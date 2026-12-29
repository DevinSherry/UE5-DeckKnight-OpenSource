#pragma once

#include "CoreMinimal.h"
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
#include "Debugger/StateTreeTraceTypes.h"
#include "Game/Systems/Debugging/GASC_RewindGhosts.h"
#include "Tickable.h"

class UStateTree;
class UStateTreeComponent;
class UAbilitySystemComponent;
class UGameplayMessageSubsystem;
struct FStateTreeDebugger;
namespace TraceServices { class IAnalysisSession; }

enum class EGASC_STDebugKind : uint8 { Phase, State, Task, Condition, Transition, Utility, Tag, Delegate, Input, Ability, Other, Parameters };

struct FGASC_STDebugRow
{
    double Time = 0, TraceTime = 0;
    uint64 Frame = 0;
    uint64 Instance = 0, ParallelChild = 0;
    int32 Depth = 0, Node = INDEX_NONE, State = INDEX_NONE, Transition = INDEX_NONE;
    int32 Evaluation = INDEX_NONE;
    int32 SourceState = INDEX_NONE, TargetState = INDEX_NONE;
    EGASC_STDebugKind Kind = EGASC_STDebugKind::Other;
    EStateTreeTraceEventType Event = EStateTreeTraceEventType::Unset;
    EStateTreeRunStatus Status = EStateTreeRunStatus::Unset;
    FString Asset, Name, Result, Data, Debug, Trigger;
    bool bFailed = false, bPassed = false, bPush = false, bPop = false;
    TArray<FString> ActiveStates;
};

struct FGASC_STDebugNode
{
    FString Name, Type, Definition, Bindings, ParallelAsset, DefaultInstanceValues;
};
struct FGASC_STDebugTransition
{
    int32 Index = INDEX_NONE, Target = INDEX_NONE;
    FString Trigger, Event, Definition;
    TArray<int32> Conditions;
};
struct FGASC_STDebugState
{
    FString Name, Definition;
    int32 Parent = INDEX_NONE;
    FString LinkedAsset;
    int32 LinkedState = INDEX_NONE;
    TArray<int32> Tasks, Conditions, Utility;
    TArray<FGASC_STDebugTransition> Transitions;
};
struct FGASC_STDebugAsset
{
    FString Name, Path;
    FString DefaultParameters;
    TArray<FGASC_STDebugState> States;
    TMap<int32, FGASC_STDebugNode> Nodes;
    TArray<int32> GlobalTasks, Evaluators;
};

enum class EGASC_STHierarchyKind : uint8 { Asset, State, Group, Task, Condition, Utility, Transition, Step };
struct FGASC_STHierarchyNode
{
    EGASC_STHierarchyKind Kind = EGASC_STHierarchyKind::Group;
    FString Asset, Label;
    uint64 Instance = 0;
    int32 State = INDEX_NONE, Node = INDEX_NONE, Transition = INDEX_NONE, Row = INDEX_NONE;
    bool bHasInstance = true, bActive = false, bExecutionSequence = false;
    TArray<int32> Children;
};
struct FGASC_STHierarchyEdge
{
    int32 Source = INDEX_NONE, Target = INDEX_NONE, Attempt = INDEX_NONE, Verdict = 0;
};
struct FGASC_STDebugCandidate
{
    TWeakObjectPtr<UStateTreeComponent> Component;
    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<const UStateTree> Asset;
    TWeakObjectPtr<UWorld> World;
    uint64 Instance = 0;
    bool bRecordedOnly = false;
    FString Name;
    FString AssetPath;
};

struct FGASC_STDebugExecutionNode
{
    int32 Row = INDEX_NONE;
    TArray<int32> Children;
    bool bAssetBoundary = false;
    bool bNoExecutionThisFrame = false;
};

struct FGASC_STDebugParallelTree
{
    uint64 Parent = 0;
    int32 Task = INDEX_NONE;
    FString ParentAsset, Asset;
};

struct FGASC_STBindingInspection
{
    FString Source,Target,Value;
    bool bCaptured=false;
};

