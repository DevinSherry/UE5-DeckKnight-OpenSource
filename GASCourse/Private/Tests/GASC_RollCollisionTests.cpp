#include "Misc/AutomationTest.h"
#include "Game/Character/NPC/GASCourseNPC_Base.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASC_RollCollisionTest, "GASCourse.Movement.RollCollision",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASC_RollCollisionTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    AActor* Ground = World->SpawnActor<AActor>();
    auto* Floor = NewObject<UBoxComponent>(Ground);
    Ground->SetRootComponent(Floor);
    Floor->SetBoxExtent(FVector(10000, 10000, 10));
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->RegisterComponent();
    Ground->SetActorLocation(FVector(0, 0, -10));

    UClass* DummyClass = LoadClass<AGASCourseNPC_Base>(nullptr,
        TEXT("/Game/GASCourse/Game/Character/NPC/Dummy/BP_DummyNPC.BP_DummyNPC_C"));
    if (!TestNotNull(TEXT("Training dummy class"), DummyClass)) return false;
    for (const bool bBypassPawn : {false, true})
    {
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Roller = World->SpawnActor<AGASCourseNPC_Base>(FVector(-300, 0, 100), FRotator::ZeroRotator, Spawn);
        auto* Dummy = World->SpawnActor<AGASCourseNPC_Base>(DummyClass, FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
        auto* RollMove = Roller->GetCharacterMovement();
        auto* DummyMove = Dummy->GetCharacterMovement();
        RollMove->bRunPhysicsWithNoController = true;
        DummyMove->bRunPhysicsWithNoController = true;
        RollMove->SetMovementMode(MOVE_Walking);
        DummyMove->SetMovementMode(MOVE_Walking);
        for (int32 Frame = 0; Frame < 10; ++Frame)
        {
            RollMove->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
            DummyMove->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
        }
        const FVector Start = Dummy->GetActorLocation();
        TestTrue(TEXT("Dummy movement is initialized"), DummyMove->HasValidData());
        TestTrue(TEXT("Dummy has settled on the test floor"), DummyMove->CurrentFloor.IsWalkableFloor());
        if (bBypassPawn) Roller->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
        double MaxSpeed = 0;
        for (int32 Frame = 0; Frame < 120; ++Frame)
        {
            // Exercise contact and restoring collision with deeply overlapping capsules.
            if (Frame < 12)
            {
                FHitResult Hit;
                RollMove->SafeMoveUpdatedComponent(FVector(25, 0, 0), FQuat::Identity, true, Hit);
            }
            if (Frame == 12) Roller->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
            DummyMove->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
            MaxSpeed = FMath::Max(MaxSpeed, DummyMove->Velocity.Size());
        }
        TestTrue(TEXT("Test roll actually reaches the dummy"), Roller->GetActorLocation().X > -100);
        if (bBypassPawn)
        {
            TestTrue(TEXT("Pawn bypass lets the roller enter the dummy capsule"), FMath::Abs(Roller->GetActorLocation().X) < 1);
        }
        AddInfo(FString::Printf(TEXT("Bypass=%d displacement=%s max speed=%.2f"), bBypassPawn,
            *(Dummy->GetActorLocation() - Start).ToString(), MaxSpeed));
        TestTrue(TEXT("Roll contact does not launch the dummy"), MaxSpeed < 600);
        TestTrue(TEXT("Dummy stays near its starting position"), FVector::Dist(Start, Dummy->GetActorLocation()) < 200);
        Roller->Destroy();
        Dummy->Destroy();
    }
    return true;
}
#endif
