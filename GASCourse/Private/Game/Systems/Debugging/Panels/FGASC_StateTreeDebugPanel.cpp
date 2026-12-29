#include "Game/Systems/Debugging/Panels/FGASC_StateTreeDebugPanel.h"
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
#include "imgui.h"
#include "Engine/World.h"
#include "StateTree.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "ImGuiDelegates.h"
#include "ImGuiModule.h"
#include "Internationalization/Regex.h"
#include "Game/DeveloperSettings/GASC_StateTreeDebuggerSettings.h"

namespace GASCStateTreeUI
{
    constexpr ImU32 Green = IM_COL32(80, 220, 110, 255), Red = IM_COL32(245, 75, 75, 255);
    constexpr ImU32 Yellow = IM_COL32(255, 220, 65, 255), Neutral = IM_COL32(135, 145, 160, 255);
    constexpr ImU32 SourceBlue = IM_COL32(135, 210, 255, 255);
    static ImU32 Color(const FGASC_STDebugRow& Row) { return Row.bFailed ? Red : Row.bPassed ? Green : Neutral; }
    static void Text(const FString& Value) { ImGui::TextUnformatted(TCHAR_TO_UTF8(*Value)); }
    static void Wrapped(const FString& Value) { ImGui::PushTextWrapPos(0); Text(FGASC_StateTreeDebug::FormatInspectionValue(Value)); ImGui::PopTextWrapPos(); }
    static void PropertyValue(const FString& Value)
    {
        Wrapped(Value);
#if WITH_EDITOR
        if (!FGASC_StateTreeDebug::Get()->OpenAsset) return;
        static const FRegexPattern Pattern(TEXT("(/[A-Za-z0-9_/-]+\\.[A-Za-z0-9_]+)"));
        FRegexMatcher Matcher(Pattern,Value); TSet<FString> Seen;
        while (Matcher.FindNext())
        {
            FString Path=Matcher.GetCaptureGroup(1);
            if (Path.StartsWith(TEXT("/Script/")) || Path.StartsWith(TEXT("/Engine/Transient")) || Seen.Contains(Path)) continue;
            Seen.Add(Path);
            if (Path.EndsWith(TEXT("_C"))) Path.LeftChopInline(2);
            ImGui::PushID(TCHAR_TO_UTF8(*Path)); ImGui::PushStyleColor(ImGuiCol_Text,SourceBlue);
            const FString Label=TEXT("Open asset: ")+FPaths::GetCleanFilename(Path);
            const ImVec2 Size=ImGui::CalcTextSize(TCHAR_TO_UTF8(*Label));
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Label),false,0,Size)) FGASC_StateTreeDebug::Get()->OpenAsset(Path);
            const ImVec2 Min=ImGui::GetItemRectMin(),Max=ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(Min.x,Max.y-1),ImVec2(Max.x,Max.y-1),SourceBlue);
            ImGui::PopStyleColor(); ImGui::PopID();
        }
