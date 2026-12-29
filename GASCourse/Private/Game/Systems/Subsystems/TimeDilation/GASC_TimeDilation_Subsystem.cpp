#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilation_Subsystem.h"

#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#if !UE_BUILD_SHIPPING
#include "HAL/PlatformStackWalk.h"
#include "UObject/Stack.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogGASCTimeDilation, Log, All);

namespace
{
    bool IsScaleValid(float Value)
    {
        return FMath::IsFinite(Value) && Value >= 0.0f;
    }
}

float FGASC_TimeDilation_Request::Evaluate(double Now) const
{
    const float Alpha = Duration > 0.0f ? static_cast<float>(FMath::Clamp((Now - StartTime) / Duration, 0.0, 1.0)) : 0.0f;
    float Value = MinValue;
    if (Profile == EGASC_TimeDilation_Profile::Curve && Curve)
    {
        Value = Curve->GetFloatValue(FMath::Lerp(CurveStart, CurveEnd, Alpha));
    }
    else if (Profile == EGASC_TimeDilation_Profile::Blend)
    {
        const float Blend = FAlphaBlend::AlphaToBlendOption(Alpha, BlendOption);
        Value = bReverse ? FMath::Lerp(MaxValue, MinValue, Blend) : FMath::Lerp(MinValue, MaxValue, Blend);
    }
    // Cubic curve tangents can overshoot below zero even with nonnegative keys.
    return FMath::IsFinite(Value) ? FMath::Max(0.0f, Value) : 1.0f;
}

bool UGASC_TimeDilation_Subsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UGASC_TimeDilation_Subsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UGASC_TimeDilation_Subsystem, STATGROUP_Tickables);
}

FGuid UGASC_TimeDilation_Subsystem::RequestConstantDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
    float Scale, float Duration, EGASC_TimeDilation_Priority Priority, FName SourceLabel)
{
    if (!IsScaleValid(Scale) || !FMath::IsFinite(Duration) || (Duration <= 0.0f && Duration != -1.0f))
    {
        UE_LOG(LogGASCTimeDilation, Error, TEXT("Constant dilation requires a nonnegative finite scale and positive duration (or -1)."));
        return FGuid();
    }
    FGASC_TimeDilation_Request Request;
    Request.Type = Type;
    Request.Priority = Priority;
    Request.MinValue = Scale;
    Request.Duration = Duration;
    return Submit(MoveTemp(Request), Actors, SourceLabel);
}

FGuid UGASC_TimeDilation_Subsystem::RequestBlendDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
    float Duration, float MinValue, float MaxValue, EAlphaBlendOption BlendOption, bool bReverse, EGASC_TimeDilation_Priority Priority, FName SourceLabel)
{
    if (!FMath::IsFinite(Duration) || Duration <= 0.0f || !IsScaleValid(MinValue) || !IsScaleValid(MaxValue)
        || MinValue > MaxValue || BlendOption == EAlphaBlendOption::Custom
        || !StaticEnum<EAlphaBlendOption>()->IsValidEnumValue(static_cast<int64>(BlendOption)))
    {
        UE_LOG(LogGASCTimeDilation, Error, TEXT("Blend dilation requires positive duration, 0 <= Min <= Max, and a built-in blend option."));
        return FGuid();
    }
    FGASC_TimeDilation_Request Request;
    Request.Type = Type;
    Request.Priority = Priority;
    Request.Profile = EGASC_TimeDilation_Profile::Blend;
    Request.Duration = Duration;
    Request.MinValue = MinValue;
    Request.MaxValue = MaxValue;
    Request.BlendOption = BlendOption;
    Request.bReverse = bReverse;
    return Submit(MoveTemp(Request), Actors, SourceLabel);
}

