#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEPerformance.h"
#include "GASC_AoEState.h"
#include "GASC_AoEDirection.h"
#include "Game/Systems/Targeting/Filtering/GASC_TargetFilter_GameplayRules.h"
#include "Game/Systems/AoE/GASC_AoEBlueprint.h"
#include "Misc/ScopeExit.h"
#include "Misc/CoreDelegates.h"
#include "DrawDebugHelpers.h"
#include "Debug/DebugDrawService.h"
#include "Serialization/ArchiveCountMem.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "GASC_AoEGeometry.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Abilities/GameplayAbility.h"
#include "Game/Systems/Damage/Statics/GASC_ResourcePipelineStatics.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Game/GameplayAbilitySystem/AttributeSets/GASCourseHealthAttributeSet.h"
#include "GenericTeamAgentInterface.h"
#include "TargetingSystem/TargetingSubsystem.h"
#include "TargetingSystem/TargetingPreset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Engine/CollisionProfile.h"
#include "Engine/AssetManager.h"
#include "EngineUtils.h"
#include "Components/SplineComponent.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Game/Systems/Subsystems/ProjectilePooling/GASC_ProjectilePoolingSubsystem.h"
#include "Game/Projectile/GASCourseProjectile.h"
#include "Game/Projectile/Components/GASCourseProjectileMovementComp.h"
#include "Components/CapsuleComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

using namespace GASC_AoE;
namespace
{
// Shared source filtering keeps instance and pending-group queries consistent, including controller teams.
bool MatchesQueryIdentity(AActor *CurrentOwner, AActor *CurrentInstigator,
                          AActor *OwnerFilter, AActor *InstigatorFilter, int32 TeamId)
{
    if ((OwnerFilter && CurrentOwner != OwnerFilter) || (InstigatorFilter && CurrentInstigator != InstigatorFilter))
        return false;
    if (TeamId == -1)
        return true;
    if (TeamId < 0 || TeamId > 255)
        return false;
    AActor *TeamActor = IsValid(CurrentInstigator) ? CurrentInstigator : CurrentOwner;
    auto *TeamAgent = Cast<IGenericTeamAgentInterface>(TeamActor);
    if (!TeamAgent)
        if (const auto *TeamPawn = Cast<APawn>(TeamActor))
            TeamAgent = Cast<IGenericTeamAgentInterface>(TeamPawn->GetController());
    const int32 CurrentTeamId = TeamAgent ? TeamAgent->GetGenericTeamId().GetId() : FGenericTeamId::NoTeam.GetId();
    return CurrentTeamId == TeamId;
}
int32 Team(AActor *Actor)
{
    auto *TeamAgent = Cast<IGenericTeamAgentInterface>(Actor);
    return TeamAgent ? int32(TeamAgent->GetGenericTeamId().GetId()) : 255;
}
bool TeamPass(EAoETeamRule Rule, AActor *Source, AActor *Target, const TArray<int32> &Ids = {})
{
    int32 SourceTeam = Team(Source), TargetTeam = Team(Target);
    switch (Rule)
    {
    case EAoETeamRule::Friendly:
        return SourceTeam != 255 && TargetTeam == SourceTeam;
    case EAoETeamRule::Hostile:
        return SourceTeam != 255 && TargetTeam != 255 && TargetTeam != SourceTeam;
    case EAoETeamRule::Explicit:
        return Ids.Contains(TargetTeam);
    default:
        return true;
    }
}
FGameplayTagContainer Tags(AActor *Actor)
{
    FGameplayTagContainer OwnedTags;
    if (auto *ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor))
        ASC->GetOwnedGameplayTags(OwnedTags);
    return OwnedTags;
}
float Proximity(const TArray<FAoEFragmentEntry> &Fragments, const FVector &Origin, const FVector &Target)
{
    auto *ProximityFragment = GASC_AoE::Find<FAoEProximityFragment>(Fragments);
    if (!ProximityFragment)
        return 1;
    const float TargetDistance = FVector::Dist2D(Origin, Target);
    if (TargetDistance <= ProximityFragment->InnerDistance)
        return 1;
    if (TargetDistance >= ProximityFragment->OuterDistance)
        return 0;
    const float Alpha = (TargetDistance - ProximityFragment->InnerDistance) /
                        (ProximityFragment->OuterDistance - ProximityFragment->InnerDistance);
    return FMath::Clamp(
        ProximityFragment->bCustomCurve
            ? ProximityFragment->Curve.GetRichCurveConst()->Eval(Alpha, 1 - Alpha)
            : float(1 - UKismetMathLibrary::Ease(0, 1, Alpha, ProximityFragment->Easing, ProximityFragment->Exponent)),
        0.f, 1.f);
}
void Resources(const TArray<FAoEFragmentEntry> &Fragments,
               TFunctionRef<void(const FString &, const FAoEResourceFragment &, bool)> Fn)
{
    for (const auto &FragmentEntry : Fragments)
    {
        if (const auto *HealingFragment = FragmentEntry.Data.GetPtr<FAoEHealingFragment>())
            Fn(FragmentEntry.Id.ToString(), *HealingFragment, true);
        else if (const auto *Damage = FragmentEntry.Data.GetPtr<FAoEDamageFragment>())
            Fn(FragmentEntry.Id.ToString(), *Damage, false);
        else if (const auto *Combined = FragmentEntry.Data.GetPtr<FAoECombinedFragment>())
        {
            Fn(FragmentEntry.Id.ToString() + TEXT(".Damage"), Combined->Damage, false);
            Fn(FragmentEntry.Id.ToString() + TEXT(".Healing"), Combined->Healing, true);
        }
    }
}
float ScheduleWeight(const FAoEResourceFragment &ResourceFragment, const TArray<FAoEFragmentEntry> &Fragments,
                     float After = -1)
{
    const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Fragments);
    const auto *PulseFragment = GASC_AoE::Find<FAoEPulseFragment>(Fragments);
    if (!PulseFragment || !LifetimeFragment || LifetimeFragment->Duration < 0)
        return 1;
    float Weight = 0;
    if (After < 0 && ResourceFragment.Events.Contains(EAoETrigger::Activation))
        Weight += ResourceFragment.ActivationWeight;
    if (ResourceFragment.Events.Contains(EAoETrigger::Pulse))
    {
        const int32 Count = FMath::Max(0, FMath::CeilToInt(LifetimeFragment->Duration / PulseFragment->Interval) - 1);
        const int32 Passed = After < 0 ? 0 : FMath::FloorToInt(After / PulseFragment->Interval);
        Weight += FMath::Max(0, Count - Passed) * ResourceFragment.PulseWeight;
        if (PulseFragment->bPulseOnActivation && After < 0)
            Weight += ResourceFragment.PulseWeight;
    }
    if (ResourceFragment.Events.Contains(EAoETrigger::Ended) &&
        LifetimeFragment->PayloadReasons.Contains(EAoEEndReason::Expired) && After < LifetimeFragment->Duration)
        Weight += ResourceFragment.EndWeight;
    return Weight;
}
float EventWeight(const FAoEResourceFragment &ResourceFragment, EAoETrigger Trigger)
{
    return Trigger == EAoETrigger::Activation ? ResourceFragment.ActivationWeight
           : Trigger == EAoETrigger::Ended    ? ResourceFragment.EndWeight
                                              : ResourceFragment.PulseWeight;
}
bool NeedsMembership(const TArray<FAoEFragmentEntry> &Fragments)
{
    bool bNeedsMembership = GASC_AoE::Find<FAoEAbilitiesFragment>(Fragments) != nullptr;
    // Enter/Exit payloads should not silently depend on adding a separate cadence fragment.
    for (const auto &Entry : Fragments)
        if (Entry.Data.IsValid())
            if (const auto *EventsProperty =
                    FindFProperty<FArrayProperty>(Entry.Data.GetScriptStruct(), TEXT("Events")))
            {
                const auto *EnumProperty = CastField<FEnumProperty>(EventsProperty->Inner);
                if (!EnumProperty || EnumProperty->GetEnum() != StaticEnum<EAoETrigger>())
                    continue;
                const auto *Triggers =
                    EventsProperty->ContainerPtrToValuePtr<TArray<EAoETrigger>>(Entry.Data.GetMemory());
                bNeedsMembership |= Triggers->Contains(EAoETrigger::Enter) || Triggers->Contains(EAoETrigger::Exit);
            }
    for (const auto &Entry : Fragments)
        if (const auto *Effects = Entry.Data.GetPtr<FAoEEffectsFragment>())
            for (const auto &Effect : Effects->Effects)
                bNeedsMembership |= Effect.Events.Contains(EAoETrigger::Enter) || Effect.Events.Contains(EAoETrigger::Exit) || Effect.bRemoveOnExit;
    Resources(Fragments, [&](const FString &, const FAoEResourceFragment &Resource, bool) {
        bNeedsMembership |= Resource.Events.Contains(EAoETrigger::Enter) || Resource.Events.Contains(EAoETrigger::Exit);
    });
    return bNeedsMembership;
}
void ResolveInstanceShapeChoices(TArray<FAoEFragmentEntry> &Fragments, const FGuid &InstanceId,
                                 const TSet<FName> *ChangedEntries = nullptr)
{
    for (auto &FragmentEntry : Fragments)
    {
        if (ChangedEntries && !ChangedEntries->Contains(FragmentEntry.Id))
            continue;
        // The instance ID supplies independent randomness, while each entry's seed stays stable across
        // unrelated edits. Resolve on copies only so previews, queries and render bounds use one choice.
        FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(InstanceId), GetTypeHash(FragmentEntry.Id))));
        if (auto *Shapes = FragmentEntry.Data.GetMutablePtr<FAoEShapeFragment>())
            for (auto &Shape : Shapes->Shapes)
                GASC_AoE::ResolveRandomizedSubdivisions(Shape, Random);
        if (auto *Armed = FragmentEntry.Data.GetMutablePtr<FAoEArmedFragment>(); Armed && Armed->bOverrideShape)
            GASC_AoE::ResolveRandomizedSubdivisions(Armed->TriggerShape, Random);
    }
}
TArray<FSoftObjectPath> RequiredAssets(const TArray<FAoEFragmentEntry> &Fragments)
{
    TArray<FSoftObjectPath> Paths;
    for (const auto &FragmentEntry : Fragments)
    {
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEEffectsFragment>())
            for (const auto &EffectEntry : Fragment->Effects)
                if (!EffectEntry.Effect.IsNull())
                    Paths.AddUnique(EffectEntry.Effect.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEAbilitiesFragment>())
            for (const auto &Ability : Fragment->Abilities)
                if (!Ability.Ability.IsNull())
                    Paths.AddUnique(Ability.Ability.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEMotionFragment>())
            if (!Fragment->TargetPreset.IsNull())
                Paths.AddUnique(Fragment->TargetPreset.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoESelectionFragment>())
            if (!Fragment->TargetPreset.IsNull())
                Paths.AddUnique(Fragment->TargetPreset.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEProjectileInteractionFragment>())
            if (!Fragment->Eligibility.TargetPreset.IsNull())
                Paths.AddUnique(Fragment->Eligibility.TargetPreset.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEArmedFragment>())
            if (!Fragment->Eligibility.TargetPreset.IsNull())
                Paths.AddUnique(Fragment->Eligibility.TargetPreset.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEProjectileEmissionFragment>())
            if (!Fragment->Definition.IsNull())
                Paths.AddUnique(Fragment->Definition.ToSoftObjectPath());
        if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEChildSpawnFragment>())
            if (!Fragment->Definition.IsNull())
                Paths.AddUnique(Fragment->Definition.ToSoftObjectPath());
        if (GASC_AoE::Find<FAoEArmedFragment>(Fragments))
            if (auto *Fragment = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
                for (const auto &PurposeGroup : Fragment->PurposeGroups)
                if (PurposeGroup.Matches(EAoETrigger::Telegraph))
                    for (const auto &MediaEntry : PurposeGroup.Entries)
                    {
                        if (!MediaEntry.Asset.IsNull())
                            Paths.AddUnique(MediaEntry.Asset.ToSoftObjectPath());
                        if (!MediaEntry.ActorClass.IsNull())
                            Paths.AddUnique(MediaEntry.ActorClass.ToSoftObjectPath());
                    }
    }
    return Paths;
}
} // namespace
UGASC_AoEInstance::UGASC_AoEInstance() : Runtime(MakeShared<FAoEInstanceState>())
{
}
UGASC_AoEInstance::~UGASC_AoEInstance() = default;
UWorld *UGASC_AoEInstance::GetWorld() const
{
    return GetOuter() ? GetOuter()->GetWorld() : nullptr;
}
FAoEInstanceState &UGASC_AoEInstance::Internal()
{
    return *Runtime;
}
const FAoEInstanceState &UGASC_AoEInstance::Internal() const
{
    return *Runtime;
}

bool UGASC_AoEInstance::Start()
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Lifecycle);
    auto &RuntimeState = *Runtime;
    if (RuntimeState.bStarted || State != EAoEState::Preparing)
        return false;
    if (!LastError.IsEmpty())
    {
        End(EAoEEndReason::PreparationFailed);
        return false;
    }
    RuntimeState.bStartRequested = true;
    if (RuntimeState.bPaused)
        return true;
    RuntimeState.bStarted = true;
    // Required gameplay classes gate preparation; optional presentation loads use a separate path.
    // Re-enter Start only while still Preparing so a completed load cannot resurrect a cancelled AoE.
    const auto Paths = RequiredAssets(Resolved);
    if (Paths.ContainsByPredicate([](const FSoftObjectPath &AssetPath) { return !AssetPath.ResolveObject(); }))
    {
        auto Weak = TWeakObjectPtr<UGASC_AoEInstance>(this);
        RuntimeState.Loads.Add(UAssetManager::GetStreamableManager().RequestAsyncLoad(
            Paths, FStreamableDelegate::CreateLambda([Weak, Paths]() {
                if (!Weak.IsValid() || Weak->State != EAoEState::Preparing)
                    return;
                for (const auto &AssetPath : Paths)
                    if (!AssetPath.ResolveObject())
                    {
                        Weak->LastError = TEXT("Required AoE asset failed to load: ") + AssetPath.ToString();
                        Weak->End(EAoEEndReason::PreparationFailed);
                        return;
                    }
                Weak->Runtime->bStarted = false;
                Weak->Start();
            })));
        return true;
    }
    RuntimeState.bStartRequested = false;
    for (const auto &AssetPath : Paths)
        ResidentAssets.Add(AssetPath.ResolveObject());
    if (const auto *Sustain = GASC_AoE::Find<FAoESustainFragment>(Resolved);
        Sustain && Sustain->bRequired && !RuntimeState.bSustained)
    {
        LastError = TEXT("Sustained AoE needs an active sustain source.");
        End(EAoEEndReason::SourceEnded);
        return false;
    }
    if (GASC_AoE::Find<FAoEArmedFragment>(Resolved))
    {
        State = EAoEState::Armed;
        RuntimeState.Wait = 0;
    }
    else
        BeginWarning();
    return true;
}
void UGASC_AoEInstance::BeginWarning()
{
    if (const auto *TelegraphFragment = GASC_AoE::Find<FAoETelegraphFragment>(Resolved);
        TelegraphFragment && TelegraphFragment->Duration > 0)
    {
        State = EAoEState::Telegraphing;
        Runtime->Wait = 0;
        StartMotion(EAoEMotionTrigger::Telegraph);
        if (State != EAoEState::Telegraphing) return;
        PlayPresentation(EAoETrigger::Telegraph);
        Emit(EAoETrigger::Telegraph);
    }
    else
        BeginGameplay();
}
void UGASC_AoEInstance::BeginGameplay()
{
    if (State == EAoEState::Ending || State == EAoEState::Ended)
        return;
    auto &RuntimeState = *Runtime;
    InterruptMotion();
    RuntimeState.EndPresentationRevision = 0;
    CleanupPresentation();
    State = EAoEState::Active;
    RuntimeState.Age = 0;
    RuntimeState.Wait = 0;
    if (RuntimeState.bPendingForceEnd)
    {
        End(RuntimeState.EndReason, true);
        return;
    }
    if (auto *MotionFragment = GASC_AoE::Find<FAoEMotionFragment>(Resolved))
    {
        // Resolve age-zero geometry before any activation selection or callbacks run.
        if (!MotionFragment->UsesMotionEntries() && MotionFragment->bScaleCurve)
            RuntimeState.Transform.SetScale3D(Request.Transform.GetScale3D() *
                                              FMath::Max(.001f, MotionFragment->EvaluateScale(0.f)));
        RuntimeState.Speed = MotionFragment->Speed;
        RuntimeState.Heading = GASC_AoEMotion::ResolveDirection(*MotionFragment, Request, RuntimeState.Transform, GetTypeHash(Handle.Id));
        if (!MotionFragment->UsesMotionEntries() && (MotionFragment->Mode == EAoEMotion::Seek || MotionFragment->Mode == EAoEMotion::AcquireDirection))
            AcquireMovementTarget();
    }
    StartMotion(EAoEMotionTrigger::Activation);
    if (State != EAoEState::Active)
        return;
    auto *Sub = GetWorld()->GetSubsystem<UGASC_AoESubsystem>();
    Sub->QueueEvent(this, EAoETrigger::Activation);
    if (State != EAoEState::Active)
        return;
    if (const auto *PulseFragment = GASC_AoE::Find<FAoEPulseFragment>(Resolved))
    {
        RuntimeState.NextPulse = PulseFragment->Interval;
        if (PulseFragment->bPulseOnActivation)
            Sub->QueueEvent(this, EAoETrigger::Pulse);
    }
    // Instant completion is resolved after its queued activation and optional initial pulse.
}
void UGASC_AoEInstance::Emit(EAoETrigger Trigger, EAoETargetStatus Status, const TArray<FAoETargetRecord> &Targets)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Callbacks);
    auto &RuntimeState = *Runtime;
    FAoEContext EventContext;
    EventContext.Handle = Handle;
    EventContext.Trigger = Trigger;
    EventContext.TargetStatus = Status;
    EventContext.Targets = Targets;
    EventContext.Transform = RuntimeState.Transform;
    EventContext.Owner = RuntimeState.Owner.Get();
    EventContext.Instigator = RuntimeState.Instigator.Get();
    EventContext.EndReason = RuntimeState.EndReason;
    EventContext.PreviousOwner = RuntimeState.PreviousOwner.Get();
    EventContext.Time = GetWorld()->GetTimeSeconds();
    if (Trigger == EAoETrigger::Enter || Trigger == EAoETrigger::Exit)
    {
        EventContext.Targets.Reset();
        EventContext.MembershipTargets = Targets;
        EventContext.TargetStatus = EAoETargetStatus::Membership;
    }
    RuntimeState.Context = EventContext;
    TRACE_BOOKMARK(TEXT("AoE %s trigger=%d revision=%d selected=%d"), *Handle.Id.ToString(), int32(Trigger),
                   RuntimeState.Revision, EventContext.Targets.Num());
    if (RuntimeState.bSilent || RuntimeState.bPreview)
        return;
    if (const auto *ArmedFragment = GASC_AoE::Find<FAoEArmedFragment>(Resolved);
        ArmedFragment && ArmedFragment->bReusable &&
        (RuntimeState.EndReason == EAoEEndReason::Expired || RuntimeState.EndReason == EAoEEndReason::Completed))
        EventContext.bTerminal = false;
    RuntimeState.Context = EventContext;