#endif
    }
    static void InstanceValues(const FString& Values)
    {
        if (Values.IsEmpty()) { ImGui::TextDisabled("No captured values."); return; }
        const auto Properties=FGASC_StateTreeDebug::ParseInspectionValues(Values);
        if (ImGui::BeginTable("InstancePropertyValues",2,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Property",ImGuiTableColumnFlags_WidthStretch,.32f);
            ImGui::TableSetupColumn("Value",ImGuiTableColumnFlags_WidthStretch,.68f); ImGui::TableHeadersRow();
            for (const auto& Property:Properties) { ImGui::PushID(TCHAR_TO_UTF8(*Property.Key)); ImGui::TableNextRow(); ImGui::TableNextColumn(); Wrapped(Property.Key); ImGui::TableNextColumn(); PropertyValue(Property.Value); ImGui::PopID(); }
            ImGui::EndTable();
        }
    }
    static void Parameters(const FString& Values)
    {
        if (Values.IsEmpty()) { ImGui::TextDisabled("No global parameters."); return; }
        TArray<FString> Lines; Values.ParseIntoArrayLines(Lines,true);
        if (ImGui::BeginTable("GlobalParameterValues",2,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Parameter",ImGuiTableColumnFlags_WidthStretch,.32f);
            ImGui::TableSetupColumn("Value",ImGuiTableColumnFlags_WidthStretch,.68f); ImGui::TableHeadersRow();
            for (const auto& Line:Lines)
            {
                const int32 Split=Line.Find(TEXT(" = "));
                ImGui::TableNextRow(); ImGui::TableNextColumn(); Wrapped(Split==INDEX_NONE?TEXT("Parameters"):Line.Left(Split));
                ImGui::TableNextColumn(); ImGui::PushID(TCHAR_TO_UTF8(*Line)); PropertyValue(Split==INDEX_NONE?Line:Line.Mid(Split+3)); ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    static void AssetMenu(FGASC_StateTreeDebug& Model,const FString& Path)
    {
        if (Model.OpenAsset && ImGui::BeginPopupContextItem("StateTreeAssetActions"))
        {
            if (ImGui::MenuItem("Open StateTree asset in editor")) Model.OpenAsset(Path);
            ImGui::EndPopup();
        }
    }
    static FString StateKey(const FString& Asset, int32 Index) { return Asset + TEXT("#") + FString::FromInt(Index); }
    static FString TaskStatus(const FGASC_STDebugRow& Row)
    {
        if (Row.Event == EStateTreeTraceEventType::OnExited || Row.Event == EStateTreeTraceEventType::OnTreeStopped)
            return Row.Status==EStateTreeRunStatus::Failed?TEXT("Inactive / exited after failure"):TEXT("Inactive / exited");
        if (Row.Status == EStateTreeRunStatus::Failed) return TEXT("Finished / failed");
        if (Row.Status == EStateTreeRunStatus::Succeeded) return TEXT("Finished / succeeded");
        if (Row.Status == EStateTreeRunStatus::Running) return TEXT("Active / running");
        return Row.Result;
    }
}

FGASC_StateTreeDebugPanel::FGASC_StateTreeDebugPanel(UWorld* InWorld,bool EmbeddedEditorViewer) : Model(FGASC_StateTreeDebug::Get()), PanelWorld(InWorld),bEmbeddedEditorViewer(EmbeddedEditorViewer)
{
    if (!Model->bOfflineRecording && Model->ResolveLiveWorld) PanelWorld=Model->ResolveLiveWorld(InWorld);
    Model->RefreshCandidates(PanelWorld.Get());
    FImGuiDelegates::OnExternalFileDrop().BindLambda([](const TArray<FString>& Paths)
    {
        for (const auto& Path:Paths) if (Path.EndsWith(TEXT(".stcapture")))
        { FGASC_StateTreeDebug::Get()->LoadRecording(Path); return true; }
        return false;
    });
}
void FGASC_StateTreeDebugPanel::UpdateCachedPawns(TArray<TWeakObjectPtr<APawn>> Pawns)
{
    CachedPawns = MoveTemp(Pawns);
    for (const auto& Pawn : CachedPawns) if (Pawn.IsValid()) { PanelWorld = Pawn->GetWorld(); break; }
}
void FGASC_StateTreeDebugPanel::OnDebugPanelClosed()
{ Model->bTimelineScrubbing=false; bRecordOnOpen=true; bHierarchyWasLive=true; Model->bGhosts = false; Model->DrawGhost(); }

bool FGASC_StateTreeDebugPanel::Matches(const FGASC_STDebugRow& Row) const
{
    if (bFailuresOnly && !Row.bFailed) return false;
    if (!Model->IsSelectedInstance(Row.Instance)) return false;
    if (KindFilter > 0 && int32(Row.Kind) != KindFilter - 1) return false;
    switch (CauseFilter)
    {
        case 1: if (!Row.Trigger.Contains(TEXT("OnTick")) && !(Row.Kind==EGASC_STDebugKind::Phase && Row.Name.Contains(TEXT("Tick")))) return false; break;
        case 2: if (!Row.Trigger.Contains(TEXT("OnStateCompleted")) && Row.Event!=EStateTreeTraceEventType::OnTaskCompleted && Row.Event!=EStateTreeTraceEventType::OnStateCompleted) return false; break;
        case 3: if (!Row.Trigger.Contains(TEXT("OnStateSucceeded")) && Row.Status!=EStateTreeRunStatus::Succeeded) return false; break;
        case 4: if (!Row.Trigger.Contains(TEXT("OnStateFailed")) && !Row.bFailed) return false; break;
        case 5: if (!Row.Trigger.Contains(TEXT("OnEvent")) && Row.Kind!=EGASC_STDebugKind::Tag) return false; break;
        case 6: if (!Row.Trigger.Contains(TEXT("OnDelegate")) && Row.Kind!=EGASC_STDebugKind::Delegate) return false; break;
    }
    const FString Search = UTF8_TO_TCHAR(Filter);
    return Search.IsEmpty() || Row.Name.Contains(Search) || Row.Result.Contains(Search) || Row.Data.Contains(Search) || Row.Asset.Contains(Search);
}

void FGASC_StateTreeDebugPanel::DrawDebugPanel(bool& bOpen)
{
    if (!ImGui::GetCurrentContext()) return;
    if (!Model->bOfflineRecording && Model->ResolveLiveWorld)
    {
        UWorld* LiveWorld=Model->ResolveLiveWorld(PanelWorld.Get());
        if (LiveWorld!=PanelWorld.Get()) { PanelWorld=LiveWorld; bRecordOnOpen=true; }
        if (LiveWorld!=Model->World.Get()) Model->RefreshCandidates(LiveWorld);
    }
    if (LastHistoryRevision!=Model->HistoryRevision)
    {
        LastHistoryRevision=Model->HistoryRevision;
        InspectedExecution=INDEX_NONE;
    }
    if (!Model->bOfflineRecording && bRecordOnOpen && bOpen && PanelWorld.IsValid() && PanelWorld->IsGameWorld())
    {
        bRecordOnOpen=false;
        Model->World=PanelWorld;
        Model->bLive=true; Model->bFollowRewind=true;
        if (!Model->bStandaloneRecording && !Model->bRewindRecording) Model->StartStandalone();
    }
    ImGui::SetNextWindowSize(ImVec2(1500, 900), ImGuiCond_FirstUseEver);
    Model->bTimelineScrubbing=false;
    if (!ImGui::Begin("StateTree Debugger", &bOpen,ImGuiWindowFlags_MenuBar)) { ImGui::End(); if (!bOpen) OnDebugPanelClosed(); return; }
    const bool DebuggerInput=bEmbeddedEditorViewer || (!PanelWorld.IsValid() || !PanelWorld->IsGameWorld()) || FImGuiModule::Get().GetProperties().IsInputEnabled();
    if (bHadDebuggerInput && !DebuggerInput) Model->PendingRewindSeek=-1;
    bHadDebuggerInput=DebuggerInput;
    ImGui::BeginDisabled(!DebuggerInput);
    if (ImGui::BeginMenuBar())
    {
      ImGui::SetNextWindowSizeConstraints(ImVec2(440,0),ImVec2(440,FLT_MAX));
      if (ImGui::BeginMenu("Recordings"))
      {
        if (ImGui::MenuItem("Save all characters capture...",nullptr,false,!Model->Rows.IsEmpty()))
        {
#if WITH_EDITOR
            const FString Path=Model->RecordingFileDialog(true);
#else
            const FString Path=Model->RecordingDirectory()/(TEXT("StateTree_")+FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))+TEXT(".stcapture"));
#endif
            if (!Path.IsEmpty()) Model->SaveRecording(Path);
        }
        if (ImGui::MenuItem("Load capture..."))
        { const FString Path=Model->RecordingFileDialog(false); if (!Path.IsEmpty()) Model->LoadRecording(Path); }
        ImGui::SetNextWindowSizeConstraints(ImVec2(440,0),ImVec2(440,FLT_MAX));
        if (ImGui::BeginMenu("Saved captures"))
        {
            TArray<FString> Files; IFileManager::Get().FindFiles(Files,*(Model->RecordingDirectory()/TEXT("*.stcapture")),true,false); Files.Sort();
            if (Files.IsEmpty()) ImGui::TextDisabled("No captures in the default directory.");
            for (const auto& File:Files) if (ImGui::MenuItem(TCHAR_TO_UTF8(*File))) Model->LoadRecording(Model->RecordingDirectory()/File);
            ImGui::EndMenu();
        }
        if (Model->bOfflineRecording && ImGui::MenuItem("Return to live recording")) { Model->ReturnToLive(); bRecordOnOpen=true; }
        ImGui::Separator(); ImGui::TextUnformatted("Drop a .stcapture onto the viewport with ImGui input enabled.");
        ImGui::TextWrapped("Captures include all recorded character candidates, their linked/parallel trees, captured values and pose history. Ghost meshes require matching project assets.");
        ImGui::EndMenu();
      }
      ImGui::SetNextWindowSizeConstraints(ImVec2(440,0),ImVec2(440,FLT_MAX));
      if (ImGui::BeginMenu("Settings"))
      {
        ImGui::TextWrapped("Left-click states, tasks, conditions, trees or transition paths to inspect their details below.");
        ImGui::Checkbox("Character ghosts",&Model->bGhosts);
        ImGui::Checkbox("Record all character poses",&Model->bRecordGhosts);
        ImGui::Checkbox("Auto-expand on scrub",&Model->bAutoExpandOnScrub);
        ImGui::TextWrapped("History duration: Project Settings > Game > StateTree Debugger (default 120 seconds). Older samples roll out automatically. Memory limits may retain less: 100,000 events / 64 MiB event data, 64 MiB poses; pose capture budget 2 ms/frame.");
        ImGui::TextWrapped("The character list retains up to 4,096 recorded component instances, including despawned characters.");
        ImGui::EndMenu();
      }
      ImGui::EndMenuBar();
    }
    if (ImGui::BeginCombo("Character / component", Model->Selected.Name.IsEmpty() ? "Select a character" : TCHAR_TO_UTF8(*Model->Selected.Name)))
    {
        if (ImGui::IsWindowAppearing()) Model->RefreshCandidates(PanelWorld.Get());
        for (int32 I = 0; I < Model->Candidates.Num(); ++I)
        {
            const auto& C = Model->Candidates[I]; ImGui::PushID(I);
            if (ImGui::Selectable(TCHAR_TO_UTF8(*C.Name), Model->Selected.Instance==C.Instance && Model->Selected.Name==C.Name))
            { Model->Select(C); GraphAsset = C.AssetPath; if (GraphAsset.IsEmpty() && C.Asset.IsValid()) GraphAsset=C.Asset->GetPathName(); GraphInstance=C.Instance; SelectedState = INDEX_NONE; InspectedNode=InspectedExecution=InspectedTransition=INDEX_NONE; bInspectTransitions=false; bInspectTree=false; }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (Model->bOfflineRecording) { ImGui::TextColored(ImVec4(.5f,.8f,1,1),"Read-only capture: %s",TCHAR_TO_UTF8(*FPaths::GetCleanFilename(Model->RecordingPath))); }
    ImGui::BeginDisabled(Model->bOfflineRecording);
    ImGui::Checkbox("Follow Rewind", &Model->bFollowRewind);
    ImGui::SameLine(); ImGui::Checkbox("Follow live", &Model->bLive);
    ImGui::EndDisabled();
    if (!Model->Notice.IsEmpty()) GASCStateTreeUI::Wrapped(Model->Notice);
    if (!Model->GhostNotice.IsEmpty()) GASCStateTreeUI::Wrapped(Model->GhostNotice);
    const float TimelineWidth=ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild("CenteredTimeline",ImVec2(TimelineWidth,210),false);
    ImGui::PushItemWidth(-FLT_MIN);
    DrawTimeline();
    ImGui::PopItemWidth(); ImGui::EndChild();
    DrawPerformance();
    DrawFeed();
    DrawHierarchy();
    if (bRevealInspector) { ImGui::SetNextItemOpen(true,ImGuiCond_Always); bRevealInspector=false; }
    if (ImGui::CollapsingHeader("Inspector",ImGuiTreeNodeFlags_DefaultOpen)) DrawInspector();
    ImGui::EndDisabled(); ImGui::End(); if (!bOpen) OnDebugPanelClosed();
}

void FGASC_StateTreeDebugPanel::DrawHierarchy()
{
    for (int32 Direction:{-1,1})
    {
        if (Direction>0) ImGui::SameLine();
        if (ImGui::Button(Direction<0?"< Execution step":"Execution step >"))
            for (int32 I=Model->Cursor+Direction; Model->Rows.IsValidIndex(I); I+=Direction)
                if (Model->Rows[I].Event!=EStateTreeTraceEventType::Pop && Matches(Model->Rows[I])) { Model->SeekRow(I,false); break; }
    }
    ImGui::Combo("Step cause",&CauseFilter,"All\0Tick\0State/task completed\0Succeeded\0Failed\0Tag event\0Delegate\0");
    ImGui::TextUnformatted("Active: yellow | transition source: light blue | paths: attempted yellow, passed green, failed red");
    TArray<FGASC_STHierarchyNode> Nodes; TArray<int32> Roots; TArray<FGASC_STHierarchyEdge> Edges;
    Model->BuildHierarchy(Model->Cursor,Nodes,Roots,Edges);
    TArray<bool> Expand,FocusTargets;
    Model->BuildHierarchyFocus(Model->Cursor,Nodes,Edges,Expand,FocusTargets);
    const bool ResetReveal=HierarchyRevealRevision!=Model->HistoryRevision || HierarchyRevealInstance!=Model->Selected.Instance
        || Model->Cursor<HierarchyRevealCursor;
    if (ResetReveal) { RevealedTransitionAttempts.Reset(); PreviousHierarchyRows.Reset(); }
    HierarchyRevealRevision=Model->HistoryRevision; HierarchyRevealInstance=Model->Selected.Instance; HierarchyRevealCursor=Model->Cursor;
    TArray<int32> Parents; Parents.Init(INDEX_NONE,Nodes.Num());
    for (int32 N=0; N<Nodes.Num(); ++N) for (int32 Child:Nodes[N].Children) Parents[Child]=N;
    TSet<int32> Reveal;
    auto RevealPath=[&](int32 N) { for (; Nodes.IsValidIndex(N); N=Parents[N]) Reveal.Add(N); };
    for (const auto& Edge:Edges)
        if (Edge.Verdict>0 && !RevealedTransitionAttempts.Contains(Edge.Attempt))
        {
            RevealedTransitionAttempts.Add(Edge.Attempt);
            RevealPath(Edge.Source); RevealPath(Edge.Target);
            if (Model->Rows.IsValidIndex(Edge.Attempt))
            {
                const auto& Attempt=Model->Rows[Edge.Attempt];
                for (int32 N=0; N<Nodes.Num(); ++N)
                    if (Nodes[N].Kind==EGASC_STHierarchyKind::Transition && Nodes[N].Asset==Attempt.Asset
                        && Nodes[N].Instance==Attempt.Instance && Nodes[N].Transition==Attempt.Transition) RevealPath(N);
            }
        }
    const bool Refocus=!Model->bLive && Model->bAutoExpandOnScrub && Model->bAutoScrollHierarchy
        && (bHierarchyWasLive || LastHierarchyCursor!=Model->Cursor || LastHierarchyTime!=Model->ScrubTime || LastHierarchyInstance!=Model->Selected.Instance);
    LastHierarchyCursor=Model->Cursor; LastHierarchyTime=Model->ScrubTime; LastHierarchyInstance=Model->Selected.Instance;
    bHierarchyWasLive=Model->bLive;
    TSet<int32> Incoming; for (const auto& Edge:Edges) Incoming.Add(Edge.Target);
    TSet<int32> TransitionSources; for (const auto& Edge:Edges) TransitionSources.Add(Edge.Source);
    const uint64 Frame=Model->Rows.IsValidIndex(Model->Cursor)?Model->Rows[Model->Cursor].Frame:MAX_uint64;
    ImGui::BeginChild("UnifiedStateTreeHierarchy",ImVec2(0,FMath::Max(350.f,ImGui::GetContentRegionAvail().y-180)),true,ImGuiWindowFlags_HorizontalScrollbar);
    // Choose the anchor using this frame's scroll, so wheel and scrollbar input wins.
    const float PreviousScroll=ImGui::GetScrollY();
    FString ScrollAnchor; float AnchorOffset=0; bool HaveAnchor=false;
    if (!Reveal.IsEmpty())
        for (const auto& Row:PreviousHierarchyRows)
            if (Row.Value+ImGui::GetTextLineHeightWithSpacing()>PreviousScroll)
            { ScrollAnchor=Row.Key; AnchorOffset=Row.Value-PreviousScroll; HaveAnchor=true; break; }
    TArray<TPair<FString,float>> CurrentHierarchyRows;
    float AnchorScroll=PreviousScroll; bool FoundAnchor=false;
    auto* Draw=ImGui::GetWindowDrawList();
    const ImVec2 Origin=ImGui::GetCursorScreenPos();
    const float Width=FMath::Max(700.f,ImGui::GetContentRegionAvail().x);
    const float TreeRight=Origin.x+Width-10;
    TMap<int32,ImVec2> TreePositions;
    TMap<int32,int32> VisibleAncestors;
    TFunction<void(int32,int32)> DrawNodeBranch;
    DrawNodeBranch=[&](int32 N,int32 Depth)
    {
        if (!Nodes.IsValidIndex(N) || Depth>96) return;
        const auto& Node=Nodes[N];
        FString Label=FGASC_StateTreeDebug::FormatInspectionValue(Node.Label);
        ImU32 Color=Node.bActive?GASCStateTreeUI::Yellow:GASCStateTreeUI::Neutral;
        const bool State=Node.Kind==EGASC_STHierarchyKind::State;
        const bool FromState=State && TransitionSources.Contains(N);
        if (FromState) Color=GASCStateTreeUI::SourceBlue;
        if (State && Node.bActive) Label+=TEXT(" [ACTIVE]");
        const bool HaveSnapshot=Model->Rows.IsValidIndex(Node.Row);
        if (HaveSnapshot && Node.Kind!=EGASC_STHierarchyKind::State && Node.Kind!=EGASC_STHierarchyKind::Asset)
        {
            const auto& Row=Model->Rows[Node.Row];
            if (Row.Kind==EGASC_STDebugKind::Transition && Row.Event==EStateTreeTraceEventType::OnEvaluating)
            {
                const int32 Verdict=Model->GetTransitionVerdict(Node.Row,Model->Cursor);
                Color=Verdict<0?GASCStateTreeUI::Red:Verdict>0?GASCStateTreeUI::Green:GASCStateTreeUI::Yellow;
                Label+=Verdict<0?TEXT(" [FAILED]"):Verdict==2?TEXT(" [APPLIED]"):Verdict>0?TEXT(" [PASSED]"):TEXT(" [ATTEMPTED]");
            }
            else
            {
                if (Row.Frame==Frame) Color=GASCStateTreeUI::Color(Row);
                Label+=TEXT(" | ")+GASCStateTreeUI::TaskStatus(Row);
                if (Row.Debug.Contains(TEXT("Activation rejected: cooldown"))) Label+=TEXT(" | cooldown active");
                if (Node.Kind==EGASC_STHierarchyKind::Task && !Node.bActive && Row.Status==EStateTreeRunStatus::Running) Label+=TEXT(" (not active at playhead)");
                if (Row.Frame!=Frame) Label+=FString::Printf(TEXT(" [last observed F%llu]"),Row.Frame);
            }
        }
        else if ((Node.Kind==EGASC_STHierarchyKind::Task || Node.Kind==EGASC_STHierarchyKind::Condition || Node.Kind==EGASC_STHierarchyKind::Utility) && !HaveSnapshot) Label+=TEXT(" [not observed]");
        const ImVec2 Start=ImGui::GetCursorScreenPos();
        if (State || Node.Kind==EGASC_STHierarchyKind::Asset)
            Draw->AddRectFilled(ImVec2(Start.x,Start.y),ImVec2(TreeRight,Start.y+ImGui::GetTextLineHeightWithSpacing()),FromState?IM_COL32(35,90,135,130):Node.bActive?IM_COL32(90,76,17,125):IM_COL32(45,50,60,90),3);
        FString Identity=FString::Printf(TEXT("%d|%s|%llu|%d|%d|%d|%d"),int32(Node.Kind),*Node.Asset,Node.Instance,Node.State,Node.Node,Node.Transition,Node.Kind==EGASC_STHierarchyKind::Step?Node.Row:INDEX_NONE);
        if (Node.Kind==EGASC_STHierarchyKind::Group) Identity+=Node.Label;
        const float ContentY=Start.y-ImGui::GetWindowPos().y+PreviousScroll;
        CurrentHierarchyRows.Emplace(Identity,ContentY);
        if (HaveAnchor && Identity==ScrollAnchor) { AnchorScroll=ContentY-AnchorOffset; FoundAnchor=true; }
        ImGui::PushID(TCHAR_TO_UTF8(*Identity)); ImGui::PushStyleColor(ImGuiCol_Text,Color);
        ImGuiTreeNodeFlags Flags=ImGuiTreeNodeFlags_OpenOnArrow;
        if ((Node.bActive && Node.Kind==EGASC_STHierarchyKind::Group) || Roots.Contains(N)) Flags|=ImGuiTreeNodeFlags_DefaultOpen;
        if (Node.Children.IsEmpty()) Flags|=ImGuiTreeNodeFlags_Leaf;
        if (GraphInstance==Node.Instance && GraphAsset==Node.Asset && SelectedState==Node.State && State) Flags|=ImGuiTreeNodeFlags_Selected;
        if (Refocus && !Node.Children.IsEmpty())
        {
            const bool Open=Roots.Contains(N) || (Expand.IsValidIndex(N) && Expand[N] && (!State || Node.bActive || Incoming.Contains(N)));
            ImGui::SetNextItemOpen(Open,ImGuiCond_Always);
        }
        if (Reveal.Contains(N) && !Node.Children.IsEmpty()) ImGui::SetNextItemOpen(true,ImGuiCond_Always);
        Draw->PushClipRect(ImVec2(Origin.x,Start.y-2),ImVec2(TreeRight,Start.y+ImGui::GetTextLineHeightWithSpacing()+2),true);
        const bool Open=ImGui::TreeNodeEx("##HierarchyNode",Flags,"%s",TCHAR_TO_UTF8(*Label));
        Draw->PopClipRect();
        TreePositions.Add(N,ImVec2(Start.x+7,Start.y+ImGui::GetTextLineHeight()*.5f));
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
        {
            GraphAsset=Node.Asset; GraphInstance=Node.Instance; SelectedState=Node.State; bInspectTree=Node.Kind==EGASC_STHierarchyKind::Asset; bInspectTreeHasInstance=Node.bHasInstance;
            bInspectTransitions=Node.Kind==EGASC_STHierarchyKind::Group && Node.Label==TEXT("Transitions");
            InspectedNode=Node.Node; InspectedExecution=Node.Kind==EGASC_STHierarchyKind::Step?Node.Row:INDEX_NONE;
            InspectedTransition=Node.Transition; bRevealInspector=true; bOpenNodeInspector=true;
        }
        GASCStateTreeUI::AssetMenu(*Model,Node.Asset);
        ImGui::PopStyleColor();
        for (int32 Child:Node.Children) VisibleAncestors.Add(Child,N);
        if (Open) { for (int32 Child:Node.Children) DrawNodeBranch(Child,Depth+1); ImGui::TreePop(); }
        else
        {
            TArray<int32> Hidden=Node.Children;
            for (int32 H=0; H<Hidden.Num(); ++H) { VisibleAncestors.Add(Hidden[H],N); Hidden.Append(Nodes[Hidden[H]].Children); }
        }
        ImGui::PopID();
    };
    for (int32 Root:Roots) DrawNodeBranch(Root,0);
    for (const auto& Pair:TreePositions)
        if (const int32* Parent=VisibleAncestors.Find(Pair.Key))
            if (const ImVec2* P=TreePositions.Find(*Parent))
            {
                const ImVec2 Corner(P->x,Pair.Value.y);
                Draw->AddLine(ImVec2(P->x,P->y+8),Corner,IM_COL32(100,110,125,100));
                Draw->AddLine(Corner,ImVec2(Pair.Value.x-4,Pair.Value.y),IM_COL32(100,110,125,100));
            }
    if (Roots.IsEmpty()) ImGui::TextWrapped("Select a character with a StateTree component to inspect its complete hierarchy.");
    auto Visible=[&](int32 N){if (TreePositions.Contains(N)) return N; const int32* P=VisibleAncestors.Find(N); return P?*P:INDEX_NONE;};
    const ImVec2 Mouse=ImGui::GetIO().MousePos;
    int32 Hovered=INDEX_NONE; float Nearest=36.f;
    for (int32 E=0; E<Edges.Num(); ++E)
    {
        const auto& Edge=Edges[E];
        const int32 Source=Visible(Edge.Source),Target=Visible(Edge.Target);
        if (Source==INDEX_NONE || Target==INDEX_NONE) continue;
        if (Source==Target && Edge.Source!=Edge.Target) continue; // A collapsed ancestor is not a transition endpoint.
        TArray<int32> From,To;
        for (int32 N=Source; N!=INDEX_NONE; N=Parents[N]) From.Add(N);
        for (int32 N=Target; N!=INDEX_NONE; N=Parents[N]) To.Add(N);
        int32 Common=INDEX_NONE;
        for (int32 N:From) if (To.Contains(N)) { Common=N; break; }
        if (Common==INDEX_NONE) continue;
        const ImU32 Color=Edge.Verdict<0?GASCStateTreeUI::Red:Edge.Verdict>0?GASCStateTreeUI::Green:GASCStateTreeUI::Yellow;
        // Offset shared routes slightly so passed and failed attempts remain distinguishable.
        const float Offset=(E%3-1)*2.5f;
        auto Segment=[&](ImVec2 A,ImVec2 B)
        {
            A.x+=Offset; B.x+=Offset;
            Draw->AddLine(A,B,Color,2);
            const float DX=B.x-A.x,DY=B.y-A.y;
            const float T=FMath::Clamp(((Mouse.x-A.x)*DX+(Mouse.y-A.y)*DY)/FMath::Max(1.f,DX*DX+DY*DY),0.f,1.f);
            const float MX=Mouse.x-A.x-T*DX,MY=Mouse.y-A.y-T*DY,Distance=MX*MX+MY*MY;
            if (Distance<Nearest && ImGui::IsWindowHovered()) { Nearest=Distance; Hovered=E; }
        };
        auto Connector=[&](int32 Child,int32 Parent)
        {
            const ImVec2* C=TreePositions.Find(Child); const ImVec2* P=TreePositions.Find(Parent);
            if (!C || !P) return;
            const ImVec2 Corner(P->x,C->y);
            if (Parent!=Common || Common==Source || Common==Target) Segment(ImVec2(P->x,P->y+8),Corner);
            Segment(Corner,ImVec2(C->x-4,C->y));
        };
        if (Common!=Source && Common!=Target)
        {
            int32 FromBranch=Source,ToBranch=Target;
            while (Parents[FromBranch]!=Common) FromBranch=Parents[FromBranch];
            while (Parents[ToBranch]!=Common) ToBranch=Parents[ToBranch];
            const ImVec2* P=TreePositions.Find(Common); const ImVec2* A=TreePositions.Find(FromBranch); const ImVec2* B=TreePositions.Find(ToBranch);
            if (P && A && B) Segment(ImVec2(P->x,A->y),ImVec2(P->x,B->y));
        }
        for (int32 N=Source; N!=Common; N=Parents[N]) Connector(N,Parents[N]);
        for (int32 N=Target; N!=Common; N=Parents[N]) Connector(N,Parents[N]);
        if (Source==Target)
            if (const ImVec2* P=TreePositions.Find(Source)) Segment(ImVec2(P->x-13,P->y-6),ImVec2(P->x-13,P->y+6));
        if (const ImVec2* P=TreePositions.Find(Target))
        {
            const ImVec2 Tip(P->x-4+Offset,P->y);
            Draw->AddTriangleFilled(Tip,ImVec2(Tip.x-5,Tip.y-3),ImVec2(Tip.x-5,Tip.y+3),Color);
        }
    }
    if (Hovered!=INDEX_NONE)
    {
        const auto& Edge=Edges[Hovered]; const auto& Row=Model->Rows[Edge.Attempt];
        ImGui::BeginTooltip(); ImGui::PushTextWrapPos(ImGui::GetFontSize()*80);
        GASCStateTreeUI::Text(DescribeTransition(Row.Asset,Row.Instance,Row.SourceState,Row.Transition,Edge.Attempt,true));
        ImGui::PopTextWrapPos(); ImGui::EndTooltip();
        if (ImGui::IsMouseClicked(0))
        {
            GraphAsset=Row.Asset; GraphInstance=Row.Instance; SelectedState=Row.SourceState;
            bInspectTree=false; bInspectTransitions=false; InspectedNode=INDEX_NONE; InspectedExecution=Edge.Attempt;
            InspectedTransition=Row.Transition; bRevealInspector=true;
        }
    }
    ImGui::Dummy(ImVec2(Width,10));
    if (FoundAnchor) ImGui::SetScrollY(FMath::Max(0.f,AnchorScroll));
    PreviousHierarchyRows=MoveTemp(CurrentHierarchyRows);
    ImGui::EndChild();
}

void FGASC_StateTreeDebugPanel::DrawTimeline()
{
    const UWorld* PlaybackWorld=PanelWorld.Get();
    const bool Paused=!Model->bLive || (!Model->bOfflineRecording && ((PlaybackWorld && PlaybackWorld->IsPaused())
        || (Model->bFollowRewind && Model->bRewindAttached && !Model->bRewindSimulating)));
    const float ButtonWidth=90.f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()+FMath::Max(0.f,(ImGui::GetContentRegionAvail().x-ButtonWidth*3-ImGui::GetStyle().ItemSpacing.x*2)*.5f));
    if (ImGui::Button("< Frame",ImVec2(ButtonWidth,0))) Model->StepFrame(-1);
    ImGui::SameLine();
    if (ImGui::Button(Paused?"Resume":"Pause",ImVec2(ButtonWidth,0)))
    {
        Model->SetPlaybackPaused(!Paused);
    }
    ImGui::SameLine(); if (ImGui::Button("Frame >",ImVec2(ButtonWidth,0))) Model->StepFrame(1);
    if (Model->Rows.IsEmpty()) { ImGui::TextDisabled("No recorded execution for this component yet."); return; }
    uint64 Frame=Model->GetScrubFrame();
    uint64 FirstFrame,LastFrame; Model->GetFrameRange(FirstFrame,LastFrame);
    const bool FrameChanged=ImGui::SliderScalar("##InspectedFrame",ImGuiDataType_U64,&Frame,&FirstFrame,&LastFrame,"Frame: %llu",ImGuiSliderFlags_AlwaysClamp);
    Model->bTimelineScrubbing=ImGui::IsItemActive();
    if (FrameChanged || ImGui::IsItemActivated()) Model->SeekFrame(Frame);
    double Time=Model->ScrubTime,Min,Max; Model->GetTimelineRange(Min,Max);
    const FString TimeFormat=FString::Printf(TEXT("Time: %%.%df s"),FMath::Clamp(GetDefault<UGASC_StateTreeDebuggerSettings>()->FloatDecimalPlaces,0,8));
    const bool TimeChanged=ImGui::SliderScalar("##RecordingTime",ImGuiDataType_Double,&Time,&Min,&Max,TCHAR_TO_UTF8(*TimeFormat),ImGuiSliderFlags_NoRoundToFormat|ImGuiSliderFlags_AlwaysClamp);
    Model->bTimelineScrubbing|=ImGui::IsItemActive();
    if (TimeChanged || ImGui::IsItemActivated()) Model->SeekTime(Time);
    if (Model->Rows.IsValidIndex(Model->Cursor))
    {
        const auto& Row = Model->Rows[Model->Cursor];
        GASCStateTreeUI::Wrapped(FString::Printf(TEXT("Latest StateTree event frame %llu | event %d / %d | playhead %.8f s"), Row.Frame, Model->Cursor + 1, Model->Rows.Num(), Model->ScrubTime));
    }
    const ImVec2 Origin = ImGui::GetCursorScreenPos(), Size(ImGui::GetContentRegionAvail().x, 65);
    ImGui::InvisibleButton("ExecutionTimeline", Size);
    Model->bTimelineScrubbing|=ImGui::IsItemActive();
    auto* Draw = ImGui::GetWindowDrawList(); Draw->AddRectFilled(Origin, ImVec2(Origin.x+Size.x,Origin.y+Size.y), IM_COL32(25,28,35,255));
    const double Range = FMath::Max(.00001, Max-Min);
    // Pixel bucketing bounds draw calls without changing which event is selected.
    int32 LastPixel = -1;
    for (int32 I = 0; I < Model->Rows.Num(); ++I)
    {
        const auto& Row = Model->Rows[I];
        if (!Model->IsSelectedInstance(Row.Instance)) continue;
        const int32 Pixel = int32((Row.Time-Min)/Range * Size.x);
        if (Pixel == LastPixel && !Row.bFailed && !Row.bPassed) continue;
        LastPixel = Pixel;
        const float X = Origin.x + Pixel, Y = Origin.y + 4 + FMath::Min(Row.Depth, 5)*9;
        Draw->AddLine(ImVec2(X,Y), ImVec2(X,Y+7), GASCStateTreeUI::Color(Row));
    }
    const float X = Origin.x + float((Time-Min)/Range)*Size.x;
    Draw->AddLine(ImVec2(X,Origin.y), ImVec2(X,Origin.y+Size.y), GASCStateTreeUI::Yellow,2);
    if (bHadDebuggerInput && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)
        && (ImGui::IsItemHovered() || ImGui::IsMouseDragging(ImGuiMouseButton_Left)))
    {
        const double T = Min + FMath::Clamp(double(ImGui::GetIO().MousePos.x-Origin.x)/Size.x,0.,1.)*Range;
        Model->SeekTime(T);
    }
}

void FGASC_StateTreeDebugPanel::DrawNode(const FGASC_STDebugAsset& Asset, int32 Node)
{
    const auto* Definition=Asset.Nodes.Find(Node); if (!Definition) return;
    ImGui::PushID(Node);
    const bool Expanded=ImGui::TreeNode(TCHAR_TO_UTF8(*Definition->Name));
    GASCStateTreeUI::AssetMenu(*Model,Asset.Path);
    if (Expanded)
    {
        GASCStateTreeUI::Wrapped(Definition->Type);
        const int32 Snapshot=Model->FindNode(Model->Cursor,Asset.Path,Node,GraphInstance);
        if (Model->Rows.IsValidIndex(Snapshot))
        {
            const auto& Row=Model->Rows[Snapshot];
            ImGui::PushStyleColor(ImGuiCol_Text,GASCStateTreeUI::Color(Row)); GASCStateTreeUI::Wrapped(GASCStateTreeUI::TaskStatus(Row)); ImGui::PopStyleColor();
            GASCStateTreeUI::Wrapped(FString::Printf(TEXT("Last observed: %.8f s | F%llu"),Row.Time,Row.Frame));
            GASCStateTreeUI::Wrapped(Row.Debug);
            if (ImGui::TreeNodeEx("Captured instance values",ImGuiTreeNodeFlags_DefaultOpen)) { GASCStateTreeUI::InstanceValues(Row.Data); ImGui::TreePop(); }
            const int32 Previous=Model->FindNode(Snapshot-1,Asset.Path,Node,GraphInstance);
            if (Model->Rows.IsValidIndex(Previous) && Model->Rows[Previous].Data!=Row.Data && ImGui::TreeNode("Previous snapshot (values changed)"))
            { GASCStateTreeUI::InstanceValues(Model->Rows[Previous].Data); ImGui::TreePop(); }
        }
        else
        {
            ImGui::TextDisabled("Not observed by this point in the recording. Configured defaults (before bindings):");
            GASCStateTreeUI::InstanceValues(Definition->DefaultInstanceValues);
        }
        if (ImGui::TreeNodeEx("Property bindings",ImGuiTreeNodeFlags_DefaultOpen))
        { DrawBindings(Asset.Path,Node,Model->Cursor); ImGui::TreePop(); }
        if (ImGui::TreeNode("Compiled node definition")) { GASCStateTreeUI::InstanceValues(Definition->Definition); ImGui::TreePop(); }
        ImGui::TreePop();
    }
    ImGui::PopID();
}
FString FGASC_StateTreeDebugPanel::DescribeTransition(const FString& AssetPath,uint64 Instance,int32 StateIndex,int32 TransitionIndex,int32 ExecutionIndex,bool Compact) const
{
    const auto* Asset=Model->Assets.Find(AssetPath); if (!Asset) return FString();
    const FGASC_STDebugTransition* Definition=nullptr;
    int32 Source=StateIndex;
    for (int32 S=0; S<Asset->States.Num(); ++S) for (const auto& T:Asset->States[S].Transitions)
        if (T.Index==TransitionIndex) { Definition=&T; Source=S; }
    if (!Definition) return TEXT("No compiled transition definition available.");
    int32 Attempt=ExecutionIndex;
    if (Model->Rows.IsValidIndex(Attempt) && Model->Rows[Attempt].Evaluation!=INDEX_NONE) Attempt=Model->Rows[Attempt].Evaluation;
    const bool Observed=Model->Rows.IsValidIndex(Attempt) && Attempt<=Model->Cursor && Model->Rows[Attempt].Asset==AssetPath
        && Model->Rows[Attempt].Instance==Instance && Model->Rows[Attempt].Kind==EGASC_STDebugKind::Transition;
    const FString Target=Asset->States.IsValidIndex(Definition->Target)?Asset->States[Definition->Target].Name:TEXT("Completion / special target");
    FString Details=(Asset->States.IsValidIndex(Source)?Asset->States[Source].Name:TEXT("State"))+TEXT(" -> ")+Target+TEXT("\n");
    if (Observed)
    {
        const auto& Row=Model->Rows[Attempt]; FString Description=Row.Name;
        const int32 Destination=Description.Find(TEXT(" go to State"),ESearchCase::IgnoreCase);
        if (Destination!=INDEX_NONE)
        {
            const int32 Priority=Description.Find(TEXT("(Priority"),ESearchCase::IgnoreCase,ESearchDir::FromStart,Destination);
            Description=Description.Left(Destination)+(Priority!=INDEX_NONE?TEXT(" ")+Description.Mid(Priority):FString());
        }
        Description.ReplaceInline(TEXT("\n"),TEXT(" "));
        Details+=Row.Trigger+TEXT(" ")+Description;
        const int32 Verdict=Model->GetTransitionVerdict(Attempt,Model->Cursor);
        if (Verdict<0) Details+=TEXT("\nFAILED"); else if (Verdict==0) Details+=TEXT("\nATTEMPTED"); else if (Compact || Verdict==1) Details+=TEXT("\nSUCCEEDED");
    }
    else Details+=Definition->Trigger+TEXT(" ")+Definition->Event+TEXT("\nNot attempted through the inspected step.");
    Details+=TEXT("\nConditions:");
    if (Definition->Conditions.IsEmpty()) Details+=TEXT("\nNo conditions.");
    for (int32 C:Definition->Conditions)
    {
        const auto* Condition=Asset->Nodes.Find(C);
        Details+=TEXT("\n\n")+(Condition?Condition->Name:FString::FromInt(C));
        if (Compact)
        {
            const FGASC_STDebugRow* Check=nullptr;
            if (Observed) for (int32 I=Attempt+1; I<=Model->Cursor && Model->Rows.IsValidIndex(I); ++I)
                if (Model->Rows[I].Evaluation==Attempt && Model->Rows[I].Kind==EGASC_STDebugKind::Condition && Model->Rows[I].Node==C) Check=&Model->Rows[I];
            if (!Check) Details+=TEXT(": not evaluated");
            else
            {
                Details+=Check->bPassed?TEXT(": passed"):Check->bFailed?TEXT(": failed"):TEXT(": attempted");
                if (Check->Debug.Contains(TEXT("Input tags:")))
                {
                    TArray<FString> Lines; Check->Debug.ParseIntoArrayLines(Lines,true);
                    for (const auto& Line:Lines) if (Line.StartsWith(TEXT("Input tags:")) || Line.StartsWith(TEXT("Query:"))) Details+=TEXT("\n")+Line;
                }
                else
                {
                    FString Values=Check->Debug.IsEmpty()?Check->Data:Check->Debug;
                    Values.ReplaceInline(TEXT("\n"),TEXT(" "));
                    if (!Values.IsEmpty()) Details+=TEXT(" | ")+Values.Left(220);
                }
            }
            continue;
        }
        bool Checked=false;
        if (Observed) for (int32 I=Attempt+1; I<=Model->Cursor && Model->Rows.IsValidIndex(I); ++I)
            if (Model->Rows[I].Evaluation==Attempt && Model->Rows[I].Kind==EGASC_STDebugKind::Condition && Model->Rows[I].Node==C)
            { const auto& Check=Model->Rows[I]; Details+=TEXT("\n")+Check.Result+TEXT("\n")+Check.Debug+TEXT("\n")+Check.Data; Checked=true; }
        if (!Checked) Details+=TEXT("\nNot evaluated through this step (or short-circuited).");
        if (Condition && !Condition->Bindings.IsEmpty())
            for (const auto& Binding:Model->InspectBindings(AssetPath,Instance,C,Model->Cursor)) Details+=TEXT("\n")+Binding.Source+TEXT(" -> ")+Binding.Target+TEXT(" = ")+Binding.Value;
    }
    return Details;
}

void FGASC_StateTreeDebugPanel::DrawInspector()
{
    const auto* Asset=Model->Assets.Find(GraphAsset); if (!Asset) return;
    if (bInspectTransitions) { DrawTransitions(*Asset,SelectedState); return; }
    if (bInspectTree)
    {
        GASCStateTreeUI::Text(Asset->Name+TEXT(" / Global parameters"));
        const int32 Snapshot=bInspectTreeHasInstance?Model->FindParameters(Model->Cursor,GraphAsset,GraphInstance):INDEX_NONE;
        if (Model->Rows.IsValidIndex(Snapshot))
        {
            const auto& Row=Model->Rows[Snapshot];
            GASCStateTreeUI::Wrapped(FString::Printf(TEXT("Captured at %.8f s | frame %llu | instance %llu"),Row.Time,Row.Frame,Row.Instance));
            GASCStateTreeUI::Parameters(Row.Data);
        }
        else
        {
            ImGui::TextDisabled("Asset defaults; no runtime snapshot through this playhead.");
            GASCStateTreeUI::Parameters(Asset->DefaultParameters);
        }
        return;
    }
    if (InspectedTransition!=INDEX_NONE)
    {
        GASCStateTreeUI::Wrapped(DescribeTransition(GraphAsset,GraphInstance,SelectedState,InspectedTransition,InspectedExecution,false));
        return;
    }
    if (Model->Rows.IsValidIndex(InspectedExecution) && InspectedExecution<=Model->Cursor)
    {
        const auto& Row=Model->Rows[InspectedExecution];
        if (Row.Asset==GraphAsset && Row.Instance==GraphInstance)
        {
            if (Row.Kind==EGASC_STDebugKind::Parameters) { GASCStateTreeUI::Parameters(Row.Data); return; }
            GASCStateTreeUI::Wrapped(Row.Name+TEXT("\n")+Row.Result+TEXT("\n")+Row.Debug);
            GASCStateTreeUI::InstanceValues(Row.Data);
            DrawBindings(Asset->Path,Row.Node,InspectedExecution);
            return;
        }
    }
    if (InspectedNode!=INDEX_NONE && Asset->Nodes.Contains(InspectedNode))
    {
        if (bOpenNodeInspector) { ImGui::SetNextItemOpen(true,ImGuiCond_Always); bOpenNodeInspector=false; }
        DrawNode(*Asset,InspectedNode);
        return;
    }
    const int32 Active=Model->FindActiveStates(Model->Cursor,GraphInstance);
    if (ImGui::CollapsingHeader("Recorded active hierarchy",ImGuiTreeNodeFlags_DefaultOpen) && Model->Rows.IsValidIndex(Active))
        for (const auto& Key:Model->Rows[Active].ActiveStates)
        {
            int32 Separator=INDEX_NONE;
            if (!Key.FindLastChar('#',Separator)) continue;
            const FString Path=Key.Left(Separator); const int32 StateIndex=FCString::Atoi(*Key.Mid(Separator+1));
            const auto* ActiveAsset=Model->Assets.Find(Path);
            if (!ActiveAsset || !ActiveAsset->States.IsValidIndex(StateIndex)) continue;
            ImGui::PushID(TCHAR_TO_UTF8(*Key)); ImGui::PushStyleColor(ImGuiCol_Text,GASCStateTreeUI::Yellow);
            const FString Label=ActiveAsset->Name+TEXT(" / ")+ActiveAsset->States[StateIndex].Name;
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Label),GraphAsset==Path && SelectedState==StateIndex)) { GraphAsset=Path; SelectedState=StateIndex; }
            GASCStateTreeUI::AssetMenu(*Model,Path); ImGui::PopStyleColor(); ImGui::PopID();
        }
    Asset=Model->Assets.Find(GraphAsset);
    if (!Asset || !Asset->States.IsValidIndex(SelectedState)) { ImGui::TextWrapped("Select a state in the hierarchy to inspect its tasks, enter conditions, transitions and utility considerations."); return; }
    const auto& State=Asset->States[SelectedState]; GASCStateTreeUI::Text(State.Name);
    if (ImGui::CollapsingHeader("Enter conditions",ImGuiTreeNodeFlags_DefaultOpen)) for (int32 Node:State.Conditions) DrawNode(*Asset,Node);
    if (ImGui::CollapsingHeader("Tasks",ImGuiTreeNodeFlags_DefaultOpen)) for (int32 Node:State.Tasks) DrawNode(*Asset,Node);
    if (ImGui::CollapsingHeader("Transitions",ImGuiTreeNodeFlags_DefaultOpen)) DrawTransitions(*Asset,SelectedState);
    if (ImGui::CollapsingHeader("Utility considerations")) for (int32 Node:State.Utility) DrawNode(*Asset,Node);
    if (ImGui::CollapsingHeader("State properties / utility weight / selection behavior")) GASCStateTreeUI::InstanceValues(State.Definition);
}

