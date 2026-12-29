#pragma once
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
#include "Game/Systems/Debugging/Interface/IGASCDebugPanel.h"
#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"

class GASCOURSE_API FGASC_StateTreeDebugPanel : public IIGASCDebugPanel
{
public:
    explicit FGASC_StateTreeDebugPanel(UWorld* InWorld,bool EmbeddedEditorViewer=false);
    virtual const char* GetDebugPanelName() const override { return "StateTree Debugger"; }
    virtual void DrawDebugPanel(bool& bOpen) override;
    virtual void DrawAuxiliaryPanels() override;
    virtual void OnDebugPanelClosed() override;
    virtual bool ConsumeAutoOpenRequest() override { const bool Requested=Model->bOpenRequested; Model->bOpenRequested=false; return Requested; }
    virtual void UpdateCachedPawns(TArray<TWeakObjectPtr<APawn>> Pawns) override;
private:
    friend class FGASCStateTreeAutoExpandScrollTest;
    friend class FGASCStateTreeTimelineScrubbingTest;
    TSharedRef<FGASC_StateTreeDebug> Model;
    TWeakObjectPtr<UWorld> PanelWorld;
    bool bEmbeddedEditorViewer=false;
    FString GraphAsset;
    uint64 GraphInstance = 0;
    int32 SelectedState = INDEX_NONE;
    int32 KindFilter = 0;
    int32 CauseFilter = 0;
    bool bFailuresOnly = false;
    bool bRecordOnOpen = true;
    bool bHadDebuggerInput = false;
    int32 LastHierarchyCursor = INDEX_NONE, LastHierarchyRowCount = 0;
    uint64 LastHierarchyInstance = MAX_uint64;
    uint64 LastHistoryRevision = 0;
    double LastHierarchyTime = -1;
    bool bHierarchyWasLive = true;
    TSet<int32> RevealedTransitionAttempts;
    TArray<TPair<FString,float>> PreviousHierarchyRows;
    uint64 HierarchyRevealRevision = MAX_uint64;
    uint64 HierarchyRevealInstance = MAX_uint64;
    int32 HierarchyRevealCursor = INDEX_NONE;
    bool bInspectTree = false, bInspectTreeHasInstance = true;
    bool bInspectTransitions = false;
    int32 InspectedNode = INDEX_NONE, InspectedExecution = INDEX_NONE, InspectedTransition = INDEX_NONE;
    bool bRevealInspector = false, bOpenNodeInspector = false;
    char Filter[128] = {};
    void DrawTimeline();
    void DrawHierarchy();
    void DrawInspector();
    void DrawTransitions(const FGASC_STDebugAsset& Asset,int32 State);
    void DrawBindings(const FString& Asset,int32 Node,int32 Through);
    FString DescribeTransition(const FString& AssetPath,uint64 Instance,int32 StateIndex,int32 TransitionIndex,int32 ExecutionIndex,bool Compact) const;
    void DrawNode(const FGASC_STDebugAsset& Asset, int32 Node);
    void DrawFeed();
    void DrawPerformance();
    bool Matches(const FGASC_STDebugRow& Row) const;
};
#endif