#if !UE_BUILD_SHIPPING
    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->CaptureDebugEvent(
        EventContext, Request.Definition ? Request.Definition->GetName() : TEXT("custom"));
#endif
    OnEvent.Broadcast(EventContext);
    if (auto *EventsFragment = GASC_AoE::Find<FAoEEventsFragment>(Resolved))
    {
        FGameplayTag Tag = Trigger == EAoETrigger::Activation         ? EventsFragment->ActivationTag
                           : Trigger == EAoETrigger::Pulse            ? EventsFragment->PulseTag
                           : Trigger == EAoETrigger::Ended            ? EventsFragment->EndedTag
                           : Trigger == EAoETrigger::Telegraph        ? EventsFragment->TelegraphTag
                           : Trigger == EAoETrigger::OwnershipChanged ? EventsFragment->OwnershipChangedTag
                           : Trigger == EAoETrigger::Enter            ? EventsFragment->EnterTag
                           : Trigger == EAoETrigger::Exit             ? EventsFragment->ExitTag
                                                                      : FGameplayTag();
        FGameplayEventData Data;
        Data.EventTag = Tag;
        Data.Instigator = RuntimeState.Instigator.Get();
        Data.OptionalObject = this;
        Data.EventMagnitude = Targets.Num();
        if (Tag.IsValid() && RuntimeState.Instigator.IsValid())
            UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(RuntimeState.Instigator.Get(), Tag, Data);
        if (Trigger != EAoETrigger::Enter && Trigger != EAoETrigger::Exit && EventsFragment->bNotifyTargets &&
            EventsFragment->SelectedTargetTag.IsValid())
            for (const auto &TargetRecord : Targets)
            {
                Data.EventTag = EventsFragment->SelectedTargetTag;
                Data.Target = TargetRecord.Target;
                UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetRecord.Target,
                                                                         EventsFragment->SelectedTargetTag, Data);
            }
    }
    if (!RuntimeState.bInEvent)
        GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->Record(this);
}
FAoESnapshot UGASC_AoEInstance::GetSnapshot() const
{
    const auto &RuntimeState = *Runtime;
    FAoESnapshot Snapshot;
    Snapshot.Handle = Handle;
    Snapshot.State = State;
    Snapshot.Spawn = Request;
    Snapshot.Transform = RuntimeState.Transform;
    Snapshot.Fragments = Resolved;
    Snapshot.Context = RuntimeState.Context;
    Snapshot.Diagnostics = RuntimeState.Diagnostics;
    Snapshot.Age = RuntimeState.Age;
    Snapshot.CapturedAmounts = RuntimeState.Amounts;
    Snapshot.AccountedAmounts = RuntimeState.Accounted;
    Snapshot.NextPulse = RuntimeState.NextPulse;
    Snapshot.SeekAttempts = RuntimeState.SearchAttempts;
    Snapshot.CPUTimeMs = RuntimeState.CPUTimeMs;
    Snapshot.Revision = RuntimeState.Revision;
    Snapshot.bPaused = RuntimeState.bPaused;
    const auto CopyTrack = [](const FAoEMotionTrackState &Track) {
        FAoEMotionSnapshot Result;
        Result.bStarted = Track.bStarted;
        Result.bRunning = Track.bRunning;
        Result.Trigger = Track.Entry.Trigger;
        Result.Elapsed = Track.Elapsed;
        Result.Duration = Track.Duration;
        Result.NormalizedTime = Track.Duration > 0 ? FMath::Clamp(Track.Elapsed / Track.Duration, 0.f, 1.f) : 0;
        Result.Baseline = Track.Baseline;
        return Result;
    };
    Snapshot.TranslationMotion = CopyTrack(RuntimeState.TranslationMotion);
    Snapshot.ScalingMotion = CopyTrack(RuntimeState.ScalingMotion);
    Snapshot.EndingTranslationMotion = CopyTrack(RuntimeState.EndingTranslationMotion);
    Snapshot.EndingScalingMotion = CopyTrack(RuntimeState.EndingScalingMotion);
    Snapshot.EndingPresentationTransform = RuntimeState.EndingTransform;
    return Snapshot;
}
void UGASC_AoEInstance::CollectTargets(TArray<FAoETargetRecord> &Out, bool bTrigger)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Query);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Acquisition);
    auto &RuntimeState = *Runtime;
    RuntimeState.Diagnostics.Reset();
    Out.Reset();
    const auto *SF = GASC_AoE::Find<FAoEShapeFragment>(Resolved);
    if (!SF)
        return;
    FAoESelectionFragment Default;
    const auto *Filter = GASC_AoE::Find<FAoESelectionFragment>(Resolved);
    if (!Filter)
        Filter = &Default;
    TArray<FAoEShapeData> Shapes = SF->Shapes;
    if (bTrigger)
        if (const auto *ArmedFragment = GASC_AoE::Find<FAoEArmedFragment>(Resolved))
        {
            Filter = &ArmedFragment->Eligibility;
            if (ArmedFragment->bOverrideShape)
                Shapes = {ArmedFragment->TriggerShape};
        }
    if (!bTrigger)
        if (const auto *WaveFragment = GASC_AoE::Find<FAoEWaveFragment>(Resolved))
        {
            const float Alpha = FMath::Clamp(RuntimeState.Age / WaveFragment->TravelDuration, 0.f, 1.f),
                        Progress = WaveFragment->EvaluateProgress(Alpha);
            for (auto &ShapeData : Shapes)
            {
                ShapeData.Radius = FMath::Lerp(WaveFragment->StartRadius, WaveFragment->EndRadius, Progress);
                if (!WaveFragment->bFilled)
                {
                    ShapeData.Kind = EAoEShape::Ring;
                    ShapeData.InnerRadius = FMath::Max(0.f, ShapeData.Radius - WaveFragment->BandThickness);
                }
            }
        }
    ECollisionChannel Channel = ECC_Pawn;
    FCollisionResponseParams Response;
    UCollisionProfile::GetChannelAndResponseParams(TEXT("Mesh"), Channel, Response);
    FCollisionObjectQueryParams Objects;
    Objects.AddObjectTypesToQuery(Channel);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AoEOverlap), false);
    TMap<AActor *, UPrimitiveComponent *> Candidates;
    for (const auto &ShapeData : Shapes)
    {
        const FTransform ShapeTransform = ShapeData.LocalTransform * RuntimeState.Transform;
        float Rad = ShapeData.Kind == EAoEShape::Box ? ShapeData.HalfExtents.Size()
                    : ShapeData.Kind == EAoEShape::Sphere
                        ? ShapeData.Radius
                        : FMath::Sqrt(ShapeData.Radius * ShapeData.Radius + ShapeData.Height * ShapeData.Height * .25f);
        TArray<FOverlapResult> Hits;
        GetWorld()->OverlapMultiByObjectType(Hits, ShapeTransform.GetLocation(), FQuat::Identity, Objects,
                                             FCollisionShape::MakeSphere(Rad * ShapeTransform.GetScale3D().X), Query);
        for (const auto &Overlap : Hits)
        {
            auto *CollisionComponent = Overlap.GetComponent();
            auto *Actor = Overlap.GetActor();
            if (!CollisionComponent || !Actor || CollisionComponent->GetCollisionProfileName() != TEXT("Mesh"))
                continue;
            FString Error;
            if (IntersectsComponent(ShapeData, RuntimeState.Transform, CollisionComponent, Error))
            {
                if (!Candidates.Contains(Actor) ||
                    FVector::DistSquared(CollisionComponent->Bounds.Origin, RuntimeState.Transform.GetLocation()) <
                        FVector::DistSquared(Candidates[Actor]->Bounds.Origin, RuntimeState.Transform.GetLocation()))
                    Candidates.Add(Actor, CollisionComponent);
            }
            else
            {
                FAoETargetRecord RejectedTarget;
                RejectedTarget.Target = Actor;
                RejectedTarget.TargetCenter = CollisionComponent->Bounds.Origin;
                RejectedTarget.Reason = Error.IsEmpty() ? TEXT("Shape") : Error;
                RuntimeState.Diagnostics.Add(RejectedTarget);
            }
        }
    }
    for (const auto &Pair : Candidates)
    {
        auto *TargetActor = Pair.Key;
        auto *CollisionComponent = Pair.Value;
        FBox GameplayBounds(ForceInit);
        TArray<UPrimitiveComponent *> Components;
        TargetActor->GetComponents(Components);
        for (auto *Component : Components)
            if (Component->GetCollisionObjectType() == Channel && Component->GetCollisionProfileName() == TEXT("Mesh"))
            {
                if (auto *Mesh = Cast<USkeletalMeshComponent>(Component); Mesh && Mesh->GetPhysicsAsset())
                {
                    for (const auto &Body : Mesh->GetPhysicsAsset()->SkeletalBodySetups)
                        if (auto *BI = Mesh->GetBodyInstance(Body->BoneName);
                            BI && BI->IsValidBodyInstance() && CollisionEnabledHasQuery(BI->GetCollisionEnabled()))
                            GameplayBounds += BI->GetBodyBounds();
                }
                else
                    GameplayBounds += Component->Bounds.GetBox();
            }
        const FVector TargetCenter =
            GameplayBounds.IsValid ? GameplayBounds.GetCenter() : CollisionComponent->Bounds.Origin;
        FAoETargetRecord TargetRecord;
        TargetRecord.Target = TargetActor;
        TargetRecord.TargetCenter = TargetCenter;
        TargetRecord.Hit = FHitResult(TargetActor, CollisionComponent, TargetCenter, FVector::ZeroVector);
        // An overlap has identity/location but no traced surface normal or guaranteed bone.
        // Preserve the query origin/end for consumers without pretending it is a blocking impact.
        TargetRecord.Hit.TraceStart = RuntimeState.Transform.GetLocation();
        TargetRecord.Hit.TraceEnd = TargetCenter;
        TargetRecord.Hit.bBlockingHit = false;
        TargetRecord.HitSource = EAoEHitSource::Overlap;
        if (TargetRecord.Reason.IsEmpty() && Filter->bRefineContact)
        {
            FHitResult Hit;
            if (CollisionComponent->LineTraceComponent(Hit, RuntimeState.Transform.GetLocation(), TargetCenter, Query))
            {
                TargetRecord.Hit = Hit;
                TargetRecord.HitSource = EAoEHitSource::Contact;
            }
            else if (Filter->bSkipIfContactMissing)
                TargetRecord.Reason = TEXT("ContactUnavailable");
        }
        if (TargetRecord.Reason.IsEmpty())
            Out.Add(TargetRecord);
        else
            RuntimeState.Diagnostics.Add(TargetRecord);
    }
    GASC_AoETargeting::FilterCandidates(GetWorld(), this, RuntimeState.Owner.Get(), RuntimeState.Instigator.Get(),
                                        RuntimeState.Transform.GetLocation(), *Filter, Out, RuntimeState.Diagnostics);
    if (Filter->Ranking.IsEmpty())
        return;
    Out.Sort([&](const auto &LeftTarget, const auto &RightTarget) {
        for (const auto &Rule : Filter->Ranking)
        {
            float VA = 0, VB = 0;
            if (Rule.Criterion == EAoERank::Distance)
            {
                VA = FVector::DistSquared(LeftTarget.TargetCenter, RuntimeState.Transform.GetLocation());
                VB = FVector::DistSquared(RightTarget.TargetCenter, RuntimeState.Transform.GetLocation());
            }
            else if (Rule.Criterion == EAoERank::AuthoredPriority)
            {
                auto *MA = LeftTarget.Target->template FindComponentByClass<UGASC_AoETargetComponent>();
                auto *MB = RightTarget.Target->template FindComponentByClass<UGASC_AoETargetComponent>();
                VA = MA ? MA->SelectionPriority : 0;
                VB = MB ? MB->SelectionPriority : 0;
            }
            else if (Rule.Criterion == EAoERank::HealthFraction)
            {
                auto Health = [](AActor *Actor) {
                    auto *ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor);
                    return ASC ? ASC->GetNumericAttribute(UGASCourseHealthAttributeSet::GetCurrentHealthAttribute()) /
                                     FMath::Max(1.f, ASC->GetNumericAttribute(
                                                         UGASCourseHealthAttributeSet::GetMaxHealthAttribute()))
                               : 1.f;
                };
                VA = Health(LeftTarget.Target);
                VB = Health(RightTarget.Target);
            }
            if (!FMath::IsNearlyEqual(VA, VB))
                return Rule.bDescending ? VA > VB : VA < VB;
        }
        return LeftTarget.Target->GetUniqueID() < RightTarget.Target->GetUniqueID();
    });
}
void UGASC_AoEInstance::ResolveEvent(EAoETrigger Trigger, const TArray<FAoETargetRecord> &Selected, float Manual,
                                     bool bManual)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Payload);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Payloads);
    auto &RuntimeState = *Runtime;
    RuntimeState.bInEvent = true;
    TArray<FAoETargetRecord> Targets = Selected;
    struct FPayload
    {
        FString Id;
        const FAoEResourceFragment *Data;
        bool bHeal;
    };
    TArray<FPayload> Payloads;
    Resources(Resolved, [&](const FString &Id, const FAoEResourceFragment &ResourceFragment, bool bHealing) {
        if (ResourceFragment.Events.Contains(Trigger))
            Payloads.Add({Id, &ResourceFragment, bHealing});
    });
    Payloads.StableSort([](const auto &LeftPayload, const auto &RightPayload) {
        return LeftPayload.Data->Order < RightPayload.Data->Order;
    });
    for (const auto &Payload : Payloads)
    {
        const auto &ResourceFragment = *Payload.Data;
        float Amount = bManual ? (Manual >= 0 ? Manual : RuntimeState.ManualAmounts.FindRef(Payload.Id))
                               : RuntimeState.Amounts.FindRef(Payload.Id);
        if (!bManual && ResourceFragment.bTotalDuration && GASC_AoE::Find<FAoEPulseFragment>(Resolved))
            Amount *= EventWeight(ResourceFragment, Trigger);
        if (!bManual)
            RuntimeState.Accounted.FindOrAdd(Payload.Id) += Amount;
        for (auto &TargetRecord : Targets)
        {
            if (!IsValid(TargetRecord.Target))
            {
                TargetRecord.PayloadNotes += Payload.Id + TEXT(": target unavailable; ");
                continue;
            }
            if (!ResourceFragment.bAffectInstigator && TargetRecord.Target == RuntimeState.Instigator)
            {
                TargetRecord.PayloadNotes += Payload.Id + TEXT(": instigator excluded; ");
                continue;
            }
            if (!TeamPass(ResourceFragment.Recipients, RuntimeState.Instigator.Get(), TargetRecord.Target))
            {
                TargetRecord.PayloadNotes += Payload.Id + TEXT(": recipient team; ");
                continue;
            }
            FDamagePipelineContext DamageContext;
            DamageContext.HitResult = TargetRecord.Hit;
            DamageContext.DamageType = ResourceFragment.DamageType.IsValid()
                                           ? ResourceFragment.DamageType
                                           : (Payload.bHeal ? DamageType_Healing : DamageType_Physical);
            DamageContext.GrantedTags = ResourceFragment.GrantedTags;
            // Provenance belongs to every AoE resource submission, including healing and manual pulses.
            DamageContext.GrantedTags.AddTag(DamageInstance_AoE);
            float Value =
                Amount * (ResourceFragment.bUseProximity
                              ? Proximity(Resolved, RuntimeState.Transform.GetLocation(), TargetRecord.TargetCenter)
                              : 1.f);
            if (Payload.bHeal)
                TargetRecord.bHealingSubmitted |= UGASC_ResourcePipelineStatics::ApplyHealToTarget(
                    TargetRecord.Target, RuntimeState.Instigator.Get(), Value, DamageContext);
            else
                TargetRecord.bDamageSubmitted |= UGASC_ResourcePipelineStatics::ApplyDamageToTarget(
                    TargetRecord.Target, RuntimeState.Instigator.Get(), Value, DamageContext);
            if (!(Payload.bHeal ? TargetRecord.bHealingSubmitted : TargetRecord.bDamageSubmitted))
                TargetRecord.PayloadNotes += Payload.Id + TEXT(": pipeline rejected submission; ");
        }
    }
    for (const auto &Entry : Resolved)
    {
        if (const auto *Fragment = Entry.Data.GetPtr<FAoEEffectsFragment>())
            for (const auto &PayloadEntry : Fragment->Effects)
                if (PayloadEntry.Events.Contains(Trigger))
                    for (const auto &TargetRecord : Targets)
                    {
                        if (!IsValid(TargetRecord.Target) ||
                            (!PayloadEntry.bAffectInstigator && TargetRecord.Target == RuntimeState.Instigator) ||
                            !TeamPass(PayloadEntry.Recipients, RuntimeState.Instigator.Get(), TargetRecord.Target))
                            continue;
                        auto *Source =
                            UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(RuntimeState.Instigator.Get());
                        auto *Dest = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetRecord.Target);
                        auto *Class = PayloadEntry.Effect.Get();
                        if (!Source || !Dest || !Class)
                            continue;
                        auto Context = Source->MakeEffectContext();
                        Context.AddSourceObject(this);
                        Context.AddHitResult(TargetRecord.Hit);
                        auto Spec = Source->MakeOutgoingSpec(Class, Request.EvaluationLevel, Context);
                        if (!Spec.IsValid())
                            continue;
                        if (PayloadEntry.bSetProximity)
                            Spec.Data->SetSetByCallerMagnitude(
                                Data_Proximity_Strength,
                                Proximity(Resolved, RuntimeState.Transform.GetLocation(), TargetRecord.TargetCenter));
                        const auto GrantedHandle = Source->ApplyGameplayEffectSpecToTarget(*Spec.Data, Dest);
                        if (PayloadEntry.bRemoveOnExit && GrantedHandle.IsValid())
                            RuntimeState.Grants.Add({TargetRecord.Target, Dest, GrantedHandle, Entry.Id});
                    }
        if (const auto *Fragment = Entry.Data.GetPtr<FAoEAbilitiesFragment>())
            for (const auto &PayloadEntry : Fragment->Abilities)
                if (PayloadEntry.Events.Contains(Trigger))
                    for (auto &TargetRecord : Targets)
                    {
                        if (!IsValid(TargetRecord.Target) ||
                            (!PayloadEntry.bAffectInstigator && TargetRecord.Target == RuntimeState.Instigator) ||
                            !TeamPass(PayloadEntry.Recipients, RuntimeState.Instigator.Get(), TargetRecord.Target))
                            continue;
                        auto *Dest = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetRecord.Target);
                        auto *Class = PayloadEntry.Ability.Get();
                        if (!Dest || !Class || Class->HasAnyClassFlags(CLASS_Abstract))
                        {
                            TargetRecord.PayloadNotes +=
                                Entry.Id.ToString() + TEXT(": ability class or target ASC unavailable; ");
                            continue;
                        }
                        // Never take ownership of a spec granted by another system or multiply grants on pulses.
                        if (Dest->FindAbilitySpecFromClass(Class))
                        {
                            TargetRecord.PayloadNotes += Entry.Id.ToString() + TEXT(": ability already granted; ");
                            continue;
                        }
                        FGameplayAbilitySpec Spec(Class, FMath::Max(1, FMath::FloorToInt(Request.EvaluationLevel)),
                                                  INDEX_NONE, this);
                        const auto GrantedHandle = Dest->GiveAbility(Spec);
                        if (!GrantedHandle.IsValid())
                        {
                            TargetRecord.PayloadNotes += Entry.Id.ToString() + TEXT(": ability grant failed; ");
                            continue;
                        }
                        RuntimeState.AbilityGrants.Add({TargetRecord.Target, Dest, GrantedHandle, Entry.Id});
                        TargetRecord.PayloadNotes += Entry.Id.ToString() + TEXT(": ability granted; ");
                        // Grant hooks may already activate a custom ability. Do not issue a second activation.
                        const auto *Granted = Dest->FindAbilitySpecFromHandle(GrantedHandle);
                        if (PayloadEntry.bActivateWhenGranted && Granted && !Granted->IsActive() &&
                            !Dest->TryActivateAbility(GrantedHandle))
                            TargetRecord.PayloadNotes +=
                                Entry.Id.ToString() + TEXT(": ability activation rejected by GAS; ");
                    }
        if (const auto *Cue = Entry.Data.GetPtr<FAoEImpactCueFragment>(); Cue && Cue->Events.Contains(Trigger))
            for (const auto &TargetRecord : Targets)
            {
                if (Cue->bRequireResourceSubmission && !TargetRecord.bDamageSubmitted &&
                    !TargetRecord.bHealingSubmitted)
                    continue;
                if (auto *ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetRecord.Target))
                {
                    FGameplayCueParameters Parameters;
                    Parameters.Instigator = RuntimeState.Instigator;
                    Parameters.EffectCauser = RuntimeState.Owner;
                    Parameters.SourceObject = this;
                    Parameters.Location = TargetRecord.Hit.Location;
                    Parameters.Normal = TargetRecord.Hit.ImpactNormal;
                    Parameters.RawMagnitude =
                        Proximity(Resolved, RuntimeState.Transform.GetLocation(), TargetRecord.TargetCenter);
                    for (const auto &Tag : Cue->Cues)
                        ASC->ExecuteGameplayCue(Tag, Parameters);
                }
            }
        if (const auto *Child = Entry.Data.GetPtr<FAoEChildSpawnFragment>();
            Child && Child->Events.Contains(Trigger) && Child->Definition.Get() && Request.Generation < 8)
        {
            FAoEGroupRequest GroupRequest;
            GroupRequest.Spawn.Definition = Child->Definition.Get();
            GroupRequest.Spawn.Owner = RuntimeState.Owner.Get();
            GroupRequest.Spawn.Instigator = RuntimeState.Instigator.Get();
            GroupRequest.Spawn.Transform = RuntimeState.Transform;
            GroupRequest.Spawn.EvaluationLevel = Request.EvaluationLevel;
            GroupRequest.Spawn.Generation = Request.Generation + 1;
            GroupRequest.Spawn.Ancestry = Request.Ancestry;
            GroupRequest.Pattern = Child->Pattern;
            GroupRequest.Count = Child->Count;
            GroupRequest.Radius = Child->Radius;
            GroupRequest.Spacing = Child->Spacing;
            GroupRequest.Delay = Child->Delay;
            GroupRequest.ArcDegrees = Child->ArcDegrees;
            auto *Sub = GetWorld()->GetSubsystem<UGASC_AoESubsystem>();
            const FGuid Group = Sub->SpawnGroup(GroupRequest, {});
            RuntimeState.ChildGroups.Add(Group);
            Sub->BindGroupClock(Group, this, Child->bCancelWithParent);
        }
        if (const auto *PayloadEntry = Entry.Data.GetPtr<FAoEProjectileEmissionFragment>();
            PayloadEntry && PayloadEntry->Events.Contains(Trigger) && Request.Generation < 8)
        {
            auto *Pool = GetWorld()->GetSubsystem<UGASC_ProjectilePoolingSubsystem>();
            if (!Pool || !PayloadEntry->Definition.Get())
                continue;
            for (int32 ProjectileIndex = 0; ProjectileIndex < FMath::Clamp(PayloadEntry->Count, 0, 128);
                 ++ProjectileIndex)
            {
                FTransform ProjectileTransform = RuntimeState.Transform;
                ProjectileTransform.ConcatenateRotation(FQuat(
                    FVector::UpVector,
                    FMath::DegreesToRadians(PayloadEntry->Count > 1
                                                ? PayloadEntry->SpreadDegrees * ProjectileIndex / PayloadEntry->Count
                                                : 0.f)));
                FProjectileAoEAncestryFragment Ancestor;
                Ancestor.Generation = Request.Generation + 1;
                Ancestor.Ancestry = Request.Ancestry;
                TArray<FInstancedStruct> Additional;
                Additional.Add(FInstancedStruct::Make(Ancestor));
                Pool->SpawnAndClaimProjectile(RuntimeState.Instigator.Get(), ProjectileTransform,
                                              PayloadEntry->Definition.Get(), nullptr, Additional);
            }
        }
    }
    if (Trigger == EAoETrigger::Ended)
    {
        // Older ending visuals finish at their last transform; a reusable field's new ending
        // animation must not pick them up and move them again.
        RuntimeState.EndingMedia.Reset();
        RuntimeState.EndingTransform = RuntimeState.Transform;
        StartMotion(EAoEMotionTrigger::Ended);
    }
    PlayPresentation(Trigger);