FGuid UGASC_TimeDilation_Subsystem::RequestCurveDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
    UCurveFloat* Curve, float OverrideDuration, EGASC_TimeDilation_Priority Priority, FName SourceLabel)
{
    if (!IsValid(Curve) || !FMath::IsFinite(OverrideDuration) || OverrideDuration < 0.0f || Curve->FloatCurve.GetNumKeys() < 2)
    {
        UE_LOG(LogGASCTimeDilation, Error, TEXT("Curve dilation requires at least two keys and a nonnegative finite duration override."));
        return FGuid();
    }
    FGASC_TimeDilation_Request Request;
    Curve->GetTimeRange(Request.CurveStart, Request.CurveEnd);
    Request.Duration = OverrideDuration > 0.0f ? OverrideDuration : Request.CurveEnd - Request.CurveStart;
    if (!FMath::IsFinite(Request.CurveStart) || !FMath::IsFinite(Request.CurveEnd)
        || Request.CurveEnd <= Request.CurveStart || !FMath::IsFinite(Request.Duration) || Request.Duration <= 0.0f)
    {
        UE_LOG(LogGASCTimeDilation, Error, TEXT("Curve dilation requires a finite, nonzero key time range."));
        return FGuid();
    }
    for (const FRichCurveKey& Key : Curve->FloatCurve.GetConstRefOfKeys())
    {
        if (!FMath::IsFinite(Key.Time) || !IsScaleValid(Key.Value))
        {
            UE_LOG(LogGASCTimeDilation, Error, TEXT("Curve dilation requires finite key times and nonnegative finite key values."));
            return FGuid();
        }
    }
    Request.Type = Type;
    Request.Priority = Priority;
    Request.Profile = EGASC_TimeDilation_Profile::Curve;
    Request.Curve = Curve;
    return Submit(MoveTemp(Request), Actors, SourceLabel);
}

FGuid UGASC_TimeDilation_Subsystem::Submit(FGASC_TimeDilation_Request Request, const TArray<AActor*>& Actors, FName SourceLabel)
{
    if (bShuttingDown || !IsInitialized() || !GetWorld()
        || !StaticEnum<EGASC_TimeDilation_Type>()->IsValidEnumValue(static_cast<int64>(Request.Type))
        || !StaticEnum<EGASC_TimeDilation_Priority>()->IsValidEnumValue(static_cast<int64>(Request.Priority)))
    {
        return FGuid();
    }
    if (Request.Type != EGASC_TimeDilation_Type::Global)
    {
        for (AActor* Actor : Actors)
        {
            if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
            {
                continue;
            }
            if (Request.Type == EGASC_TimeDilation_Type::Local)
            {
                Request.Actors.AddUnique(Actor);
            }
            else
            {
                TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
                if (Meshes.IsEmpty())
                {
                    UE_LOG(LogGASCTimeDilation, Error, TEXT("Animation dilation skipped actor '%s': no skeletal mesh component."), *Actor->GetPathName());
                }
                for (USkeletalMeshComponent* Mesh : Meshes)
                {
                    if (IsValid(Mesh))
                    {
                        Request.Meshes.AddUnique(Mesh);
                    }
                }
            }
        }
        if (Request.Actors.IsEmpty() && Request.Meshes.IsEmpty())
        {
            return FGuid();
        }
    }
#if !UE_BUILD_SHIPPING
    // Read the actual VM caller, not a user-provided object or the statics world context.
    // PreviousTrackingFrame includes nested script/native calls on this thread.
    for (const FFrame* Frame = FFrame::GetThreadLocalTopStackFrame(); Frame; Frame = Frame->PreviousTrackingFrame)
    {
        if (!IsValid(Frame->Node) || Frame->Node->HasAnyFunctionFlags(FUNC_Native)) { continue; }
        Request.DebugCallstack += Frame->Node->GetPathName() + TEXT("\n");
        if (Request.DebugSource.IsEmpty())
        {
            Request.DebugSource = Frame->Node->GetPathName();
            if (IsValid(Frame->Object))
            {
                Request.DebugSource = Frame->Object->GetClass()->GetName() + TEXT(" :: ") + Frame->Node->GetName();
                Request.DebugCallstack = Frame->Object->GetPathName() + TEXT("\n") + Request.DebugCallstack;
            }
        }
    }
    if (Request.DebugSource.IsEmpty())
    {
        // Native C++ does not expose its calling UObject; retain the invoking function and stack instead.
        // Derive it even with a label so a descriptive label never replaces caller attribution.
        ANSICHAR Stack[32768] = {};
        FPlatformStackWalk::StackWalkAndDump(Stack, UE_ARRAY_COUNT(Stack), 2);
        Request.DebugCallstack = ANSI_TO_TCHAR(Stack);
        TArray<FString> Lines;
        Request.DebugCallstack.ParseIntoArrayLines(Lines, true);
        for (const FString& Line : Lines)
        {
            if (!Line.Contains(TEXT("TimeDilation_Subsystem::")) && !Line.Contains(TEXT("TimeDilationStatics::"))
                && !Line.Contains(TEXT("StackWalk")))
            {
                Request.DebugSource = Line.TrimStartAndEnd();
                break;
            }
        }
    }
    if (Request.DebugSource.IsEmpty()) { Request.DebugSource = TEXT("Native caller (symbols unavailable)"); }
    if (!SourceLabel.IsNone()) { Request.DebugSource += TEXT(" | ") + SourceLabel.ToString(); }
#endif
    Request.Handle = FGuid::NewGuid();
    Request.StartTime = GetWorld()->GetAudioTimeSeconds();
    const FGuid Handle = Request.Handle;
    Requests.Add(MoveTemp(Request));
    ApplyWinners();
    return Handle;
}

