#include "Tests/GASC_InputLatencyTestTypes.h"
#include "AbilitySystemComponent.h"

AGASCInputLatencyTestPawn::AGASCInputLatencyTestPawn()
{
    ASC = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("ASC"));
}

uint64 UGASCInputLatencyTestAbility::ActivationFrame = MAX_uint64;
int32 UGASCInputLatencyTestAbility::ActivationCount = 0;

UGASCInputLatencyTestAbility::UGASCInputLatencyTestAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
}

void UGASCInputLatencyTestAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    ActivationFrame = GFrameCounter;
    ++ActivationCount;
    if (bEndImmediately)
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeExecutionContext.h"
#include "Components/StateTreeComponentSchema.h"
#include "Game/StateTree/Tasks/STT_GrantAbilityDynamic.h"
#include "Game/Character/Components/InputBuffer/GASC_InputBufferComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCInputLatencyAbilityTest,
    "GASCourse.Input.Latency.ActivateOnStateEntry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCInputLatencyAbilityTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world"), World)) return false;
    APlayerController* Controller = World->SpawnActor<APlayerController>();
    AGASCInputLatencyTestPawn* Pawn = World->SpawnActor<AGASCInputLatencyTestPawn>();
    Controller->Possess(Pawn);
    Pawn->ASC->InitAbilityActorInfo(Pawn, Pawn);

    // No preliminary StateTree ticks: entry must activate on the current frame for a new
    // spec, a pre-existing spec, and an ability that ends synchronously during activation.
    for (int32 Scenario = 0; Scenario < 4; ++Scenario)
    {
        UClass* AbilityClass = Scenario == 2
            ? UGASCInputLatencyInstantTestAbility::StaticClass() : UGASCInputLatencyTestAbility::StaticClass();
        FGameplayAbilitySpecHandle ExistingHandle;
        if (Scenario == 1)
            ExistingHandle = Pawn->ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1));

        UStateTree* Tree = NewObject<UStateTree>();
        UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(Tree);
        Tree->EditorData = EditorData;
        EditorData->Schema = NewObject<UStateTreeComponentSchema>(EditorData);
        UStateTreeState& Root = EditorData->AddSubTree(TEXT("Root"));
        Root.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::Succeeded);
        auto& Grant = Root.AddTask<FGrantAbilityDynamicTask>();
        Grant.GetNode().AbilityClass = AbilityClass;
        FStateTreeCompilerLog Log;
        FStateTreeCompiler Compiler(Log);
        if (!TestTrue(TEXT("Compile test StateTree"), Compiler.Compile(*Tree))) break;

        FStateTreeInstanceData InstanceData;
        FStateTreeExecutionContext Context(*Controller, *Tree, InstanceData);
        Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Controller));
        UGASCInputLatencyTestAbility::ActivationFrame = MAX_uint64;
        UGASCInputLatencyTestAbility::ActivationCount = 0;
        if (Scenario == 3)
            Controller->UnPossess();
        const EStateTreeRunStatus Status = Context.Start();
        if (Scenario == 3)
        {
            TestEqual(TEXT("Wait while pawn is genuinely unavailable"), UGASCInputLatencyTestAbility::ActivationCount, 0);
            Controller->Possess(Pawn);
            Context.Tick(1.f / 30.f);
        }
        TestEqual(TEXT("Ability activates during entry without waiting for a tick"),
            UGASCInputLatencyTestAbility::ActivationCount, 1);
        TestEqual(TEXT("Activation uses the entry frame"), UGASCInputLatencyTestAbility::ActivationFrame, GFrameCounter);
        TestEqual(TEXT("Synchronous completion is observed immediately"), Context.GetLastTickStatus(),
            Scenario == 2 ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running);
        if (Scenario == 2)
        {
            TestEqual(TEXT("Completed task follows its success transition"), Context.Tick(1.f / 30.f), EStateTreeRunStatus::Succeeded);
            TestEqual(TEXT("Instant ability executes only once"), UGASCInputLatencyTestAbility::ActivationCount, 1);
        }
        else if (Status == EStateTreeRunStatus::Running)
        {
            Context.Tick(1.f / 30.f);
            Context.Tick(1.f / 120.f);
            TestEqual(TEXT("Monitoring ticks do not reactivate the ability"), UGASCInputLatencyTestAbility::ActivationCount, 1);
            Context.Stop();
        }
        if (Scenario == 1)
        {
            TestNotNull(TEXT("Task leaves a pre-existing grant intact"), Pawn->ASC->FindAbilitySpecFromHandle(ExistingHandle));
            Pawn->ASC->ClearAbility(ExistingHandle);
        }
        else
        {
            TestNull(TEXT("Task-owned grant is removed on exit"), Pawn->ASC->FindAbilitySpecFromClass(AbilityClass));
        }
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCAbilityReselectTest,
    "GASCourse.Input.Latency.AbilitySelfTransition",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCAbilityReselectTest::RunTest(const FString& Parameters)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    auto* PC=World->SpawnActor<APlayerController>();
    auto* Pawn=World->SpawnActor<AGASCInputLatencyTestPawn>();
    PC->Possess(Pawn); Pawn->ASC->InitAbilityActorInfo(Pawn,Pawn);
    const FGameplayTag Tag=FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered"));
    UStateTree* Tree=NewObject<UStateTree>();
    auto* Data=NewObject<UStateTreeEditorData>(Tree); Tree->EditorData=Data;
    Data->Schema=NewObject<UStateTreeComponentSchema>(Data);
    auto& Root=Data->AddSubTree(TEXT("Root"));
    auto& Dodge=Root.AddChildState(TEXT("Dodge"));
    Dodge.AddTask<FGrantAbilityDynamicTask>().GetNode().AbilityClass=UGASCInputLatencyTestAbility::StaticClass();
    Dodge.AddTransition(EStateTreeTransitionTrigger::OnEvent,Tag,EStateTreeTransitionType::GotoState,&Dodge);
    Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded,EStateTreeTransitionType::GotoState,&Root);
    FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
    if (!TestTrue(TEXT("Compile self-transition fixture"),Compiler.Compile(*Tree))) { World->DestroyWorld(false); return false; }
    FStateTreeInstanceData Instance;
    FStateTreeExecutionContext Context(*PC,*Tree,Instance);
    Context.SetContextDataByName(TEXT("Actor"),FStateTreeDataView(PC));
    UGASCInputLatencyTestAbility::ActivationCount=0;
    Context.Start();
    TestEqual(TEXT("Initial dodge activates"),UGASCInputLatencyTestAbility::ActivationCount,1);
    for (int32 Repeat=0; Repeat<3; ++Repeat)
    {
        Context.SendEvent(Tag);
        Context.Tick(1.f/60.f);
        TestEqual(TEXT("Self transition grants and activates again"),UGASCInputLatencyTestAbility::ActivationCount,Repeat+2);
    }
    auto* Spec=Pawn->ASC->FindAbilitySpecFromClass(UGASCInputLatencyTestAbility::StaticClass());
    Pawn->ASC->CancelAbilityHandle(Spec->Handle);
    Context.SendEvent(Tag);
    Context.Tick(1.f/60.f);
    TestEqual(TEXT("Input coincident with ability end activates again"),UGASCInputLatencyTestAbility::ActivationCount,5);
    Pawn->ASC->IncrementAbilityListLock();
    Context.SendEvent(Tag);
    Context.Tick(1.f/60.f);
    Pawn->ASC->DecrementAbilityListLock();
    Context.Tick(1.f/60.f);
    TestEqual(TEXT("Deferred removal on re-entry does not reuse an expiring grant"),UGASCInputLatencyTestAbility::ActivationCount,6);
    Context.Stop();
    TestNull(TEXT("No grant leaked on exit"),Pawn->ASC->FindAbilitySpecFromClass(UGASCInputLatencyTestAbility::StaticClass()));
    World->DestroyWorld(false);
    return true;
}