#if !UE_BUILD_SHIPPING
    if (!RuntimeState.bPreview && !RuntimeState.bSilent)
        GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->CaptureDebugHits(
            Handle, Trigger, Targets, Request.Definition ? Request.Definition->GetName() : TEXT("custom"));
#endif
    Emit(Trigger, EAoETargetStatus::Resolved, Targets);
    if (Trigger == EAoETrigger::Pulse && State == EAoEState::Active && !RuntimeState.bPendingForceEnd)
        StartMotion(EAoEMotionTrigger::Pulse);
    RuntimeState.bInEvent = false;
}
void UGASC_AoEInstance::CleanupOccupancy(AActor *Target)
{
    // Detach records before invoking GAS: cancellation may call back into this AoE.
    TArray<FAoEInstanceState::FAbilityGrant> Removed;
    for (int32 GrantIndex = Runtime->AbilityGrants.Num() - 1; GrantIndex >= 0; --GrantIndex)
        if (!Target || Runtime->AbilityGrants[GrantIndex].Target == Target)
        {
            Removed.Add(Runtime->AbilityGrants[GrantIndex]);
            Runtime->AbilityGrants.RemoveAt(GrantIndex);
        }
    for (const auto &Grant : Removed)
        if (auto *ASC = Grant.ASC.Get())
            ASC->ClearAbility(Grant.Handle);
    auto &EffectGrants = Runtime->Grants;
    for (int32 GrantIndex = EffectGrants.Num() - 1; GrantIndex >= 0; --GrantIndex)
        if (!Target || EffectGrants[GrantIndex].Target == Target)
        {
            if (EffectGrants[GrantIndex].ASC.IsValid())
                EffectGrants[GrantIndex].ASC->RemoveActiveGameplayEffect(EffectGrants[GrantIndex].Handle);
            EffectGrants.RemoveAt(GrantIndex);
        }
}
void UGASC_AoEInstance::End(EAoEEndReason Reason, bool bForce, bool bSilent)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Lifecycle);
    auto &RuntimeState = *Runtime;
    if (State == EAoEState::Ended || State == EAoEState::Ending)
        return;
    RuntimeState.EndReason = Reason;
    RuntimeState.bSilent = bSilent;
    if (bForce && !bSilent && State == EAoEState::Telegraphing)
    {
        RuntimeState.bPendingForceEnd = true;
        return;
    }
    if (RuntimeState.bInEvent)
    {
        RuntimeState.bPendingForceEnd = true;
        RuntimeState.bEndingPayload = bForce;
        return;
    }
    State = EAoEState::Ending;
    RuntimeState.bEndingPayload = bForce;
    const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
    if (!bSilent && (bForce || (LifetimeFragment && LifetimeFragment->PayloadReasons.Contains(Reason))))
    {
        GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->QueueEvent(this, EAoETrigger::Ended);
        return;
    }
    if (!bSilent)
        Emit(EAoETrigger::Ended);
    FinishEnd();
}
void UGASC_AoEInstance::FinishEnd()
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Lifecycle);
    CleanupOccupancy();
    CleanupPresentation();
    if (const auto *ArmedFragment = GASC_AoE::Find<FAoEArmedFragment>(Resolved);
        ArmedFragment && ArmedFragment->bReusable && !Runtime->bSilent &&
        (Runtime->EndReason == EAoEEndReason::Expired || Runtime->EndReason == EAoEEndReason::Completed))
    {
        State = EAoEState::Armed;
        Runtime->Wait = -ArmedFragment->RearmCooldown;
        Runtime->Age = 0;
        Runtime->NextMembership = 0;
        Runtime->SearchAttempts = 0;
        Runtime->TranslationMotion = {};
        Runtime->ScalingMotion = {};
        Runtime->Accounted.Reset();
        Runtime->WaveHits.Reset();
        Runtime->Members.Reset();
        return;
    }
    State = EAoEState::Ended;
    Runtime->EndedAt = GetWorld()->GetTimeSeconds();
    Runtime->Revision++;
    Runtime->Transfers.Reset();
    OnTerminated.Broadcast();
    if (Runtime->bSilent)
        for (auto &LoadHandle : Runtime->Loads)
            if (LoadHandle)
                LoadHandle->CancelHandle();
    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->Record(this);
}
bool UGASC_AoEInstance::ForceActivate(AActor *NewOwner)
{
    if (Runtime->bPaused)
        return false;
    if (State != EAoEState::Armed)
    {
        LastError = State == EAoEState::Preparing ? TEXT("Not Ready") : TEXT("Not armed");
        return false;
    }
    if (NewOwner)
        Takeover(NewOwner, NewOwner);
    BeginWarning();
    return true;
}
bool UGASC_AoEInstance::ManualPulse(float Override)
{
    if (State != EAoEState::Active || !GASC_AoE::Find<FAoEPulseFragment>(Resolved) || Runtime->bPendingForceEnd)
        return false;
    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->QueueEvent(this, EAoETrigger::Pulse, Override, true);
    return true;
}
void UGASC_AoEInstance::SetPaused(bool bPaused)
{
    Runtime->bPaused = bPaused;
    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->Record(this);
}
void UGASC_AoEInstance::ReleaseSustain()
{
    Runtime->bSustained = false;
    if (GASC_AoE::Find<FAoESustainFragment>(Resolved))
        End(EAoEEndReason::SourceEnded);
}
void UGASC_AoEInstance::FreezeInWorld()
{
    Runtime->bFrozen = true;
    Runtime->bAttachmentFrameCaptured = false;
    Runtime->Anchor.Reset();
    Request.bFollow = false;
}