/** Read-only recording model; event indices preserve multiple transitions in a single frame. */
class GASCOURSE_API FGASC_StateTreeDebug : public FTickableGameObject
{
public:
    static TSharedRef<FGASC_StateTreeDebug> Get();
    FGASC_StateTreeDebug();
    virtual ~FGASC_StateTreeDebug() override;
    virtual void Tick(float DeltaTime) override;
    virtual bool IsTickableWhenPaused() const override { return true; }
    virtual bool IsTickableInEditor() const override { return true; }
    virtual TStatId GetStatId() const override;
    void RefreshCandidates(UWorld* World);
    void Select(const FGASC_STDebugCandidate& Candidate);
    void ReadSession(const TraceServices::IAnalysisSession& Session, double TraceEnd);
    void Append(const FStateTreeTraceEventVariantType& Event, double TraceTime, uint64 Frame, uint64 Instance = 0);
    void ResetTrace();
    void Clear();
    void StartStandalone();
    void StopStandalone(bool KeepTrace=false);
    bool SaveRecording(const FString& Path);
    bool LoadRecording(const FString& Path);
    void ReturnToLive();
    static FString RecordingDirectory();
    static FString RecordingFileDialog(bool Save);
    static TArray<TPair<FString,FString>> ParseInspectionValues(const FString& Values);
    static FString FormatInspectionValue(const FString& Value);
    TArray<FGASC_STBindingInspection> InspectBindings(const FString& Asset,uint64 Instance,int32 Node,int32 Through) const;
    bool bOfflineRecording = false;
    FString RecordingPath, ReplayRootAsset;
    int32 FindAtTime(double Time) const;
    int32 FindNode(int32 Through, const FString& Asset, int32 Node, uint64 Instance = 0) const;
    int32 FindActiveStates(int32 Through, uint64 Instance = 0) const;
    int32 FindParameters(int32 Through, const FString& Asset, uint64 Instance) const;
    void BuildExecutionTree(int32 Through, TArray<FGASC_STDebugExecutionNode>& Nodes, TArray<int32>& Roots) const;
    void BuildHierarchy(int32 Through, TArray<FGASC_STHierarchyNode>& Nodes, TArray<int32>& Roots, TArray<FGASC_STHierarchyEdge>& Edges) const;
    int32 BuildHierarchyFocus(int32 Through, const TArray<FGASC_STHierarchyNode>& Nodes, const TArray<FGASC_STHierarchyEdge>& Edges, TArray<bool>& Expand, TArray<bool>& Targets) const;
    /** 0=attempted, -1=failed, 1=conditions passed/requested, 2=applied. Never reads beyond Through. */
    int32 GetTransitionVerdict(int32 Attempt, int32 Through) const;
    bool IsStateTreeEvent(int32 Row) const;
    bool IsSelectedInstance(uint64 Instance) const;
    int32 FindEventFrame(int32 Through, int32 Direction) const;
    void SeekRow(int32 Row, bool AutoScrollHierarchy = true);
    void SeekTime(double Time);
    void SeekFrame(uint64 Frame);
    void GetTimelineRange(double& Min, double& Max) const;
    void GetFrameRange(uint64& Min, uint64& Max) const;
    uint64 GetScrubFrame() const;
    bool bTimelineScrubbing = false;
    void SetPlaybackPaused(bool Paused);
    void StepFrame(int32 Direction);
    void CaptureAsset(const UStateTree* Asset);
    void DrawGhost();
    void RecordDiagnostic(const UObject* Source, const TCHAR* Kind, const FString& Message);

    TArray<FGASC_STDebugCandidate> Candidates;
    FGASC_STDebugCandidate Selected;
    TArray<FGASC_STDebugRow> Rows;
    TMap<FString, FGASC_STDebugAsset> Assets;
    TMap<uint64, FGASC_STDebugParallelTree> ParallelTrees;
    int32 Cursor = INDEX_NONE;
    double ScrubTime = 0;
    double TimelineEnd = 0;
    bool bFollowRewind = true, bRewindAttached = false, bRewindSimulating = false, bRewindRecording = false;
    bool bGhosts = true, bRecordGhosts = true, bStandaloneRecording = false, bLive = true;
    bool bLimitReached = false;
    bool bOpenRequested = false;
    FString Notice;
    FString GhostNotice;
    TFunction<bool(double)> RewindSeek;
    TFunction<bool(int32)> RewindStep;
    TFunction<bool(bool)> RewindPause;
    TFunction<bool()> RewindRecord;
    TFunction<UWorld*(UWorld*)> ResolveLiveWorld;
    TFunction<void(const FString&)> OpenAsset;
    TWeakObjectPtr<UWorld> World;
    double LastRead = -1;
    double PendingRewindSeek = -1;
    bool bAutoScrollHierarchy = true;
    bool bAutoExpandOnScrub = true;
    uint64 SeekRevision = 0;
    SIZE_T HistoryBytes = 0, GhostBytes = 0;
    uint64 HistoryRevision = 0;
    void TrimHistory(double LatestTime);
    int32 DroppedGhosts = 0;
    static constexpr int32 MaxEvents = 100000;
    static constexpr SIZE_T MaxHistoryBytes = 64 * 1024 * 1024;

private:
    friend class FGASCStateTreeTimelineScrubbingTest;
    void SerializeRecording(FArchive& Ar,int32 Version=2);
    struct FGhostFrame { double Time; uint64 Frame; uint64 Instance; FGASC_RewindActorPose Pose; };
    TArray<FGhostFrame> GhostFrames;
    TArray<FGASC_STDebugCandidate> RecordedCandidates;
    struct FRecordedFrame { double Time; uint64 Frame; };
    TArray<FRecordedFrame> RecordedFrames;
    FGASC_RewindGhostRenderer GhostRenderer;
    TUniquePtr<FStateTreeDebugger> Standalone;
    bool bOwnsTrace = false;
    struct FInstanceReadState
    {
        FString Asset;
        int32 Depth = 0, Evaluation = INDEX_NONE;
        TArray<int32> Phases;
    };
    TMap<uint64, FInstanceReadState> InstanceReadStates;
    double LastDiscovery = 0;
    int32 CaptureOffset = 0;
    struct FASCSubscription
    {
        TWeakObjectPtr<UAbilitySystemComponent> ASC;
        FDelegateHandle Event, Activated, Failed, Ended;
    };
    TArray<FASCSubscription> ASCSubscriptions;
    TWeakObjectPtr<UGameplayMessageSubsystem> MessageRouter;
    FDelegateHandle MessageBroadcast;
    void UpdateSubscriptions();
};

GASCOURSE_API void GASC_StateTreeDiagnostic(const UObject* Source, const TCHAR* Kind, const FString& Message);
#endif