void UGASC_TimeDilation_Subsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (bShuttingDown || UGameplayStatics::IsGamePaused(GetWorld()))
    {
        return;
    }
    const double Now = GetWorld()->GetAudioTimeSeconds();
    TArray<TPair<FGuid, EGASC_TimeDilation_EndReason>> Ended;
    for (int32 Index = Requests.Num() - 1; Index >= 0; --Index)
    {
        FGASC_TimeDilation_Request& Request = Requests[Index];
        Request.Actors.RemoveAll([](const TWeakObjectPtr<AActor>& Actor)
        {
            return !Actor.IsValid() || Actor->IsActorBeingDestroyed();
        });
        Request.Meshes.RemoveAll([](const TWeakObjectPtr<USkeletalMeshComponent>& Mesh)
        {
            return !Mesh.IsValid() || !IsValid(Mesh->GetOwner()) || Mesh->GetOwner()->IsActorBeingDestroyed();
        });
        const bool bLostTargets = Request.Type != EGASC_TimeDilation_Type::Global && Request.Actors.IsEmpty() && Request.Meshes.IsEmpty();
        const bool bExpired = Request.Duration > 0.0f && Now - Request.StartTime >= Request.Duration;
        if (bLostTargets || bExpired)
        {
            Ended.Emplace(Request.Handle, bExpired ? EGASC_TimeDilation_EndReason::Completed : EGASC_TimeDilation_EndReason::TargetsLost);
            Requests.RemoveAt(Index);
        }
    }
    ApplyWinners();
    // No references into Requests survive callbacks; listeners may submit or cancel requests.
    for (const auto& Event : Ended)
    {
        OnDilationEnded.Broadcast(Event.Key, Event.Value);
    }
}