void UGASC_AoEInstance::AcquireMovementTarget()
{
    auto &RuntimeState = *Runtime;
    auto *MotionFragment = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
    if (!MotionFragment)
        return;
    RuntimeState.LastSearch = GetWorld()->GetTimeSeconds();
    AActor *Target = nullptr;
    if (!RuntimeState.bDirectionAcquired && IsValid(Request.ExplicitTarget))
        Target = Request.ExplicitTarget;
    else if (auto *Preset = MotionFragment->TargetPreset.Get())
        if (auto *TargetingSubsystem = UTargetingSubsystem::Get(GetWorld()))
        {
            FTargetingSourceContext Source;
            Source.SourceActor = RuntimeState.Owner.Get();
            Source.InstigatorActor = RuntimeState.Instigator.Get();
            Source.SourceLocation = RuntimeState.Transform.GetLocation();
            Source.SourceObject = this;
            auto TargetRequestHandle = UTargetingSubsystem::MakeTargetRequestHandle(Preset, Source);
            TargetingSubsystem->ExecuteTargetingRequestWithHandle(TargetRequestHandle);
            TArray<AActor *> Targets;
            TargetingSubsystem->GetTargetingResultsActors(TargetRequestHandle, Targets);
            if (!Targets.IsEmpty())
                Target = Targets[0];
            UTargetingSubsystem::ReleaseTargetRequestHandle(TargetRequestHandle);
        }
    if (IsValid(Target))
    {
        RuntimeState.Target = Target;
        RuntimeState.SearchAttempts = 0;
        RuntimeState.LostSince = -1;
        RuntimeState.Heading = (Target->GetActorLocation() - RuntimeState.Transform.GetLocation()).GetSafeNormal();
        RuntimeState.bDirectionAcquired = true;
        return;
    }
    RuntimeState.Target.Reset();
    if (RuntimeState.LostSince < 0)
        RuntimeState.LostSince = GetWorld()->GetTimeSeconds();
    ++RuntimeState.SearchAttempts;
    if (MotionFragment->OnTargetLoss == EAoELossAction::End)
    {
        End(EAoEEndReason::TargetLost);
        return;
    }
    if ((MotionFragment->MaxReacquisitionAttempts > 0 &&
         RuntimeState.SearchAttempts >= MotionFragment->MaxReacquisitionAttempts) ||
        (MotionFragment->MaxReacquisitionDuration > 0 &&
         GetWorld()->GetTimeSeconds() - RuntimeState.LostSince >= MotionFragment->MaxReacquisitionDuration))
    {
        if (MotionFragment->OnSearchExhausted == EAoELossAction::End)
            End(EAoEEndReason::TargetLost);
        else
            RuntimeState.bSeekDisabled = true;
    }
}
void UGASC_AoEInstance::AdvanceTranslation(float Delta, const FAoEMotionFragment &Motion, float NormalizedAge, float SpeedOverride)
{
    auto &RuntimeState = *Runtime;
    const auto *MotionFragment = &Motion;
        if (MotionFragment->Mode == EAoEMotion::Attach)
        {
            if (!RuntimeState.Target.IsValid())
            {
                End(EAoEEndReason::TargetLost);
                return;
            }
            RuntimeState.Transform.SetLocation(RuntimeState.Target->GetActorLocation());
            if (MotionFragment->bInheritRotation)
                RuntimeState.Transform.SetRotation(RuntimeState.Target->GetActorQuat());
            if (MotionFragment->bInheritScale)
                RuntimeState.Transform.SetScale3D(RuntimeState.Target->GetActorScale3D());
        }
        if (MotionFragment->Mode == EAoEMotion::Seek ||
            (MotionFragment->Mode == EAoEMotion::AcquireDirection && !RuntimeState.bDirectionAcquired))
        {
            if (!RuntimeState.Target.IsValid() && !RuntimeState.bSeekDisabled &&
                MotionFragment->OnTargetLoss == EAoELossAction::End)
            {
                End(EAoEEndReason::TargetLost);
                return;
            }
            if (!RuntimeState.Target.IsValid() && !RuntimeState.bSeekDisabled &&
                MotionFragment->OnTargetLoss == EAoELossAction::Reacquire &&
                GetWorld()->GetTimeSeconds() - RuntimeState.LastSearch >= MotionFragment->SearchInterval)
                AcquireMovementTarget();
            if (State == EAoEState::Ending || State == EAoEState::Ended)
                return;
            if (RuntimeState.Target.IsValid())
            {
                const FVector Desired =
                    (RuntimeState.Target->GetActorLocation() - RuntimeState.Transform.GetLocation()).GetSafeNormal();
                const bool Angle =
                    FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Desired, RuntimeState.Heading),
                                                                     -1., 1.))) > MotionFragment->StopAngleDegrees;
                TArray<bool> Stops;
                if (MotionFragment->StopAngleDegrees < 180)
                    Stops.Add(Angle);
                if (!MotionFragment->StopTargetTags.IsEmpty())
                    Stops.Add(MotionFragment->StopTargetTags.Matches(Tags(RuntimeState.Target.Get())));
                if (!MotionFragment->StopInstigatorTags.IsEmpty())
                    Stops.Add(MotionFragment->StopInstigatorTags.Matches(Tags(RuntimeState.Instigator.Get())));
                bool Stop = !Stops.IsEmpty() &&
                            (MotionFragment->bAllStopConditions ? !Stops.Contains(false) : Stops.Contains(true));
                if (Stop)
                    RuntimeState.bSeekDisabled = true;
                else if (MotionFragment->bAllowResume)
                    RuntimeState.bSeekDisabled = false;
                if (RuntimeState.bSeekDisabled && MotionFragment->OnSeekDisabled == EAoESeekDisabled::End)
                {
                    End(EAoEEndReason::TargetLost);
                    return;
                }
                if (!RuntimeState.bSeekDisabled)
                    RuntimeState.Heading = FMath::VInterpNormalRotationTo(RuntimeState.Heading, Desired, Delta,
                                                                          MotionFragment->TurnDegreesPerSecond);
            }
        }
        bool Move = MotionFragment->Mode == EAoEMotion::Direction ||
                    MotionFragment->Mode == EAoEMotion::AcquireDirection || MotionFragment->Mode == EAoEMotion::Seek;
        if (MotionFragment->Mode == EAoEMotion::Seek &&
            (!RuntimeState.Target.IsValid() ||
             (RuntimeState.bSeekDisabled && MotionFragment->OnSeekDisabled == EAoESeekDisabled::Hold)))
            Move = false;
        if (MotionFragment->Mode == EAoEMotion::Seek && RuntimeState.Target.IsValid() && !RuntimeState.bSeekDisabled &&
            FVector::Dist(RuntimeState.Transform.GetLocation(), RuntimeState.Target->GetActorLocation()) <=
                MotionFragment->ArrivalRadius)
            Move = false;
        if (Move)
        {
            RuntimeState.Speed = SpeedOverride >= 0 ? SpeedOverride : FMath::Max(0.f, RuntimeState.Speed + MotionFragment->Acceleration * Delta);
            const float Speed =
                SpeedOverride >= 0 ? SpeedOverride : MotionFragment->bSpeedCurve
                    ? MotionFragment->EvaluateSpeed(NormalizedAge)
                    : RuntimeState.Speed;
            RuntimeState.Transform.AddToTranslation(RuntimeState.Heading * Speed * Delta);
        }
}
void UGASC_AoEInstance::Advance(float Delta)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Lifecycle);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_InstanceTick);
    auto &RuntimeState = *Runtime;
    const double Begin = FPlatformTime::Seconds();
    const auto *DebugSubsystem = GetWorld()->GetSubsystem<UGASC_AoESubsystem>();
    const double DebugSecondsBefore = DebugSubsystem->DebugEventSeconds;
    ON_SCOPE_EXIT
    {
        RuntimeState.CPUTimeMs = float(FMath::Max(0.0, FPlatformTime::Seconds() - Begin - (DebugSubsystem->DebugEventSeconds - DebugSecondsBefore)) * 1000);
    };
    if (RuntimeState.bEndingMotion)
    {
        AdvanceMotion(Delta, true);
        UpdatePresentation();
    }
    if (State == EAoEState::Ended) return;
    if (State == EAoEState::Ending) return;
    UpdateOwnership();
    if (State == EAoEState::Ended || State == EAoEState::Ending)
        return;
    if (RuntimeState.bHadOwner &&
        (!RuntimeState.Owner.IsValid() || Tags(RuntimeState.Owner.Get()).HasTag(Status_Death)))
    {
        const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
        End(EAoEEndReason::OwnerDestroyed, false, LifetimeFragment && LifetimeFragment->bSilentOnOwnerDestroyed);
        return;
    }
    if (RuntimeState.bPendingForceEnd && State == EAoEState::Active)
    {
        RuntimeState.bPendingForceEnd = false;
        End(RuntimeState.EndReason, RuntimeState.bEndingPayload);
        return;
    }
    if (RuntimeState.bPendingEdit && !RuntimeState.bInEvent)
        CommitEdits();
    if (RuntimeState.bPaused)
        return;
    if (State == EAoEState::Preparing)
    {
        if (RuntimeState.bStartRequested && !RuntimeState.bStarted)
            Start();
        return;
    }
    if (Request.bFollow && !RuntimeState.bFrozen)
    {
        if (!RuntimeState.Anchor.IsValid() || !RuntimeState.Anchor->IsRegistered() ||
            (Request.bWeaponAttachment &&
             UGASC_AoEBlueprint::ResolveWeaponAnchor(Request.Instigator) != RuntimeState.Anchor.Get()))
        {
            End(EAoEEndReason::AttachmentLost, false, true);
            return;
        }
        FTransform AnchorTransform = RuntimeState.Anchor->GetSocketTransform(Request.Socket);
        if (const auto *MotionFragment = GASC_AoE::Find<FAoEMotionFragment>(Resolved))
        {
            if (!MotionFragment->bInheritRotation)
                AnchorTransform.SetRotation(FQuat::Identity);
            if (!MotionFragment->bInheritScale)
                AnchorTransform.SetScale3D(FVector::OneVector);
        }
        const auto *AttachmentMotion = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
        if (AttachmentMotion && AttachmentMotion->UsesMotionEntries())
        {
            // Carry the animated transform and captured baselines through the moving attachment frame.
            // This preserves scale and displacement instead of resetting to the socket every tick.
            if (RuntimeState.bAttachmentFrameCaptured)
            {
                const FTransform PreviousFrame = RuntimeState.AttachmentFrame;
                RuntimeState.Transform = RuntimeState.Transform.GetRelativeTransform(PreviousFrame) * AnchorTransform;
                for (auto *Track : {&RuntimeState.TranslationMotion, &RuntimeState.ScalingMotion})
                {
                    Track->Baseline = Track->Baseline.GetRelativeTransform(PreviousFrame) * AnchorTransform;
                    for (auto &Captured : Track->Captured)
                        Captured.Value = Captured.Value.GetRelativeTransform(PreviousFrame) * AnchorTransform;
                }
                RuntimeState.Heading = AnchorTransform.TransformVectorNoScale(PreviousFrame.InverseTransformVectorNoScale(RuntimeState.Heading));
            }
            RuntimeState.AttachmentFrame = AnchorTransform;
            RuntimeState.bAttachmentFrameCaptured = true;
        }
        else RuntimeState.Transform = Request.Transform * AnchorTransform;
    }
    float MotionDelta = Delta;
    if (State == EAoEState::Telegraphing)
        if (const auto *Warning = GASC_AoE::Find<FAoETelegraphFragment>(Resolved))
            MotionDelta = FMath::Min(Delta, FMath::Max(0.f, Warning->Duration - RuntimeState.Wait));
    if (State == EAoEState::Active)
        if (const auto *Lifetime = GASC_AoE::Find<FAoELifetimeFragment>(Resolved); Lifetime && Lifetime->Duration > 0)
            MotionDelta = FMath::Min(Delta, FMath::Max(0.f, Lifetime->Duration - RuntimeState.Age));
    if (State == EAoEState::Active || State == EAoEState::Telegraphing)
        AdvanceMotion(MotionDelta);
    if (State == EAoEState::Ending || State == EAoEState::Ended) return;
    RuntimeState.Wait += Delta;
    if (RuntimeState.bPreview)
    {
        UpdatePresentation();
        if (auto *TelegraphFragment = GASC_AoE::Find<FAoETelegraphFragment>(Resolved);
            !TelegraphFragment || RuntimeState.Wait >= TelegraphFragment->Duration)
            End(EAoEEndReason::Completed, false, true);
        return;
    }
    if (State == EAoEState::Telegraphing)
    {
        UpdatePresentation();
        if (RuntimeState.bRewarning)
        {
            RuntimeState.Age += Delta;
            if (const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
                LifetimeFragment && LifetimeFragment->Duration > 0 && RuntimeState.Age >= LifetimeFragment->Duration)
            {
                End(EAoEEndReason::Expired);
                return;
            }
        }
        if (auto *TelegraphFragment = GASC_AoE::Find<FAoETelegraphFragment>(Resolved);
            !TelegraphFragment || RuntimeState.Wait >= TelegraphFragment->Duration)
        {
            if (RuntimeState.bPendingForceEnd)
            {
                RuntimeState.bPendingForceEnd = false;
                State = EAoEState::Active;
                End(RuntimeState.EndReason, true);
            }
            else if (RuntimeState.bRewarning)
            {
                InterruptMotion();
                RuntimeState.bRewarning = false;
                State = EAoEState::Active;
                StartMotion(EAoEMotionTrigger::Activation);
            }
            else
                BeginGameplay();
        }
        return;
    }
    if (State == EAoEState::Armed)
    {
        auto *ArmedFragment = GASC_AoE::Find<FAoEArmedFragment>(Resolved);
        if (!ArmedFragment)
            return;
        if (ArmedFragment->Timeout > 0 && RuntimeState.Wait >= ArmedFragment->Timeout)
        {
            End(EAoEEndReason::Expired);
            return;
        }
        if (RuntimeState.Wait >= ArmedFragment->ArmingDelay && RuntimeState.Wait >= RuntimeState.NextMembership)
        {
            RuntimeState.NextMembership = RuntimeState.Wait + ArmedFragment->QueryInterval;
            TArray<FAoETargetRecord> TriggerTargets;
            CollectTargets(TriggerTargets, true);
            bool New = false;
            for (const auto &TargetRecord : TriggerTargets)
                if (!RuntimeState.Members.Contains(TargetRecord.Target))
                {
                    New = true;
                    break;
                }
            const bool Initial = RuntimeState.Members.IsEmpty() && RuntimeState.SearchAttempts == 0;
            RuntimeState.SearchAttempts++;
            RuntimeState.Members.Reset();
            for (const auto &TargetRecord : TriggerTargets)
                RuntimeState.Members.Add(TargetRecord.Target);
            if (!TriggerTargets.IsEmpty() && (!Initial || ArmedFragment->bDetectAlreadyInside) && New)
                BeginWarning();
        }
        return;
    }
    if (State != EAoEState::Active)
        return;
    RuntimeState.Age += Delta;
    const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
    if (LifetimeFragment && !LifetimeFragment->bInstant && LifetimeFragment->Duration > 0 &&
        RuntimeState.Age >= LifetimeFragment->Duration)
    {
        End(EAoEEndReason::Expired);
        return;
    }
    if (const auto *WaveFragment = GASC_AoE::Find<FAoEWaveFragment>(Resolved);
        WaveFragment && !WaveFragment->bHoldAtEnd && RuntimeState.Age >= WaveFragment->TravelDuration)
    {
        End(EAoEEndReason::Completed);
        return;
    }
    if (const auto *MotionFragment = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
        MotionFragment && !MotionFragment->UsesMotionEntries() && !RuntimeState.bFrozen && !Request.bFollow)
    {
        const float NormalizedAge = FMath::Clamp(RuntimeState.Age / FMath::Max(KINDA_SMALL_NUMBER, MotionFragment->CurveDuration), 0.f, 1.f);
        if (MotionFragment->bScaleCurve)
            RuntimeState.Transform.SetScale3D(Request.Transform.GetScale3D() * FMath::Max(.001f, MotionFragment->EvaluateScale(NormalizedAge)));
        AdvanceTranslation(Delta, *MotionFragment, NormalizedAge);
    }
    auto *Sub = GetWorld()->GetSubsystem<UGASC_AoESubsystem>();
    const auto *OccupancyFragment = GASC_AoE::Find<FAoEOccupancyFragment>(Resolved);
    if ((OccupancyFragment || RuntimeState.bTrackMembership) && RuntimeState.Age >= RuntimeState.NextMembership)
    {
        RuntimeState.NextMembership = RuntimeState.Age + (OccupancyFragment ? OccupancyFragment->Interval : 0.1f);
        TArray<FAoETargetRecord> Current, Entered, Exited;
        CollectTargets(Current);
        for (const auto &TargetRecord : Current)
            if (!RuntimeState.Members.Contains(TargetRecord.Target))
                Entered.Add(TargetRecord);
        for (auto PreviousMember : RuntimeState.Members)
            if (PreviousMember.IsValid() && !Current.ContainsByPredicate([&](const auto &TargetRecord) {
                    return TargetRecord.Target == PreviousMember;
                }))
            {
                FAoETargetRecord ExitedTarget;
                ExitedTarget.Target = PreviousMember.Get();
                Exited.Add(ExitedTarget);
                CleanupOccupancy(PreviousMember.Get());
            }
        TArray<TWeakObjectPtr<AActor>> AbilityExits;
        for (const auto &Grant : RuntimeState.AbilityGrants)
            if (!Current.ContainsByPredicate(
                    [&](const auto &TargetRecord) { return TargetRecord.Target == Grant.Target; }))
                AbilityExits.AddUnique(Grant.Target);
        for (auto Target : AbilityExits)
            if (Target.IsValid())
                CleanupOccupancy(Target.Get());
        RuntimeState.Members.Reset();
        for (const auto &TargetRecord : Current)
            RuntimeState.Members.Add(TargetRecord.Target);
        if (!Entered.IsEmpty())
            Sub->QueueSelectedEvent(this, EAoETrigger::Enter, Entered);
        if (State != EAoEState::Active)
            return;
        if (!Exited.IsEmpty())
        {
            ResolveEvent(EAoETrigger::Exit, Exited);
            // Exit payloads may grant an immediate action, but cannot keep an occupancy-bound ability.
            for (const auto &ExitedTarget : Exited)
                if (IsValid(ExitedTarget.Target))
                    CleanupOccupancy(ExitedTarget.Target);
        }
    }
    if (const auto *PulseFragment = GASC_AoE::Find<FAoEPulseFragment>(Resolved);
        PulseFragment && RuntimeState.Age >= RuntimeState.NextPulse)
    {
        const int32 Due = FMath::FloorToInt((RuntimeState.Age - RuntimeState.NextPulse) / PulseFragment->Interval) + 1;
        RuntimeState.NextPulse += Due * PulseFragment->Interval;
        // Ordinary frame quantization resolves one due point; multi-interval hitches skip all missed work.
        if (Due == 1)
            Sub->QueueEvent(this, EAoETrigger::Pulse);
        else
            Resources(Resolved, [&](const FString &Id, const auto &ResourceFragment, bool) {
                if (ResourceFragment.Events.Contains(EAoETrigger::Pulse))
                    RuntimeState.Accounted.FindOrAdd(Id) +=
                        Due * RuntimeState.Amounts.FindRef(Id) *
                        (ResourceFragment.bTotalDuration ? ResourceFragment.PulseWeight : 1.f);
            });
    }
    UpdatePresentation();
    RuntimeState.CPUTimeMs = float(FMath::Max(0.0, FPlatformTime::Seconds() - Begin - (DebugSubsystem->DebugEventSeconds - DebugSecondsBefore)) * 1000);
}
FGuid UGASC_AoEInstance::Transfer(AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    if (SourceAbility && (!SourceAbility->IsActive() || SourceAbility->HasAnyFlags(RF_ClassDefaultObject)))
        return {};
    if (!IsValid(Owner) || !FMath::IsFinite(Duration) || Duration <= 0 || State == EAoEState::Ended || State == EAoEState::Ending)
        return {};
    FAoETransferState TransferState;
    TransferState.Token = FGuid::NewGuid();
    TransferState.Owner = Owner;
    TransferState.Instigator = Instigator;
    TransferState.Issued = FPlatformTime::Seconds();
    TransferState.Expires = GetWorld()->GetTimeSeconds() + Duration;
    Runtime->Transfers.Add(TransferState);
    if (SourceAbility)
    {
        const FGuid Token = TransferState.Token;
        SourceAbility->OnGameplayAbilityEnded.AddWeakLambda(
            this, [this, Token](UGameplayAbility *) { ReleaseTransfer(Token); });
    }
    UpdateOwnership();
    return TransferState.Token;
}
void UGASC_AoEInstance::ReleaseTransfer(FGuid Token)
{
    Runtime->Transfers.RemoveAll([&](const auto &TransferState) { return TransferState.Token == Token; });
    UpdateOwnership();
}
void UGASC_AoEInstance::Takeover(AActor *NewOwner, AActor *NewInstigator)
{
    if (!IsValid(NewOwner) || State == EAoEState::Ended)
        return;
    Runtime->Transfers.Reset();
    Runtime->BaseOwner = NewOwner;
    Runtime->BaseInstigator = NewInstigator;
    UpdateOwnership();
}
void UGASC_AoEInstance::UpdateOwnership()
{
    auto &RuntimeState = *Runtime;
    if (State == EAoEState::Ended || State == EAoEState::Ending || RuntimeState.bInEvent)
        return;
    // Effective-owner loss ends even if a lower override could be restored.
    if (RuntimeState.bHadOwner &&
        (!RuntimeState.Owner.IsValid() || Tags(RuntimeState.Owner.Get()).HasTag(Status_Death)))
    {
        const auto *LifetimeFragment = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
        End(EAoEEndReason::OwnerDestroyed, false, LifetimeFragment && LifetimeFragment->bSilentOnOwnerDestroyed);
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    RuntimeState.Transfers.RemoveAll([&](const auto &TransferState) {
        return TransferState.Expires <= Now || !TransferState.Owner.IsValid() ||
               Tags(TransferState.Owner.Get()).HasTag(Status_Death);
    });
    // Transfers retain their original absolute expiry times. Removing the newest override reveals
    // the next unexpired transfer instead of restarting its duration or rewriting the base owner.
    const FAoETransferState *Best = nullptr;
    for (const auto &TransferState : RuntimeState.Transfers)
        if (!Best || TransferState.Issued > Best->Issued)
            Best = &TransferState;
    AActor *NewOwner = Best ? Best->Owner.Get() : RuntimeState.BaseOwner.Get();
    AActor *NewInstigator = Best ? Best->Instigator.Get() : RuntimeState.BaseInstigator.Get();
    if (RuntimeState.bHadOwner && (!IsValid(NewOwner) || Tags(NewOwner).HasTag(Status_Death)))
    {
        End(EAoEEndReason::OwnerDestroyed);
        return;
    }
    if (RuntimeState.Owner != NewOwner || RuntimeState.Instigator != NewInstigator)
    {
        RuntimeState.PreviousOwner = RuntimeState.Owner;
        RuntimeState.Owner = NewOwner;
        RuntimeState.Instigator = NewInstigator;
        RuntimeState.bHadOwner = IsValid(NewOwner);
        RuntimeState.Revision++;
        if (auto *MotionFragment = GASC_AoE::Find<FAoEMotionFragment>(Resolved);
            MotionFragment && MotionFragment->bReacquireOnOwnershipChange &&
            (MotionFragment->Mode == EAoEMotion::Seek || MotionFragment->Mode == EAoEMotion::AcquireDirection) &&
            State == EAoEState::Active)
        {
            RuntimeState.Target.Reset();
            RuntimeState.bDirectionAcquired = true;
            AcquireMovementTarget();
        }
        PlayPresentation(EAoETrigger::OwnershipChanged);
        Emit(EAoETrigger::OwnershipChanged);
    }
}
bool UGASC_AoEInstance::ApplyEdits(const TArray<FAoEFragmentEntry> &Edits, FString &Error)
{
    if (State == EAoEState::Ended || State == EAoEState::Ending)
    {
        Error = TEXT("Cannot edit ended/ending AoE.");
        return false;
    }
    // Validate a private candidate first. Keep the active fragments untouched until every required
    // asset is ready, and defer commits requested by a payload until that event finishes using its data.
    // Multiple Blueprint writes in one event/loading window must compose instead of losing earlier edits.
    TArray<FAoEFragmentEntry> Candidate = Runtime->bPendingEdit ? Runtime->PendingEdits : Resolved;
    if (!UGASC_AoEDefinition::ApplyOverrides(Candidate, Edits, Error) ||
        !UGASC_AoEDefinition::Validate(Candidate, Error))
        return false;
    Runtime->PendingEdits = MoveTemp(Candidate);
    PendingEditRoots = Runtime->PendingEdits;
    Runtime->bPendingEdit = true;
    auto Paths = RequiredAssets(Runtime->PendingEdits);
    if (Paths.ContainsByPredicate([](const auto &AssetPath) { return !AssetPath.ResolveObject(); }))
        Runtime->EditLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
    if (!Runtime->bInEvent)
        CommitEdits();
    return true;
}
bool UGASC_AoEInstance::RefreshDefinition(FString &Error)
{
    if (!Request.Definition)
        return false;
    TArray<FAoEFragmentEntry> DefinitionFragments;
    if (!Request.Definition->Resolve(DefinitionFragments, Error))
        return false;
    for (const auto &FragmentEntry : Resolved)
        if (!DefinitionFragments.ContainsByPredicate(
                [&](const auto &CandidateEntry) { return CandidateEntry.Id == FragmentEntry.Id; }))
        {
            FAoEFragmentEntry Remove;
            Remove.Id = FragmentEntry.Id;
            Remove.Operation = EAoEEditOperation::Remove;
            DefinitionFragments.Add(Remove);
        }
    return ApplyEdits(DefinitionFragments, Error);
}
void UGASC_AoEInstance::CommitEdits()
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Lifecycle);
    auto &RuntimeState = *Runtime;
    const auto Paths = RequiredAssets(RuntimeState.PendingEdits);
    if (Paths.ContainsByPredicate([](const auto &AssetPath) { return !AssetPath.ResolveObject(); }))
    {
        if (RuntimeState.EditLoad && RuntimeState.EditLoad->HasLoadCompleted())
        {
            LastError = TEXT("Runtime edit rejected: required asset failed to load.");
            RuntimeState.PendingEdits.Reset();
            RuntimeState.bPendingEdit = false;
            PendingEditRoots.Reset();
            RuntimeState.EditLoad.Reset();
        }
        return;
    }
    for (const auto &Path : Paths)
        ResidentAssets.AddUnique(Path.ResolveObject());
    auto Old = Resolved;
    const auto *OldPulse = GASC_AoE::Find<FAoEPulseFragment>(Old);
    const float PreviousInterval = OldPulse ? OldPulse->Interval : -1;
    TSet<FName> Changed;
    for (const auto &Entry : Old)
    {
        const auto *New = RuntimeState.PendingEdits.FindByPredicate(
            [&](const auto &CandidateEntry) { return CandidateEntry.Id == Entry.Id; });
        if (!New || !(New->Data == Entry.Data))
            Changed.Add(Entry.Id);
    }
    for (const auto &Entry : RuntimeState.PendingEdits)
        if (!Old.ContainsByPredicate([&](const auto &CandidateEntry) { return CandidateEntry.Id == Entry.Id; }))
            Changed.Add(Entry.Id);
    // Clean up only resources owned by changed entries before replacing their data. Unchanged
    // fragments retain their running effects; externally owned effects and abilities are never claimed.
    for (int32 GrantIndex = RuntimeState.Grants.Num() - 1; GrantIndex >= 0; --GrantIndex)
        if (Changed.Contains(RuntimeState.Grants[GrantIndex].EntryId))
        {
            if (RuntimeState.Grants[GrantIndex].ASC.IsValid())
                RuntimeState.Grants[GrantIndex].ASC->RemoveActiveGameplayEffect(RuntimeState.Grants[GrantIndex].Handle);
            RuntimeState.Grants.RemoveAt(GrantIndex);
        }
    TArray<FAoEInstanceState::FAbilityGrant> RemovedAbilities;
    for (int32 GrantIndex = RuntimeState.AbilityGrants.Num() - 1; GrantIndex >= 0; --GrantIndex)
        if (Changed.Contains(RuntimeState.AbilityGrants[GrantIndex].EntryId))
        {
            RemovedAbilities.Add(RuntimeState.AbilityGrants[GrantIndex]);
            RuntimeState.AbilityGrants.RemoveAt(GrantIndex);
        }
    for (const auto &Grant : RemovedAbilities)
        if (auto *ASC = Grant.ASC.Get())
            ASC->ClearAbility(Grant.Handle);
    for (FName ChangedEntry : Changed) CleanupPresentation(ChangedEntry);
    ResolveInstanceShapeChoices(RuntimeState.PendingEdits, Handle.Id, &Changed);
    const bool bMotionChanged = Old.ContainsByPredicate([&](const FAoEFragmentEntry &Entry) {
        return Entry.Data.GetPtr<FAoEMotionFragment>() && Changed.Contains(Entry.Id);
    }) || RuntimeState.PendingEdits.ContainsByPredicate([&](const FAoEFragmentEntry &Entry) {
        return Entry.Data.GetPtr<FAoEMotionFragment>() && Changed.Contains(Entry.Id);
    });
    Resolved = MoveTemp(RuntimeState.PendingEdits);
    if (bMotionChanged)
    {
        RuntimeState.TranslationMotion = {};
        RuntimeState.ScalingMotion = {};
        if (State == EAoEState::Telegraphing) StartMotion(EAoEMotionTrigger::Telegraph);
        else if (State == EAoEState::Active) StartMotion(EAoEMotionTrigger::Activation);
    }
    RuntimeState.bTrackMembership = NeedsMembership(Resolved);
    RuntimeState.bPendingEdit = false;
    PendingEditRoots.Reset();
    RuntimeState.EditLoad.Reset();
    RuntimeState.Revision++;
    RuntimeState.MediaRevision++;
    const auto *NewPulse = GASC_AoE::Find<FAoEPulseFragment>(Resolved);
    const auto *OldLife = GASC_AoE::Find<FAoELifetimeFragment>(Old);
    const auto *NewLife = GASC_AoE::Find<FAoELifetimeFragment>(Resolved);
    const bool ScheduleChanged = (NewPulse ? NewPulse->Interval : -1) != PreviousInterval ||
                                 (OldLife && NewLife && OldLife->Duration != NewLife->Duration);
    if (NewPulse && NewPulse->Interval != PreviousInterval)
        RuntimeState.NextPulse = RuntimeState.Age + NewPulse->Interval;
    Resources(Resolved, [&](const FString &Id, const auto &ResourceFragment, bool) {
        const bool ResourceChanged =
            Changed.Contains(FName(*Id)) || Changed.Contains(FName(*Id.Left(Id.Find(TEXT(".")))));
        if (!ResourceChanged && !ScheduleChanged)
            return;
        if (!ResourceChanged && !ResourceFragment.bTotalDuration)
            return;
        float Base = ResourceFragment.Amount.GetValueAtLevel(Request.EvaluationLevel);
        if (ResourceFragment.bTotalDuration && NewPulse && NewLife)
        {
            // A schedule edit redistributes only the remaining authored budget. Already accounted
            // portions include skipped scheduled pulses; manual pulses deliberately never consume it.
            Base = FMath::Max(0.f, Base - RuntimeState.Accounted.FindRef(Id));
            const int32 Remaining =
                FMath::Max(0, FMath::CeilToInt((NewLife->Duration - RuntimeState.NextPulse) / NewPulse->Interval));
            const float Weight =
                (ResourceFragment.Events.Contains(EAoETrigger::Pulse) ? Remaining * ResourceFragment.PulseWeight : 0) +
                (ResourceFragment.Events.Contains(EAoETrigger::Ended) &&
                         NewLife->PayloadReasons.Contains(EAoEEndReason::Expired)
                     ? ResourceFragment.EndWeight
                     : 0);
            Base = Weight > 0 ? Base / Weight : 0;
        }
        RuntimeState.Amounts.Add(Id, Base);
        if (ResourceChanged)
            RuntimeState.ManualAmounts.Add(Id, ResourceFragment.ManualAmount.GetValueAtLevel(Request.EvaluationLevel));
    });
    if (NewLife && NewLife->Duration > 0 && RuntimeState.Age >= NewLife->Duration)
    {
        End(EAoEEndReason::Expired);
        return;
    }
    const bool ShapeChanged = Old.ContainsByPredicate([&](const auto &FragmentEntry) {
        return Changed.Contains(FragmentEntry.Id) && FragmentEntry.Data.template GetPtr<FAoEShapeFragment>();
    });
    if (ShapeChanged)
    {
        // Topology edits may add/remove repeated Niagara instances. Retire the old phase media
        // using its captured finish policies; replay presentation only, never gameplay payloads.
        CleanupPresentation();
    }
    if (ShapeChanged && GASC_AoE::Find<FAoEArmedFragment>(Resolved) &&
        GASC_AoE::Find<FAoETelegraphFragment>(Resolved) && State == EAoEState::Active)
    {
        InterruptMotion();
        RuntimeState.bRewarning = true;
        State = EAoEState::Telegraphing;
        RuntimeState.Wait = 0;
        StartMotion(EAoEMotionTrigger::Telegraph);
        PlayPresentation(EAoETrigger::Telegraph);
    }
    else if (ShapeChanged && (State == EAoEState::Active || State == EAoEState::Telegraphing))
        PlayPresentation(State == EAoEState::Telegraphing ? EAoETrigger::Telegraph : EAoETrigger::Activation);
    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->Record(this);
}
void UGASC_AoEInstance::DrawDebug(const FColor &Color) const
{
    FAoECPUScope ExcludeDebugScope(nullptr, TEXT(""), EAoECPUStage::Scheduling);
    UGASC_AoESubsystem::DrawSnapshot(GetWorld(), GetSnapshot(), Color);
}
void UGASC_AoESubsystem::DrawSnapshot(UWorld *World, const FAoESnapshot &Snapshot, const FColor &Color)
{
    FAoECPUScope ExcludeDebugScope(nullptr, TEXT(""), EAoECPUStage::Scheduling);
#if !UE_BUILD_SHIPPING
    if (auto *ShapeFragment = GASC_AoE::Find<FAoEShapeFragment>(Snapshot.Fragments))
        for (auto Shape : ShapeFragment->Shapes)
        {
            if (auto *WaveFragment = GASC_AoE::Find<FAoEWaveFragment>(Snapshot.Fragments))
            {
                Shape.Radius = FMath::Lerp(WaveFragment->StartRadius, WaveFragment->EndRadius,
                                           WaveFragment->EvaluateProgress(
                                               FMath::Clamp(Snapshot.Age / WaveFragment->TravelDuration, 0.f, 1.f)));
                if (!WaveFragment->bFilled)
                {
                    Shape.Kind = EAoEShape::Ring;
                    Shape.InnerRadius = FMath::Max(0.f, Shape.Radius - WaveFragment->BandThickness);
                }
            }
            DrawShape(World, Shape, Snapshot.Transform, Color);
        }
    const FVector Center = Snapshot.Transform.GetLocation();
    DrawDebugPoint(World, Center, 10, FColor::White);
    if (auto *ProximityFragment = GASC_AoE::Find<FAoEProximityFragment>(Snapshot.Fragments))
    {
        DrawDebugCircle(World, Center, ProximityFragment->InnerDistance, 48, FColor::Green, false, -1, 0, 1,
                        FVector::ForwardVector, FVector::RightVector, false);
        DrawDebugCircle(World, Center, ProximityFragment->OuterDistance, 48, FColor::Yellow, false, -1, 0, 1,
                        FVector::ForwardVector, FVector::RightVector, false);
    }
    for (const auto &Target : Snapshot.Context.Targets)
    {
        DrawDebugPoint(World, Target.TargetCenter, 8, FColor::Green);
        DrawDebugLine(World, Center, Target.TargetCenter, FColor::Green);
    }
    for (const auto &Target : Snapshot.Diagnostics)
    {
        DrawDebugPoint(World, Target.TargetCenter, 8, FColor::Red);
        DrawDebugString(World, Target.TargetCenter, Target.Reason, nullptr, FColor::Red, 0);
    }
#endif
}

