#include "Game/Systems/Subsystems/TimeDilation/AnimNotify/GASC_TimeWarp_NotifyState.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimNotifyEndDataContext.h"
#include "Components/SkeletalMeshComponent.h"

namespace TimeWarp
{
struct FEventKey
{
    bool bHasEvent;
    float TriggerTime;
    float Duration;
    int32 TrackIndex;
    explicit FEventKey(const FAnimNotifyEvent* Event = nullptr)
        : bHasEvent(Event != nullptr), TriggerTime(Event ? Event->GetTriggerTime() : 0.f),
          Duration(Event ? Event->GetDuration() : 0.f), TrackIndex(Event ? Event->TrackIndex : INDEX_NONE) {}
    bool operator==(const FEventKey& Other) const
    {
        return bHasEvent == Other.bHasEvent && TriggerTime == Other.TriggerTime && Duration == Other.Duration && TrackIndex == Other.TrackIndex;
    }
};
struct FLayer
{
    TWeakObjectPtr<UGASC_TimeWarp_NotifyState> Notify;
    TWeakObjectPtr<USkeletalMeshComponent> Mesh;
    FEventKey Event; // Engine notify records are copied between begin, tick and end; pointer identity is unstable.
    float StartTime = 0.f;
    float Duration = 0.f;
    float PlayRate = 1.f;
};
struct FPlayback
{
    TWeakObjectPtr<UAnimInstance> Owner;
    int32 InstanceId = INDEX_NONE;
    float OriginalRate = 1.f;
    TArray<FLayer> Layers;
    FAnimMontageInstance* Resolve() const
    {
        return Owner.IsValid() ? Owner->GetMontageInstanceForID(InstanceId) : nullptr;
    }
};
// Notify assets are shared across characters. Keep a single baseline per actual playback instance,
// shared across different notify objects; all references are weak and access is on the game thread.
TArray<FPlayback> Playbacks;

void UnbindIfUnused(UAnimInstance* Owner, UGASC_TimeWarp_NotifyState* Notify)
{
    if (!Owner || !Notify) return;
    for (const FPlayback& Playback : Playbacks)
        if (Playback.Owner == Owner && Playback.Layers.ContainsByPredicate([&](const FLayer& Layer) { return Layer.Notify == Notify; }))
            return;
    Owner->OnMontageBlendingOut.RemoveDynamic(Notify, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut);
    Owner->OnMontageEnded.RemoveDynamic(Notify, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut);
}

template<typename PredicateType>
void RemoveLayers(int32 PlaybackIndex, PredicateType Predicate)
{
    FPlayback& Playback = Playbacks[PlaybackIndex];
    TArray<FLayer> Removed;
    for (int32 LayerIndex = Playback.Layers.Num() - 1; LayerIndex >= 0; --LayerIndex)
        if (Predicate(Playback.Layers[LayerIndex]))
        {
            Removed.Add(Playback.Layers[LayerIndex]);
            Playback.Layers.RemoveAt(LayerIndex);
        }
    if (Removed.IsEmpty()) return;
    // Asset-level Montage_SetPlayRate only finds an active instance, and can accidentally target
    // a newly restarted copy. Restore by ID even when this instance is paused or blending out.
    if (FAnimMontageInstance* Instance = Playback.Resolve())
        Instance->SetPlayRate(Playback.Layers.IsEmpty() ? Playback.OriginalRate : Playback.Layers.Last().PlayRate);
    UAnimInstance* Owner = Playback.Owner.Get();
    if (Playback.Layers.IsEmpty()) Playbacks.RemoveAt(PlaybackIndex);
    for (const FLayer& Layer : Removed) UnbindIfUnused(Owner, Layer.Notify.Get());
}

void Prune()
{
    for (int32 PlaybackIndex = Playbacks.Num() - 1; PlaybackIndex >= 0; --PlaybackIndex)
    {
        const FPlayback& Playback = Playbacks[PlaybackIndex];
        const FAnimMontageInstance* Instance = Playback.Resolve();
        const bool bRetired = !Instance || !Instance->IsActive();
        UAnimInstance* Owner = Playback.Owner.Get();
        RemoveLayers(PlaybackIndex, [&](const FLayer& Layer) {
            return bRetired || !Layer.Notify.IsValid() || !Layer.Mesh.IsValid() || Layer.Mesh->GetAnimInstance() != Owner;
        });
    }
}

bool FindLayer(UGASC_TimeWarp_NotifyState* Notify, USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
               const FAnimNotifyEventReference& Reference, int32& PlaybackIndex, int32& LayerIndex)
{
    const auto* Context = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    for (PlaybackIndex = 0; PlaybackIndex < Playbacks.Num(); ++PlaybackIndex)
    {
        const FPlayback& Playback = Playbacks[PlaybackIndex];
        if (Context && Playback.InstanceId != Context->MontageInstanceID) continue;
        const FAnimMontageInstance* Instance = Playback.Resolve();
        if (!Instance || Instance->Montage != Animation) continue;
        LayerIndex = Playback.Layers.IndexOfByPredicate([&](const FLayer& Layer) {
            return Layer.Notify == Notify && Layer.Mesh == Mesh && Layer.Event == FEventKey(Reference.GetNotify());
        });
        if (LayerIndex != INDEX_NONE) return true;
    }
    return false;
}

void Evaluate(int32 PlaybackIndex, int32 LayerIndex)
{
    FPlayback& Playback = Playbacks[PlaybackIndex];
    FLayer& Layer = Playback.Layers[LayerIndex];
    FAnimMontageInstance* Instance = Playback.Resolve();
    const FRichCurve* Curve = Layer.Notify->TimeWarpCurve.GetRichCurveConst();
    float MinimumTime = 0.f, MaximumTime = 0.f;
    float Rate = 0.f;
    if (Curve && Curve->GetNumKeys() > 0 && Instance)
    {
        Curve->GetTimeRange(MinimumTime, MaximumTime);
        const float Progress = FMath::Clamp((Instance->GetPosition() - Layer.StartTime) / Layer.Duration, 0.f, 1.f);
        Rate = Curve->Eval(FMath::Lerp(MinimumTime, MaximumTime, Progress));
    }
    if (!FMath::IsFinite(Rate) || Rate <= 0.f)
    {
        UE_LOG(LogTemp, Warning, TEXT("TimeWarp released: curve must contain finite positive play rates (%s)."), *GetPathNameSafe(Layer.Notify.Get()));
        const auto Notify = Layer.Notify;
        const auto Event = Layer.Event;
        RemoveLayers(PlaybackIndex, [&](const FLayer& Candidate) { return Candidate.Notify == Notify && Candidate.Event == Event; });
        return;
    }
    Layer.PlayRate = Rate;
    // Updating an older layer must not overwrite the newest overlapping warp. Its current value
    // is retained so ending the newer layer immediately reveals the correct preceding rate.
    if (LayerIndex == Playback.Layers.Num() - 1) Instance->SetPlayRate(Rate);
}

FAnimNotifyEventReference BranchReference(const FBranchingPointNotifyPayload& Payload)
{
    FAnimNotifyEventReference Reference(Payload.NotifyEvent, Payload.SequenceAsset);
    Reference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Payload.MontageInstanceID);
    if (Payload.bReachedEnd) Reference.AddContextData<UE::Anim::FAnimNotifyEndDataContext>(true);
    return Reference;
}
}

