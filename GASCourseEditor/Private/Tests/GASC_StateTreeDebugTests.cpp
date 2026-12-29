#if WITH_DEV_AUTOMATION_TESTS && WITH_STATETREE_TRACE_DEBUGGER
#include "Misc/AutomationTest.h"
#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
#include "Game/DeveloperSettings/GASC_StateTreeDebuggerSettings.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "Components/StateTreeComponentSchema.h"
#include "Game/StateTree/Tasks/STT_GrantAbilityDynamic.h"
#include "Tests/GASC_InputLatencyTestTypes.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "PropertyBindingTypes.h"
#include "Game/Systems/Debugging/Panels/FGASC_StateTreeDebugPanel.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "ImGuiModule.h"
#include "StateTreeExecutionContext.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "AbilitySystemComponent.h"
#include "UObject/StrongObjectPtr.h"
#include "HAL/PlatformTime.h"
#include "Components/StateTreeComponent.h"
#include "Tasks/StateTreeRunParallelStateTreeTask.h"
#include "Game/StateTree/Conditions/FGASCGameplayTagQueryCondition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeHistoryTest,"GASCourse.StateTreeDebug.HistoricalFramesAndLinkedAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeRollingHistoryTest,"GASCourse.StateTreeDebug.RollingHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeCaptureTest,"GASCourse.StateTreeDebug.CaptureRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeInputFocusTest,"GASCourse.StateTreeDebug.InputFocusDoesNotPause",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeAutoExpandScrollTest,"GASCourse.StateTreeDebug.AutoExpandPreservesScrollAnchor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCStateTreeAutoExpandScrollTest::RunTest(const FString& Parameters)
{
    ImGuiContext* PreviousContext=ImGui::GetCurrentContext();
    ImGuiContext* Context=ImGui::CreateContext(); ImGui::SetCurrentContext(Context);
    auto& IO=ImGui::GetIO(); IO.IniFilename=nullptr; IO.DisplaySize=ImVec2(1200,900); IO.DeltaTime=1.f/60.f;
    unsigned char* Pixels; int Width,Height; IO.Fonts->GetTexDataAsRGBA32(&Pixels,&Width,&Height);
    FGASC_StateTreeDebugPanel Panel(nullptr);
    Panel.Model=MakeShared<FGASC_StateTreeDebug>(); auto& Model=*Panel.Model;
    Model.Selected.Instance=1; Model.Selected.AssetPath=TEXT("/Test/ScrollTree"); Model.bLive=true;
    auto& Asset=Model.Assets.Add(Model.Selected.AssetPath); Asset.Path=Model.Selected.AssetPath; Asset.Name=TEXT("ScrollTree");
    for (int32 I=0; I<70; ++I)
    {
        FGASC_STDebugState State; State.Name=FString::Printf(TEXT("State %d"),I);
        State.Parent=I>0 && I<21?0:INDEX_NONE; Asset.States.Add(State);
    }
    FGASC_STDebugTransition Transition; Transition.Index=0; Transition.Target=21; Asset.States[0].Transitions.Add(Transition);
    FGASC_STDebugRow Attempt; Attempt.Asset=Asset.Path; Attempt.Instance=1; Attempt.Frame=1;
    Attempt.Kind=EGASC_STDebugKind::Transition; Attempt.Event=EStateTreeTraceEventType::OnEvaluating;
    Attempt.SourceState=0; Attempt.TargetState=21; Attempt.Transition=0; Model.Rows.Add(Attempt); Model.Cursor=0;
    auto Draw=[&]
    {
        ImGui::NewFrame(); ImGui::SetNextWindowSize(ImVec2(1100,800),ImGuiCond_Always);
        ImGui::Begin("Scroll regression"); Panel.DrawHierarchy(); ImGui::End(); ImGui::Render();
    };
    Draw(); Draw();
    ImGuiWindow* Hierarchy=nullptr;
    for (auto* Window:Context->Windows) if (FCStringAnsi::Strstr(Window->Name,"UnifiedStateTreeHierarchy")) Hierarchy=Window;
    if (TestNotNull(TEXT("Hierarchy child exists"),Hierarchy) && TestTrue(TEXT("Fixture overflows viewport"),Panel.PreviousHierarchyRows.Num()>20))
    {
        const FString Anchor=Panel.PreviousHierarchyRows[15].Key;
        Hierarchy->Scroll.y=Panel.PreviousHierarchyRows[15].Value+3.f;
        Draw();
        float Before=0;
        for (const auto& Row:Panel.PreviousHierarchyRows) if (Row.Key==Anchor) Before=Row.Value-Hierarchy->Scroll.y;
        const int32 CollapsedRows=Panel.PreviousHierarchyRows.Num();
        FGASC_STDebugRow Passed=Attempt; Passed.Event=EStateTreeTraceEventType::Passed; Passed.bPassed=true; Passed.Evaluation=0;
        Model.Rows.Add(Passed); Model.Cursor=1;
        Draw(); Draw();
        TestTrue(TEXT("Successful transition reveals previously collapsed path"),Panel.PreviousHierarchyRows.Num()>CollapsedRows+15);
        float After=MAX_flt;
        for (const auto& Row:Panel.PreviousHierarchyRows) if (Row.Key==Anchor) After=Row.Value-Hierarchy->Scroll.y;
        TestTrue(TEXT("Expansion above viewport preserves viewed row and pixel offset"),FMath::IsNearlyEqual(Before,After,1.f));
        TestEqual(TEXT("Successful attempt is revealed once"),Panel.RevealedTransitionAttempts.Num(),1);
    }
    ImGui::DestroyContext(Context); ImGui::SetCurrentContext(PreviousContext);
    return true;
}

bool FGASCStateTreeInputFocusTest::RunTest(const FString& Parameters)
{
    auto Model=FGASC_StateTreeDebug::Get(); Model->Clear(); Model->Selected={}; Model->Selected.Name=TEXT("Focus fixture");
    FGASC_STDebugRow Row; Row.Time=1; Row.Frame=1; Model->Rows.Add(Row); Row.Time=2; Row.Frame=2; Model->Rows.Add(Row);
    Model->Cursor=1; Model->ScrubTime=2; Model->TimelineEnd=2; Model->bOfflineRecording=false; Model->bStandaloneRecording=true;
    auto* World=UWorld::CreateWorld(EWorldType::Game,false); GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    const auto PreviousWorld=Model->World; const auto PreviousPause=Model->RewindPause; const auto PreviousSeek=Model->RewindSeek;
    Model->World=World; Model->bFollowRewind=true;
    int32 PauseCalls=0; Model->RewindPause=[&](bool){++PauseCalls; return true;}; Model->RewindSeek=[](double){return true;};
    auto& Properties=FImGuiModule::Get().GetProperties(); const bool PreviousInput=Properties.IsInputEnabled(); Properties.SetInputEnabled(false);
    ImGuiContext* PreviousContext=ImGui::GetCurrentContext(); ImGuiContext* Context=ImGui::CreateContext(); ImGui::SetCurrentContext(Context);
    auto& IO=ImGui::GetIO(); IO.IniFilename=nullptr; IO.DisplaySize=ImVec2(1600,1000); IO.DeltaTime=1.f/60.f;
    unsigned char* Pixels; int Width,Height; IO.Fonts->GetTexDataAsRGBA32(&Pixels,&Width,&Height);
    FGASC_StateTreeDebugPanel Panel(World); bool Open=true;
    auto Draw=[&] { ImGui::NewFrame(); Panel.DrawDebugPanel(Open); ImGui::Render(); };
    Draw(); ImVec2 Chart(0,0); bool Found=false;
    for (const auto* Window:Context->Windows) if (FCStringAnsi::Strstr(Window->Name,"CenteredTimeline"))
    { Chart=ImVec2((Window->WorkRect.Min.x+Window->WorkRect.Max.x)*.5f,Window->DC.CursorPosPrevLine.y+32); Found=true; }
    TestTrue(TEXT("Regression clicks the real timeline chart"),Found);
    const uint64 Revision=Model->SeekRevision;
    IO.AddMousePosEvent(Chart.x,Chart.y); IO.AddMouseButtonEvent(ImGuiMouseButton_Left,true); Draw();
    TestEqual(TEXT("Gameplay click with debugger input disabled cannot seek"),Model->SeekRevision,Revision);
    TestEqual(TEXT("Gameplay click does not issue a pause"),PauseCalls,0);
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,false); Draw(); Properties.SetInputEnabled(true);
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,true); Draw();
    TestTrue(TEXT("Same chart click with debugger input enabled still scrubs and pauses"),Model->SeekRevision>Revision && PauseCalls>0);
    ImGui::DestroyContext(Context); ImGui::SetCurrentContext(PreviousContext); Properties.SetInputEnabled(PreviousInput);
    Model->bStandaloneRecording=false; Model->Clear(); Model->Selected={}; Model->World=PreviousWorld; Model->RewindPause=PreviousPause; Model->RewindSeek=PreviousSeek;
    World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
    return true;
}

