#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Game/Systems/WeaponTrails/GASC_WeaponTrailSubsystem.h"
#include "Game/Systems/WeaponTrails/GASC_WeaponTrailStatics.h"
#include "Game/Systems/WeaponTrails/AnimNotifyState/GASC_WeaponTrail_AnimNotifyState.h"
#include "Animation/AnimMontage.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCWeaponTrailOverrideTest, "GASCourse.WeaponTrails.ActorOverrides",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCWeaponTrailOverrideTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    auto* Subsystem = World->GetSubsystem<UGASC_WeaponTrailSubsystem>();
    if (!TestNotNull(TEXT("World creates trail subsystem"), Subsystem)) { return false; }
    AActor* A = World->SpawnActor<AActor>();
    AActor* B = World->SpawnActor<AActor>();
    auto* MeshA = NewObject<USkeletalMeshComponent>(A);
    auto* MeshB = NewObject<USkeletalMeshComponent>(B);
    A->AddInstanceComponent(MeshA);
    B->AddInstanceComponent(MeshB);
    auto* DefaultA = NewObject<UGASC_WeaponTrails_DataAsset>();
    auto* DefaultB = NewObject<UGASC_WeaponTrails_DataAsset>();
    auto* Override = NewObject<UGASC_WeaponTrails_DataAsset>();
    Override->WeaponTrailNiagaraSystem = NewObject<UNiagaraSystem>();
    auto* NotifyA = NewObject<UGASC_WeaponTrail_AnimNotifyState>();
    auto* NotifyB = NewObject<UGASC_WeaponTrail_AnimNotifyState>();
    NotifyA->WeaponTrailData = DefaultA;
    NotifyB->WeaponTrailData = DefaultB;
    NotifyB->WeaponIndex = 1;
    auto* Montage = NewObject<UAnimMontage>();
    FAnimNotifyEvent EventA, EventB;
    EventA.NotifyStateClass = NotifyA;
    EventB.NotifyStateClass = NotifyB;
    FAnimNotifyEventReference RefA(&EventA, Montage), RefB(&EventB, Montage), RefConcurrent(&EventA, Montage);
    RefA.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(1);
    RefB.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(1);
    RefConcurrent.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(2);
    NotifyA->NotifyBegin(MeshA, Montage, 1.0f, RefA);
    NotifyB->NotifyBegin(MeshA, Montage, 1.0f, RefB);
    NotifyA->NotifyBegin(MeshB, Montage, 1.0f, RefA);
    TestEqual(TEXT("Each actor and notify has its own execution"), Subsystem->ActiveTrails.Num(), 3);
    TestTrue(TEXT("First notify uses its own default"), Subsystem->ActiveTrails[0].AppliedData == DefaultA);
    TestTrue(TEXT("Second notify uses a different default"), Subsystem->ActiveTrails[1].AppliedData == DefaultB);
    TestTrue(TEXT("Static API sets actor override"), UGASC_WeaponTrailStatics::SetWeaponTrailOverride(A, Override));
    TestTrue(TEXT("Override updates active first weapon"), Subsystem->ActiveTrails[0].AppliedData == Override);
    TestTrue(TEXT("Override updates active second weapon"), Subsystem->ActiveTrails[1].AppliedData == Override);
    TestTrue(TEXT("Another actor sharing the notify stays independent"), Subsystem->ActiveTrails[2].AppliedData == DefaultA);
    TestTrue(TEXT("Notify asset default is not mutated"), NotifyA->WeaponTrailData == DefaultA);
    TestFalse(TEXT("Invalid replacement rejected"), UGASC_WeaponTrailStatics::SetWeaponTrailOverride(A, nullptr));
    TestTrue(TEXT("Rejected replacement preserves current override"), UGASC_WeaponTrailStatics::GetWeaponTrailOverride(A) == Override);
    NotifyA->NotifyBegin(MeshA, Montage, 1.0f, RefConcurrent);
    TestEqual(TEXT("Concurrent montage execution is separate"), Subsystem->ActiveTrails.Num(), 4);
    TestTrue(TEXT("New montage execution inherits actor override"), Subsystem->ActiveTrails.Last().AppliedData == Override);
    // UAnimInstance copies queued notify events into its active-state array.
    // Tick and End therefore receive different addresses from Begin.
    FAnimNotifyEvent TickEventA = EventA;
    FAnimNotifyEventReference TickRefA(&TickEventA, Montage);
    TickRefA.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(1);
    const int32 TickIndex = Subsystem->FindNotify(MeshA, NotifyA, TickRefA);
    TestTrue(TEXT("Copied tick event finds original execution"), TickIndex != INDEX_NONE);
    if (TickIndex != INDEX_NONE)
    {
        Subsystem->ActiveTrails[TickIndex].TimeRatio = -1.0f;
        NotifyA->NotifyTick(MeshA, Montage, 0.016f, TickRefA);
        TestTrue(TEXT("Copied tick updates original execution"), Subsystem->ActiveTrails[TickIndex].TimeRatio >= 0.0f);
    }
    FAnimNotifyEvent EndEventA = TickEventA;
    FAnimNotifyEventReference EndRefA(&EndEventA, Montage);
    EndRefA.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(1);
    auto* ImmediateEffect = NewObject<UNiagaraComponent>(A);
    if (TickIndex != INDEX_NONE)
    {
        Subsystem->ActiveTrails[TickIndex].Component = ImmediateEffect;
        Subsystem->ActiveTrails[TickIndex].bDestroyAtEnd = true;
    }
    NotifyA->NotifyEnd(MeshA, Montage, EndRefA);
    TestEqual(TEXT("End only removes matching montage execution"), Subsystem->ActiveTrails.Num(), 3);
    TestTrue(TEXT("Copied end destroys effect when destroy-at-end is enabled"), ImmediateEffect->IsBeingDestroyed());
    NotifyA->NotifyEnd(MeshA, Montage, EndRefA);
    TestEqual(TEXT("Repeated copied end leaves other executions intact"), Subsystem->ActiveTrails.Num(), 3);
    TestTrue(TEXT("Ending notify preserves actor override"), Subsystem->GetWeaponTrailOverride(A) == Override);
    TestTrue(TEXT("Static clear removes actor override"), UGASC_WeaponTrailStatics::ClearWeaponTrailOverride(A));
    TestTrue(TEXT("Clear restores second notify default"), Subsystem->ActiveTrails[0].AppliedData == DefaultB);
    TestTrue(TEXT("Clear restores concurrent notify default"), Subsystem->ActiveTrails.Last().AppliedData == DefaultA);
    TestNull(TEXT("Getter reports no override after clear"), UGASC_WeaponTrailStatics::GetWeaponTrailOverride(A));
    TestFalse(TEXT("Repeated clear is harmless"), Subsystem->ClearWeaponTrailOverride(A));
    FAnimNotifyEvent ConcurrentEndEvent = EventA;
    FAnimNotifyEventReference ConcurrentEndRef(&ConcurrentEndEvent, Montage);
    ConcurrentEndRef.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(2);
    auto* FadingEffect = NewObject<UNiagaraComponent>(A);
    const int32 ConcurrentIndex = Subsystem->FindNotify(MeshA, NotifyA, ConcurrentEndRef);
    if (ConcurrentIndex != INDEX_NONE) { Subsystem->ActiveTrails[ConcurrentIndex].Component = FadingEffect; }
    NotifyA->NotifyEnd(MeshA, Montage, ConcurrentEndRef);
    TestTrue(TEXT("Copied end hands non-immediate effect to fade cleanup"), Subsystem->FadingTrails.Contains(FadingEffect));
    TestNull(TEXT("Ended execution no longer exposes an active effect"), Subsystem->GetActiveEffect(MeshA, NotifyA));
    NotifyB->NotifyEnd(MeshA, Montage, RefB);
    TestEqual(TEXT("Other actor survives all first actor notify ends"), Subsystem->ActiveTrails.Num(), 1);
    UGASC_WeaponTrailStatics::SetWeaponTrailOverride(B, Override);
    B->Destroy();
    Subsystem->Tick(0.0f);
    TestTrue(TEXT("Destroyed actor executions are cleaned up"), Subsystem->ActiveTrails.IsEmpty());
    TestTrue(TEXT("Destroyed actor override is cleaned up"), Subsystem->Overrides.IsEmpty());
    TestFalse(TEXT("Null actor rejected"), UGASC_WeaponTrailStatics::SetWeaponTrailOverride(nullptr, Override));
    return true;
}
#endif