UGASC_TimeWarp_NotifyState::UGASC_TimeWarp_NotifyState()
{
    TimeWarpCurve.EditorCurveData.AddKey(0.f, 1.f);
    TimeWarpCurve.EditorCurveData.AddKey(1.f, 1.f);
#if WITH_EDITORONLY_DATA
    NotifyColor = FColor::Red;
#endif
}

void UGASC_TimeWarp_NotifyState::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
    TimeWarp::Prune();
    UAnimInstance* Owner = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
    auto* Montage = Cast<UAnimMontage>(Animation);
    if (!Owner || !Montage || !FMath::IsFinite(TotalDuration) || TotalDuration <= UE_SMALL_NUMBER) return;
    const auto* Context = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    FAnimMontageInstance* Instance = Context ? Owner->GetMontageInstanceForID(Context->MontageInstanceID) : Owner->GetActiveInstanceForMontage(Montage);
    if (!Instance || Instance->Montage != Montage || !Instance->IsActive()) return;
    int32 PlaybackIndex = TimeWarp::Playbacks.IndexOfByPredicate([&](const TimeWarp::FPlayback& Playback) {
        return Playback.Owner == Owner && Playback.InstanceId == Instance->GetInstanceID();
    });
    if (PlaybackIndex == INDEX_NONE)
    {
        PlaybackIndex = TimeWarp::Playbacks.AddDefaulted();
        auto& Playback = TimeWarp::Playbacks[PlaybackIndex];
        Playback.Owner = Owner;
        Playback.InstanceId = Instance->GetInstanceID();
        Playback.OriginalRate = Instance->GetPlayRate();
    }
    auto& Playback = TimeWarp::Playbacks[PlaybackIndex];
    if (Playback.Layers.ContainsByPredicate([&](const TimeWarp::FLayer& Layer) { return Layer.Notify == this && Layer.Event == TimeWarp::FEventKey(EventReference.GetNotify()); })) return;
    TimeWarp::FLayer Layer;
    Layer.Notify = this;
    Layer.Mesh = MeshComp;
    Layer.Event = TimeWarp::FEventKey(EventReference.GetNotify());
    Layer.StartTime = Layer.Event.bHasEvent ? Layer.Event.TriggerTime : Instance->GetPosition();
    Layer.Duration = TotalDuration;
    Playback.Layers.Add(Layer);
    Owner->OnMontageBlendingOut.AddUniqueDynamic(this, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut);
    Owner->OnMontageEnded.AddUniqueDynamic(this, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut);
    TimeWarp::Evaluate(PlaybackIndex, Playback.Layers.Num() - 1);
}

void UGASC_TimeWarp_NotifyState::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
    TimeWarp::Prune();
    int32 PlaybackIndex = INDEX_NONE, LayerIndex = INDEX_NONE;
    if (TimeWarp::FindLayer(this, MeshComp, Animation, EventReference, PlaybackIndex, LayerIndex))
        TimeWarp::Evaluate(PlaybackIndex, LayerIndex);
}

void UGASC_TimeWarp_NotifyState::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    // Restore before forwarding Blueprint end callbacks so they observe the cleaned-up rate.
    TimeWarp::Prune();
    int32 PlaybackIndex = INDEX_NONE, LayerIndex = INDEX_NONE;
    if (TimeWarp::FindLayer(this, MeshComp, Animation, EventReference, PlaybackIndex, LayerIndex))
        TimeWarp::RemoveLayers(PlaybackIndex, [&](const TimeWarp::FLayer& Layer) {
            return Layer.Notify == this && Layer.Mesh == MeshComp && Layer.Event == TimeWarp::FEventKey(EventReference.GetNotify());
        });
    Super::NotifyEnd(MeshComp, Animation, EventReference);
}

void UGASC_TimeWarp_NotifyState::OnMontageBlendingOut(UAnimMontage*, bool)
{
    // This multicast has no sender/instance ID. Pruning only retired instances prevents a shared
    // notify asset's callback from resetting a different character or a restarted active montage.
    TimeWarp::Prune();
}
void UGASC_TimeWarp_NotifyState::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    NotifyBegin(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.NotifyEvent ? Payload.NotifyEvent->GetDuration() : 0.f, TimeWarp::BranchReference(Payload));
}
void UGASC_TimeWarp_NotifyState::BranchingPointNotifyTick(FBranchingPointNotifyPayload& Payload, float FrameDeltaTime)
{
    NotifyTick(Payload.SkelMeshComponent, Payload.SequenceAsset, FrameDeltaTime, TimeWarp::BranchReference(Payload));
}
void UGASC_TimeWarp_NotifyState::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    NotifyEnd(Payload.SkelMeshComponent, Payload.SequenceAsset, TimeWarp::BranchReference(Payload));
}
void UGASC_TimeWarp_NotifyState::BeginDestroy()
{
    for (int32 PlaybackIndex = TimeWarp::Playbacks.Num() - 1; PlaybackIndex >= 0; --PlaybackIndex)
        TimeWarp::RemoveLayers(PlaybackIndex, [&](const TimeWarp::FLayer& Layer) { return Layer.Notify.HasSameIndexAndSerialNumber(TWeakObjectPtr<UGASC_TimeWarp_NotifyState>(this)); });
    Super::BeginDestroy();
}
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Curves/CurveFloat.h"
namespace TimeWarpTests
{
struct FPlaybackFixture
{
    USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>();
    UAnimInstance* Owner = NewObject<UAnimInstance>(Mesh);
    FAnimMontageInstance Instance;
    explicit FPlaybackFixture(UAnimMontage* Montage, float OriginalRate) : Instance(Owner)
    {
        Mesh->AnimScriptInstance = Owner;
        Instance.Initialize(Montage);
        Instance.SetDesiredWeight(1.f);
        Instance.SetPlaying(true);
        Instance.SetPlayRate(OriginalRate);
        Owner->MontageInstances.Add(&Instance);
    }
    ~FPlaybackFixture()
    {
        Instance.SetDesiredWeight(0.f);
        TimeWarp::Prune();
        Owner->MontageInstances.Remove(&Instance);
    }
    FAnimNotifyEventReference Reference(FAnimNotifyEvent& Event) const
    {
        FAnimNotifyEventReference Result(&Event, Instance.Montage);
        Result.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Instance.GetInstanceID());
        return Result;
    }
};
UGASC_TimeWarp_NotifyState* Warp(float Rate)
{
    auto* Notify = NewObject<UGASC_TimeWarp_NotifyState>();
    Notify->TimeWarpCurve.EditorCurveData.Reset();
    Notify->TimeWarpCurve.EditorCurveData.AddKey(0.f, Rate);
    Notify->TimeWarpCurve.EditorCurveData.AddKey(1.f, Rate);
    return Notify;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTimeWarpResetTest, "DeckKnight.Animation.TimeWarp.ResetAndIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTimeWarpResetTest::RunTest(const FString&)
{
    auto* Montage = NewObject<UAnimMontage>();
    auto* Notify = TimeWarpTests::Warp(.25f);
    FAnimNotifyEvent Event;
    Event.NotifyStateClass = Notify;
    Event.SetDuration(1.f);
    TimeWarpTests::FPlaybackFixture First(Montage, 1.5f), Second(Montage, .8f);
    const auto FirstReference = First.Reference(Event);
    const auto SecondReference = Second.Reference(Event);
    Notify->NotifyBegin(First.Mesh, Montage, 1.f, FirstReference);
    Notify->NotifyBegin(First.Mesh, Montage, 1.f, FirstReference);
    Notify->NotifyBegin(Second.Mesh, Montage, 1.f, SecondReference);
    TestEqual(TEXT("Begin immediately applies the curve"), First.Instance.GetPlayRate(), .25f);
    First.Instance.SetDesiredWeight(0.f);
    First.Owner->OnMontageBlendingOut.Broadcast(Montage, true);
    TestEqual(TEXT("Blending-out instance restored"), First.Instance.GetPlayRate(), 1.5f);
    TestEqual(TEXT("Other actor using same asset stays warped"), Second.Instance.GetPlayRate(), .25f);
    TestFalse(TEXT("Interrupted delegate removed"), First.Owner->OnMontageBlendingOut.IsAlreadyBound(Notify, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut));
    Second.Instance.SetPlaying(false);
    FAnimNotifyEvent CopiedEvent = Event;
    Notify->NotifyEnd(Second.Mesh, Montage, Second.Reference(CopiedEvent));
    TestEqual(TEXT("Paused instance restores nondefault baseline"), Second.Instance.GetPlayRate(), .8f);
    TestFalse(TEXT("End delegate also removed"), Second.Owner->OnMontageEnded.IsAlreadyBound(Notify, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut));

    FAnimMontageInstance Restart(First.Owner);
    Restart.Initialize(Montage);
    Restart.SetDesiredWeight(1.f);
    Restart.SetPlaying(true);
    Restart.SetPlayRate(1.75f);
    First.Owner->MontageInstances.Add(&Restart);
    FAnimNotifyEventReference RestartReference(&Event, Montage);
    RestartReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Restart.GetInstanceID());
    Notify->NotifyBegin(First.Mesh, Montage, 1.f, RestartReference);
    Notify->NotifyEnd(First.Mesh, Montage, FirstReference);
    TestEqual(TEXT("Late old end cannot reset restarted montage"), Restart.GetPlayRate(), .25f);
    Notify->NotifyEnd(First.Mesh, Montage, RestartReference);
    TestEqual(TEXT("Restart restores its own baseline"), Restart.GetPlayRate(), 1.75f);
    First.Owner->MontageInstances.Remove(&Restart);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTimeWarpOverlapTest, "DeckKnight.Animation.TimeWarp.CurvesAndOverlap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTimeWarpOverlapTest::RunTest(const FString&)
{
    auto* Montage = NewObject<UAnimMontage>();
    TimeWarpTests::FPlaybackFixture Playback(Montage, 1.3f);
    FAnimNotifyEvent OlderEvent, NewerEvent;
    auto* Older = TimeWarpTests::Warp(.2f);
    auto* Newer = TimeWarpTests::Warp(.6f);
    OlderEvent.NotifyStateClass = Older;
    NewerEvent.NotifyStateClass = Newer;
    OlderEvent.SetDuration(1.f);
    NewerEvent.SetDuration(1.f);
    const auto OlderReference = Playback.Reference(OlderEvent);
    const auto NewerReference = Playback.Reference(NewerEvent);
    Older->NotifyBegin(Playback.Mesh, Montage, 1.f, OlderReference);
    Newer->NotifyBegin(Playback.Mesh, Montage, 1.f, NewerReference);
    Older->NotifyTick(Playback.Mesh, Montage, .1f, OlderReference);
    TestEqual(TEXT("Older tick cannot win over newer warp"), Playback.Instance.GetPlayRate(), .6f);
    Older->NotifyEnd(Playback.Mesh, Montage, OlderReference);
    TestEqual(TEXT("Out-of-order end retains newer warp"), Playback.Instance.GetPlayRate(), .6f);
    Newer->NotifyEnd(Playback.Mesh, Montage, NewerReference);
    TestEqual(TEXT("Final end restores original not warped baseline"), Playback.Instance.GetPlayRate(), 1.3f);
    Older->NotifyBegin(Playback.Mesh, Montage, 1.f, OlderReference);
    Newer->NotifyBegin(Playback.Mesh, Montage, 1.f, NewerReference);
    Newer->NotifyEnd(Playback.Mesh, Montage, NewerReference);
    TestEqual(TEXT("Nested end reveals older warp"), Playback.Instance.GetPlayRate(), .2f);
    Older->NotifyEnd(Playback.Mesh, Montage, OlderReference);

    auto* ExternalCurve = NewObject<UCurveFloat>();
    ExternalCurve->FloatCurve.AddKey(5.f, .4f);
    ExternalCurve->FloatCurve.AddKey(9.f, .8f);
    Older->TimeWarpCurve.EditorCurveData.Reset();
    Older->TimeWarpCurve.ExternalCurve = ExternalCurve;
    Older->NotifyBegin(Playback.Mesh, Montage, 1.f, OlderReference);
    Playback.Instance.SetPosition(.5f);
    Older->NotifyTick(Playback.Mesh, Montage, .1f, OlderReference);
    TestTrue(TEXT("External curve maps its nonzero time range"), FMath::IsNearlyEqual(Playback.Instance.GetPlayRate(), .6f));
    ExternalCurve->FloatCurve.Reset();
    AddExpectedError(TEXT("TimeWarp released: curve must contain finite positive play rates"), EAutomationExpectedErrorFlags::Contains, 2);
    Older->NotifyTick(Playback.Mesh, Montage, .1f, OlderReference);
    TestEqual(TEXT("Invalidated curve restores rate immediately"), Playback.Instance.GetPlayRate(), 1.3f);
    TestFalse(TEXT("Invalidated curve unbinds"), Playback.Owner->OnMontageBlendingOut.IsAlreadyBound(Older, &UGASC_TimeWarp_NotifyState::OnMontageBlendingOut));
    ExternalCurve->FloatCurve.AddKey(0.f, 0.f);
    Older->NotifyBegin(Playback.Mesh, Montage, 1.f, OlderReference);
    TestEqual(TEXT("Zero rate cannot trap playback inside notify"), Playback.Instance.GetPlayRate(), 1.3f);

    NewerEvent.SetDuration(1.f);
    FBranchingPointNotifyPayload Payload(Playback.Mesh, Montage, &NewerEvent, Playback.Instance.GetInstanceID());
    Newer->BranchingPointNotifyBegin(Payload);
    TestEqual(TEXT("Branching point applies warp"), Playback.Instance.GetPlayRate(), .6f);
    Newer->BranchingPointNotifyEnd(Payload);
    TestEqual(TEXT("Branching point preserves identity for restoration"), Playback.Instance.GetPlayRate(), 1.3f);
    return true;
}
#endif