void UGASC_TimeDilation_Subsystem::ApplyWinners()
{
    const double Now = GetWorld()->GetAudioTimeSeconds();
    const FGASC_TimeDilation_Request* GlobalWinner = nullptr;
    TMap<TWeakObjectPtr<AActor>, const FGASC_TimeDilation_Request*> ActorWinners;
    TMap<TWeakObjectPtr<USkeletalMeshComponent>, const FGASC_TimeDilation_Request*> MeshWinners;
    // Stable insertion order means >= chooses the newest equal-priority request.
    for (const FGASC_TimeDilation_Request& Request : Requests)
    {
        if (Request.Duration > 0.0f && Now - Request.StartTime >= Request.Duration)
        {
            continue;
        }
        if (Request.Type == EGASC_TimeDilation_Type::Global)
        {
            if (!GlobalWinner || Request.Priority >= GlobalWinner->Priority)
            {
                GlobalWinner = &Request;
            }
        }
        for (const auto& Actor : Request.Actors)
        {
            if (Actor.IsValid() && !Actor->IsActorBeingDestroyed())
            {
                auto& Winner = ActorWinners.FindOrAdd(Actor);
                if (!Winner || Request.Priority >= Winner->Priority) { Winner = &Request; }
            }
        }
        for (const auto& Mesh : Request.Meshes)
        {
            if (Mesh.IsValid() && IsValid(Mesh->GetOwner()) && !Mesh->GetOwner()->IsActorBeingDestroyed())
            {
                auto& Winner = MeshWinners.FindOrAdd(Mesh);
                if (!Winner || Request.Priority >= Winner->Priority) { Winner = &Request; }
            }
        }
    }
    if (GlobalWinner)
    {
        if (!GlobalBaseline.IsSet()) { GlobalBaseline = UGameplayStatics::GetGlobalTimeDilation(GetWorld()); }
        // Respect world limits without producing a warning every frame for a zero-valued curve.
        GetWorld()->GetWorldSettings()->SetTimeDilation(GlobalWinner->Evaluate(Now));
    }
    else if (GlobalBaseline.IsSet())
    {
        GetWorld()->GetWorldSettings()->SetTimeDilation(GlobalBaseline.GetValue());
        GlobalBaseline.Reset();
    }
    for (auto It = ActorBaselines.CreateIterator(); It; ++It)
    {
        if (!ActorWinners.Contains(It.Key()))
        {
            if (It.Key().IsValid()) { It.Key()->CustomTimeDilation = It.Value(); }
            It.RemoveCurrent();
        }
    }
    for (const auto& Entry : ActorWinners)
    {
        if (!ActorBaselines.Contains(Entry.Key)) { ActorBaselines.Add(Entry.Key, Entry.Key->CustomTimeDilation); }
        Entry.Key->CustomTimeDilation = Entry.Value->Evaluate(Now);
    }
    for (auto It = MeshBaselines.CreateIterator(); It; ++It)
    {
        if (!MeshWinners.Contains(It.Key()))
        {
            if (It.Key().IsValid()) { It.Key()->GlobalAnimRateScale = It.Value(); }
            It.RemoveCurrent();
        }
    }
    for (const auto& Entry : MeshWinners)
    {
        if (!MeshBaselines.Contains(Entry.Key)) { MeshBaselines.Add(Entry.Key, Entry.Key->GlobalAnimRateScale); }
        Entry.Key->GlobalAnimRateScale = Entry.Value->Evaluate(Now);
    }
}

bool UGASC_TimeDilation_Subsystem::IsDilationActive(FGuid Handle) const
{
    return Requests.ContainsByPredicate([Handle](const FGASC_TimeDilation_Request& Request) { return Request.Handle == Handle; });
}

bool UGASC_TimeDilation_Subsystem::CancelDilation(FGuid Handle)
{
    const int32 Index = Requests.IndexOfByPredicate([Handle](const FGASC_TimeDilation_Request& Request) { return Request.Handle == Handle; });
    if (Index == INDEX_NONE) { return false; }
    Requests.RemoveAt(Index);
    ApplyWinners();
    OnDilationEnded.Broadcast(Handle, EGASC_TimeDilation_EndReason::Cancelled);
    return true;
}

void UGASC_TimeDilation_Subsystem::CancelMatching(TOptional<EGASC_TimeDilation_Type> Type)
{
    TArray<FGuid> Cancelled;
    for (int32 Index = Requests.Num() - 1; Index >= 0; --Index)
    {
        if (!Type.IsSet() || Requests[Index].Type == Type.GetValue())
        {
            Cancelled.Add(Requests[Index].Handle);
            Requests.RemoveAt(Index);
        }
    }
    ApplyWinners();
    for (FGuid Handle : Cancelled) { OnDilationEnded.Broadcast(Handle, EGASC_TimeDilation_EndReason::Cancelled); }
}

void UGASC_TimeDilation_Subsystem::CancelAllDilations()
{
    CancelMatching(TOptional<EGASC_TimeDilation_Type>());
}