#include "Tests/AutomationEditorCommon.h"
#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "InputAction.h"
#include "GameplayAbilitiesDeveloperSettings.h"
#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
class FGASCBufferedDodgePIEExercise : public IAutomationLatentCommand
{
public:
    explicit FGASCBufferedDodgePIEExercise(FAutomationTestBase* InTest):Test(InTest) {}
    ~FGASCBufferedDodgePIEExercise()
    {
        if (ASC.IsValid()) { ASC->AbilityActivatedCallbacks.Remove(ActivationDelegate); ASC->AbilityFailedCallbacks.Remove(FailureDelegate); }
        if (Capture) Capture->StopStandalone();
    }
    bool Update() override
    {
        UWorld* World=GEditor?GEditor->PlayWorld:nullptr;
        auto* PC=World?World->GetFirstPlayerController():nullptr;
        APawn* Character=PC?PC->GetPawn():nullptr;
        if (!Character || World->TimeSeconds<1.f)
        {
            if (FPlatformTime::Seconds()-Started<40) return false;
            Test->AddError(TEXT("PIE player did not become ready")); return true;
        }
        auto* Buffer=Character->FindComponentByClass<UGASC_InputBufferComponent>();
        if (!Test->TestNotNull(TEXT("Player input buffer"),Buffer)) return true;
        if (Stage==0)
        {
            auto* AbilityOwner=Cast<IAbilitySystemInterface>(Character);
            if (!Test->TestNotNull(TEXT("Player ability interface"),AbilityOwner)) return true;
            ASC=AbilityOwner->GetAbilitySystemComponent();
            if (!Test->TestNotNull(TEXT("Player ability system"),ASC.Get())) return true;
            Capture=MakeUnique<FGASC_StateTreeDebug>();
            Capture->World=World; Capture->bGhosts=false; Capture->bRecordGhosts=false;
            Capture->RefreshCandidates(World); Capture->StartStandalone();
            ActivationDelegate=ASC->AbilityActivatedCallbacks.AddLambda([this](UGameplayAbility* Ability)
            {
                if (Ability->GetClass()->GetName().Contains(TEXT("GA_Dodge"))) { ++Activations; Test->AddInfo(FString::Printf(TEXT("Dodge activation %d frame %llu"),Activations,GFrameCounter)); }
            });
            FailureDelegate=ASC->AbilityFailedCallbacks.AddLambda([this](const UGameplayAbility* Ability,const FGameplayTagContainer& Tags)
            {
                if (Ability && Ability->GetClass()->GetName().Contains(TEXT("GA_Dodge"))) RejectionTags.AppendTags(Tags);
            });
            Action=LoadObject<UInputAction>(nullptr,TEXT("/Game/GASCourse/Game/Character/Input/Actions/IA_Evade.IA_Evade"));
            if (!Test->TestNotNull(TEXT("Evade action"),Action)) return true;
            Buffer->QueueStateTreeEventOncePerActionPerFrame(Action,FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered")),ETriggerEvent::Triggered,FInputActionValue(true),false);
            Stage=1; StageStarted=FPlatformTime::Seconds();
        }
        else if (Stage==1 && Activations==1 && Buffer->IsInputBufferOpenForCategory(Buffer->FindCategoryTagForInputAction(Action)))
        {
            Test->AddInfo(TEXT("Queue second dodge inside actual animation buffer window"));
            Buffer->QueueStateTreeEventOncePerActionPerFrame(Action,FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered")),ETriggerEvent::Triggered,FInputActionValue(true),true);
            Stage=2; StageStarted=FPlatformTime::Seconds();
        }
        else if (Stage==2 && !RejectionTags.IsEmpty())
        {
            Test->TestEqual(TEXT("Cooldown rejects the second dodge without reactivation"),Activations,1);
            Test->TestTrue(TEXT("GAS exposes the cooldown rejection tag"),RejectionTags.HasTagExact(GetDefault<UGameplayAbilitiesDeveloperSettings>()->ActivateFailCooldownTag));
            Test->AddInfo(TEXT("Buffered dodge rejection: ")+RejectionTags.ToStringSimple());
            Stage=3; StageStarted=FPlatformTime::Seconds();
        }
        else if (Stage==3)
        {
            const auto* Failure=Capture->Rows.FindByPredicate([](const auto& Row)
            {
                return Row.Kind==EGASC_STDebugKind::Task && Row.Event==EStateTreeTraceEventType::OnExited
                    && Row.Debug.Contains(TEXT("Activation rejected: cooldown is active"))
                    && Row.Data.Contains(TEXT("Ability.Activation.Failure.OnCooldown"));
            });
            if (Failure)
            {
                Test->TestEqual(TEXT("Exited task retains failed result"),Failure->Status,EStateTreeRunStatus::Failed);
                Test->TestTrue(TEXT("Inspector retains readable failure reason"),Failure->Data.Contains(TEXT("ActivationFailureReason")));
                Test->AddInfo(TEXT("Captured cooldown failure: ")+Failure->Debug);
                Test->TestTrue(TEXT("Save diagnostics for review"),Capture->SaveRecording(FPaths::ProjectSavedDir()/TEXT("Automation/CooldownRejection.stcapture")));
                return true;
            }
            if (FPlatformTime::Seconds()-StageStarted<15) return false;
            Test->AddError(TEXT("Cooldown failure reason/tags did not survive into the exited task trace snapshot"));
            return true;
        }
        if (FPlatformTime::Seconds()-StageStarted>5)
        {
            Test->AddError(FString::Printf(TEXT("Buffered dodge timed out at stage %d with %d activations, pending=%d, bufferOpen=%d, blocked=%d"),Stage,Activations,Buffer->NumPendingInputBufferEvents(),Buffer->IsInputBufferOpenForCategory(Buffer->FindCategoryTagForInputAction(Action)),Buffer->IsInputBlockedForCategory(Buffer->FindCategoryTagForInputAction(Action))));
            return true;
        }
        return false;
    }
private:
    FAutomationTestBase* Test;
    double Started=FPlatformTime::Seconds(),StageStarted=0;
    int32 Stage=0,Activations=0;
    TWeakObjectPtr<UAbilitySystemComponent> ASC;
    TUniquePtr<FGASC_StateTreeDebug> Capture;
    UInputAction* Action=nullptr;
    FDelegateHandle ActivationDelegate,FailureDelegate;
    FGameplayTagContainer RejectionTags;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCBufferedDodgePIETest,"GASCourse.Input.BufferedDodge.PIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCBufferedDodgePIETest::RunTest(const FString&)
{
    if (GEditor->PlayWorld) { AddError(TEXT("Stop PIE before running this test")); return false; }
    ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/GASCourse/Game/Maps/GASCourse_Default")));
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FGASCBufferedDodgePIEExercise(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif

