#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Game/GameplayAbilitySystem/Tasks/Gameplay/GASCourse_ShakeCharacter.h"
#include "Game/Character/NPC/GASCourseNPC_Base.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "GameplayTasksComponent.h"
#include "TargetingSystem/TargetingPreset.h"
#include "TargetingSystem/TargetingSubsystem.h"
#include "Tasks/TargetingSelectionTask_AOE.h"
#include "Types/TargetingSystemDataStores.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCShakeTargetingTest, "GASCourse.Targeting.ShakePreservesMeleeCandidates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCShakeTargetingTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    auto* Preset = LoadObject<UTargetingPreset>(nullptr, TEXT("/Game/GASCourse/Game/Character/Player/AbilitySystem/Abilities/TestExamples/Melee/Targeting/DT_Melee_TargetingPreset.DT_Melee_TargetingPreset"));
    if (!TestNotNull(TEXT("Actual melee preset loads"), Preset)) return false;
    auto* Selection = Preset->TargetingTaskSet.Tasks.Num() ? Cast<UTargetingSelectionTask_AOE>(Preset->TargetingTaskSet.Tasks[0]) : nullptr;
    if (!TestNotNull(TEXT("Actual preset starts with AoE selection"), Selection)) return false;
    auto* DummyClass = LoadClass<AGASCourseNPC_Base>(nullptr, TEXT("/Game/GASCourse/Game/Character/NPC/Dummy/BP_DummyNPC.BP_DummyNPC_C"));
    if (!TestNotNull(TEXT("Dummy class loads"), DummyClass)) return false;
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Source = World->SpawnActor<AActor>();
    auto* Tasks = NewObject<UGameplayTasksComponent>(Source);
    Tasks->RegisterComponent();
    auto* Target = World->SpawnActor<AGASCourseNPC_Base>(DummyClass, FVector(200,0,100), FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Target spawns"), Target)) return false;
    auto* Mesh = Target->GetMesh();
    const FVector OriginalLocation = Mesh->GetRelativeLocation();
    auto* Curve = NewObject<UCurveFloat>();
    Curve->FloatCurve.AddKey(0.f, 0.f);
    Curve->FloatCurve.AddKey(1.f, 10.f);
    auto CountCandidates = [&]()
    {
        FTargetingSourceContext Context;
        Context.SourceActor = Source;
        auto Handle = UTargetingSubsystem::MakeTargetRequestHandle(Preset, Context);
        Selection->Execute(Handle);
        int32 Count = 0;
        if (const auto* Results = FTargetingDefaultResultsSet::Find(Handle))
            for (const auto& Result : Results->TargetResults) Count += Result.HitResult.GetActor() == Target;
        UTargetingSubsystem::ReleaseTargetRequestHandle(Handle);
        return Count;
    };
    for (const auto Mode : { ECollisionEnabled::QueryOnly, ECollisionEnabled::QueryAndPhysics,
        ECollisionEnabled::NoCollision, ECollisionEnabled::PhysicsOnly })
    {
        Mesh->SetCollisionEnabled(Mode);
        const bool bQueryable = Mesh->IsQueryCollisionEnabled();
        const int32 Expected = bQueryable ? 1 : 0;
        TestEqual(TEXT("Baseline preset candidates match initial query collision"), CountCandidates(), Expected);
        auto* Shake = NewObject<UGASCourse_ShakeCharacter>();
        Shake->InitTask(*Tasks, 0);
        Shake->TargetActor = Target;
        Shake->ShakeFloatCurve = Curve;
        Shake->ShakeAxesMask = 1;
        Shake->ReadyForActivation();
        TestTrue(TEXT("Shake starts"), Shake->bHasAppliedShake);
        TestEqual(TEXT("Shake preserves existing query eligibility"), Mesh->IsQueryCollisionEnabled(), bQueryable);
        TestEqual(TEXT("Actual AoE still finds target during shake"), CountCandidates(), Expected);
        Shake->TickTask(0.25f);
        TestEqual(TEXT("Moving shaken mesh remains discoverable"), CountCandidates(), Expected);
        Shake->StopShake();
        TestTrue(TEXT("Stopping restores exact collision mode"), Mesh->GetCollisionEnabled() == Mode);
        TestTrue(TEXT("Stopping restores mesh placement"), Mesh->GetRelativeLocation().Equals(OriginalLocation));
        TestEqual(TEXT("Targeting remains consistent after shake"), CountCandidates(), Expected);
    }
    return true;
}
#endif
