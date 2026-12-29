#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEState.h"
#include "GASC_AoEDirection.h"
#include "Components/SceneComponent.h"
#include "Curves/CurveFloat.h"

namespace
{
float MotionDuration(const FAoEMotionEntry &Entry, const TArray<FAoEFragmentEntry> &Fragments, float Age, float WarningElapsed)
{
    if (Entry.DurationSource == EAoEMotionDuration::Explicit) return Entry.Duration;
    if (Entry.Trigger == EAoEMotionTrigger::Telegraph)
    {
        const auto *Warning = GASC_AoE::Find<FAoETelegraphFragment>(Fragments);
        return Warning ? FMath::Max(0.f, Warning->Duration - WarningElapsed) : 0.f;
    }
    if (Entry.Trigger == EAoEMotionTrigger::Pulse && Entry.PulseBehavior == EAoEMotionPulse::Restart)
    {
        const auto *Pulse = GASC_AoE::Find<FAoEPulseFragment>(Fragments);
        return Pulse ? Pulse->Interval : 0.f;
    }
    const auto *Lifetime = GASC_AoE::Find<FAoELifetimeFragment>(Fragments);
    return Lifetime && !Lifetime->bInstant ? FMath::Max(0.f, Lifetime->Duration - Age) : 0.f;
}
void RestoreTrack(FAoEMotionTrackState &Track, FTransform &Transform, bool bScaling)
{
    if (Track.Entry.Completion != EAoEMotionCompletion::RestoreStart) return;
    if (bScaling) Transform.SetScale3D(Track.Baseline.GetScale3D());
    else
    {
        Transform.SetLocation(Track.Baseline.GetLocation());
        Transform.SetRotation(Track.Baseline.GetRotation());
    }
}
}

void UGASC_AoEInstance::InterruptMotion()
{
    const auto *Motion = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
    if (!Motion || !Motion->UsesMotionEntries()) return;
    auto &RuntimeState = *Runtime;
    // Complete only opted-in tracks; never advance the other track while settling a boundary.
    for (auto *Track : {&RuntimeState.TranslationMotion, &RuntimeState.ScalingMotion})
    {
        if (!Track->bRunning) continue;
        const bool bScaling = Track == &RuntimeState.ScalingMotion;
        if (Track->Entry.Interruption == EAoEMotionInterruption::CompleteToFinal)
        {
            if (bScaling)
                RuntimeState.Transform.SetScale3D(Track->Baseline.GetScale3D() * FMath::Max(.001f, Track->Entry.Evaluate(1.f)));
            else
            {
                // Integrate the remaining speed curve along the last heading. Boundary settlement must
                // not perform target searches, callbacks, or additional gameplay queries.
                const float Remaining = FMath::Max(0.f, Track->Duration - Track->Elapsed);
                float Distance = 0;
                constexpr int32 IntegrationSteps = 32;
                for (int32 Step = 0; Step < IntegrationSteps; ++Step)
                {
                    const float SampleTime = Track->Elapsed + Remaining * (Step + .5f) / IntegrationSteps;
                    Distance += FMath::Max(0.f, Track->Entry.Evaluate(SampleTime / FMath::Max(SMALL_NUMBER, Track->Duration))) * Remaining / IntegrationSteps;
                }
                RuntimeState.Transform.AddToTranslation(RuntimeState.Heading * Distance);
            }
            Track->Elapsed = Track->Duration;
            RestoreTrack(*Track, RuntimeState.Transform, bScaling);
        }
        Track->bRunning = false;
    }
}