UGASC_AoEInstance *UGASC_AoESubsystem::Prepare(const FAoESpawnRequest &SpawnRequest)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Prepare);
    auto *Instance = NewObject<UGASC_AoEInstance>(this);
    Instance->Request = SpawnRequest;
    FAoECPUScope PerformanceScope(Instance, EAoECPUStage::Lifecycle);
    Instance->Handle.Id = FGuid::NewGuid();
    auto &RuntimeState = Instance->Internal();
    RuntimeState.Transform = SpawnRequest.Transform;
    RuntimeState.Created = GetWorld()->GetTimeSeconds();
    RuntimeState.Owner = RuntimeState.BaseOwner = SpawnRequest.Owner;
    RuntimeState.Instigator = RuntimeState.BaseInstigator = SpawnRequest.Instigator;
    RuntimeState.Anchor = SpawnRequest.Anchor;
    RuntimeState.Target = SpawnRequest.ExplicitTarget;
    RuntimeState.bHadOwner = IsValid(SpawnRequest.Owner);
    RuntimeState.bSustained = SpawnRequest.bSustained;
    if (SpawnRequest.bFollow && SpawnRequest.Anchor)
        RuntimeState.Transform = SpawnRequest.Transform * SpawnRequest.Anchor->GetSocketTransform(SpawnRequest.Socket);
    if (!Instance->Request.Ancestry.IsValid())
        Instance->Request.Ancestry = Instance->Handle.Id;
    Instances.Add(Instance->Handle.Id, Instance);
    if (!SpawnRequest.Definition || !SpawnRequest.Definition->Resolve(Instance->Resolved, Instance->LastError) ||
        !UGASC_AoEDefinition::ApplyOverrides(Instance->Resolved, SpawnRequest.Overrides, Instance->LastError) ||
        !UGASC_AoEDefinition::Validate(Instance->Resolved, Instance->LastError))
    {
        if (Instance->LastError.IsEmpty())
            Instance->LastError = TEXT("Missing AoE definition.");
        return Instance;
    }
    if (SpawnRequest.Transform.ContainsNaN() || !FMath::IsFinite(SpawnRequest.EvaluationLevel) ||
        !SpawnRequest.Transform.GetScale3D().Equals(FVector(SpawnRequest.Transform.GetScale3D().X)) ||
        SpawnRequest.Transform.GetScale3D().X <= 0)
    {
        Instance->LastError = TEXT("Use positive uniform spawn scale; author shape dimensions explicitly.");
        return Instance;
    }
    if (SpawnRequest.Generation > 8)
    {
        Instance->LastError = TEXT("AoE ancestry generation limit exceeded.");
        return Instance;
    }
    ResolveInstanceShapeChoices(Instance->Resolved, Instance->Handle.Id);
    RuntimeState.bTrackMembership = NeedsMembership(Instance->Resolved);
    Resources(Instance->Resolved, [&](const FString &Id, const auto &ResourceFragment, bool) {
        float Amount = ResourceFragment.Amount.GetValueAtLevel(SpawnRequest.EvaluationLevel);
        if (ResourceFragment.bTotalDuration && GASC_AoE::Find<FAoEPulseFragment>(Instance->Resolved))
        {
            float Weight = ScheduleWeight(ResourceFragment, Instance->Resolved);
            Amount = Weight > 0 ? Amount / Weight : 0;
        }
        RuntimeState.Amounts.Add(Id, Amount);
        RuntimeState.ManualAmounts.Add(Id, ResourceFragment.ManualAmount.GetValueAtLevel(SpawnRequest.EvaluationLevel));
    });
    if (SpawnRequest.SustainAbility)
    {
        RuntimeState.bSustained =
            SpawnRequest.SustainAbility->IsActive() && !SpawnRequest.SustainAbility->HasAnyFlags(RF_ClassDefaultObject);
        SpawnRequest.SustainAbility->OnGameplayAbilityEnded.AddWeakLambda(
            Instance, [Instance](UGameplayAbility *) { Instance->ReleaseSustain(); });
    }
    Instance->SpawnResolved = Instance->Resolved;
    return Instance;
}
UGASC_AoEInstance *UGASC_AoESubsystem::Spawn(const FAoESpawnRequest &SpawnRequest)
{
    auto *Instance = Prepare(SpawnRequest);
    Instance->Start();
    return Instance;
}
UGASC_AoEInstance *UGASC_AoESubsystem::Find(FAoEHandle Handle) const
{
    auto *StoredInstance = Instances.Find(Handle.Id);
    return StoredInstance ? StoredInstance->Get() : nullptr;
}
void UGASC_AoESubsystem::ClearAndEnd(FAoEHandle &Handle, EAoEEndReason Reason)
{
    if (auto *Instance = Find(Handle))
        Instance->End(Reason);
    Handle.Id.Invalidate();
}
TArray<FAoEHandle> UGASC_AoESubsystem::Query(bool bPulseCapableOnly, AActor *Instigator,
                                          AActor *Owner, int32 TeamId, bool bActiveOnly) const
{
    TArray<FAoEHandle> MatchingHandles;
    if (TeamId < -1 || TeamId > 255)
        return MatchingHandles;
    for (const auto &InstancePair : Instances)
    {
        const UGASC_AoEInstance *Instance = InstancePair.Value;
        if (!IsValid(Instance) || Instance->State == EAoEState::Ending || Instance->State == EAoEState::Ended)
            continue;
        if ((bActiveOnly || bPulseCapableOnly) && Instance->State != EAoEState::Active)
            continue;
        if (bPulseCapableOnly && !GASC_AoE::Find<FAoEPulseFragment>(Instance->GetFragments()))
            continue;
        const auto &RuntimeState = Instance->Internal();
        if (!MatchesQueryIdentity(RuntimeState.Owner.Get(), RuntimeState.Instigator.Get(), Owner, Instigator, TeamId))
            continue;
        MatchingHandles.Add(Instance->Handle);
    }
    return MatchingHandles;
}