bool FGASCStateTreeCaptureTest::RunTest(const FString& Parameters)
{
    FGASC_StateTreeDebug Source;
    Source.Selected.Name=TEXT("Character from previous session"); Source.Selected.Instance=42;
    FGASC_STDebugRow Attempt; Attempt.Time=4; Attempt.Frame=100; Attempt.Instance=42;
    Attempt.Kind=EGASC_STDebugKind::Transition; Attempt.Event=EStateTreeTraceEventType::OnEvaluating;
    Attempt.Transition=7;
    Attempt.Asset=TEXT("/Game/Test/CapturedTree"); Attempt.Name=TEXT("Input.Attack"); Attempt.SourceState=0; Attempt.TargetState=1;
    Attempt.Data=TEXT("(Query=(Tags=(Input.Attack)),bPassed=True,Task=(Speed=300.00000))"); Attempt.Evaluation=0; Attempt.Node=2;
    Source.Rows.Add(Attempt); Source.Cursor=0; Source.TimelineEnd=4; Source.ScrubTime=4;
    FGASC_STDebugAsset Asset; Asset.Path=Attempt.Asset; Asset.Name=TEXT("CapturedTree"); Asset.DefaultParameters=TEXT("Speed = 300");
    FGASC_STDebugState Root; Root.Name=TEXT("Root"); FGASC_STDebugState Child; Child.Name=TEXT("Attack"); Child.Parent=0;
    FGASC_STDebugTransition ActiveTransition; ActiveTransition.Index=7; ActiveTransition.Target=1; ActiveTransition.Trigger=TEXT("OnEvent");
    FGASC_STDebugTransition Unattempted=ActiveTransition; Unattempted.Index=8;
    Root.Transitions={ActiveTransition,Unattempted};
    Asset.States={Root,Child}; Asset.Nodes.Add(2,{TEXT("Captured Task"),TEXT("TaskType"),TEXT("(Enabled=True)"),TEXT("Speed -> Task.Speed"),TEXT(""),TEXT("Speed = 300")});
    Source.Assets.Add(Asset.Path,Asset); Source.ParallelTrees.Add(43,{42,2,Asset.Path,TEXT("/Game/Test/ParallelTree")});
    auto First=Source.Selected; First.AssetPath=Asset.Path;
    auto Second=First; Second.Name=TEXT("Second recorded character"); Second.Instance=99;
    Source.Candidates={First,Second};
    auto OtherAttempt=Attempt; OtherAttempt.Instance=99; OtherAttempt.Evaluation=1; OtherAttempt.Data.ReplaceInline(TEXT("300.00000"),TEXT("600.00000"));
    Source.Rows.Add(OtherAttempt);
    const FString Path=FPaths::ProjectSavedDir()/TEXT("Automation/StateTreeRoundTrip.stcapture");
    TestTrue(TEXT("Save portable capture"),Source.SaveRecording(Path));
    FGASC_StateTreeDebug Loaded;
    TestTrue(TEXT("Load portable capture"),Loaded.LoadRecording(Path));
    TestTrue(TEXT("Replay is isolated from live recording"),Loaded.bOfflineRecording && !Loaded.bStandaloneRecording && !Loaded.bLive);
    TestEqual(TEXT("Recorded character identity survives without live UObject"),Loaded.Selected.Instance,uint64(42));
    TestEqual(TEXT("Captured task inputs preserved"),Loaded.Rows[0].Data,Attempt.Data);
    TestEqual(TEXT("Bindings preserved"),Loaded.Assets[Asset.Path].Nodes[2].Bindings,TEXT("Speed -> Task.Speed"));
    TestEqual(TEXT("Parallel instance relationship preserved"),Loaded.ParallelTrees[43].Parent,uint64(42));
    const auto Bound=Loaded.InspectBindings(Asset.Path,42,2,Loaded.Cursor);
    TestTrue(TEXT("Binding table resolves the actual captured destination value"),Bound.Num()==1 && Bound[0].Source==TEXT("Speed") && Bound[0].Value==TEXT("300.00000") && Bound[0].bCaptured);
    TArray<FGASC_STHierarchyNode> Nodes; TArray<int32> Roots; TArray<FGASC_STHierarchyEdge> Edges;
    Loaded.BuildHierarchy(Loaded.Cursor,Nodes,Roots,Edges);
    TestTrue(TEXT("Hierarchy reconstructed from saved definitions without original assets"),!Roots.IsEmpty() && Nodes.ContainsByPredicate([](const auto& N){return N.Label==TEXT("Attack");}));
    TestEqual(TEXT("Inspector retains all configured transitions"),Loaded.Assets[Asset.Path].States[0].Transitions.Num(),2);
    TestFalse(TEXT("Unattempted transitions excluded from hierarchy"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::Transition && N.Transition==8;}));
    TestTrue(TEXT("Current-frame attempted transition visible"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::Transition && N.Transition==7;}));
    TestEqual(TEXT("Capture includes all candidates"),Loaded.Candidates.Num(),2);
    Loaded.Cursor=Loaded.Rows.Num()-1; const double TimeBeforeSwitch=Loaded.ScrubTime;
    Loaded.Select(Loaded.Candidates[1]);
    TestEqual(TEXT("Switching archived characters preserves shared playhead"),Loaded.ScrubTime,TimeBeforeSwitch);
    const auto OtherBindings=Loaded.InspectBindings(Asset.Path,Loaded.Selected.Instance,2,Loaded.Cursor);
    TestTrue(TEXT("Second character uses its own same-asset values"),OtherBindings.Num()==1 && OtherBindings[0].Value==TEXT("600.00000"));
    TestFalse(TEXT("Other character's parallel children are excluded"),Loaded.IsSelectedInstance(43));
    TArray<FGASC_STDebugExecutionNode> Execution; TArray<int32> ExecutionRoots;
    Loaded.BuildExecutionTree(Loaded.Cursor,Execution,ExecutionRoots);
    TestTrue(TEXT("Execution path isolates the selected archived character"),!Execution.IsEmpty());
    for (const auto& N:Execution) TestEqual(TEXT("Execution row belongs to second character"),Loaded.Rows[N.Row].Instance,uint64(99));
    Loaded.Select(Loaded.Candidates[0]);
    TestTrue(TEXT("Switching back retains both character histories"),Loaded.Rows.Num()==2 && Loaded.IsSelectedInstance(43));
    const auto Properties=FGASC_StateTreeDebug::ParseInspectionValues(TEXT("(AbilityParams=(Value=/Engine/Transient.PropertyBag_123(Damage=50,Curve=\"/Game/Test/Curve.Curve\",Settings=(bEnabled=True,Description=\"A,B\"))))"));
    TestTrue(TEXT("Ability property bag fields split into individual rows"),Properties.ContainsByPredicate([](const auto& P){return P.Key==TEXT("AbilityParams.Value.Damage") && P.Value==TEXT("50");}));
    TestTrue(TEXT("Nested properties preserve quoted commas"),Properties.ContainsByPredicate([](const auto& P){return P.Key==TEXT("AbilityParams.Value.Settings.Description") && P.Value==TEXT("\"A,B\"");}));
    auto* Settings=GetMutableDefault<UGASC_StateTreeDebuggerSettings>(); const int32 PreviousPlaces=Settings->FloatDecimalPlaces;
    Settings->FloatDecimalPlaces=2;
    TestEqual(TEXT("Floats rounded for display only"),FGASC_StateTreeDebug::FormatInspectionValue(TEXT("300.123456f")),TEXT("300.12f"));
    TestEqual(TEXT("Asset paths remain unchanged"),FGASC_StateTreeDebug::FormatInspectionValue(TEXT("/Game/Version_1.234/Curve.Curve")),TEXT("/Game/Version_1.234/Curve.Curve"));
    Settings->FloatDecimalPlaces=3;
    TestEqual(TEXT("Project setting controls precision"),FGASC_StateTreeDebug::FormatInspectionValue(TEXT("1.23456")),TEXT("1.235")); Settings->FloatDecimalPlaces=PreviousPlaces;
    TArray<uint8> Bytes; FFileHelper::LoadFileToArray(Bytes,*Path); Bytes.Last()^=1;
    const FString Bad=Path+TEXT(".damaged"); FFileHelper::SaveArrayToFile(Bytes,*Bad);
    TestFalse(TEXT("Corrupt capture rejected"),Loaded.LoadRecording(Bad));
    TestEqual(TEXT("Failed load preserves current capture"),Loaded.Rows[0].Data,Attempt.Data);
    return true;
}

