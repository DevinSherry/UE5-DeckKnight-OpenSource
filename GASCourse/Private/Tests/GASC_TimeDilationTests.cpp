#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilation_Subsystem.h"
#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilationStatics.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Stack.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerState.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDilationCurveTest, "GASCourse.TimeDilation.CurveEvaluation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCDilationCurveTest::RunTest(const FString& Parameters)
{
    UCurveFloat* Curve = NewObject<UCurveFloat>();
    Curve->FloatCurve.AddKey(2.0f, 0.2f);
    Curve->FloatCurve.AddKey(6.0f, 1.8f);
    FGASC_TimeDilation_Request Request;
    Request.Curve = Curve;
    Request.Profile = EGASC_TimeDilation_Profile::Curve;
    Request.CurveStart = 2.0f;
    Request.CurveEnd = 6.0f;
    Request.Duration = 8.0f;
    Request.StartTime = 10.0;
    TestEqual(TEXT("Nonzero key range starts at first key"), Request.Evaluate(10.0), 0.2f);
    TestEqual(TEXT("Override stretches entire range and uses Y directly"), Request.Evaluate(14.0), 1.0f);
    TestEqual(TEXT("Endpoint preserves speed-up"), Request.Evaluate(18.0), 1.8f);
    TestEqual(TEXT("Curve asset is never modified"), Curve->FloatCurve.GetConstRefOfKeys().Last().Time, 6.0f);
    Request.Profile = EGASC_TimeDilation_Profile::Blend;
    Request.MinValue = 0.25f;
    Request.MaxValue = 2.0f;
    Request.BlendOption = EAlphaBlendOption::Linear;
    TestEqual(TEXT("Blend starts at minimum"), Request.Evaluate(10.0), 0.25f);
    TestEqual(TEXT("Blend ends at maximum"), Request.Evaluate(18.0), 2.0f);
    Request.bReverse = true;
    TestEqual(TEXT("Reverse starts at maximum"), Request.Evaluate(10.0), 2.0f);
    TestEqual(TEXT("Reverse ends at minimum"), Request.Evaluate(18.0), 0.25f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDilationArbitrationTest, "GASCourse.TimeDilation.ArbitrationAndLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCDilationArbitrationTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    auto* Subsystem = World->GetSubsystem<UGASC_TimeDilation_Subsystem>();
    if (!TestNotNull(TEXT("Subsystem created"), Subsystem)) { return false; }
    AActor* A = World->SpawnActor<AActor>();
    AActor* B = World->SpawnActor<AActor>();
    A->CustomTimeDilation = 0.8f;
    B->CustomTimeDilation = 1.2f;
    const auto Low = Subsystem->RequestBlendDilation(EGASC_TimeDilation_Type::Local, {A, B}, 4.0f, 0.2f, 1.0f,
        EAlphaBlendOption::Linear, false, EGASC_TimeDilation_Priority::Low, TEXT("Automation"));
    const auto High = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Local, {A}, 0.0f, 1.0f,
        EGASC_TimeDilation_Priority::High, TEXT("Automation"));
    TestEqual(TEXT("High priority freezes only its actor"), A->CustomTimeDilation, 0.0f);
    TestEqual(TEXT("Unrelated actor continues lower request"), B->CustomTimeDilation, 0.2f);
    TestTrue(TEXT("Suppressed request remains active"), Subsystem->IsDilationActive(Low));
    World->AudioTimeSeconds += 1.5;
    Subsystem->Tick(0.001f);
    TestFalse(TEXT("High request expires in undilated time"), Subsystem->IsDilationActive(High));
    TestEqual(TEXT("Lower request resumes at current phase"), A->CustomTimeDilation, 0.5f);
    TestEqual(TEXT("Actor group shares elapsed time"), B->CustomTimeDilation, 0.5f);
    const auto Tie = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Local, {A}, 0.7f, -1.0f,
        EGASC_TimeDilation_Priority::Low, TEXT("Automation"));
    TestEqual(TEXT("Newest equal priority wins"), A->CustomTimeDilation, 0.7f);
    TestTrue(TEXT("Cancellation succeeds"), Subsystem->CancelDilation(Tie));
    TestEqual(TEXT("Cancellation immediately exposes lower request"), A->CustomTimeDilation, 0.5f);
    const auto Critical = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Local, {A}, 0.0f, -1.0f,
        EGASC_TimeDilation_Priority::Critical, TEXT("Automation"));
    World->AudioTimeSeconds += 5.0;
    Subsystem->Tick(1.0f);
    TestFalse(TEXT("Suppressed effects expire"), Subsystem->IsDilationActive(Low));
    Subsystem->CancelDilation(Critical);
    TestEqual(TEXT("Expired lower request cannot resume; baseline restored"), A->CustomTimeDilation, 0.8f);
    TestEqual(TEXT("Other actor baseline restored"), B->CustomTimeDilation, 1.2f);

    auto* MeshA = NewObject<USkeletalMeshComponent>(A);
    auto* MeshB = NewObject<USkeletalMeshComponent>(A);
    A->AddInstanceComponent(MeshA);
    A->AddInstanceComponent(MeshB);
    MeshA->GlobalAnimRateScale = 1.3f;
    MeshB->GlobalAnimRateScale = 0.9f;
    AddExpectedError(TEXT("no skeletal mesh component"), EAutomationExpectedErrorFlags::Contains, 1);
    const auto Anim = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Animation, {A, B}, 0.3f, -1.0f,
        EGASC_TimeDilation_Priority::Normal, TEXT("Animation test"));
    TestTrue(TEXT("Mixed-validity actor array accepts valid meshes"), Anim.IsValid());
    TestEqual(TEXT("First mesh scaled"), MeshA->GlobalAnimRateScale, 0.3f);
    TestEqual(TEXT("Second mesh scaled"), MeshB->GlobalAnimRateScale, 0.3f);
    Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Global, {}, 0.5f, -1.0f,
        EGASC_TimeDilation_Priority::Normal, TEXT("Automation"));
    Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Local, {A}, 0.25f, -1.0f,
        EGASC_TimeDilation_Priority::Normal, TEXT("Automation"));
    TestEqual(TEXT("Global independent"), World->GetWorldSettings()->GetEffectiveTimeDilation(), 0.5f);
    TestEqual(TEXT("Local independent"), A->CustomTimeDilation, 0.25f);
    TestEqual(TEXT("Animation independent"), MeshA->GlobalAnimRateScale, 0.3f);