void UGASC_TimeDilation_Subsystem::CancelDilationsOfType(EGASC_TimeDilation_Type Type)
{
    CancelMatching(Type);
}

void UGASC_TimeDilation_Subsystem::Deinitialize()
{
    bShuttingDown = true;
    Requests.Reset();
    ApplyWinners();
    OnDilationEnded.Clear();
    Super::Deinitialize();
}

#if !UE_BUILD_SHIPPING
void UGASC_TimeDilation_Subsystem::GetDebugEntries(EGASC_TimeDilation_Type Type, TArray<FGASC_TimeDilation_DebugEntry>& OutEntries) const
{
    OutEntries.Reset();
    const double Now = GetWorld()->GetAudioTimeSeconds();
    for (const FGASC_TimeDilation_Request& Request : Requests)
    {
        if (Request.Type != Type) { continue; }
        const auto AddEntry = [&](AActor* Actor, USkeletalMeshComponent* Mesh)
        {
            const FGASC_TimeDilation_Request* Winner = nullptr;
            for (const FGASC_TimeDilation_Request& Candidate : Requests)
            {
                if (Candidate.Type != Type || (Candidate.Duration > 0.0f && Now - Candidate.StartTime >= Candidate.Duration)) { continue; }
                const bool bMatches = Type == EGASC_TimeDilation_Type::Global
                    || (Type == EGASC_TimeDilation_Type::Local && Candidate.Actors.Contains(Actor))
                    || (Type == EGASC_TimeDilation_Type::Animation && Candidate.Meshes.Contains(Mesh));
                if (bMatches && (!Winner || Candidate.Priority >= Winner->Priority)) { Winner = &Candidate; }
            }
            FGASC_TimeDilation_DebugEntry& Entry = OutEntries.AddDefaulted_GetRef();
            Entry.Handle = Request.Handle;
            Entry.Type = Type;
            Entry.TargetName = Actor ? Actor->GetActorNameOrLabel() : TEXT("Entire World");
            Entry.TargetPath = Actor ? Actor->GetPathName() : GetWorld()->GetPathName();
            if (Mesh) { Entry.TargetName += TEXT(" / ") + Mesh->GetName(); Entry.TargetPath = Mesh->GetPathName(); }
            Entry.Source = Request.DebugSource;
            Entry.Callstack = Request.DebugCallstack;
            Entry.Profile = Request.Profile == EGASC_TimeDilation_Profile::Curve ? GetNameSafe(Request.Curve)
                : Request.Profile == EGASC_TimeDilation_Profile::Blend ? StaticEnum<EAlphaBlendOption>()->GetNameStringByValue(static_cast<int64>(Request.BlendOption))
                : TEXT("Constant");
            Entry.Priority = StaticEnum<EGASC_TimeDilation_Priority>()->GetNameStringByValue(static_cast<int64>(Request.Priority));
            Entry.Elapsed = static_cast<float>(FMath::Max(0.0, Now - Request.StartTime));
            Entry.Duration = Request.Duration;
            Entry.Evaluated = Request.Evaluate(Now);
            Entry.Applied = Mesh ? Mesh->GlobalAnimRateScale : Actor ? Actor->CustomTimeDilation : UGameplayStatics::GetGlobalTimeDilation(GetWorld());
            Entry.bWinning = Winner == &Request;
            constexpr int32 SampleCount = 128;
            Entry.Samples.Reserve(SampleCount);
            for (int32 Sample = 0; Sample < SampleCount; ++Sample)
            {
                Entry.Samples.Add(Request.Evaluate(Request.StartTime + (Request.Duration > 0.0f ? Request.Duration : 1.0f) * Sample / (SampleCount - 1)));
            }
        };
        if (Type == EGASC_TimeDilation_Type::Global) { AddEntry(nullptr, nullptr); }
        for (const auto& Actor : Request.Actors) { if (Actor.IsValid()) { AddEntry(Actor.Get(), nullptr); } }
        for (const auto& Mesh : Request.Meshes) { if (Mesh.IsValid()) { AddEntry(Mesh->GetOwner(), Mesh.Get()); } }
    }
}
#endif