void FGASC_StateTreeDebugPanel::DrawTransitions(const FGASC_STDebugAsset& Asset,int32 StateIndex)
{
    if (!Asset.States.IsValidIndex(StateIndex)) return;
    const uint64 Frame=Model->Rows.IsValidIndex(Model->Cursor)?Model->Rows[Model->Cursor].Frame:MAX_uint64;
    for (const auto& Transition:Asset.States[StateIndex].Transitions)
    {
        int32 Attempt=INDEX_NONE;
        for (int32 I=FMath::Min(Model->Cursor,Model->Rows.Num()-1); I>=0; --I)
        {
            const auto& R=Model->Rows[I]; if (R.Frame!=Frame) break;
            if (R.Instance==GraphInstance && R.Asset==Asset.Path && R.Transition==Transition.Index && R.Kind==EGASC_STDebugKind::Transition && R.Event==EStateTreeTraceEventType::OnEvaluating) { Attempt=I; break; }
        }
        const int32 Verdict=Attempt==INDEX_NONE?0:Model->GetTransitionVerdict(Attempt,Model->Cursor);
        const ImU32 Color=Attempt==INDEX_NONE?GASCStateTreeUI::Neutral:Verdict<0?GASCStateTreeUI::Red:Verdict>0?GASCStateTreeUI::Green:GASCStateTreeUI::Yellow;
        FString Label=Transition.Trigger+TEXT(" ")+Transition.Event+TEXT(" -> ")+(Asset.States.IsValidIndex(Transition.Target)?Asset.States[Transition.Target].Name:TEXT("Completion / special target"));
        if (Attempt!=INDEX_NONE) Label+=Verdict<0?TEXT(" [FAILED]"):Verdict>0?TEXT(" [SUCCEEDED]"):TEXT(" [ATTEMPTED]");
        ImGui::PushID(Transition.Index); ImGui::PushStyleColor(ImGuiCol_Text,Color);
        const bool Open=ImGui::TreeNode(TCHAR_TO_UTF8(*Label)); ImGui::PopStyleColor();
        if (Open)
        {
            if (Attempt!=INDEX_NONE) { ImGui::PushStyleColor(ImGuiCol_Text,Color); GASCStateTreeUI::Wrapped(DescribeTransition(Asset.Path,GraphInstance,StateIndex,Transition.Index,Attempt,false)); ImGui::PopStyleColor(); }
            for (int32 Node:Transition.Conditions) DrawNode(Asset,Node);
            if (ImGui::TreeNode("Transition properties")) { GASCStateTreeUI::InstanceValues(Transition.Definition); ImGui::TreePop(); }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

void FGASC_StateTreeDebugPanel::DrawBindings(const FString& Asset,int32 Node,int32 Through)
{
    const auto Bindings=Model->InspectBindings(Asset,GraphInstance,Node,Through);
    if (Bindings.IsEmpty()) { ImGui::TextDisabled("No compiled bindings."); return; }
    if (ImGui::BeginTable("PropertyBindingValues",3,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable))
    {
        ImGui::TableSetupColumn("Source property"); ImGui::TableSetupColumn("Bound property"); ImGui::TableSetupColumn("Captured value"); ImGui::TableHeadersRow();
        int32 Index=0;
        for (const auto& B:Bindings)
        {
            ImGui::PushID(Index++); ImGui::TableNextRow(); ImGui::TableNextColumn(); GASCStateTreeUI::Wrapped(B.Source);
            ImGui::TableNextColumn(); GASCStateTreeUI::Wrapped(B.Target); ImGui::TableNextColumn(); GASCStateTreeUI::PropertyValue(B.Value); ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void FGASC_StateTreeDebugPanel::DrawFeed()
{
    ImGui::TextUnformatted("StateTree tag & delegate events");
    for (int32 Direction:{-1,1})
    {
        if (Direction>0) ImGui::SameLine();
        const int32 Target=Model->FindEventFrame(Model->Cursor,Direction);
        ImGui::BeginDisabled(Target==INDEX_NONE);
        if (ImGui::Button(Direction<0?"< Previous event":"Next event >")) Model->SeekRow(Target,false);
        ImGui::EndDisabled();
    }
    ImGui::TextWrapped("Current frame only. Amber: attempted. Green: succeeded. Red: failed.");
    ImGui::BeginChild("CurrentFrameBroadcasts",ImVec2(0,110),true);
    int32 Count=0;
    if (Model->Rows.IsValidIndex(Model->Cursor))
    {
        const uint64 Frame=Model->Rows[Model->Cursor].Frame;
        ImGui::Text("Frame %llu",Frame);
        for (int32 I=0; I<=Model->Cursor; ++I)
        {
            const auto& Row=Model->Rows[I];
            if (Row.Frame!=Frame || !Model->IsStateTreeEvent(I)) continue;
            ++Count;
            const bool Transition=Row.Kind==EGASC_STDebugKind::Transition;
            const int32 Verdict=Transition?Model->GetTransitionVerdict(I,Model->Cursor):0;
            const ImU32 Color=Verdict<0?GASCStateTreeUI::Red:Verdict>0?GASCStateTreeUI::Green:IM_COL32(230,175,80,255);
            FString EventName=Row.Name;
            if (Transition)
                if (const auto* Asset=Model->Assets.Find(Row.Asset))
                    for (const auto& State:Asset->States) for (const auto& T:State.Transitions)
                        if (T.Index==Row.Transition) EventName=(Row.Trigger.Contains(TEXT("OnDelegate"))?TEXT("Delegate: "):TEXT("Tag: "))+T.Event;
            const FString Status=Verdict<0?TEXT("FAILED"):Verdict>0?TEXT("SUCCEEDED"):TEXT("ATTEMPTED");
            const FString Label=TEXT("[")+Status+TEXT("] ")+EventName;
            ImGui::PushID(I); ImGui::PushStyleColor(ImGuiCol_Text,Color);
            const ImVec2 Origin=ImGui::GetCursorScreenPos();
            const float WrapWidth=FMath::Max(40.f,ImGui::GetContentRegionAvail().x);
            const float Height=ImGui::CalcTextSize(TCHAR_TO_UTF8(*Label),nullptr,false,WrapWidth).y+6;
            if (ImGui::Selectable("##Event",false,ImGuiSelectableFlags_None,ImVec2(WrapWidth,Height)))
            {
                GraphAsset=Row.Asset; GraphInstance=Row.Instance; SelectedState=Row.SourceState; bInspectTree=false; bInspectTransitions=false;
                InspectedNode=INDEX_NONE; InspectedExecution=I; InspectedTransition=Row.Transition; bRevealInspector=true;
            }
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(),ImGui::GetFontSize(),ImVec2(Origin.x,Origin.y+3),Color,TCHAR_TO_UTF8(*Label),nullptr,WrapWidth);
            GASCStateTreeUI::AssetMenu(*Model,Row.Asset);
            ImGui::PopStyleColor(); ImGui::PopID();
        }
    }
    if (!Count) ImGui::TextWrapped("No StateTree tag or delegate activity through this step of the inspected frame.");
    ImGui::EndChild();
}
void FGASC_StateTreeDebugPanel::DrawPerformance()
{
    if (ImGui::CollapsingHeader("StateTree performance"))
    {
        ImGui::TextWrapped("Traced phase wall times include debug instrumentation. They are not exclusive CPU timings. Use Insights for authoritative profiling.");
        GASCStateTreeUI::Wrapped(FString::Printf(TEXT("Events: %d | local data %.8f MiB | ghosts %.8f MiB | skipped/truncated ghost captures: %d"),Model->Rows.Num(),double(Model->HistoryBytes)/(1024*1024),double(Model->GhostBytes)/(1024*1024),Model->DroppedGhosts));
        TMap<FString, TArray<double>> Times;
        TMap<uint64,TArray<int32>> Stacks;
        for (int32 I=0; I<=Model->Cursor && Model->Rows.IsValidIndex(I); ++I)
        {
            const auto& Row=Model->Rows[I]; if (Row.Kind!=EGASC_STDebugKind::Phase || !Model->IsSelectedInstance(Row.Instance)) continue;
            auto& Stack=Stacks.FindOrAdd(Row.Instance);
            if (Row.bPush) Stack.Add(I);
            if (Row.bPop && !Stack.IsEmpty()) { const auto& Begin=Model->Rows[Stack.Pop()]; Times.FindOrAdd(Begin.Name).Add((Row.TraceTime-Begin.TraceTime)*1000.0); }
        }
        if (ImGui::BeginTable("PhaseCosts",4,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg))
        {
            for (const char* H:{"Phase","Calls","Mean ms","Max ms"}) ImGui::TableSetupColumn(H); ImGui::TableHeadersRow();
            for (const auto& Pair:Times)
            {
                double Sum=0,Max=0; for (double Value:Pair.Value) { Sum+=Value; Max=FMath::Max(Max,Value); }
                ImGui::TableNextRow(); ImGui::TableNextColumn(); GASCStateTreeUI::Text(Pair.Key);
                ImGui::TableNextColumn(); ImGui::Text("%d",Pair.Value.Num()); ImGui::TableNextColumn(); GASCStateTreeUI::Wrapped(FString::Printf(TEXT("%.8f"),Sum/Pair.Value.Num())); ImGui::TableNextColumn(); GASCStateTreeUI::Wrapped(FString::Printf(TEXT("%.8f"),Max));
            }
            ImGui::EndTable();
        }
    }
}
void FGASC_StateTreeDebugPanel::DrawAuxiliaryPanels()
{
    if (!ImGui::GetCurrentContext()) return;
}
#endif
