#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "MontageRetimingAnimInstance.h"
#include "MontageRetimingData.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Misc/ScopeExit.h"
#include "Game/Systems/Subsystems/MeleeTrace/GASC_MeleeTrace_NotifyState.h"
#include "Game/Systems/Subsystems/MeleeTrace/GASC_MeleeTrace_Subsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASC_RetimedMeleeShapesTest, "GASCourse.MeleeTrace.RetimedMontageShapes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASC_RetimedMeleeShapesTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    auto* System = World->GetSubsystem<UGASC_MeleeTrace_Subsystem>();
    System->DebugOptions.bRecord = true;
    System->DebugOptions.bEnabled = false;
    auto* Settings = GetMutableDefault<UGASC_MeleeSubsystem_Settings>();
    const auto SavedChannels = Settings->CollisionObjectTypes;
    const bool SavedObstacles = Settings->bCheckObstacles;
    Settings->CollisionObjectTypes = { UEngineTypes::ConvertToObjectType(ECC_Pawn) };
    Settings->bCheckObstacles = false;
    ON_SCOPE_EXIT { Settings->CollisionObjectTypes = SavedChannels; Settings->bCheckObstacles = SavedObstacles; };

    auto* Attacker = World->SpawnActor<AActor>();
    auto* Weapon = NewObject<UStaticMeshComponent>(Attacker);
    Attacker->AddInstanceComponent(Weapon);
    Attacker->SetRootComponent(Weapon);
    auto* Asset = NewObject<UStaticMesh>(Weapon);
    auto* Start = NewObject<UStaticMeshSocket>(Asset); Start->SocketName = TEXT("Start"); Asset->AddSocket(Start);
    auto* End = NewObject<UStaticMeshSocket>(Asset); End->SocketName = TEXT("End"); End->RelativeLocation = FVector(100, 0, 0); Asset->AddSocket(End);
    Weapon->SetStaticMesh(Asset);
    auto* Target = World->SpawnActor<AActor>();
    auto* Body = NewObject<USphereComponent>(Target);
    Target->SetRootComponent(Body);
    Body->SetSphereRadius(4.f);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Body->SetCollisionObjectType(ECC_Pawn);
    Body->SetCollisionResponseToAllChannels(ECR_Overlap);
    Body->RegisterComponentWithWorld(World);
    Body->SetWorldLocation(FVector(0, 100, 0));

    auto* Skeleton = NewObject<USkeleton>();
    { FReferenceSkeletonModifier Bones(Skeleton); Bones.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity); }
    auto* Sequence = NewObject<UAnimSequence>();
    Sequence->SetSkeleton(Skeleton);
    Sequence->GetController().InitializeModel();
    Sequence->GetController().SetFrameRate(FFrameRate(30, 1), false);
    Sequence->GetController().SetNumberOfFrames(FFrameNumber(30), false);
    Sequence->WaitOnExistingCompression();

    for (const auto Shape : { EGASC_MeleeTrace_TraceShape::Sphere, EGASC_MeleeTrace_TraceShape::Box, EGASC_MeleeTrace_TraceShape::Capsule })
    for (const float Speed : { 0.5f, 2.f, 4.f })
    {
        const FString Case = FString::Printf(TEXT("Shape %d at %.1fx"), int32(Shape), Speed);
        auto* EmittingMesh = NewObject<USkeletalMeshComponent>(Attacker);
        Attacker->AddInstanceComponent(EmittingMesh);
        auto* Anim = NewObject<UMontageRetimingAnimInstance>(EmittingMesh);
        EmittingMesh->AnimScriptInstance = Anim;
        Anim->CurrentSkeleton = Skeleton;
        auto* Montage = NewObject<UAnimMontage>();
        Montage->SetSkeleton(Skeleton);
        Montage->SlotAnimTracks.Reset();
        FAnimSegment Segment; Segment.SetAnimReference(Sequence); Segment.AnimEndTime = 1;
        Montage->AddSlot(TEXT("DefaultSlot")).AnimTrack.AnimSegments.Add(Segment);
        static_cast<UAnimCompositeBase*>(Montage)->SetCompositeLength(1);
        Montage->CompositeSections.Reset();
        Montage->AddAnimCompositeSection(TEXT("Attack"), 0);
        Montage->bEnableAutoBlendOut = false;
        auto* Retiming = NewObject<UMontageRetimingSettings>(Montage); Retiming->bEnabled = true; Montage->AddMetaData(Retiming);
        auto* Section = NewObject<UMontageRetimingSection>(Montage);
        Section->Identity = FGuid::NewGuid(); Section->bOverride = true; Section->TargetSeconds = 1.0 / Speed;
        Montage->CompositeSections[0].MetaData.Add(Section);
        auto* Notify = NewObject<UGASC_MeleeTrace_NotifyState>(Montage);
        Notify->HitPolicy = EGASC_MeleeHitPolicy::OncePerTarget;
        FGASC_MeleeTrace_TraceShapeData Row;
        Row.TraceShape = Shape; Row.SphereRadius = 5; Row.BoxExtent = FVector(5); Row.CapsuleRadius = 5; Row.CapsuleHeight = 10;
        Row.TraceObject = EGASC_MeleeTrace_TraceObject::CharacterMesh;
        Row.MeshComponentNameOrTag = Weapon->GetFName(); Row.StartSocket = TEXT("Start"); Row.EndSocket = TEXT("End");
        Notify->InlineShapes.Add(Row);
        auto& Event = Montage->Notifies.AddDefaulted_GetRef();
        Event.NotifyStateClass = Notify; Event.TriggerWeightThreshold = 0; Event.Link(Montage, 0.2f); Event.SetDuration(0.6f);
        Anim->Montage_Play(Montage, 1, EMontagePlayReturnType::MontageLength, 0, false);
        auto* MI = Anim->GetActiveInstanceForMontage(Montage);
        if (!TestNotNull(Case + TEXT(" montage plays"), MI)) return false;
        MI->UpdateWeight(1);
        System->ClearDebugHistory();
        Weapon->SetWorldRotation(FRotator::ZeroRotator);
        bool bOpened = false;
        // 10 Hz deliberately stresses the sweep between animated socket poses.
        constexpr float Delta = 0.1f;
        for (int32 Step = 0; Step < FMath::CeilToInt(1.f / Speed / Delta) + 3; ++Step)
        {
            Anim->NotifyQueue.AnimNotifies.Reset();
            Anim->NotifyQueue.UnfilteredMontageAnimNotifies.Reset();
            Anim->Montage_Advance(Delta);
            // A deterministic rotating weapon pose, driven by actual montage advancement.
            // Real gameplay supplies these transforms through skeletal evaluation/attachment.
            Weapon->SetWorldRotation(FRotator(0, 180.f * MI->GetPosition(), 0));
            Anim->TriggerAnimNotifies(Delta);
            if (!System->GetActiveTraces().IsEmpty())
            {
                if (!bOpened) TestTrue(Case + TEXT(" window begins at authored animation position"), MI->GetPosition() >= 0.2f - KINDA_SMALL_NUMBER);
                bOpened = true;
            }
            System->OnWorldPostActorTick(World, LEVELTICK_All, Delta);
        }
        TestTrue(Case + TEXT(" opens its notify window"), bOpened);
        int32 Hits = 0;
        for (const auto& Sample : System->GetDebugHistory()) if (Sample.bAccepted) ++Hits;
        TestEqual(Case + TEXT(" sweeps arc and accepts target exactly once"), Hits, 1);
        TestEqual(Case + TEXT(" closes all trace shapes"), System->GetActiveTraces().Num(), 0);
        TestEqual(Case + TEXT(" leaves notify visually authored"), Event.GetTime(), 0.2f);
        Anim->EndNotifyStates();
        EmittingMesh->DestroyComponent();
    }
    return true;
}
#endif