bool FGASCStateTreeRollingHistoryTest::RunTest(const FString& Parameters)
{
    FGASC_StateTreeDebug Model;
    TestTrue(TEXT("Follow live defaults enabled"),Model.bLive);
    TestTrue(TEXT("Follow Rewind defaults enabled"),Model.bFollowRewind);
    TestTrue(TEXT("Automatic expansion on manual scrub defaults enabled"),Model.bAutoExpandOnScrub);
    const double Length=GetDefault<UGASC_StateTreeDebuggerSettings>()->HistoryLengthSeconds;
    for (double Time:{0.,1.,Length,Length+1.})
    {
        FGASC_STDebugRow Row; Row.Time=Time; Row.Evaluation=0;
        Model.HistoryBytes+=sizeof(Row)+Row.Name.GetAllocatedSize()+Row.Data.GetAllocatedSize()+Row.Debug.GetAllocatedSize()+Row.Asset.GetAllocatedSize();
        Model.Rows.Add(MoveTemp(Row));
    }
    Model.Cursor=3;
    Model.TrimHistory(Length+1.);
    TestEqual(TEXT("Expired sample removed"),Model.Rows.Num(),3);
    TestEqual(TEXT("Sample exactly on duration boundary retained"),Model.Rows[0].Time,1.);
    TestEqual(TEXT("Playhead row remapped"),Model.Cursor,2);
    TestEqual(TEXT("Expired evaluation reference cleared"),Model.Rows.Last().Evaluation,INDEX_NONE);
    TestFalse(TEXT("Recording remains enabled after trimming"),Model.bLimitReached);
    TestEqual(TEXT("Inspector invalidation revision"),Model.HistoryRevision,uint64(1));
    return true;
}