TArray<FAoETransferResult> UGASC_AoESubsystem::TransferAoEs(const TArray<FAoEHandle> &Handles,
    AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    // Ownership callbacks may modify the caller's array or end later instances. Snapshot identities,
    // then resolve each instance immediately before use instead of retaining pointers across callbacks.
    const TArray<FAoEHandle> RequestedHandles = Handles;
    TArray<FAoETransferResult> Results;
    Results.Reserve(RequestedHandles.Num());
    TSet<FGuid> VisitedIds;
    for (const FAoEHandle &Handle : RequestedHandles)
    {
        if (VisitedIds.Contains(Handle.Id))
            continue;
        VisitedIds.Add(Handle.Id);
        FAoETransferResult &Result = Results.AddDefaulted_GetRef();
        Result.Handle = Handle;
        UGASC_AoEInstance *Instance = Find(Handle);
        if (!IsValid(Instance))
            Result.Error = TEXT("AoE handle is invalid or no longer available in this world.");
        else if (Instance->State == EAoEState::Ending || Instance->State == EAoEState::Ended)
            Result.Error = TEXT("AoE is ending or has ended.");
        else if (!IsValid(Owner))
            Result.Error = TEXT("A valid new owner is required.");
        else if (!FMath::IsFinite(Duration) || Duration <= 0)
            Result.Error = TEXT("Transfer duration must be finite and greater than zero.");
        else if (SourceAbility && (!IsValid(SourceAbility) || !SourceAbility->IsActive() ||
                                  SourceAbility->HasAnyFlags(RF_ClassDefaultObject)))
            Result.Error = TEXT("Source ability must be an active ability instance.");
        else
        {
            Result.TransferToken = Instance->Transfer(Owner, Instigator, Duration, SourceAbility);
            Result.bSucceeded = Result.TransferToken.IsValid();
            if (!Result.bSucceeded)
                Result.Error = TEXT("AoE rejected the transfer.");
        }
    }
    return Results;
}
TArray<FAoETransferResult> UGASC_AoESubsystem::TransferAoEsByIds(const TArray<FGuid> &InstanceIds,
    AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    TArray<FAoEHandle> Handles;
    Handles.Reserve(InstanceIds.Num());
    for (const FGuid &InstanceId : InstanceIds)
        Handles.AddDefaulted_GetRef().Id = InstanceId;
    return TransferAoEs(Handles, Owner, Instigator, Duration, SourceAbility);
}
void UGASC_AoESubsystem::ReleaseAoETransfers(const TArray<FAoETransferResult> &Transfers)
{
    // Releasing a token broadcasts ownership changes, so callbacks must not invalidate iteration.
    const TArray<FAoETransferResult> RequestedTransfers = Transfers;
    for (const FAoETransferResult &TransferResult : RequestedTransfers)
        if (TransferResult.bSucceeded && TransferResult.TransferToken.IsValid())
            if (UGASC_AoEInstance *Instance = Find(TransferResult.Handle); IsValid(Instance) &&
                Instance->State != EAoEState::Ending && Instance->State != EAoEState::Ended)
                Instance->ReleaseTransfer(TransferResult.TransferToken);
}
void UGASC_AoESubsystem::QueueEvent(UGASC_AoEInstance *Instance, EAoETrigger Trigger, float Manual, bool bManual)
{
    Events.Add({Instance, Trigger, Manual, bManual});
    if (!bResolving && !bTicking)
        FlushEvents();
}
void UGASC_AoESubsystem::QueueSelectedEvent(UGASC_AoEInstance *Instance, EAoETrigger Trigger,
                                            const TArray<FAoETargetRecord> &Targets)
{
    FQueuedEvent Event{Instance, Trigger, -1.f, false};
    Event.bProvidedTargets = true;
    Event.Targets = Targets;
    Events.Add(MoveTemp(Event));
    if (!bResolving && !bTicking)
        FlushEvents();
}
void UGASC_AoESubsystem::FlushEvents()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Arbitration);
    FAoECPUScope ArbitrationScope(this, TEXT(""), EAoECPUStage::Scheduling);
    if (bResolving)
        return;
    TGuardValue<bool> Guard(bResolving, true);
    for (int32 Pass = 0; Pass < 16 && !Events.IsEmpty(); ++Pass)
    {
        auto Batch = MoveTemp(Events);
        Events.Reset();
        // Resolve higher-priority siblings first, then use creation time and handle as stable ties.
        // The first accepted target reserves the shared cooldown before any later sibling is evaluated.
        Batch.StableSort([](const auto &LeftEvent, const auto &RightEvent) {
            if (!LeftEvent.Instance.IsValid())
                return false;
            if (!RightEvent.Instance.IsValid())
                return true;
            const auto *AP = GASC_AoE::Find<FAoEProtectionFragment>(LeftEvent.Instance->GetFragments());
            const auto *BP = GASC_AoE::Find<FAoEProtectionFragment>(RightEvent.Instance->GetFragments());
            if ((AP ? AP->Priority : 0) != (BP ? BP->Priority : 0))
                return (AP ? AP->Priority : 0) > (BP ? BP->Priority : 0);
            if (LeftEvent.Instance->Internal().Created != RightEvent.Instance->Internal().Created)
                return LeftEvent.Instance->Internal().Created < RightEvent.Instance->Internal().Created;
            return LeftEvent.Instance->Handle.Id < RightEvent.Instance->Handle.Id;
        });
        for (const auto &QueuedEvent : Batch)
        {
            auto *Instance = QueuedEvent.Instance.Get();
            if (!Instance)
                continue;
            if (QueuedEvent.Trigger == EAoETrigger::Ended ? Instance->State != EAoEState::Ending
                                                          : Instance->State != EAoEState::Active)
                continue;
            FAoECPUScope EventScope(Instance, EAoECPUStage::Query);
            const double Start = FPlatformTime::Seconds();
            const double DebugSecondsBefore = DebugEventSeconds;
            TArray<FAoETargetRecord> CandidateTargets;
            if (QueuedEvent.bProvidedTargets)
                CandidateTargets = QueuedEvent.Targets;
            else
                Instance->CollectTargets(CandidateTargets);
            auto &RuntimeState = Instance->Internal();
            TArray<FAoETargetRecord> Selected;
            const auto *ProtectionFragment = GASC_AoE::Find<FAoEProtectionFragment>(Instance->Resolved);
            const auto *SelectionFragment = GASC_AoE::Find<FAoESelectionFragment>(Instance->Resolved);
            const auto *WaveFragment = GASC_AoE::Find<FAoEWaveFragment>(Instance->Resolved);
            const FGuid Key = Instance->Request.GroupId.IsValid() ? Instance->Request.GroupId : Instance->Handle.Id;
            auto &Ledger = Cooldowns.FindOrAdd(Key);
            const double Now = GetWorld()->GetTimeSeconds();
            for (auto TargetRecord : CandidateTargets)
            {
                const auto *Pawn = Cast<APawn>(TargetRecord.Target);
                bool Protected = ProtectionFragment &&
                                 (!ProtectionFragment->bPlayerOnly || (Pawn && Pawn->IsPlayerControlled())) &&
                                 (ProtectionFragment->ProtectedTeams.IsEmpty() ||
                                  ProtectionFragment->ProtectedTeams.Contains(Team(TargetRecord.Target))) &&
                                 (ProtectionFragment->ProtectedTags.IsEmpty() ||
                                  ProtectionFragment->ProtectedTags.Matches(Tags(TargetRecord.Target)));
                if (WaveFragment && WaveFragment->bOncePerWave && RuntimeState.WaveHits.Contains(TargetRecord.Target))
                    TargetRecord.Reason = TEXT("OncePerWave");
                else if (Protected && Ledger.FindRef(TargetRecord.Target) > Now)
                    TargetRecord.Reason = TEXT("SiblingPriorityOrCooldown");
                else if (SelectionFragment && SelectionFragment->TargetCap >= 0 &&
                         Selected.Num() >= SelectionFragment->TargetCap)
                    TargetRecord.Reason = TEXT("TargetCap");
                if (!TargetRecord.Reason.IsEmpty())
                {
                    RuntimeState.Diagnostics.Add(TargetRecord);
                    continue;
                }
                TargetRecord.bSelected = true;
                Selected.Add(TargetRecord);
                // Selection is the success boundary, even if GAS later rejects damage or an effect.
                // Reserve a positive interval at zero authored cooldown to prevent same-time sibling hits.
                if (Protected)
                    Ledger.Add(TargetRecord.Target, Now + FMath::Max(ProtectionFragment->Cooldown, KINDA_SMALL_NUMBER));
                if (WaveFragment && WaveFragment->bOncePerWave)
                    RuntimeState.WaveHits.Add(TargetRecord.Target);
            }
            Instance->ResolveEvent(QueuedEvent.Trigger, Selected, QueuedEvent.Manual, QueuedEvent.bManual);
            RuntimeState.CPUTimeMs += float(FMath::Max(0.0, FPlatformTime::Seconds() - Start - (DebugEventSeconds - DebugSecondsBefore)) * 1000);
            Record(Instance);
            if (QueuedEvent.Trigger == EAoETrigger::Ended)
            {
                Instance->FinishEnd();
                continue;
            }
            if (RuntimeState.bPendingForceEnd)
            {
                RuntimeState.bPendingForceEnd = false;
                Instance->End(RuntimeState.EndReason, RuntimeState.bEndingPayload, RuntimeState.bSilent);
                continue;
            }
            const auto *Life = GASC_AoE::Find<FAoELifetimeFragment>(Instance->Resolved);
            const auto *Pulse = GASC_AoE::Find<FAoEPulseFragment>(Instance->Resolved);
            if (Life && Life->bInstant &&
                (QueuedEvent.Trigger == EAoETrigger::Pulse || !Pulse || !Pulse->bPulseOnActivation))
                Instance->End(EAoEEndReason::Completed);
        }
    }
}
bool UGASC_AoESubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
    return Type == EWorldType::Game || Type == EWorldType::PIE || Type == EWorldType::GamePreview;
}
TStatId UGASC_AoESubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UGASC_AoESubsystem, STATGROUP_Tickables);
}
void UGASC_AoESubsystem::Tick(float Delta)
{
    TArray<TObjectPtr<UGASC_AoEInstance>> DebugInstances;
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Frame);
        FAoECPUScope PerformanceScope(this, TEXT(""), EAoECPUStage::Scheduling);
        bTicking = true;
        TArray<TObjectPtr<UGASC_AoEInstance>> Current;
        // Payloads and Blueprint callbacks can spawn or end other instances. Iterate a snapshot so those
        // mutations cannot invalidate the subsystem map while this frame is advancing its existing AoEs.
        Instances.GenerateValueArray(Current);
        for (auto Instance : Current)
        {
            Instance->Advance(Delta);
        }
        const double Now = GetWorld()->GetTimeSeconds();
        TArray<FGuid> GroupIds;
        Groups.GetKeys(GroupIds);
        for (auto Id : GroupIds)
        {
            auto GroupState = Groups.FindRef(Id);
            if (!GroupState)
                continue;
            if (auto *Parent = GroupState->ParentClock.Get())
            {
                if (GroupState->bCancelWithParent &&
                    (Parent->State == EAoEState::Ended || Parent->State == EAoEState::Ending))
                    CancelGroup(Id);
                if (Parent->Internal().bPaused)
                {
                    for (int32 PendingIndex = GroupState->Next; PendingIndex < GroupState->Due.Num(); ++PendingIndex)
                        GroupState->Due[PendingIndex] += Delta;
                    continue;
                }
            }
            // Limit overdue staggered work, but keep members sharing one scheduled timestamp together;
            // a deliberately simultaneous group must not become a multi-frame sequence under that limit.
            int32 Catchup = 0;
            while (GroupState->Next < GroupState->Due.Num() && GroupState->Due[GroupState->Next] <= Now &&
                   (Catchup < 32 || (GroupState->Next > 0 &&
                                        GroupState->Due[GroupState->Next] == GroupState->Due[GroupState->Next - 1])) &&
                   !GroupState->bCancelled)
            {
                ++Catchup;
                const int32 Slot = GroupState->Next++;
                FTransform SpawnTransform = GroupState->Transforms[Slot];
                bool Reject = false;
                GroupState->Callback.ExecuteIfBound(Slot, SpawnTransform, Reject);
                if (GroupState->bCancelled)
                    break;
                if (Reject)
                {
                    GroupState->Outcomes[Slot] = TEXT("Rejected");
                    continue;
                }
                FAoESpawnRequest SpawnRequest = GroupState->Request.Spawn;
                SpawnRequest.Transform = SpawnTransform;
                SpawnRequest.GroupId = Id;
                SpawnRequest.GroupMovementCenter = GroupState->MovementCenter;
                SpawnRequest.bHasGroupMovementCenter = true;
                if (GroupState->Request.Definitions.Num())
                    SpawnRequest.Definition =
                        GroupState->Request.Definitions[Slot % GroupState->Request.Definitions.Num()];
                if (const auto* EditedDefinition = GroupState->PendingDefinitions.Find(Slot))
                {
                    SpawnRequest.Definition = EditedDefinition->Get();
                    SpawnRequest.Overrides.Reset(); // The private definition already contains the resolved overrides.
                }
                auto *Instance = Prepare(SpawnRequest);
                GroupState->Members.Add(Instance->Handle);
                // Copy absolute deadlines, not full durations, so a delayed member receives only the
                // remaining transfer time and competes with individual transfers by the same issue order.
                for (const auto &Tr : GroupState->Transfers)
                    if (Tr.Expires > Now && Tr.Owner.IsValid())
                        Instance->Internal().Transfers.Add(Tr);
                Instance->UpdateOwnership();
                if (!Instance->Start())
                {
                    GroupState->Outcomes[Slot] = Instance->LastError;
                    if (GroupState->Request.bCancelOnFailure)
                        CancelGroup(Id);
                }
                else
                    GroupState->Outcomes[Slot] = TEXT("Spawned");
            }
        }
        FlushEvents();
        FlushFeedback();
        bTicking = false;
        for (const auto &Id : GroupIds)
            if (auto GroupState = Groups.FindRef(Id))
            {
                const auto Snapshot = GetGroupSnapshot(Id);
                if ((Snapshot.bSpawningComplete && !GroupState->bNotifiedSpawning) ||
                    (Snapshot.bEnded && !GroupState->bNotifiedEnded))
                {
                    GroupState->bNotifiedSpawning = Snapshot.bSpawningComplete;
                    GroupState->bNotifiedEnded = Snapshot.bEnded;
                    if (Snapshot.bEnded)
                        GroupState->EndedAt = Now;
                    OnGroupChanged.Broadcast(Snapshot);
                }
                if (GroupState->EndedAt >= 0 && Now - GroupState->EndedAt > 5)
                {
                    Groups.Remove(Id);
                    GroupRoots.RemoveAll([&](const auto &GroupRequest) { return GroupRequest.Spawn.GroupId == Id; });
                }
            }
        // Retain ended records briefly for inspection, and let valid late presentation loads complete
        // before retiring their instance. PIE teardown uses Deinitialize instead of this grace period.
        for (auto It = Instances.CreateIterator(); It; ++It)
            if (It.Value()->State == EAoEState::Ended && Now - It.Value()->Internal().EndedAt > FMath::Max(5.f, bDrawShapes ? FMath::Clamp(MinimumDebugDrawLifetime, 0.f, 30.f) : 0.f) && !It.Value()->Internal().bEndingMotion &&
                !It.Value()->Internal().Loads.ContainsByPredicate([](const auto &LoadHandle) {
                    return LoadHandle && !LoadHandle->HasLoadCompleted() && !LoadHandle->WasCanceled();
                }))
                It.RemoveCurrent();
        if (!bHistoryFrozen)
            while (!History.IsEmpty() && Now - History[0].Context.Time > HistorySeconds)
            {
                HistoryBytes -= HistorySizes[0];
                HistorySizes.RemoveAt(0);
                History.RemoveAt(0);
            }
        for (auto It = Cooldowns.CreateIterator(); It; ++It)
        {
            for (auto CooldownIterator = It.Value().CreateIterator(); CooldownIterator; ++CooldownIterator)
                if (!CooldownIterator.Key().IsValid() || CooldownIterator.Value() <= Now)
                    CooldownIterator.RemoveCurrent();
            if (It.Value().IsEmpty())
                It.RemoveCurrent();
        }
        DebugInstances = MoveTemp(Current);
    }
    DrawDebugEvents();
    // Keep world-shape drawing outside both CPU attribution and the AoE_Frame Insights scope.
    if (bDrawShapes)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DebugDrawing);
        const double DebugWorldTime = GetWorld()->GetTimeSeconds();
        const float MinimumVisibility = FMath::Clamp(MinimumDebugDrawLifetime, 0.f, 30.f);
        for (auto Instance : DebugInstances)
        {
            if (!IsValid(Instance))
                continue;
            const auto& RuntimeState = Instance->Internal();
            // Instant bursts can finish before the first drawing pass. Redraw their retained final
            // geometry for the remaining minimum duration, without keeping gameplay active or
            // accumulating persistent debug lines every frame. History recording is not required.
            const bool bRetainEndedShape = Instance->State == EAoEState::Ended &&
                MinimumVisibility > 0.f && RuntimeState.Age +
                    FMath::Max(0.0, DebugWorldTime - RuntimeState.EndedAt) < MinimumVisibility;
            if (Instance->State != EAoEState::Ended || bRetainEndedShape)
                Instance->DrawDebug(Instance->State == EAoEState::Telegraphing ? FColor::Orange : FColor::Cyan);
        }
    }
}
void UGASC_AoESubsystem::Deinitialize()
{
#if !UE_BUILD_SHIPPING
    UDebugDrawService::Unregister(HitOverlayHandle);
    HitOverlayHandle.Reset();
#endif
    PendingCPUFrames.Reset();
    PerformanceOverruns.Reset();
    FCoreDelegates::OnEndFrame.Remove(PulsePresentationFrameHandle);
    PulsePresentationFrameHandle.Reset();
    PendingPulsePresentations.Reset();
    TArray<TObjectPtr<UGASC_AoEInstance>> All;
    Instances.GenerateValueArray(All);
    for (auto Instance : All)
        Instance->End(EAoEEndReason::WorldTeardown, false, true);
    Instances.Reset();
    Events.Reset();
    Groups.Reset();
    GroupRoots.Reset();
    ClearHistory();
    DebugEventTexts.Reset();
    DebugHitEvents.Reset();
    Cooldowns.Reset();
    Super::Deinitialize();
}
void UGASC_AoESubsystem::Record(UGASC_AoEInstance *Instance)
{
#if !UE_BUILD_SHIPPING
    if (!bRecordHistory || bHistoryFrozen)
        return;
    auto Snapshot = Instance->GetSnapshot();
    Snapshot.Context.Time = GetWorld()->GetTimeSeconds();
    FArchiveCountMem Counter(nullptr);
    FAoESnapshot::StaticStruct()->SerializeItem(Counter, &Snapshot, nullptr);
    const int64 Size = sizeof(FAoESnapshot) + Counter.GetMax();
    const int64 Limit = int64(FMath::Max(1.f, HistoryMemoryLimitMB) * 1024 * 1024);
    if (Size > Limit)
        return;
    while (!History.IsEmpty() && (History.Num() >= FMath::Max(1, MaxHistoryEvents) || HistoryBytes + Size > Limit))
    {
        HistoryBytes -= HistorySizes[0];
        HistorySizes.RemoveAt(0);
        History.RemoveAt(0);
    }
    History.Add(MoveTemp(Snapshot));
    HistorySizes.Add(Size);
    HistoryBytes += Size;
#endif
}
FGuid UGASC_AoESubsystem::SpawnGroup(const FAoEGroupRequest &GroupRequest, FAoEBeforeSpawn Callback)
{
    if (GroupRequest.Count < 1 || GroupRequest.Count > 1024 || GroupRequest.Delay < 0 ||
        (GroupRequest.Pattern == EAoEPattern::Spline && !GroupRequest.Spline))
        return {};
    if (GroupRequest.Pattern == EAoEPattern::Explicit &&
        (GroupRequest.Transforms.IsEmpty() || GroupRequest.Transforms.Num() > 1024))
        return {};
    for (int32 MemberIndex = 0; MemberIndex < GroupRequest.TimeOffsets.Num(); ++MemberIndex)
        if (GroupRequest.TimeOffsets[MemberIndex] < 0 ||
            (MemberIndex > 0 && GroupRequest.TimeOffsets[MemberIndex] < GroupRequest.TimeOffsets[MemberIndex - 1]))
            return {};
    auto GroupState = MakeShared<FAoEGroupState>();
    GroupState->Request = GroupRequest;
    GroupState->Callback = Callback;
    GroupState->Created = GetWorld()->GetTimeSeconds();
    const FGuid Id = FGuid::NewGuid();
    GroupState->Request.Spawn.GroupId = Id;
    FRandomStream Random(GroupRequest.Seed);
    const int32 Count =
        GroupRequest.Pattern == EAoEPattern::Explicit ? GroupRequest.Transforms.Num() : GroupRequest.Count;
    for (int32 MemberIndex = 0; MemberIndex < Count; ++MemberIndex)
    {
        FTransform MemberTransform = GroupRequest.Spawn.Transform;
        FVector Offset = FVector::ZeroVector;
        switch (GroupRequest.Pattern)
        {
        case EAoEPattern::Explicit:
            MemberTransform = GroupRequest.Transforms[MemberIndex];
            break;
        case EAoEPattern::Line:
            Offset = FVector(MemberIndex * GroupRequest.Spacing, 0, 0);
            break;
        case EAoEPattern::Circle:
        case EAoEPattern::Arc: {
            float AngleRadians = FMath::DegreesToRadians(
                GroupRequest.Pattern == EAoEPattern::Circle
                    ? 360.f * MemberIndex / Count
                    : -GroupRequest.ArcDegrees * .5f +
                          (Count > 1 ? GroupRequest.ArcDegrees * MemberIndex / (Count - 1) : 0.f));
            Offset = FVector(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0) * GroupRequest.Radius;
            break;
        }
        case EAoEPattern::Grid: {
            int32 Width = FMath::CeilToInt(FMath::Sqrt(float(Count)));
            Offset = FVector(MemberIndex % Width, MemberIndex / Width, 0) * GroupRequest.Spacing;
            break;
        }
        case EAoEPattern::Scatter: {
            float AngleRadians = Random.FRand() * 2 * PI;
            Offset = FVector(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0) * FMath::Sqrt(Random.FRand()) *
                     GroupRequest.Radius;
            break;
        }
        case EAoEPattern::Spline:
            if (GroupRequest.Spline)
                MemberTransform = GroupRequest.Spline->GetTransformAtDistanceAlongSpline(
                    Count > 1 ? GroupRequest.Spline->GetSplineLength() * MemberIndex / (Count - 1) : 0,
                    ESplineCoordinateSpace::World);
            break;
        }
        if (GroupRequest.Pattern != EAoEPattern::Explicit)
            MemberTransform.AddToTranslation(GroupRequest.Spawn.Transform.TransformVector(Offset));
        GroupState->Transforms.Add(MemberTransform);
        GroupState->Due.Add(GroupState->Created + (GroupRequest.TimeOffsets.IsValidIndex(MemberIndex)
                                                       ? GroupRequest.TimeOffsets[MemberIndex]
                                                       : MemberIndex * GroupRequest.Delay));
        GroupState->Outcomes.Add(TEXT("Pending"));
    }
    // Circular/arc/scatter layouts have an explicit geometric center. Other layouts use
    // the centroid of planned positions; later per-member callbacks do not shift siblings' center.
    GroupState->MovementCenter = GroupRequest.Spawn.Transform.GetLocation();
    if (GroupRequest.Pattern == EAoEPattern::Line || GroupRequest.Pattern == EAoEPattern::Grid ||
        GroupRequest.Pattern == EAoEPattern::Explicit || GroupRequest.Pattern == EAoEPattern::Spline)
    {
        FVector PositionSum = FVector::ZeroVector;
        for (const FTransform& PlannedTransform : GroupState->Transforms) PositionSum += PlannedTransform.GetLocation();
        GroupState->MovementCenter = PositionSum / GroupState->Transforms.Num();
    }
    Groups.Add(Id, GroupState);
    GroupRoots.Add(GroupState->Request);
    return Id;
}
void UGASC_AoESubsystem::CancelGroup(FGuid Id)
{
    if (auto GroupState = Groups.FindRef(Id))
    {
        GroupState->bCancelled = true;
        for (int32 PendingIndex = GroupState->Next; PendingIndex < GroupState->Outcomes.Num(); ++PendingIndex)
            GroupState->Outcomes[PendingIndex] = TEXT("Cancelled");
        GroupState->Next = GroupState->Outcomes.Num();
        for (auto MemberHandle : GroupState->Members)
            if (auto *Instance = Find(MemberHandle))
                Instance->End(EAoEEndReason::Cancelled);
    }
}
TArray<FAoEHandle> UGASC_AoESubsystem::GroupMembers(FGuid Id) const
{
    if (auto GroupState = Groups.FindRef(Id))
        return GroupState->Members;
    return {};
}
FGuid UGASC_AoESubsystem::TransferGroup(FGuid Id, AActor *NewOwner, AActor *NewInstigator, float Duration,
                                        UGameplayAbility *SourceAbility)
{
    if (SourceAbility && (!SourceAbility->IsActive() || SourceAbility->HasAnyFlags(RF_ClassDefaultObject)))
        return {};
    auto GroupState = Groups.FindRef(Id);
    if (!GroupState || !IsValid(NewOwner) || Duration <= 0)
        return {};
    FAoETransferState TransferState;
    TransferState.Token = FGuid::NewGuid();
    TransferState.Owner = NewOwner;
    TransferState.Instigator = NewInstigator;
    TransferState.Issued = FPlatformTime::Seconds();
    TransferState.Expires = GetWorld()->GetTimeSeconds() + Duration;
    GroupState->Transfers.Add(TransferState);
    if (SourceAbility)
    {
        const FGuid Token = TransferState.Token;
        SourceAbility->OnGameplayAbilityEnded.AddWeakLambda(
            this, [this, Id, Token](UGameplayAbility *) { ReleaseGroupTransfer(Id, Token); });
    }
    for (auto MemberHandle : GroupState->Members)
        if (auto *MemberInstance = Find(MemberHandle); MemberInstance && MemberInstance->State != EAoEState::Ended)
        {
            MemberInstance->Internal().Transfers.Add(TransferState);
            MemberInstance->UpdateOwnership();
        }
    return TransferState.Token;
}
void UGASC_AoESubsystem::ReleaseGroupTransfer(FGuid Id, FGuid Token)
{
    if (auto GroupState = Groups.FindRef(Id))
    {
        GroupState->Transfers.RemoveAll([&](const auto &TransferState) { return TransferState.Token == Token; });
        for (auto MemberHandle : GroupState->Members)
            if (auto *Instance = Find(MemberHandle))
                Instance->ReleaseTransfer(Token);
    }
}
FAoEHandle UGASC_AoESubsystem::PreviewTelegraph(const FAoESpawnRequest &SpawnRequest)
{
    auto *Instance = Prepare(SpawnRequest);
    if (!Instance->LastError.IsEmpty())
        return Instance->Handle;
    Instance->Internal().bPreview = true;
    Instance->State = EAoEState::Telegraphing;
    Instance->StartMotion(EAoEMotionTrigger::Telegraph);
    Instance->PlayPresentation(EAoETrigger::Telegraph, true);
    return Instance->Handle;
}
void UGASC_AoESubsystem::StopPreview(FAoEHandle Handle)
{
    if (auto *Instance = Find(Handle); Instance && Instance->Internal().bPreview)
        Instance->End(EAoEEndReason::Cancelled, false, true);
}