#if !UE_BUILD_SHIPPING
    TArray<FGASC_TimeDilation_DebugEntry> Debug;
    Subsystem->GetDebugEntries(EGASC_TimeDilation_Type::Animation, Debug);
    TestEqual(TEXT("Debug exposes every mesh"), Debug.Num(), 2);
    if (Debug.Num() == 2)
    {
        TestTrue(TEXT("Caller label present"), Debug[0].Source.Contains(TEXT("Animation test")));
        TestTrue(TEXT("Actor name present"), Debug[0].TargetName.Contains(A->GetActorNameOrLabel()));
        TestTrue(TEXT("Debug winner marked"), Debug[0].bWinning);
        TestEqual(TEXT("Debug evaluation agrees with applied scale"), Debug[0].Evaluated, Debug[0].Applied);
        TestEqual(TEXT("Graph samples populated"), Debug[0].Samples.Num(), 128);
    }
#endif
    Subsystem->CancelDilationsOfType(EGASC_TimeDilation_Type::Animation);
    TestEqual(TEXT("First animation baseline restored"), MeshA->GlobalAnimRateScale, 1.3f);
    TestEqual(TEXT("Second animation baseline restored"), MeshB->GlobalAnimRateScale, 0.9f);
    TestEqual(TEXT("Cancel type leaves local alone"), A->CustomTimeDilation, 0.25f);
    Subsystem->CancelAllDilations();
    Subsystem->Tick(0.01f);
    TestEqual(TEXT("Cancel all restores global"), World->GetWorldSettings()->GetEffectiveTimeDilation(), 1.0f);
    TestEqual(TEXT("Cancel all restores actor, no queued restart"), A->CustomTimeDilation, 0.8f);
    const auto Lost = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Local, {B}, 0.5f, -1.0f,
        EGASC_TimeDilation_Priority::Normal, TEXT("Automation"));
    B->Destroy();
    Subsystem->Tick(0.01f);
    TestFalse(TEXT("Destroyed target removes request"), Subsystem->IsDilationActive(Lost));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDilationClockTest, "GASCourse.TimeDilation.ClockAndValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCDilationClockTest::RunTest(const FString& Parameters)
{
    TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
    GameInstance->InitializeStandalone();
    UWorld* World = GameInstance->GetWorld();
    ON_SCOPE_EXIT { GameInstance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    auto* Subsystem = World->GetSubsystem<UGASC_TimeDilation_Subsystem>();
    if (!TestNotNull(TEXT("Subsystem created"), Subsystem)) { return false; }
    const auto Handle = Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Global, {}, 0.1f, 0.5f,
        EGASC_TimeDilation_Priority::Normal, TEXT("Automation"));
    World->Tick(LEVELTICK_All, 0.25f);
    Subsystem->Tick(0.025f);
    TestTrue(TEXT("Still active before duration"), Subsystem->IsDilationActive(Handle));
    const double BeforePause = World->GetAudioTimeSeconds();
    World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
    World->Tick(LEVELTICK_All, 1.0f);
    Subsystem->Tick(1.0f);
    TestEqual(TEXT("Clock stops during pause"), World->GetAudioTimeSeconds(), BeforePause);
    TestTrue(TEXT("Paused request remains active"), Subsystem->IsDilationActive(Handle));
    World->GetWorldSettings()->SetPauserPlayerState(nullptr);
    World->Tick(LEVELTICK_All, 0.3f);
    Subsystem->Tick(0.03f);
    TestFalse(TEXT("Duration ignores global slowdown and paused interval"), Subsystem->IsDilationActive(Handle));
    AddExpectedError(TEXT("Constant dilation requires"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Negative scale rejected"), Subsystem->RequestConstantDilation(EGASC_TimeDilation_Type::Global, {}, -0.1f).IsValid());
    AddExpectedError(TEXT("Blend dilation requires"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Zero blend duration rejected"), Subsystem->RequestBlendDilation(EGASC_TimeDilation_Type::Global, {}, 0.0f).IsValid());
    AddExpectedError(TEXT("Curve dilation requires"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Null curve rejected"), Subsystem->RequestCurveDilation(EGASC_TimeDilation_Type::Global, {}, nullptr).IsValid());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDilationStaticsTest, "GASCourse.TimeDilation.StaticWorldContext",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCDilationStaticsTest::RunTest(const FString& Parameters)
{
    UWorld* WorldA = UWorld::CreateWorld(EWorldType::Game, false);
    UWorld* WorldB = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(WorldA);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(WorldB);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(WorldA); WorldA->DestroyWorld(false);
        GEngine->DestroyWorldContext(WorldB); WorldB->DestroyWorld(false);
    };
    WorldA->InitializeActorsForPlay(FURL());
    WorldB->InitializeActorsForPlay(FURL());
    AActor* ActorA = WorldA->SpawnActor<AActor>();
    AActor* ActorB = WorldB->SpawnActor<AActor>();
    using Statics = UGASC_TimeDilationStatics;
    const FGuid HandleA = Statics::RequestConstantDilation(ActorA, EGASC_TimeDilation_Type::Global, {}, 0.5f, -1.0f,
        EGASC_TimeDilation_Priority::Normal, TEXT("StaticContextTest"));
    const FGuid HandleB = Statics::RequestBlendDilation(ActorB, EGASC_TimeDilation_Type::Global, {}, 2.0f, 0.25f, 1.0f,
        EAlphaBlendOption::Linear, true, EGASC_TimeDilation_Priority::Normal, TEXT("StaticContextTest"));
    TestTrue(TEXT("Static requests return valid handles"), HandleA.IsValid() && HandleB.IsValid());
    TestEqual(TEXT("Actor context resolves its own world"), WorldA->GetWorldSettings()->GetEffectiveTimeDilation(), 0.5f);
    TestEqual(TEXT("Second world starts independent reverse blend"), WorldB->GetWorldSettings()->GetEffectiveTimeDilation(), 1.0f);
    TestFalse(TEXT("Cannot query another world's handle"), Statics::IsDilationActive(ActorB, HandleA));
    TestFalse(TEXT("Cannot cancel another world's handle"), Statics::CancelDilation(ActorB, HandleA));
    TestTrue(TEXT("Wrong-world cancellation leaves request active"), Statics::IsDilationActive(ActorA, HandleA));
    UCurveFloat* Curve = NewObject<UCurveFloat>();
    Curve->FloatCurve.AddKey(2.0f, 0.2f);
    Curve->FloatCurve.AddKey(6.0f, 1.0f);
    const FGuid Local = Statics::RequestCurveDilation(ActorA, EGASC_TimeDilation_Type::Local, {ActorA}, Curve, 8.0f,
        EGASC_TimeDilation_Priority::High, TEXT("StaticCurve"));
    TestTrue(TEXT("Curve wrapper accepts a local request"), Local.IsValid());
    WorldA->AudioTimeSeconds += 4.0;
    Statics::GetTimeDilationSubsystem(ActorA)->Tick(0.01f);
    TestTrue(TEXT("Static curve preserves duration override and direct Y"), FMath::IsNearlyEqual(ActorA->CustomTimeDilation, 0.6f));
#if !UE_BUILD_SHIPPING
    TArray<FGASC_TimeDilation_DebugEntry> Entries;
    Statics::GetTimeDilationSubsystem(ActorA)->GetDebugEntries(EGASC_TimeDilation_Type::Local, Entries);
    if (TestEqual(TEXT("Local debug entry exists"), Entries.Num(), 1))
    {
        TestTrue(TEXT("Native caller is captured independently of the label"), Entries[0].Callstack.Contains(TEXT("FGASCDilationStaticsTest::RunTest")));
        TestTrue(TEXT("Caller label survives forwarding"), Entries[0].Source.Contains(TEXT("StaticCurve")));
    }
#endif
#if !UE_BUILD_SHIPPING
    UFunction* ScriptFunction = NewObject<UFunction>(GetTransientPackage(), TEXT("DilationBlueprintCallerTest"));
    {
        FFrame ScriptFrame(ActorB, ScriptFunction, nullptr);
        const FGuid ScriptHandle = Statics::RequestConstantDilation(ActorA, EGASC_TimeDilation_Type::Local, {ActorA}, 0.3f, 1.0f,
            EGASC_TimeDilation_Priority::Critical, TEXT("Blueprint label"));
        Statics::GetTimeDilationSubsystem(ActorA)->GetDebugEntries(EGASC_TimeDilation_Type::Local, Entries);
        const auto* ScriptEntry = Entries.FindByPredicate([ScriptHandle](const auto& Entry) { return Entry.Handle == ScriptHandle; });
        if (TestNotNull(TEXT("Script caller debug entry"), ScriptEntry))
        {
            TestTrue(TEXT("Actual VM caller object is captured, not the context actor"), ScriptEntry->Callstack.Contains(ActorB->GetPathName()));
            TestTrue(TEXT("Script function is captured despite an explicit label"), ScriptEntry->Source.Contains(TEXT("DilationBlueprintCallerTest")));
            TestTrue(TEXT("Optional label supplements caller"), ScriptEntry->Source.Contains(TEXT("Blueprint label")));
        }
        Statics::CancelDilation(ActorA, ScriptHandle);
    }
#endif
    Statics::CancelDilationsOfType(ActorA, EGASC_TimeDilation_Type::Local);
    TestEqual(TEXT("Type cancellation restores local baseline"), ActorA->CustomTimeDilation, 1.0f);
    TestTrue(TEXT("Type cancellation preserves global request"), Statics::IsDilationActive(ActorA, HandleA));
    Statics::CancelAllDilations(ActorA);
    TestFalse(TEXT("Cancel-all removes request in context world"), Statics::IsDilationActive(ActorA, HandleA));
    TestTrue(TEXT("Cancel-all does not affect another world"), Statics::IsDilationActive(ActorB, HandleB));
    TestNull(TEXT("Null context has no subsystem"), Statics::GetTimeDilationSubsystem(nullptr));
    TestFalse(TEXT("Null context cannot create requests"), Statics::RequestConstantDilation(nullptr, EGASC_TimeDilation_Type::Global, {}).IsValid());
    TestFalse(TEXT("Worldless object cannot resolve a subsystem"), Statics::IsDilationActive(Curve, HandleB));
    Statics::CancelAllDilations(nullptr);
    return true;
}
#endif