bool FGASCStateTreeHistoryTest::RunTest(const FString& Parameters)
{
    auto CompileTree=[this]() -> UStateTree*
    {
        UStateTree* Tree=NewObject<UStateTree>();
        auto* Data=NewObject<UStateTreeEditorData>(Tree); Tree->EditorData=Data;
        Data->Schema=NewObject<UStateTreeComponentSchema>(Data);
        auto& Root=Data->AddSubTree(TEXT("IdenticalStateName"));
        Root.AddChildState(TEXT("NeverExecuted"));
        Root.AddTask<FGrantAbilityDynamicTask>().GetNode().AbilityClass=UGASCInputLatencyTestAbility::StaticClass();
        UE::PropertyBinding::FPropertyCreationDescriptor Property;
        Property.PropertyDesc=FPropertyBagPropertyDesc(TEXT("ConditionInput"),EPropertyBagPropertyType::Bool);
        TArray<UE::PropertyBinding::FPropertyCreationDescriptor> Properties{Property};
        Data->CreateRootProperties(Properties);
        auto& Enter=Root.AddEnterCondition<FStateTreeCompareBoolCondition>();
        auto& Condition=Root.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,EStateTreeTransitionType::Succeeded).AddCondition<FStateTreeCompareBoolCondition>();
        Data->GetEditorPropertyBindings()->AddBinding(FPropertyBindingPath(Data->GetRootParametersGuid(),TEXT("ConditionInput")),FPropertyBindingPath(Enter.ID,TEXT("bLeft")));
        Data->GetEditorPropertyBindings()->AddBinding(FPropertyBindingPath(Data->GetRootParametersGuid(),TEXT("ConditionInput")),FPropertyBindingPath(Condition.ID,TEXT("bLeft")));
        FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
        const bool Compiled=Compiler.Compile(*Tree);
        if (!Compiled) Log.DumpToLog(LogStateTree);
        return TestTrue(TEXT("Compile debugger fixture"),Compiled)?Tree:nullptr;
    };
    UStateTree* Root=CompileTree(); UStateTree* Linked=CompileTree();
    if (!Root || !Linked) return false;
    FGASC_StateTreeDebug Model;
    auto PushAsset=[&](const UStateTree* Asset,double Time,uint64 Frame)
    { Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceInstanceFrameEvent>(),Time,EStateTreeTraceEventType::Push,Asset),Time,Frame); };
    PushAsset(Root,1,10);
    const int32 Task=Root->GetStates()[0].TasksBegin, Condition=Root->GetStates()[0].EnterConditionsBegin;
    TestTrue(TEXT("Compiled binding paths are retained in the inspector"),Model.Assets[Root->GetPathName()].Nodes[Condition].Bindings.Contains(TEXT("ConditionInput")));
    TestTrue(TEXT("Unexecuted conditions retain inspectable configured inputs"),Model.Assets[Root->GetPathName()].Nodes[Condition].DefaultInstanceValues.Contains(TEXT("bLeft")));
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTaskEvent>(),1,FStateTreeIndex16(Task),EStateTreeTraceEventType::OnEntered,EStateTreeRunStatus::Running,TEXT("Task"),TEXT("Value=Before"),TEXT("")),1.001,10);
    const int32 Before=Model.Rows.Num()-1;
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceConditionEvent>(),1,FStateTreeIndex16(Condition),EStateTreeTraceEventType::Failed,TEXT("Condition"),TEXT("bLeft=false,bRight=true"),TEXT("")),1.002,10);
    TestTrue(TEXT("Failed conditions are explicitly failed"),Model.Rows.Last().bFailed);
    const auto* Transition=Root->GetTransitionFromIndex(FStateTreeIndex16(Root->GetStates()[0].TransitionsBegin));
    const FStateTreeTransitionSource Source(Root,FStateTreeIndex16(Root->GetStates()[0].TransitionsBegin),Transition->State,Transition->Priority);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTransitionEvent>(),1,Source,EStateTreeTraceEventType::OnEvaluating),1.003,10);
    const int32 Attempt=Model.Rows.Num()-1;
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceConditionEvent>(),1,FStateTreeIndex16(Transition->ConditionsBegin),EStateTreeTraceEventType::Failed,TEXT("Condition"),TEXT("bLeft=false"),TEXT("")),1.004,10);
    TestEqual(TEXT("Condition result is linked to its exact transition evaluation"),Model.Rows.Last().Evaluation,Attempt);
    TestFalse(TEXT("An evaluation alone is not a passed transition"),Model.Rows[Attempt].bPassed);
    const int32 BeforeAggregate=Model.Rows.Num()-1;
    TestEqual(TEXT("One failed OR term does not imply the aggregate transition failed"),Model.GetTransitionVerdict(Attempt,BeforeAggregate),0);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTransitionEvent>(),1,Source,EStateTreeTraceEventType::Passed),1.005,10);
    TestEqual(TEXT("Explicit aggregate pass wins over an individual failed condition"),Model.GetTransitionVerdict(Attempt,Model.Rows.Num()-1),1);
    TestEqual(TEXT("Scrubbing earlier cannot see the later aggregate verdict"),Model.GetTransitionVerdict(Attempt,BeforeAggregate),0);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTransitionEvent>(),1,Source,EStateTreeTraceEventType::OnEvaluating),1.006,10);
    const int32 SecondAttempt=Model.Rows.Num()-1;
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTransitionEvent>(),1,Source,EStateTreeTraceEventType::Failed),1.007,10);
    TestEqual(TEXT("Each repeated attempt retains its own failed verdict"),Model.GetTransitionVerdict(SecondAttempt,Model.Rows.Num()-1),-1);
    TestEqual(TEXT("A later attempt cannot recolor the earlier passed attempt"),Model.GetTransitionVerdict(Attempt,Model.Rows.Num()-1),1);
    TArray<FGASC_STDebugExecutionNode> ExecutionNodes; TArray<int32> ExecutionRoots;
    Model.BuildExecutionTree(BeforeAggregate,ExecutionNodes,ExecutionRoots);
    const int32 AttemptNode=ExecutionNodes.IndexOfByPredicate([&](const auto& Node){return !Node.bAssetBoundary && Node.Row==Attempt;});
    TestTrue(TEXT("Transition evaluation is a navigable execution-tree branch"),AttemptNode!=INDEX_NONE);
    if (AttemptNode!=INDEX_NONE) TestTrue(TEXT("Condition checks are nested below their owning attempt"),!ExecutionNodes[AttemptNode].Children.IsEmpty());
    const int32 EndOfFrame=Model.Rows.Num()-1;
    Model.Selected.Asset=Root;
    TArray<FGASC_STHierarchyNode> Hierarchy; TArray<int32> HierarchyRoots; TArray<FGASC_STHierarchyEdge> HierarchyEdges;
    Model.BuildHierarchy(BeforeAggregate,Hierarchy,HierarchyRoots,HierarchyEdges);
    TestTrue(TEXT("Complete hierarchy includes states with no execution events"),Hierarchy.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::State && N.Label==TEXT("NeverExecuted");}));
    TestEqual(TEXT("An attempted transition has an arrow before its verdict exists"),HierarchyEdges.Num(),1);
    if (!HierarchyEdges.IsEmpty()) TestEqual(TEXT("Scrubbing before the verdict leaves the hierarchy arrow attempted"),HierarchyEdges[0].Verdict,0);
    Model.BuildHierarchy(EndOfFrame,Hierarchy,HierarchyRoots,HierarchyEdges);
    TestEqual(TEXT("Repeated transition attempts retain separate arrows"),HierarchyEdges.Num(),2);
    if (HierarchyEdges.Num()==2) { TestEqual(TEXT("First arrow keeps its passed result"),HierarchyEdges[0].Verdict,1); TestEqual(TEXT("Second arrow keeps its failed result"),HierarchyEdges[1].Verdict,-1); }
    TArray<bool> Expand,FocusTargets;
    const int32 Focus=Model.BuildHierarchyFocus(EndOfFrame,Hierarchy,HierarchyEdges,Expand,FocusTargets);
    TestTrue(TEXT("Scrubbing focuses a recorded transition"),Hierarchy.IsValidIndex(Focus) && Hierarchy[Focus].Row==SecondAttempt);
    const int32 Dormant=Hierarchy.IndexOfByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::State && N.Label==TEXT("NeverExecuted");});
    TestTrue(TEXT("Inactive states outside attempted paths stay collapsed"),Dormant!=INDEX_NONE && !Expand[Dormant]);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTaskEvent>(),2,FStateTreeIndex16(Task),EStateTreeTraceEventType::OnTaskCompleted,EStateTreeRunStatus::Failed,TEXT("Task"),TEXT("Value=After"),TEXT("")),2.001,11);
    TestEqual(TEXT("Historical cursor never reads future task data"),Model.FindNode(Before,Root->GetPathName(),Task),Before);
    TestEqual(TEXT("Entry snapshot remains unchanged after completion"),Model.Rows[Before].Data,FString(TEXT("Value=Before")));
    TestFalse(TEXT("Future failure never recolors an earlier event"),Model.Rows[Before].bFailed);
    TestEqual(TEXT("Time lookup selects the last event in a recorded frame"),Model.FindAtTime(1),EndOfFrame);
    TestEqual(TEXT("Before recording has no fabricated state"),Model.FindAtTime(.5),INDEX_NONE);

    FStateTreeTraceActiveStatesEvent Active(2);
    FStateTreeTraceActiveStates::FAssetActiveStates PerAsset; PerAsset.WeakStateTree=Root; PerAsset.ActiveStates.Add(FStateTreeStateHandle(0));
    Active.ActiveStates.PerAssetStates.Add(PerAsset);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceActiveStatesEvent>(),Active),2.002,11);
    const int32 ActiveIndex=Model.Rows.Num()-1;
    FStateTreeTraceActiveStatesEvent Stopped(3);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceActiveStatesEvent>(),Stopped),3.001,12);
    TestEqual(TEXT("Stopped tree has an explicit empty hierarchy"),Model.FindActiveStates(Model.Rows.Num()-1),Model.Rows.Num()-1);
    TestTrue(TEXT("Stopped hierarchy does not inherit active states"),Model.Rows.Last().ActiveStates.IsEmpty());
    TestEqual(TEXT("Earlier hierarchy remains available"),Model.FindActiveStates(ActiveIndex),ActiveIndex);

    PushAsset(Root,4,13);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceStateEvent>(),4,FStateTreeIndex16(0),EStateTreeTraceEventType::Push),4.0001,13);
    const int32 LinkedOwner=Model.Rows.Num()-1;
    PushAsset(Linked,4,13);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTaskEvent>(),4,FStateTreeIndex16(Linked->GetStates()[0].TasksBegin),EStateTreeTraceEventType::OnEntered,EStateTreeRunStatus::Running,TEXT("Task"),TEXT("LinkedValue"),TEXT("")),4.001,13);
    TestEqual(TEXT("Linked asset node index cannot overwrite the root asset"),Model.Rows.Last().Asset,Linked->GetPathName());
    TestEqual(TEXT("Both compiled layouts are available"),Model.Assets.Num(),2);
    Model.BuildExecutionTree(Model.Rows.Num()-1,ExecutionNodes,ExecutionRoots);
    const int32 OwnerNode=ExecutionNodes.IndexOfByPredicate([&](const auto& Node){return !Node.bAssetBoundary && Node.Row==LinkedOwner;});
    const int32 LinkedBoundary=ExecutionNodes.IndexOfByPredicate([&](const auto& Node){return Node.bAssetBoundary && Model.Rows[Node.Row].Asset==Linked->GetPathName();});
    TestTrue(TEXT("Linked asset has an explicit execution-tree boundary"),LinkedBoundary!=INDEX_NONE);
    if (OwnerNode!=INDEX_NONE && LinkedBoundary!=INDEX_NONE) TestTrue(TEXT("Linked asset stays nested under its owning state"),ExecutionNodes[OwnerNode].Children.Contains(LinkedBoundary));
    TestEqual(TEXT("Root lookup remains separate from identical linked node index"),Model.Rows[Model.FindNode(Model.Rows.Num()-1,Root->GetPathName(),Task)].Data,FString(TEXT("Value=After")));
    // Same asset and node index in two independent parallel contexts must remain isolated.
    const int32 OriginalRows=Model.Rows.Num();
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceInstanceFrameEvent>(),5,EStateTreeTraceEventType::Push,Root),5,14,101);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTaskEvent>(),5,FStateTreeIndex16(Task),EStateTreeTraceEventType::OnTicking,EStateTreeRunStatus::Running,TEXT("ParallelA"),TEXT("InstanceA"),TEXT("")),5.001,14,101);
    const int32 ParallelA=Model.Rows.Num()-1;
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceInstanceFrameEvent>(),5,EStateTreeTraceEventType::Push,Root),5.0015,14,102);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceTaskEvent>(),5,FStateTreeIndex16(Task),EStateTreeTraceEventType::OnTicking,EStateTreeRunStatus::Failed,TEXT("ParallelB"),TEXT("InstanceB"),TEXT("")),5.002,14,102);
    TestEqual(TEXT("Same-asset parallel task data uses exact instance identity"),Model.FindNode(Model.Rows.Num()-1,Root->GetPathName(),Task,101),ParallelA);
    FGASC_STDebugRow EventRow; EventRow.Frame=20; EventRow.Name=TEXT("[Tag.Sent] Test.Event"); Model.Rows.Add(EventRow);
    const int32 FirstEvent=Model.Rows.Num()-1;
    EventRow.Frame=21; EventRow.Name=TEXT("[GAS.Event] Ignore.Me"); Model.Rows.Add(EventRow);
    TestFalse(TEXT("GAS broadcasts are excluded from the StateTree event panel/navigation"),Model.IsStateTreeEvent(Model.Rows.Num()-1));
    EventRow.Frame=22; EventRow.Name=TEXT("[Delegate.Broadcast] TestDelegate"); Model.Rows.Add(EventRow);
    const int32 LastEvent=Model.Rows.Num()-1;
    TestEqual(TEXT("Next event skips frames without StateTree event attempts"),Model.FindEventFrame(FirstEvent,1),LastEvent);
    TestEqual(TEXT("Previous event navigation is symmetric"),Model.FindEventFrame(LastEvent,-1),FirstEvent);
    Model.Rows.SetNum(OriginalRows); // Restore the original history for frame stepping/rendering below.
    Model.Cursor=Before;
    Model.SeekRow(Model.Rows.Num()-1);
    Model.StepFrame(-1);
    TestEqual(TEXT("Frame stepping respects recorded event frames"),Model.Rows[Model.Cursor].Frame,uint64(12));

    // Exercise the actual ImGui renderer with recorded data, without a GPU or gameplay viewport.
    auto Shared=FGASC_StateTreeDebug::Get();
    Shared->Clear(); Shared->Rows=Model.Rows; Shared->Assets=Model.Assets;
    Shared->Selected.Asset=Root; Shared->Selected.Name=TEXT("Debugger fixture character"); Shared->Cursor=BeforeAggregate;
    ImGuiContext* PreviousContext=ImGui::GetCurrentContext();
    ImGuiContext* Context=ImGui::CreateContext();
    ImGui::SetCurrentContext(Context);
    auto& IO=ImGui::GetIO(); IO.IniFilename=nullptr; IO.DisplaySize=ImVec2(1600,1000); IO.DeltaTime=1.f/60.f;
    unsigned char* Pixels=nullptr; int Width=0,Height=0;
    IO.Fonts->GetTexDataAsRGBA32(&Pixels,&Width,&Height);
    ImGui::NewFrame();
    {
        FGASC_StateTreeDebugPanel Panel(nullptr); bool Open=true; Panel.DrawDebugPanel(Open); Panel.DrawAuxiliaryPanels();
    }
    ImGui::Render();
    TestTrue(TEXT("Debugger produces renderable ImGui commands"),ImGui::GetDrawData() && ImGui::GetDrawData()->TotalVtxCount>0);
    ImGui::DestroyContext(Context); ImGui::SetCurrentContext(PreviousContext);
    Shared->Clear(); Shared->Selected={};
    return true;
}