void UGASC_AoESubsystem::ProcessProjectile(AGASCourseProjectile *Projectile, const FVector &Start, const FVector &End)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_ProjectileCrossings);
    FAoECPUScope ProjectileScope(this, TEXT(""), EAoECPUStage::Scheduling);
    if (!Projectile || Projectile->bBypassAoEDefensiveFields || Projectile->IsReturnedToPool())
        return;
    UGASC_AoEInstance *Best = nullptr;
    double BestT = 2;
    int32 Priority = MIN_int32;
    for (const auto &Pair : Instances)
    {
        auto *Instance = Pair.Value.Get();
        auto &RuntimeState = Instance->Internal();
        auto *InteractionFragment = GASC_AoE::Find<FAoEProjectileInteractionFragment>(Instance->Resolved);
        auto *Shape = GASC_AoE::Find<FAoEShapeFragment>(Instance->Resolved);
        if (!InteractionFragment || !Shape || Instance->State != EAoEState::Active || RuntimeState.bPaused ||
            RuntimeState.ProjectileHits.FindRef(Projectile) == Projectile->AoELeaseId ||
            (InteractionFragment->Capacity >= 0 && RuntimeState.Interactions >= InteractionFragment->Capacity) ||
            Projectile->AoERedirections >= InteractionFragment->MaxRedirections)
            continue;
        FAoECPUScope FieldScope(Instance, EAoECPUStage::Query);
        const double FieldNow = GetWorld()->GetTimeSeconds();
        if (FieldNow - RuntimeState.RateStart >= 1)
        {
            RuntimeState.RateStart = FieldNow;
            RuntimeState.RateCount = 0;
        }
        if (InteractionFragment->PerSecondLimit >= 0 && RuntimeState.RateCount >= InteractionFragment->PerSecondLimit)
            continue;
        TArray<FAoETargetRecord> ProjectileCandidates;
        FAoETargetRecord ProjectileTarget;
        ProjectileTarget.Target = Projectile;
        ProjectileTarget.TargetCenter = Projectile->GetActorLocation();
        ProjectileTarget.Hit = FHitResult(Projectile, Projectile->ProjectileCollisionComp.Get(),
                                          ProjectileTarget.TargetCenter, FVector::ZeroVector);
        ProjectileCandidates.Add(ProjectileTarget);
        TArray<FAoETargetRecord> Rejected;
        GASC_AoETargeting::FilterCandidates(GetWorld(), Instance, RuntimeState.Owner.Get(),
                                            RuntimeState.Instigator.Get(), RuntimeState.Transform.GetLocation(),
                                            InteractionFragment->Eligibility, ProjectileCandidates, Rejected, true);
        if (ProjectileCandidates.IsEmpty())
            continue;
        for (const auto &ShapeData : Shape->Shapes)
        {
            double HitFraction;
            if (SweptCapsuleIntersects(ShapeData, RuntimeState.Transform, Start, End,
                                       Projectile->ProjectileCollisionComp
                                           ? Projectile->ProjectileCollisionComp->GetUpVector() *
                                                 (Projectile->ProjectileCollisionComp->GetScaledCapsuleHalfHeight() -
                                                  Projectile->ProjectileCollisionComp->GetScaledCapsuleRadius())
                                           : FVector::ZeroVector,
                                       Projectile->ProjectileCollisionComp
                                           ? Projectile->ProjectileCollisionComp->GetScaledCapsuleRadius()
                                           : 0,
                                       HitFraction))
                if (HitFraction < BestT ||
                    (FMath::IsNearlyEqual(HitFraction, BestT) && InteractionFragment->Priority > Priority))
                {
                    Best = Instance;
                    BestT = HitFraction;
                    Priority = InteractionFragment->Priority;
                }
        }
    }
    if (!Best || Projectile->bBypassAoEDefensiveFields)
        return;
    if (auto *Collision = Projectile->ProjectileCollisionComp.Get())
    {
        FCollisionQueryParams Query(SCENE_QUERY_STAT(AoEProjectileObstruction), false, Projectile);
        Query.AddIgnoredActor(Projectile->GetOwner());
        FHitResult Blocking;
        FCollisionResponseParams Responses(Collision->GetCollisionResponseToChannels());
        if (GetWorld()->SweepSingleByChannel(Blocking, Start, End, Collision->GetComponentQuat(),
                                             Collision->GetCollisionObjectType(), Collision->GetCollisionShape(), Query,
                                             Responses) &&
            Blocking.Time < BestT)
            return;
    }
    auto &RuntimeState = Best->Internal();
    const auto *InteractionFragment = GASC_AoE::Find<FAoEProjectileInteractionFragment>(Best->Resolved);
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now - RuntimeState.RateStart >= 1)
    {
        RuntimeState.RateStart = Now;
        RuntimeState.RateCount = 0;
    }
    if (InteractionFragment->PerSecondLimit >= 0 && RuntimeState.RateCount >= InteractionFragment->PerSecondLimit)
        return;
    RuntimeState.ProjectileHits.Add(Projectile, Projectile->AoELeaseId);
    RuntimeState.Interactions++;
    RuntimeState.RateCount++;
    if (InteractionFragment->Response == EAoEInteraction::Destroy)
    {
        Projectile->ReturnProjectileToPool();
        return;
    }
    auto *MovementComponent = Projectile->ProjectileMovementComp.Get();
    if (!MovementComponent)
        return;
    const FVector Point = FMath::Lerp(Start, End, BestT);
    FVector Direction = -MovementComponent->Velocity.GetSafeNormal();
    if (InteractionFragment->Response == EAoEInteraction::Deflect)
        Direction = InteractionFragment->bOutwardDeflection
                        ? (Point - RuntimeState.Transform.GetLocation()).GetSafeNormal()
                        : InteractionFragment->DeflectionDirection.GetSafeNormal();
    else if (InteractionFragment->bAimAtOriginalShooter && IsValid(Projectile->GetInstigator()))
        Direction = (Projectile->GetInstigator()->GetActorLocation() - Point).GetSafeNormal();
    Projectile->RedirectFromAoE(Direction);
    Projectile->AoERedirections++;
    Projectile->SetActorLocation(Point + Direction * .1);
    Projectile->SetActorRotation(Direction.Rotation());
    if (InteractionFragment->bTakeOwnership)
    {
        Projectile->SetOwner(RuntimeState.Owner.Get());
        Projectile->SetInstigator(Cast<APawn>(RuntimeState.Instigator.Get()));
    }
    Record(Best);
}