void UGASC_AoEInstance::StartMotion(EAoEMotionTrigger Trigger)
{
    const auto *Motion = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
    if (!Motion || !Motion->UsesMotionEntries()) return;
    auto &RuntimeState = *Runtime;
    const FTransform GameplayTransform = RuntimeState.Transform;
    FAoEMotionTrackState PreviousTranslation, PreviousScaling;
    if (Trigger == EAoEMotionTrigger::Ended)
    {
        // Keep the public gameplay snapshot fixed at termination; only finishing media use this copy.
        InterruptMotion();
        RuntimeState.EndingTransform = RuntimeState.Transform;
        PreviousTranslation = MoveTemp(RuntimeState.TranslationMotion);
        PreviousScaling = MoveTemp(RuntimeState.ScalingMotion);
        RuntimeState.TranslationMotion = {};
        RuntimeState.ScalingMotion = {};
    }
    if (Request.bFollow && RuntimeState.Anchor.IsValid() && !RuntimeState.bAttachmentFrameCaptured)
    {
        RuntimeState.AttachmentFrame = RuntimeState.Anchor->GetSocketTransform(Request.Socket);
        if (!Motion->bInheritRotation) RuntimeState.AttachmentFrame.SetRotation(FQuat::Identity);
        if (!Motion->bInheritScale) RuntimeState.AttachmentFrame.SetScale3D(FVector::OneVector);
        RuntimeState.bAttachmentFrameCaptured = true;
    }
    for (bool bScaling : {false, true})
    {
        const auto &Entries = bScaling ? Motion->ScalingEntries : Motion->TranslationEntries;
        const auto *Entry = Entries.FindByPredicate([&](const FAoEMotionEntry &Candidate) { return Candidate.Trigger == Trigger; });
        if (!Entry) continue;
        auto &Track = bScaling ? RuntimeState.ScalingMotion : RuntimeState.TranslationMotion;
        if (Trigger == EAoEMotionTrigger::Pulse && Entry->PulseBehavior == EAoEMotionPulse::Continue &&
            Track.bStarted && Track.Entry.Trigger == Trigger) continue;
        if (Track.bRunning)
        {
            // Settle only the property being replaced. Independent tracks are unaffected.
            auto &OtherTrack = bScaling ? RuntimeState.TranslationMotion : RuntimeState.ScalingMotion;
            const bool bOtherRunning = OtherTrack.bRunning;
            OtherTrack.bRunning = false;
            InterruptMotion();
            OtherTrack.bRunning = bOtherRunning;
        }
        FTransform *Captured = Track.Captured.Find(Trigger);
        if (!Captured) Captured = &Track.Captured.Add(Trigger, RuntimeState.Transform);
        Track.Baseline = (Trigger == EAoEMotionTrigger::Pulse || Entry->StartFrom == EAoEMotionStart::CapturedBaseline)
            ? *Captured : RuntimeState.Transform;
        Track.Entry = *Entry;
        if (Entry->Curve.ExternalCurve) ResidentAssets.AddUnique(Entry->Curve.ExternalCurve);
        Track.Elapsed = 0;
        Track.Duration = MotionDuration(*Entry, Resolved, RuntimeState.Age, RuntimeState.Wait);
        Track.bStarted = true;
        Track.bRunning = Track.Duration > 0;
        if (bScaling)
            RuntimeState.Transform.SetScale3D(Track.Baseline.GetScale3D() * FMath::Max(.001f, Entry->Evaluate(0.f)));
        else
        {
            RuntimeState.Transform.SetLocation(Track.Baseline.GetLocation());
            RuntimeState.Transform.SetRotation(Track.Baseline.GetRotation());
            RuntimeState.Speed = Motion->Speed;
            RuntimeState.Heading = GASC_AoEMotion::ResolveDirection(*Motion, Request, RuntimeState.Transform, GetTypeHash(Handle.Id));
            if (Trigger != EAoEMotionTrigger::Ended && !RuntimeState.bPreview &&
                (Motion->Mode == EAoEMotion::Seek || Motion->Mode == EAoEMotion::AcquireDirection))
                AcquireMovementTarget();
        }
    }
    if (Trigger == EAoEMotionTrigger::Ended)
    {
        RuntimeState.EndingTransform = RuntimeState.Transform;
        RuntimeState.bEndingMotion = RuntimeState.TranslationMotion.bRunning || RuntimeState.ScalingMotion.bRunning;
        RuntimeState.EndingTranslationMotion = MoveTemp(RuntimeState.TranslationMotion);
        RuntimeState.EndingScalingMotion = MoveTemp(RuntimeState.ScalingMotion);
        RuntimeState.TranslationMotion = MoveTemp(PreviousTranslation);
        RuntimeState.ScalingMotion = MoveTemp(PreviousScaling);
        RuntimeState.Transform = GameplayTransform;
    }
}

void UGASC_AoEInstance::AdvanceMotion(float DeltaTime, bool bPresentationOnly)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Motion);
    const auto *Motion = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
    if (!Motion || !Motion->UsesMotionEntries()) return;
    auto &RuntimeState = *Runtime;
    const FTransform GameplayTransform = RuntimeState.Transform;
    if (bPresentationOnly) RuntimeState.Transform = RuntimeState.EndingTransform;
    auto &Translation = bPresentationOnly ? RuntimeState.EndingTranslationMotion : RuntimeState.TranslationMotion;
    if (Translation.bRunning)
    {
        const float Step = FMath::Min(FMath::Max(0.f, DeltaTime), FMath::Max(0.f, Translation.Duration - Translation.Elapsed));
        const float Alpha = (Translation.Elapsed + Step * .5f) / FMath::Max(SMALL_NUMBER, Translation.Duration);
        Translation.Elapsed += Step;
        const float Speed = FMath::Max(0.f, Translation.Entry.Evaluate(Alpha));
        if (bPresentationOnly || RuntimeState.bPreview)
            RuntimeState.Transform.AddToTranslation(RuntimeState.Heading * Speed * Step);
        else
        {
            // Pass the sampled speed without copying fragment arrays/curves on every active frame.
            AdvanceTranslation(Step, *Motion, Alpha, Speed);
            if (State == EAoEState::Ending || State == EAoEState::Ended) return;
        }
        if (Translation.Elapsed >= Translation.Duration)
        {
            Translation.bRunning = false;
            RestoreTrack(Translation, RuntimeState.Transform, false);
        }
    }
    auto &Scaling = bPresentationOnly ? RuntimeState.EndingScalingMotion : RuntimeState.ScalingMotion;
    if (Scaling.bRunning)
    {
        Scaling.Elapsed = FMath::Min(Scaling.Duration, Scaling.Elapsed + FMath::Max(0.f, DeltaTime));
        RuntimeState.Transform.SetScale3D(Scaling.Baseline.GetScale3D() * FMath::Max(.001f, Scaling.Entry.Evaluate(Scaling.Elapsed / FMath::Max(SMALL_NUMBER, Scaling.Duration))));
        if (Scaling.Elapsed >= Scaling.Duration)
        {
            Scaling.bRunning = false;
            RestoreTrack(Scaling, RuntimeState.Transform, true);
        }
    }
    if (bPresentationOnly)
    {
        RuntimeState.EndingTransform = RuntimeState.Transform;
        RuntimeState.Transform = GameplayTransform;
        RuntimeState.bEndingMotion = Translation.bRunning || Scaling.bRunning;
    }
}