class FGASCStateTreeTraceRoundTrip : public IAutomationLatentCommand
{
public:
    explicit FGASCStateTreeTraceRoundTrip(FAutomationTestBase* InTest,UStateTree* InTree)
        : Test(InTest),Tree(InTree),Model(MakeUnique<FGASC_StateTreeDebug>()),Started(FPlatformTime::Seconds())
    {
        World=UWorld::CreateWorld(EWorldType::Game,false);
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        Controller=World->SpawnActor<APlayerController>();
        auto* Pawn=World->SpawnActor<AGASCInputLatencyTestPawn>(); Controller->Possess(Pawn);
        Pawn->ASC->InitAbilityActorInfo(Pawn,Pawn);
        Model->World=World;
        FStateTreeExecutionContext Context(Controller,Tree.Get(),Instance);
        Context.SetContextDataByName(TEXT("Actor"),FStateTreeDataView(Controller));
        Context.Start();
        FGASC_STDebugCandidate Candidate; Candidate.Asset=Tree.Get(); Candidate.Instance=Context.GetInstanceDebugId().ToUint64(); Candidate.Name=TEXT("Roundtrip fixture");
        Model->Select(Candidate); Model->bRecordGhosts=false;
        Model->bRewindAttached=true; Model->RewindRecord=[] {return false;};
        Model->StartStandalone();
        Test->TestTrue(TEXT("Unavailable editor Rewind recording falls back to a local trace"),Model->bStandaloneRecording && !Model->bRewindAttached);
    }
    virtual bool Update() override
    {
        ++Frames;
        FStateTreeExecutionContext Context(Controller,Tree.Get(),Instance);
        Context.SetContextDataByName(TEXT("Actor"),FStateTreeDataView(Controller));
        Context.Tick(1.f/60.f);
        if (Frames%5==0) Context.SendEvent(FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered")));
        const bool HaveTask=Model->Rows.ContainsByPredicate([](const auto& Row){return Row.Kind==EGASC_STDebugKind::Task;});
        const bool HaveEvent=Model->Rows.ContainsByPredicate([](const auto& Row){return Row.Kind==EGASC_STDebugKind::Tag;});
        const bool HaveVerdict=Model->Rows.ContainsByPredicate([](const auto& Row){return Row.Kind==EGASC_STDebugKind::Transition && Row.Event==EStateTreeTraceEventType::Failed && Row.Evaluation!=INDEX_NONE;});
        const bool HaveParallel=Model->ParallelTrees.Num()==2 && Model->Rows.ContainsByPredicate([&](const auto& Row){return Model->ParallelTrees.Contains(Row.Instance) && Row.Kind==EGASC_STDebugKind::Task;});
        const bool HaveParameters=Model->Rows.ContainsByPredicate([](const auto& Row){return Row.Kind==EGASC_STDebugKind::Parameters && Row.Data.Contains(TEXT("ConditionInput"));});
        const bool HaveQueryInputs=Model->Rows.ContainsByPredicate([](const auto& Row){return Row.Kind==EGASC_STDebugKind::Condition && Row.Debug.Contains(TEXT("Input tags:")) && Row.Debug.Contains(TEXT("Query tags: Input.StateTree.Evade.Triggered")) && Row.Data.Contains(TEXT("TagQuery"));});
        if ((!HaveTask || !HaveEvent || !HaveVerdict || !HaveParallel || !HaveParameters || !HaveQueryInputs) && FPlatformTime::Seconds()-Started<20.0) return false;
        Test->TestTrue(TEXT("Live trace contains real task snapshots"),HaveTask);
        Test->TestTrue(TEXT("Live trace contains gameplay-tag broadcasts"),HaveEvent);
        Test->TestTrue(TEXT("Live trace contains the engine's aggregate transition verdict"),HaveVerdict);
        Test->TestTrue(TEXT("Live trace identifies compiled tree asset"),Model->Assets.Contains(Tree->GetPathName()));
        Test->TestTrue(TEXT("Recording begun after Start discovers both same-asset parallel instances and their tasks"),HaveParallel);
        Test->TestTrue(TEXT("Live recording captures runtime global parameter values"),HaveParameters);
        Test->TestTrue(TEXT("Tag-query inspection retains readable evaluated tags and full instance data"),HaveQueryInputs);
        if (HaveParallel)
        {
            TArray<FGASC_STDebugExecutionNode> Nodes; TArray<int32> Roots;
            Model->BuildExecutionTree(Model->Rows.Num()-1,Nodes,Roots);
            int32 Attached=0;
            for (const auto& Node:Nodes)
                if (!Node.bAssetBoundary && Model->Rows[Node.Row].Kind==EGASC_STDebugKind::Task)
                    for (int32 Child:Node.Children)
                        if (Nodes[Child].bAssetBoundary && Model->ParallelTrees.Contains(Model->Rows[Nodes[Child].Row].Instance)) ++Attached;
            Test->TestTrue(TEXT("Parallel execution branches attach to their owning parent tasks"),Attached>=2);
            TArray<FGASC_STHierarchyNode> Hierarchy; TArray<int32> HierarchyRoots; TArray<FGASC_STHierarchyEdge> Edges;
            Model->BuildHierarchy(Model->Rows.Num()-1,Hierarchy,HierarchyRoots,Edges);
            TArray<bool> Expand,Targets; Model->BuildHierarchyFocus(Model->Rows.Num()-1,Hierarchy,Edges,Expand,Targets);
            TArray<int32> Parents; Parents.Init(INDEX_NONE,Hierarchy.Num());
            for (int32 N=0; N<Hierarchy.Num(); ++N) for (int32 Child:Hierarchy[N].Children) Parents[Child]=N;
            int32 ActiveParallelStates=0;
            for (int32 N=0; N<Hierarchy.Num(); ++N)
                if (Hierarchy[N].Kind==EGASC_STHierarchyKind::State && Hierarchy[N].bActive && Model->ParallelTrees.Contains(Hierarchy[N].Instance))
                {
                    ++ActiveParallelStates;
                    for (int32 P=N; P!=INDEX_NONE; P=Parents[P]) Test->TestTrue(TEXT("Scrubbing opens the complete path to active parallel states"),Expand[P]);
                }
            Test->TestTrue(TEXT("Focus planning includes active states in parallel instances"),ActiveParallelStates>=2);
        }
        Context.Stop(); Model->StopStandalone(); Model.Reset();
        World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
        return true;
    }
private:
    FAutomationTestBase* Test;
    TStrongObjectPtr<UStateTree> Tree;
    UWorld* World=nullptr;
    APlayerController* Controller=nullptr;
    FStateTreeInstanceData Instance;
    TUniquePtr<FGASC_StateTreeDebug> Model;
    double Started;
    int32 Frames=0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeTraceRoundTripTest,"GASCourse.StateTreeDebug.LiveTraceRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCStateTreeTraceRoundTripTest::RunTest(const FString& Parameters)
{
    auto* Child=NewObject<UStateTree>(); auto* ChildData=NewObject<UStateTreeEditorData>(Child); Child->EditorData=ChildData;
    ChildData->Schema=NewObject<UStateTreeComponentSchema>(ChildData);
    ChildData->AddSubTree(TEXT("ParallelRoot")).AddTask<FGrantAbilityDynamicTask>().GetNode().AbilityClass=UGASCInputLatencyTestAbility::StaticClass();
    FStateTreeCompilerLog ChildLog; FStateTreeCompiler ChildCompiler(ChildLog);
    if (!TestTrue(TEXT("Compile parallel trace fixture"),ChildCompiler.Compile(*Child))) return false;
    auto* Tree=NewObject<UStateTree>(); auto* Data=NewObject<UStateTreeEditorData>(Tree); Tree->EditorData=Data;
    Data->Schema=NewObject<UStateTreeComponentSchema>(Data);
    auto& Root=Data->AddSubTree(TEXT("TraceRoot"));
    Root.AddTask<FGrantAbilityDynamicTask>().GetNode().AbilityClass=UGASCInputLatencyTestAbility::StaticClass();
    Root.AddTask<FStateTreeRunParallelStateTreeTask>().GetInstanceData().StateTree.SetStateTree(Child);
    Root.AddTask<FStateTreeRunParallelStateTreeTask>().GetInstanceData().StateTree.SetStateTree(Child);
    UE::PropertyBinding::FPropertyCreationDescriptor Property;
    Property.PropertyDesc=FPropertyBagPropertyDesc(TEXT("ConditionInput"),EPropertyBagPropertyType::Bool);
    TArray<UE::PropertyBinding::FPropertyCreationDescriptor> Properties{Property}; Data->CreateRootProperties(Properties);
    auto& Transition=Root.AddTransition(EStateTreeTransitionTrigger::OnTick,EStateTreeTransitionType::Succeeded);
    auto& Query=Transition.AddCondition<FGASCGameplayTagQueryCondition>().GetInstanceData();
    Query.bUseAlternateTagContainer=true;
    const FGameplayTag QueryTag=FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered"));
    Query.AlternativeTagContainer.AddTag(QueryTag); Query.TagQuery=FGameplayTagQuery::MakeQuery_MatchTag(QueryTag);
    auto& Condition=Transition.AddCondition<FStateTreeCompareBoolCondition>();
    Condition.GetInstanceData().bRight=true;
    Data->GetEditorPropertyBindings()->AddBinding(FPropertyBindingPath(Data->GetRootParametersGuid(),TEXT("ConditionInput")),FPropertyBindingPath(Condition.ID,TEXT("bLeft")));
    FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
    if (!TestTrue(TEXT("Compile trace fixture"),Compiler.Compile(*Tree))) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FGASCStateTreeTraceRoundTrip(this,Tree));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeCompleteHierarchyTest,"GASCourse.StateTreeDebug.CompleteHierarchyAndPauseOnSeek",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCStateTreeCompleteHierarchyTest::RunTest(const FString& Parameters)
{
    auto* Leaf=NewObject<UStateTree>(); auto* LeafData=NewObject<UStateTreeEditorData>(Leaf); Leaf->EditorData=LeafData;
    LeafData->Schema=NewObject<UStateTreeComponentSchema>(LeafData);
    LeafData->AddSubTree(TEXT("ChildRoot")).AddChildState(TEXT("UnvisitedChildState"));
    FStateTreeCompilerLog LeafLog; FStateTreeCompiler LeafCompiler(LeafLog);
    if (!TestTrue(TEXT("Compile referenced asset fixture"),LeafCompiler.Compile(*Leaf))) return false;
    auto* Tree=NewObject<UStateTree>(); auto* Data=NewObject<UStateTreeEditorData>(Tree); Tree->EditorData=Data;
    Data->Schema=NewObject<UStateTreeComponentSchema>(Data);
    auto& Root=Data->AddSubTree(TEXT("Root"));
    UE::PropertyBinding::FPropertyCreationDescriptor Property;
    Property.PropertyDesc=FPropertyBagPropertyDesc(TEXT("InspectParameter"),EPropertyBagPropertyType::Bool);
    TArray<UE::PropertyBinding::FPropertyCreationDescriptor> Properties{Property}; Data->CreateRootProperties(Properties);
    auto& Enter=Root.AddEnterCondition<FStateTreeCompareBoolCondition>();
    Data->GetEditorPropertyBindings()->AddBinding(FPropertyBindingPath(Data->GetRootParametersGuid(),TEXT("InspectParameter")),FPropertyBindingPath(Enter.ID,TEXT("bLeft")));
    Root.AddTask<FStateTreeRunParallelStateTreeTask>().GetInstanceData().StateTree.SetStateTree(Leaf);
    Root.AddTransition(EStateTreeTransitionTrigger::OnTick,EStateTreeTransitionType::Succeeded);
    Root.AddChildState(TEXT("LinkedAsset"),EStateTreeStateType::LinkedAsset).SetLinkedStateAsset(Leaf);
    FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
    if (!TestTrue(TEXT("Compile full hierarchy fixture"),Compiler.Compile(*Tree))) return false;
    FGASC_StateTreeDebug Model; Model.Selected.Asset=Tree; Model.Selected.Instance=100; Model.CaptureAsset(Tree);
    TestTrue(TEXT("Parameter defaults include fields equal to their type's default value"),Model.Assets[Tree->GetPathName()].DefaultParameters.Contains(TEXT("InspectParameter")));
    TestTrue(TEXT("Capturing the root eagerly captures its referenced assets"),Model.Assets.Contains(Leaf->GetPathName()));
    TArray<FGASC_STHierarchyNode> Nodes; TArray<int32> Roots; TArray<FGASC_STHierarchyEdge> Edges;
    Model.BuildHierarchy(INDEX_NONE,Nodes,Roots,Edges);
    const int32 RootNode=Nodes.IndexOfByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::State && N.Label==TEXT("Root");});
    if (TestTrue(TEXT("Full hierarchy includes the root state"),RootNode!=INDEX_NONE))
    {
        const auto& Children=Nodes[RootNode].Children;
        if (TestTrue(TEXT("State includes condition/task/transition groups"),Children.Num()>=3))
        {
            TestEqual(TEXT("Enter conditions appear first"),Nodes[Children[0]].Label,FString(TEXT("Enter conditions")));
            TestEqual(TEXT("Tasks appear second"),Nodes[Children[1]].Label,FString(TEXT("Tasks")));
            TestEqual(TEXT("Transitions appear third"),Nodes[Children[2]].Label,FString(TEXT("Transitions")));
        }
    }
    TestTrue(TEXT("Linked asset hierarchy exists before the link executes"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::Asset && N.Label.StartsWith(TEXT("Linked StateTree:"));}));
    TestTrue(TEXT("Configured parallel asset hierarchy exists before its instance starts"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::Asset && N.Label.StartsWith(TEXT("Parallel StateTree:")) && !N.bHasInstance;}));
    TestTrue(TEXT("Unvisited referenced states remain visible"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::State && N.Label==TEXT("UnvisitedChildState") && !N.bActive;}));
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceInstanceFrameEvent>(),1,EStateTreeTraceEventType::Push,Tree),1,1);
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceLogEvent>(),1,ELogVerbosity::Verbose,TEXT("[Parameters] Value=Before")),1.001,1,100);
    const int32 BeforeParameters=Model.Rows.Num()-1;
    Model.Append(FStateTreeTraceEventVariantType(TInPlaceType<FStateTreeTraceLogEvent>(),2,ELogVerbosity::Verbose,TEXT("[Parameters] Value=After")),2.001,2,100);
    TestEqual(TEXT("Parameter inspection does not read values from the future"),Model.FindParameters(BeforeParameters,Tree->GetPathName(),100),BeforeParameters);
    TestEqual(TEXT("Parameter inspection isolates parallel instances of the same asset"),Model.FindParameters(Model.Rows.Num()-1,Tree->GetPathName(),200),INDEX_NONE);
    bool Paused=false; int32 PauseCalls=0;
    Model.RewindPause=[&](bool Value){Paused=Value; ++PauseCalls; return true;};
    Model.RewindSeek=[](double){return false;};
    Model.bRewindAttached=true;
    Model.SeekRow(0);
    TestTrue(TEXT("Moving the playhead pauses playback before seeking"),Paused && PauseCalls==1 && !Model.bLive);
    TestEqual(TEXT("A seek waits for the editor pause to propagate"),Model.PendingRewindSeek,1.0);
    Model.SeekRow(0,false);
    TestFalse(TEXT("Execution/event button seeks preserve the hierarchy scroll position"),Model.bAutoScrollHierarchy);
    Model.SeekRow(0);
    TestTrue(TEXT("Manual timeline scrubbing restores automatic hierarchy focus"),Model.bAutoScrollHierarchy);
    TestFalse(TEXT("Hierarchy asset labels omit numeric instance identifiers"),Nodes.ContainsByPredicate([](const auto& N){return N.Kind==EGASC_STHierarchyKind::Asset && N.Label.Contains(TEXT("[instance "));}));
    Model.SetPlaybackPaused(false);
    TestTrue(TEXT("Resume clears any pending scrub and follows playback"),!Paused && Model.bLive && Model.PendingRewindSeek<0);
    Model.bRewindAttached=false;
    int32 UnrelatedSeekCalls=0,UnrelatedStepCalls=0;
    Model.RewindSeek=[&](double){++UnrelatedSeekCalls; return true;};
    Model.RewindStep=[&](int32){++UnrelatedStepCalls; return true;};
    Model.SeekRow(0); Model.StepFrame(1);
    TestTrue(TEXT("Local editor fallback does not seek an unrelated Rewind session"),UnrelatedSeekCalls==0 && UnrelatedStepCalls==0 && Model.PendingRewindSeek<0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeCandidatesTest,"GASCourse.StateTreeDebug.StandardComponentCandidates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeEditorWorldTest,"GASCourse.StateTreeDebug.EditorUsesPIEWorld",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCStateTreeEditorWorldTest::RunTest(const FString& Parameters)
{
    auto Compile=[this](const TCHAR* Name)
    {
        UStateTree* Tree=NewObject<UStateTree>(); auto* Data=NewObject<UStateTreeEditorData>(Tree); Tree->EditorData=Data;
        Data->Schema=NewObject<UStateTreeComponentSchema>(Data); Data->AddSubTree(Name);
        FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log); TestTrue(TEXT("Compile editor-world fixture"),Compiler.Compile(*Tree)); return Tree;
    };
    UStateTree* EditorTree=Compile(TEXT("EditorTemplateRoot")); UStateTree* PlayTree=Compile(TEXT("RuntimePlayerRoot"));
    auto* EditWorld=UWorld::CreateWorld(EWorldType::EditorPreview,false); auto* PlayWorld=UWorld::CreateWorld(EWorldType::PIE,false);
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(EditWorld);
    auto& PlayContext=GEngine->CreateNewWorldContext(EWorldType::PIE); PlayContext.PIEInstance=99; PlayContext.SetCurrentWorld(PlayWorld);
    auto* EditorActor=EditWorld->SpawnActor<AActor>(); auto* EditorComponent=NewObject<UStateTreeComponent>(EditorActor); EditorComponent->SetStateTree(EditorTree); EditorComponent->RegisterComponent();
    auto* Controller=PlayWorld->SpawnActor<APlayerController>(); auto* Pawn=PlayWorld->SpawnActor<APawn>(); Controller->Possess(Pawn);
    auto* RuntimeComponent=NewObject<UStateTreeComponent>(Controller); RuntimeComponent->SetStateTree(PlayTree); RuntimeComponent->RegisterComponent();
    FGASC_StateTreeDebug Model; Model.RefreshCandidates(EditWorld);
    TestTrue(TEXT("Initial editor template candidate exists"),Model.Selected.Component.Get()==EditorComponent);
    const auto Shared=FGASC_StateTreeDebug::Get();
    TestTrue(TEXT("Editor world resolver is installed before recording starts"),bool(Shared->ResolveLiveWorld));
    if (Shared->ResolveLiveWorld)
    {
        UWorld* Resolved=Shared->ResolveLiveWorld(EditWorld);
        TestTrue(TEXT("Viewer switches from editor templates to the PIE world"),Resolved==PlayWorld);
        Model.RefreshCandidates(Resolved);
        TestTrue(TEXT("Stale editor selection is replaced by the actual PIE player"),Model.Selected.Component.Get()==RuntimeComponent && Model.Selected.Actor.Get()==Pawn);
        TArray<FGASC_STHierarchyNode> Nodes; TArray<int32> Roots; TArray<FGASC_STHierarchyEdge> Edges;
        Model.BuildHierarchy(INDEX_NONE,Nodes,Roots,Edges);
        TestTrue(TEXT("Hierarchy uses the running player's asset rather than editor template"),Nodes.ContainsByPredicate([](const auto& N){return N.Label==TEXT("RuntimePlayerRoot");}));
        TestFalse(TEXT("Editor template hierarchy is not mixed into PIE"),Nodes.ContainsByPredicate([](const auto& N){return N.Label==TEXT("EditorTemplateRoot");}));
        Model.Candidates[0].Instance=42; Model.Select(Model.Candidates[0]);
        FGASC_STDebugRow Row; Row.Instance=42; Row.Asset=PlayTree->GetPathName(); Row.Time=1; Row.Frame=1;
        Model.Rows.Add(Row); Model.Cursor=0;
        TestTrue(TEXT("Save PIE identities before ending the session"),Model.SaveRecording(FPaths::ProjectSavedDir()/TEXT("Automation/EditorPIEIdentities.stcapture")));
        Model.bLive=false; Model.RefreshCandidates(EditWorld);
        TestTrue(TEXT("Returning to the editor retains captured PIE characters"),Model.Selected.Instance==42 && Model.Selected.bRecordedOnly && Model.Selected.Asset.Get()==PlayTree);
    }
    EditWorld->DestroyWorld(false); GEngine->DestroyWorldContext(EditWorld); PlayWorld->DestroyWorld(false); GEngine->DestroyWorldContext(PlayWorld);
    return true;
}
bool FGASCStateTreeCandidatesTest::RunTest(const FString& Parameters)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    UWorld* OtherWorld=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(OtherWorld);
    auto* Controller=World->SpawnActor<APlayerController>();
    auto* Pawn=World->SpawnActor<APawn>(); Controller->Possess(Pawn);
    auto* Component=NewObject<UStateTreeComponent>(Controller); Component->RegisterComponent();
    auto* Other=OtherWorld->SpawnActor<APawn>();
    auto* OtherComponent=NewObject<UStateTreeComponent>(Other); OtherComponent->RegisterComponent();
    FGASC_StateTreeDebug Model; Model.RefreshCandidates(World);
    TestEqual(TEXT("Only this world's components appear"),Model.Candidates.Num(),1);
    if (!Model.Candidates.IsEmpty())
    {
        TestTrue(TEXT("Standard controller component maps to the possessed character"),Model.Candidates[0].Actor.Get()==Pawn);
        TestTrue(TEXT("Candidate retains exact component identity"),Model.Candidates[0].Component.Get()==Component);
    }
    auto* Replacement=World->SpawnActor<APawn>(); Controller->Possess(Replacement); Model.RefreshCandidates(World);
    TestTrue(TEXT("Possession changes refresh the selected character without losing component identity"),Model.Selected.Actor.Get()==Replacement);
    World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
    OtherWorld->DestroyWorld(false); GEngine->DestroyWorldContext(OtherWorld);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCStateTreeTimelineScrubbingTest,"GASCourse.StateTreeDebug.TimelineScrubbing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCStateTreeTimelineScrubbingTest::RunTest(const FString& Parameters)
{
    auto Model=MakeShared<FGASC_StateTreeDebug>(); Model->bOfflineRecording=true; Model->bLive=false;
    FGASC_STDebugRow A; A.Time=1; A.Frame=100;
    FGASC_STDebugRow B; B.Time=3; B.Frame=220;
    Model->Rows={A,B}; Model->TimelineEnd=4;
    for (uint64 Frame=40; Frame<=280; ++Frame) Model->RecordedFrames.Add({double(Frame-40)/60.,Frame});
    Model->SeekTime(2.345678);
    TestEqual(TEXT("Time seeks retain precision between sparse events"),Model->ScrubTime,2.345678);
    TestEqual(TEXT("Inspector uses the latest event before playhead"),Model->Cursor,0);
    Model->SeekFrame(160);
    TestEqual(TEXT("Frame without StateTree events can be selected"),Model->GetScrubFrame(),uint64(160));
    Model->SeekTime(.5);
    TestEqual(TEXT("Time before first execution event remains inspectable"),Model->Cursor,INDEX_NONE);
    uint64 First,Last; Model->GetFrameRange(First,Last);
    TestTrue(TEXT("Frame range includes quiet recording frames"),First==40 && Last==280);
    Model->SeekTime(2.345678);
    const FString Capture=FPaths::ProjectSavedDir()/TEXT("Automation/ContinuousPlayhead.stcapture");
    TestTrue(TEXT("Save continuous playhead"),Model->SaveRecording(Capture));
    FGASC_StateTreeDebug Loaded;
    TestTrue(TEXT("Reload continuous playhead"),Loaded.LoadRecording(Capture));
    TestEqual(TEXT("Saved playhead does not snap to an event"),Loaded.ScrubTime,2.345678);
    ImGuiContext* Previous=ImGui::GetCurrentContext(); ImGuiContext* Context=ImGui::CreateContext();
    ImGui::SetCurrentContext(Context);
    auto& IO=ImGui::GetIO(); IO.IniFilename=nullptr; IO.DisplaySize=ImVec2(1200,600); IO.DeltaTime=1.f/60.f;
    unsigned char* Pixels; int Width,Height; IO.Fonts->GetTexDataAsRGBA32(&Pixels,&Width,&Height);
    FGASC_StateTreeDebugPanel Panel(nullptr); Panel.Model=Model; Panel.bHadDebuggerInput=true;
    auto* Settings=GetMutableDefault<UGASC_StateTreeDebuggerSettings>(); const int OldDecimals=Settings->FloatDecimalPlaces;
    Settings->FloatDecimalPlaces=0;
    auto Draw=[&]()
    {
        ImGui::NewFrame(); ImGui::SetNextWindowPos(ImVec2(0,0)); ImGui::SetNextWindowSize(ImVec2(1100,400));
        ImGui::Begin("Timeline interaction fixture"); ImGui::PushItemWidth(-FLT_MIN); Panel.DrawTimeline(); ImGui::PopItemWidth();
        ImGui::End(); ImGui::Render();
    };
    Draw();
    auto* Window=ImGui::FindWindowByName("Timeline interaction fixture");
    const float Left=Window->WorkRect.Min.x,Right=Window->WorkRect.Max.x;
    const float RowHeight=ImGui::GetFrameHeight()+ImGui::GetStyle().ItemSpacing.y;
    const float TimeY=Window->WorkRect.Min.y+2*RowHeight+ImGui::GetFrameHeight()/2;
    const float FrameY=TimeY-RowHeight;
    Model->bLive=true;
    IO.AddMousePosEvent(Left+(Right-Left)*.46f,FrameY); Draw();
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,true); Draw();
    TestTrue(TEXT("Frame slider pauses playback on activation"),!Model->bLive && Model->bTimelineScrubbing);
    const uint64 DragStart=Model->GetScrubFrame();
    IO.AddMousePosEvent(Left+(Right-Left)*.55f,FrameY); Draw();
    TestTrue(TEXT("Frame drag selects quiet recorded frames"),Model->GetScrubFrame()>DragStart && Model->GetScrubFrame()!=100 && Model->GetScrubFrame()!=220);
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,false); Draw();
    IO.AddMousePosEvent(Left+(Right-Left)*.43f,TimeY); Draw();
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,true); Draw();
    TestTrue(TEXT("Time slider owns drag"),Model->bTimelineScrubbing);
    const double Start=Model->ScrubTime;
    IO.AddMousePosEvent(Left+(Right-Left)*.61f,TimeY); Draw();
    TestTrue(TEXT("Held drag moves through event gap"),Model->ScrubTime>Start+.5 && Model->ScrubTime<3);
    TestTrue(TEXT("Display precision does not quantize seeks to whole seconds"),FMath::Abs(Model->ScrubTime-FMath::RoundToDouble(Model->ScrubTime))>.01);
    IO.AddMousePosEvent(Left+(Right-Left)*.32f,TimeY); Draw();
    TestTrue(TEXT("Held drag moves backwards"),Model->ScrubTime<Start);
    IO.AddMouseButtonEvent(ImGuiMouseButton_Left,false); Draw();
    TestFalse(TEXT("Releasing slider releases playhead ownership"),Model->bTimelineScrubbing);
    Settings->FloatDecimalPlaces=OldDecimals;
    ImGui::DestroyContext(Context); ImGui::SetCurrentContext(Previous);
    return true;
}
#endif