void UGASC_AoESubsystem::BindGroupClock(FGuid Id, UGASC_AoEInstance *Parent, bool CancelWithParent)
{
    if (auto GroupState = Groups.FindRef(Id))
    {
        GroupState->ParentClock = Parent;
        GroupState->bCancelWithParent = CancelWithParent;
    }
}
TArray<FGuid> UGASC_AoESubsystem::QueryGroups(bool bPulseCapableOnly, AActor *Instigator,
    AActor *Owner, int32 TeamId, bool bActiveOnly, bool bIncludePendingSpawns) const
{
    TArray<FGuid> MatchingGroups;
    if (TeamId < -1 || TeamId > 255)
        return MatchingGroups;
    // Build membership once rather than rescanning all instances for every group. Each candidate
    // already passes the complete filter, so separate members cannot satisfy different criteria.
    const TArray<FAoEHandle> MatchingHandles = Query(bPulseCapableOnly, Instigator, Owner, TeamId, bActiveOnly);
    TSet<FGuid> MatchingInstanceIds;
    for (const FAoEHandle &Handle : MatchingHandles)
        MatchingInstanceIds.Add(Handle.Id);
    const double CurrentTime = GetWorld()->GetTimeSeconds();
    for (const auto &GroupPair : Groups)
    {
        const auto &GroupState = GroupPair.Value;
        if (!GroupState)
            continue;
        bool bMatches = GroupState->Members.ContainsByPredicate([&MatchingInstanceIds](const FAoEHandle &Member) {
            return MatchingInstanceIds.Contains(Member.Id);
        });
        if (!bMatches && bIncludePendingSpawns && !bActiveOnly && !bPulseCapableOnly &&
            !GroupState->bCancelled && GroupState->Next < GroupState->Due.Num())
        {
            AActor *PendingOwner = GroupState->Request.Spawn.Owner;
            AActor *PendingInstigator = GroupState->Request.Spawn.Instigator;
            const FAoETransferState *NewestTransfer = nullptr;
            // Pending members inherit group transfers only. A transfer of an existing individual
            // member must not change the identity attributed to future siblings.
            for (const FAoETransferState &Transfer : GroupState->Transfers)
                if (Transfer.Expires > CurrentTime && Transfer.Owner.IsValid() &&
                    (!NewestTransfer || Transfer.Issued >= NewestTransfer->Issued))
                    NewestTransfer = &Transfer;
            if (NewestTransfer)
            {
                PendingOwner = NewestTransfer->Owner.Get();
                PendingInstigator = NewestTransfer->Instigator.Get();
            }
            bMatches = MatchesQueryIdentity(PendingOwner, PendingInstigator, Owner, Instigator, TeamId);
        }
        if (bMatches)
            MatchingGroups.Add(GroupPair.Key);
    }
    return MatchingGroups;
}
FAoEGroupSnapshot UGASC_AoESubsystem::GetGroupSnapshot(FGuid Id) const
{
    FAoEGroupSnapshot Snapshot;
    Snapshot.Id = Id;
    if (auto GroupState = Groups.FindRef(Id))
    {
        Snapshot.Members = GroupState->Members;
        Snapshot.Outcomes = GroupState->Outcomes;
        Snapshot.Positions = GroupState->Transforms;
        Snapshot.bSpawningComplete = GroupState->Next >= GroupState->Due.Num();
        Snapshot.bEnded = Snapshot.bSpawningComplete;
        for (auto MemberHandle : GroupState->Members)
            if (auto *Instance = Find(MemberHandle); Instance && Instance->State != EAoEState::Ended)
            {
                Snapshot.bEnded = false;
                break;
            }
    }
    return Snapshot;
}

void UGASC_AoESubsystem::QueuePulsePresentation(TFunction<void()> Playback)
{
    if (!PulsePresentationFrameHandle.IsValid())
        PulsePresentationFrameHandle =
            FCoreDelegates::OnEndFrame.AddUObject(this, &UGASC_AoESubsystem::FlushPulsePresentations);
    PendingPulsePresentations.Add(MoveTemp(Playback));
}
void UGASC_AoESubsystem::FlushPulsePresentations()
{
    if (PendingPulsePresentations.IsEmpty())
        return;
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DeferredPresentation);
    FAoECPUScope PerformanceScope(this, TEXT(""), EAoECPUStage::Presentation);
    auto PendingPlayback = MoveTemp(PendingPulsePresentations);
    PendingPulsePresentations.Reset();
    if (!GetWorld() || GetWorld()->bIsTearingDown || GetWorld()->IsBeingCleanedUp())
        return;
    // Move the queue before invoking actor/VFX callbacks; newly queued work belongs to the next flush.
    for (auto &Playback : PendingPlayback)
        Playback();
    FlushFeedback();
}

void UGASC_AoESubsystem::SubmitFeedback(const FAoEMediaEntry &Entry, const FVector &Epicenter, FGuid Source)
{
    FeedbackQueue.Add(Entry);
    FeedbackPositions.Add(Epicenter);
    FeedbackSources.Add(Source);
}
void UGASC_AoESubsystem::RemoveFeedback(FGuid Source)
{
    if (!Source.IsValid())
        return;
    for (int32 FeedbackIndex = FeedbackSources.Num() - 1; FeedbackIndex >= 0; --FeedbackIndex)
        if (FeedbackSources[FeedbackIndex] == Source)
        {
            FeedbackSources.RemoveAt(FeedbackIndex);
            FeedbackQueue.RemoveAt(FeedbackIndex);
            FeedbackPositions.RemoveAt(FeedbackIndex);
        }
    auto *Controller = UGameplayStatics::GetPlayerController(GetWorld(), 0);
    for (int32 FeedbackIndex = ActiveFeedback.Num() - 1; FeedbackIndex >= 0; --FeedbackIndex)
        if (ActiveFeedback[FeedbackIndex].Source == Source)
        {
            const auto &Playback = ActiveFeedback[FeedbackIndex];
            if (Controller)
            {
                if (Playback.Shake && Controller->PlayerCameraManager)
                    Controller->PlayerCameraManager->StopCameraShake(Playback.Shake, true);
                if (Playback.Feedback)
                    Controller->ClientStopForceFeedback(Playback.Feedback, NAME_None);
            }
            ActiveFeedback.RemoveAt(FeedbackIndex);
        }
}
void UGASC_AoESubsystem::FlushFeedback()
{
    auto Entries = MoveTemp(FeedbackQueue);
    auto Positions = MoveTemp(FeedbackPositions);
    auto Sources = MoveTemp(FeedbackSources);
    FeedbackSources.Reset();
    FeedbackQueue.Reset();
    FeedbackPositions.Reset();
    auto *PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
    if (!PC || !PC->GetPawn())
        return;
    const double Now = GetWorld()->GetTimeSeconds();
    for (int32 FeedbackIndex = ActiveFeedback.Num() - 1; FeedbackIndex >= 0; --FeedbackIndex)
        if (Now >= ActiveFeedback[FeedbackIndex].Expires)
        {
            const auto &Playback = ActiveFeedback[FeedbackIndex];
            if (Playback.Shake && PC->PlayerCameraManager)
                PC->PlayerCameraManager->StopCameraShake(Playback.Shake, true);
            if (Playback.Feedback)
                PC->ClientStopForceFeedback(Playback.Feedback, NAME_None);
            ActiveFeedback.RemoveAt(FeedbackIndex);
        }
    for (int32 FeedbackIndex = 0; FeedbackIndex < Entries.Num(); ++FeedbackIndex)
    {
        FAoEFeedbackPlayback Playback;
        Playback.Entry = Entries[FeedbackIndex];
        Playback.Source = Sources[FeedbackIndex];
        Playback.Epicenter = Positions[FeedbackIndex];
        Playback.Expires = Now + FMath::Max(.01f, Playback.Entry.Lifetime);
        if (Playback.Entry.Kind == EAoEMediaKind::CameraShake && Playback.Entry.ShakeClass.Get() &&
            PC->PlayerCameraManager)
            Playback.Shake = PC->PlayerCameraManager->StartCameraShake(Playback.Entry.ShakeClass.Get(), 0);
        else if (auto *Source = Cast<UForceFeedbackEffect>(Playback.Entry.Asset.Get()))
        {
            Playback.Feedback = DuplicateObject<UForceFeedbackEffect>(Source, PC);
            for (auto &Channel : Playback.Feedback->ChannelDetails)
            {
                Channel.Curve.EditorCurveData = *Channel.Curve.GetRichCurveConst();
                Channel.Curve.ExternalCurve = nullptr;
                for (auto It = Channel.Curve.EditorCurveData.GetKeyHandleIterator(); It; ++It)
                    Channel.Curve.EditorCurveData.GetKey(*It).Value = 0;
            }
            FForceFeedbackParameters Params;
            PC->ClientPlayForceFeedback(Playback.Feedback, Params);
        }
        ActiveFeedback.Add(MoveTemp(Playback));
    }
    for (auto Kind : {EAoEMediaKind::CameraShake, EAoEMediaKind::ForceFeedback})
    {
        int32 Priority = MIN_int32;
        float Total = 0;
        TArray<float> Strengths;
        Strengths.SetNumZeroed(ActiveFeedback.Num());
        for (int32 FeedbackIndex = 0; FeedbackIndex < ActiveFeedback.Num(); ++FeedbackIndex)
            if (ActiveFeedback[FeedbackIndex].Entry.Kind == Kind)
            {
                const auto &Playback = ActiveFeedback[FeedbackIndex];
                const auto &MediaEntry = Playback.Entry;
                const float ListenerDistance =
                    MediaEntry.bDistance3D ? FVector::Dist(Playback.Epicenter, PC->GetPawn()->GetActorLocation())
                                           : FVector::Dist2D(Playback.Epicenter, PC->GetPawn()->GetActorLocation());
                const float Alpha =
                    FMath::Clamp((ListenerDistance - MediaEntry.InnerDistance) /
                                     FMath::Max(.001f, MediaEntry.OuterDistance - MediaEntry.InnerDistance),
                                 0.f, 1.f);
                const auto *Curve = MediaEntry.FeedbackCurve.GetRichCurveConst();
                const float Falloff = !MediaEntry.bDistanceFalloff ? 1.f
                                      : Curve->GetNumKeys() > 0
                                          ? Curve->Eval(Alpha, 1 - Alpha)
                                          : float(1 - UKismetMathLibrary::Ease(0, 1, Alpha, MediaEntry.FeedbackEasing,
                                                                               MediaEntry.FeedbackExponent));
                const float Strength = FMath::Max(0.f, MediaEntry.Intensity * Falloff);
                if (Strength <= 0 || MediaEntry.Priority < Priority)
                    continue;
                if (MediaEntry.Priority > Priority)
                {
                    Priority = MediaEntry.Priority;
                    Total = 0;
                    for (auto &AccumulatedStrength : Strengths)
                        AccumulatedStrength = 0;
                }
                Strengths[FeedbackIndex] = Strength;
                Total += Strength;
            }
        const float Scale = Total > 0 ? FMath::Min(1.f, FMath::Max(0.f, FeedbackLimit) / Total) : 0;
        for (int32 FeedbackIndex = 0; FeedbackIndex < ActiveFeedback.Num(); ++FeedbackIndex)
            if (ActiveFeedback[FeedbackIndex].Entry.Kind == Kind)
            {
                auto &Playback = ActiveFeedback[FeedbackIndex];
                const float Strength = Strengths[FeedbackIndex] * Scale;
                if (Playback.Shake)
                    Playback.Shake->ShakeScale = Strength;
                if (Playback.Feedback)
                    if (auto *Source = Cast<UForceFeedbackEffect>(Playback.Entry.Asset.Get()))
                    {
                        Playback.Feedback->ChannelDetails = Source->ChannelDetails;
                        for (auto &Channel : Playback.Feedback->ChannelDetails)
                        {
                            Channel.Curve.EditorCurveData = *Channel.Curve.GetRichCurveConst();
                            Channel.Curve.ExternalCurve = nullptr;
                            for (auto It = Channel.Curve.EditorCurveData.GetKeyHandleIterator(); It; ++It)
                            {
                                auto &Key = Channel.Curve.EditorCurveData.GetKey(*It);
                                Key.Value *= Strength;
                                Key.ArriveTangent *= Strength;
                                Key.LeaveTangent *= Strength;
                            }
                        }
                    }
            }
    }
}

FString UGASC_AoEInstance::GetPerformancePreset() const
{
    const auto *Definition = Request.Definition.Get();
    return !Definition || Definition->HasAnyFlags(RF_Transient) || !Request.Overrides.IsEmpty() ||
                   Internal().Revision > 1 || Definition->GetOutermost() == GetTransientPackage()
               ? TEXT("custom")
               : Definition->GetPathName();
}
void UGASC_AoESubsystem::Initialize(FSubsystemCollectionBase &Collection)
{
    Super::Initialize(Collection);
#if !UE_BUILD_SHIPPING
    HitOverlayHandle = UDebugDrawService::Register(TEXT("Game"),
        FDebugDrawDelegate::CreateUObject(this, &UGASC_AoESubsystem::DrawHitOverlay));
#endif
    // One callback guarantees ordering; multicast delegate invocation order is not a contract.
    PulsePresentationFrameHandle = FCoreDelegates::OnEndFrame.AddWeakLambda(this, [this]() {
        FlushPulsePresentations();
#if !UE_BUILD_SHIPPING
        FinishPerformanceFrame();
#endif
    });
}
void UGASC_AoESubsystem::AccumulateCPU(const FString &Preset, EAoECPUStage Stage, double Milliseconds)
{
#if !UE_BUILD_SHIPPING
    auto &Frame = PendingCPUFrames.FindOrAdd(Preset);
    Frame.Stages[static_cast<int32>(Stage)] += Milliseconds;
    Frame.TotalMs += Milliseconds;
#endif
}
void UGASC_AoESubsystem::FinishPerformanceFrame()
{
    FrameCPUTimeMs = 0;
    SharedCPUTimeMs = PendingCPUFrames.FindRef(TEXT("")).TotalMs;
    for (const auto &Entry : PendingCPUFrames)
        FrameCPUTimeMs += Entry.Value.TotalMs;
    if (FrameCPUTimeMs > CPUBudgetMs)
        for (const auto &Entry : PendingCPUFrames)
        {
            // Empty identity is shared scheduling/feedback overhead, never a fabricated preset.
            if (Entry.Key.IsEmpty())
                continue;
            auto *Overrun =
                PerformanceOverruns.FindByPredicate([&](const auto &Record) { return Record.Preset == Entry.Key; });
            if (!Overrun)
            {
                // Session history is independent of target-history retention, but remains bounded.
                if (PerformanceOverruns.Num() >= 256)
                {
                    ++DroppedPerformancePresets;
                    continue;
                }
                Overrun = &PerformanceOverruns.AddDefaulted_GetRef();
                Overrun->Preset = Entry.Key;
            }
            ++Overrun->OverBudgetFrames;
            if (Entry.Value.TotalMs > CPUBudgetMs)
                ++Overrun->IndividuallyOverBudgetFrames;
            if (Entry.Value.TotalMs > Overrun->Peak.TotalMs)
            {
                Overrun->Peak = Entry.Value;
                Overrun->CombinedMsAtPeak = FrameCPUTimeMs;
                Overrun->BudgetAtPeak = CPUBudgetMs;
            }
        }
    PendingCPUFrames.Reset();
}
