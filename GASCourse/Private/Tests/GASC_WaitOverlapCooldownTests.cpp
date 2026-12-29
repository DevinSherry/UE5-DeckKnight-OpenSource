#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Game/GameplayAbilitySystem/Tasks/WaitOverlap/GASCourse_WaitOverlapTask.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCWaitOverlapCooldownTest, "GASCourse.AbilityTasks.WaitOverlap.TargetCooldown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCWaitOverlapCooldownTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    AActor* A = World->SpawnActor<AActor>();
    AActor* B = World->SpawnActor<AActor>();
    auto* First = NewObject<UGASCourse_WaitOverlapTask>(World);
    auto* Second = NewObject<UGASCourse_WaitOverlapTask>(World);
    const auto Exit = [](UGASCourse_WaitOverlapTask* Task, AActor* Target)
    {
        Task->OnComponentEndOverlapCallback(nullptr, Target, nullptr, 0);
    };
    TestEqual(TEXT("Default cooldown is half a second"), First->MinimumTargetCooldown, 0.5f);
    TestTrue(TEXT("First entry is immediately accepted"), First->TryAcceptOverlap(A, 10.0));
    TestFalse(TEXT("Another component cannot duplicate the accepted hit"), First->TryAcceptOverlap(A, 10.01));
    Exit(First, A);
    TestFalse(TEXT("Shake-induced re-entry is suppressed"), First->TryAcceptOverlap(A, 10.1));
    TestTrue(TEXT("Different target has an independent cooldown"), First->TryAcceptOverlap(B, 10.1));
    TestTrue(TEXT("Parallel task can accept the same target immediately"), Second->TryAcceptOverlap(A, 10.1));
    Exit(First, A);
    TestFalse(TEXT("Cooldown remains active just before deadline"), First->TryAcceptOverlap(A, 10.499));
    Exit(First, A);
    TestTrue(TEXT("Exact deadline is accepted; rejected attempts did not extend it"), First->TryAcceptOverlap(A, 10.5));
    Exit(Second, A);
    TestFalse(TEXT("Second task keeps its own later deadline"), Second->TryAcceptOverlap(A, 10.55));
    TestTrue(TEXT("Second task accepts after its own deadline"), Second->TryAcceptOverlap(A, 10.601));
    TestFalse(TEXT("Expiry does not bypass current overlap membership"), First->TryAcceptOverlap(A, 11.0));
    Exit(First, A);
    TestTrue(TEXT("A later entry is accepted"), First->TryAcceptOverlap(A, 11.0));

    auto* Once = NewObject<UGASCourse_WaitOverlapTask>(World);
    Once->bTriggerOnce = true;
    Once->MinimumTargetCooldown = 0.0f;
    TestTrue(TEXT("Trigger once accepts first hit"), Once->TryAcceptOverlap(A, 10.0));
    Exit(Once, A);
    TestFalse(TEXT("Trigger once never rearms on exit, even long after timeout"), Once->TryAcceptOverlap(A, 100.0));
    TestTrue(TEXT("Trigger once still accepts a different target"), Once->TryAcceptOverlap(B, 100.0));
    TestTrue(TEXT("Trigger once creates no cooldown entries"), Once->TargetCooldownEndTimes.IsEmpty());

    auto* Disabled = NewObject<UGASCourse_WaitOverlapTask>(World);
    Disabled->MinimumTargetCooldown = 0.0f;
    TestTrue(TEXT("Zero cooldown accepts first entry"), Disabled->TryAcceptOverlap(A, 10.0));
    Exit(Disabled, A);
    TestTrue(TEXT("Zero cooldown accepts immediate re-entry"), Disabled->TryAcceptOverlap(A, 10.0));
    Disabled->OwningActor = B;
    TestFalse(TEXT("Owner is excluded"), Disabled->TryAcceptOverlap(B, 10.0));
    TestFalse(TEXT("Null target is excluded"), Disabled->TryAcceptOverlap(nullptr, 10.0));
    B->Destroy();
    TestFalse(TEXT("Destroying target is excluded"), First->TryAcceptOverlap(B, 10.2));
    return true;
}
#endif
