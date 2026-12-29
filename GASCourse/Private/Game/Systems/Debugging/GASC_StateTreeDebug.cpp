#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
#include "Game/DeveloperSettings/GASC_StateTreeDebuggerSettings.h"
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
#include "Components/StateTreeComponent.h"
#include "StateTree.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeNodeBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeInstanceData.h"
#include "StateTreeReference.h"
#include "StateTreeModule.h"
#include "Debugger/StateTreeDebugger.h"
#include "Debugger/StateTreeTraceProvider.h"
#include "Debugger/StateTreeTrace.h"
#include "PropertyBindingBinding.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "ObjectTrace.h"
#include "HAL/PlatformTime.h"
#include "TraceServices/Model/Frames.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Engine/GameInstance.h"
#include "ProfilingDebugging/TraceAuxiliary.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Tasks/StateTreeRunParallelStateTreeTask.h"
#include "Kismet/GameplayStatics.h"

static FAutoConsoleCommand GASCOpenStateTreeDebug(TEXT("gasc.StateTreeDebug"),TEXT("Open the ImGui StateTree debugger."),FConsoleCommandDelegate::CreateLambda([] { FGASC_StateTreeDebug::Get()->bOpenRequested=true; }));
static FAutoConsoleCommand GASCRecordStateTreeDebug(TEXT("gasc.StateTreeDebug.Record"),TEXT("Start StateTree debug recording (Rewind in PIE, local trace in Development)."),FConsoleCommandDelegate::CreateLambda([] { FGASC_StateTreeDebug::Get()->StartStandalone(); }));
static FAutoConsoleCommand GASCStopStateTreeDebug(TEXT("gasc.StateTreeDebug.Stop"),TEXT("Stop a local StateTree debug recording."),FConsoleCommandDelegate::CreateLambda([] { FGASC_StateTreeDebug::Get()->StopStandalone(); }));
static FAutoConsoleCommand GASCSaveStateTreeCapture(TEXT("gasc.StateTreeDebug.Save"),TEXT("Save selected StateTree history. Optional absolute .stcapture filename."),FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
{
    const FString Path=Args.IsEmpty()?FGASC_StateTreeDebug::RecordingDirectory()/(TEXT("StateTree_")+FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))+TEXT(".stcapture")):FString::Join(Args,TEXT(" "));
    auto Model=FGASC_StateTreeDebug::Get(); Model->SaveRecording(Path); UE_LOG(LogTemp,Display,TEXT("%s"),*Model->Notice);
}));
static FAutoConsoleCommand GASCLoadStateTreeCapture(TEXT("gasc.StateTreeDebug.Load"),TEXT("Load an absolute .stcapture filename for read-only inspection."),FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
{
    auto Model=FGASC_StateTreeDebug::Get(); Model->LoadRecording(FString::Join(Args,TEXT(" "))); UE_LOG(LogTemp,Display,TEXT("%s"),*Model->Notice);
}));

namespace GASCStateTreeDebug
{
    static FString Export(const UScriptStruct* Type, const void* Data)
    {
        FString Text;
        if (Type && Data) Type->ExportText(Text, Data, nullptr, nullptr, PPF_None, nullptr);
        return Text.Left(16384);
    }
    template<class T> static const T* ComponentStruct(const UStateTreeComponent* Component, FName Name)
    {
        const FStructProperty* Property = FindFProperty<FStructProperty>(UStateTreeComponent::StaticClass(), Name);
        return Property && Property->Struct == T::StaticStruct() ? Property->ContainerPtrToValuePtr<T>(Component) : nullptr;
    }
    static FGASC_STDebugCandidate Candidate(UStateTreeComponent* Component)
    {
        FGASC_STDebugCandidate Result;
        Result.Component = Component;
        Result.World = Component->GetWorld();
        AActor* Owner = Component->GetOwner();
        if (AController* Controller = Cast<AController>(Owner))
            if (Controller->GetPawn()) Owner = Controller->GetPawn();
        Result.Actor = Owner;
        const FStateTreeReference* Ref = ComponentStruct<FStateTreeReference>(Component, TEXT("StateTreeRef"));
        if (Ref) Result.Asset = Ref->GetStateTree();
        if (Result.Asset.IsValid()) Result.AssetPath=Result.Asset->GetPathName();
        const FStateTreeInstanceData* Data = ComponentStruct<FStateTreeInstanceData>(Component, TEXT("InstanceData"));
        if (Data && Data->GetExecutionState() && Data->GetExecutionState()->InstanceDebugId.IsValid()) Result.Instance = Data->GetExecutionState()->InstanceDebugId.ToUint64();
        Result.Name = FString::Printf(TEXT("%s / %s (%s.%s) [%s]"), *GetNameSafe(Owner), *GetNameSafe(Result.Asset.Get()), *GetNameSafe(Component->GetOwner()), *Component->GetName(), *GetNameSafe(Component->GetWorld()));
        return Result;
    }
    static bool Failed(EStateTreeTraceEventType Type)
    {
        return Type == EStateTreeTraceEventType::Failed || Type == EStateTreeTraceEventType::ForcedFailure || Type == EStateTreeTraceEventType::InternalForcedFailure;
    }
}

TSharedRef<FGASC_StateTreeDebug> FGASC_StateTreeDebug::Get()
{
    static TSharedRef<FGASC_StateTreeDebug> Instance = MakeShared<FGASC_StateTreeDebug>();
    return Instance;
}
FGASC_StateTreeDebug::FGASC_StateTreeDebug() = default;
FGASC_StateTreeDebug::~FGASC_StateTreeDebug()
{
    StopStandalone();
    if (auto* Router=MessageRouter.Get()) Router->OnDebugMessageBroadcast.Remove(MessageBroadcast);
    for (const auto& Subscription : ASCSubscriptions)
        if (auto* ASC = Subscription.ASC.Get())
        {
            ASC->RemoveGameplayEventTagContainerDelegate(FGameplayTagContainer(), Subscription.Event);
            ASC->AbilityActivatedCallbacks.Remove(Subscription.Activated);
            ASC->AbilityFailedCallbacks.Remove(Subscription.Failed);
            ASC->AbilityEndedCallbacks.Remove(Subscription.Ended);
        }
}
TStatId FGASC_StateTreeDebug::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(FGASC_StateTreeDebug, STATGROUP_Tickables); }

void FGASC_StateTreeDebug::RefreshCandidates(UWorld* InWorld)
{
    World = InWorld;
    if (bOfflineRecording) return;
    if (InWorld && !InWorld->IsGameWorld() && !Rows.IsEmpty() && !RecordedCandidates.IsEmpty() && !bStandaloneRecording && !bRewindRecording)
    {
        // Ending PIE destroys its components; keep their captured identities available for scrubbing/saving.
        Candidates=RecordedCandidates;
        for (auto& Candidate:Candidates) { Candidate.bRecordedOnly=true; Candidate.Name+=TEXT(" [recorded]"); }
        const auto* Previous=Candidates.FindByPredicate([&](const auto& C){return C.Instance==Selected.Instance;});
        if (Previous) Selected=*Previous; else Select(Candidates[0]);
        return;
    }
    if (!Selected.World.IsExplicitlyNull() && Selected.World.Get()!=InWorld) Selected={};
    Candidates.Reset();
    for (TObjectIterator<UStateTreeComponent> It; It; ++It)
        if (IsValid(*It) && !It->IsTemplate() && It->GetWorld() == InWorld && IsValid(It->GetOwner()))
            Candidates.Add(GASCStateTreeDebug::Candidate(*It));
    if (bStandaloneRecording || bRewindRecording)
        for (const auto& Candidate:Candidates)
        {
            if (!Candidate.Instance) continue;
            CaptureAsset(Candidate.Asset.Get());
            auto* Existing=RecordedCandidates.FindByPredicate([&](const auto& Entry){return Entry.Instance==Candidate.Instance;});
            if (Existing) *Existing=Candidate; else RecordedCandidates.Add(Candidate);
        }
    if (RecordedCandidates.Num()>4096) RecordedCandidates.RemoveAt(0,RecordedCandidates.Num()-4096,EAllowShrinking::No);
    for (const auto& Recorded:RecordedCandidates)
        if (Recorded.World==InWorld && !Candidates.ContainsByPredicate([&](const auto& Entry){return Entry.Instance==Recorded.Instance;}))
        {
            auto Archived=Recorded; Archived.bRecordedOnly=true; Archived.Name+=TEXT(" [recorded / despawned]"); Candidates.Add(MoveTemp(Archived));
        }
    Candidates.Sort([](const auto& A, const auto& B) { return A.Name < B.Name; });
    if (Selected.Name.IsEmpty() && !Candidates.IsEmpty())
    {
        const auto* Player=Candidates.FindByPredicate([](const auto& C){const auto* Pawn=Cast<APawn>(C.Actor.Get()); return Pawn && Pawn->IsPlayerControlled();});
        Select(Player?*Player:Candidates[0]);
    }
    if (Selected.Component.IsValid() && !Selected.bRecordedOnly)
    {
        auto Updated = GASCStateTreeDebug::Candidate(Selected.Component.Get());
        if (Updated.Instance != Selected.Instance || Updated.Asset!=Selected.Asset) Select(Updated);
        else Selected=Updated;
    }
}
void FGASC_StateTreeDebug::Select(const FGASC_STDebugCandidate& Candidate)
{
    Selected = Candidate;
    if (Selected.AssetPath.IsEmpty() && Selected.Asset.IsValid()) Selected.AssetPath=Selected.Asset->GetPathName();
    ++HistoryRevision;
    if (bOfflineRecording) { ReplayRootAsset=Selected.AssetPath; GhostRenderer.ClearGhostMeshes(); return; }
    if (Selected.Asset.IsValid()) CaptureAsset(Selected.Asset.Get());
}
void FGASC_StateTreeDebug::ResetTrace()
{
    Rows.Reset(); Assets.Reset(); ParallelTrees.Reset(); InstanceReadStates.Reset(); HistoryBytes = 0; LastRead = -1; PendingRewindSeek=-1; Cursor = INDEX_NONE;
    bLimitReached = false; bTimelineScrubbing=false;
    GhostRenderer.ClearGhostMeshes();
    if (Selected.Asset.IsValid()) CaptureAsset(Selected.Asset.Get());
}
void FGASC_StateTreeDebug::Clear()
{
    ResetTrace(); GhostFrames.Reset(); RecordedFrames.Reset(); RecordedCandidates.Reset(); GhostBytes = 0; DroppedGhosts = 0; TimelineEnd=0;
}

void FGASC_StateTreeDebug::CaptureAsset(const UStateTree* Asset)
{
    if (!Asset || Assets.Contains(Asset->GetPathName())) return;
    FGASC_STDebugAsset Snapshot;
    TArray<const UStateTree*> ReferencedAssets;
    Snapshot.Path = Asset->GetPathName(); Snapshot.Name = Asset->GetName();
    const FConstStructView Parameters=Asset->GetDefaultParameters().GetValue();
    if (Parameters.IsValid()) for (TFieldIterator<FProperty> It(Parameters.GetScriptStruct()); It; ++It)
    {
        FString Value; It->ExportText_InContainer(0,Value,Parameters.GetMemory(),nullptr,nullptr,PPF_None);
        if (const FStructProperty* Struct=CastField<FStructProperty>(*It); Struct && Struct->Struct==FGameplayTagQuery::StaticStruct())
        {
            const FGameplayTagQuery& Query=*Struct->ContainerPtrToValuePtr<FGameplayTagQuery>(Parameters.GetMemory());
            TArray<FString> Tags; for (const FGameplayTag& Tag:Query.GetGameplayTagArray()) Tags.Add(Tag.ToString());
            Value=Query.GetDescription()+TEXT(" | Tags: ")+FString::Join(Tags,TEXT(", "));
        }
        Snapshot.DefaultParameters+=It->GetName()+TEXT(" (")+It->GetCPPType()+TEXT(") = ")+Value+TEXT("\n");
    }
    for (int32 Index = 0; Index < Asset->GetNodes().Num(); ++Index)
    {
        FConstStructView View = Asset->GetNode(Index);
        const FStateTreeNodeBase* Node = View.GetPtr<const FStateTreeNodeBase>();
        if (!Node) continue;
        auto& Target = Snapshot.Nodes.Add(Index);
        const UStruct* InstanceType=Node->GetInstanceDataType();
        Target.Name = Node->Name.IsNone()?FName::NameToDisplayString(InstanceType && InstanceType->IsA<UClass>()?InstanceType->GetName():View.GetScriptStruct()->GetName(),false):Node->Name.ToString(); Target.Type = View.GetScriptStruct()->GetPathName();
        Target.Definition = GASCStateTreeDebug::Export(View.GetScriptStruct(), View.GetMemory());
        if (Node->InstanceTemplateIndex.IsValid())
        {
            const int32 Template=Node->InstanceTemplateIndex.Get();
            FConstStructView Defaults;
            const auto Source=Node->InstanceDataHandle.GetSource();
            if (Source==EStateTreeDataSourceType::EvaluationScopeInstanceData || Source==EStateTreeDataSourceType::EvaluationScopeInstanceDataObject)
            { if (Asset->GetDefaultEvaluationScopeInstanceData().IsValidIndex(Template)) Defaults=Asset->GetDefaultEvaluationScopeInstanceData().GetStruct(Template); }
            else if (Source==EStateTreeDataSourceType::SharedInstanceData || Source==EStateTreeDataSourceType::SharedInstanceDataObject)
            { const auto Shared=Asset->GetSharedInstanceData(); if (Shared && Shared->IsValidIndex(Template)) Defaults=Shared->GetStruct(Template); }
            else if (Asset->GetDefaultInstanceData().IsValidIndex(Template)) Defaults=Asset->GetDefaultInstanceData().GetStruct(Template);
            const UStruct* Type=Defaults.IsValid()?Defaults.GetScriptStruct():nullptr;
            const void* Memory=Defaults.IsValid()?Defaults.GetMemory():nullptr;
            if (Defaults.IsValid()) if (const auto* Wrapper=Defaults.GetPtr<const FStateTreeInstanceObjectWrapper>(); Wrapper && Wrapper->InstanceObject)
            { Type=Wrapper->InstanceObject->GetClass(); Memory=Wrapper->InstanceObject; }
            if (Type && Memory) for (TFieldIterator<FProperty> It(Type); It; ++It)
            {
                if (It->HasAnyPropertyFlags(CPF_Deprecated|CPF_EditorOnly)) continue;
                FString Value; It->ExportText_InContainer(0,Value,Memory,nullptr,nullptr,PPF_None);
                if (const FStructProperty* Struct=CastField<FStructProperty>(*It); Struct && Struct->Struct==FGameplayTagQuery::StaticStruct())
                {
                    const FGameplayTagQuery& Query=*Struct->ContainerPtrToValuePtr<FGameplayTagQuery>(Memory);
                    TArray<FString> Tags; for (const FGameplayTag& Tag:Query.GetGameplayTagArray()) Tags.Add(Tag.ToString());
                    Value=Query.GetDescription()+TEXT(" | Tags: ")+FString::Join(Tags,TEXT(", "));
                }
                Target.DefaultInstanceValues+=It->GetName()+TEXT(" = ")+Value+TEXT("\n");
                if (Target.DefaultInstanceValues.Len()>16384) { Target.DefaultInstanceValues+=TEXT("[defaults truncated]"); break; }
            }
        }
        if (View.GetScriptStruct()->IsChildOf(FStateTreeRunParallelStateTreeTask::StaticStruct()) && Node->InstanceTemplateIndex.IsValid()
            && Asset->GetDefaultInstanceData().IsValidIndex(Node->InstanceTemplateIndex.Get()))
            if (const auto* Parallel=Asset->GetDefaultInstanceData().GetStruct(Node->InstanceTemplateIndex.Get()).GetPtr<const FStateTreeRunParallelStateTreeTaskInstanceData>())
                if (const UStateTree* Child=Parallel->StateTree.GetStateTree())
                { Target.ParallelAsset=Child->GetPathName(); ReferencedAssets.AddUnique(Child); }
        const FPropertyBindingBindingCollection& Bindings = Asset->GetPropertyBindings();
        // Compiled batches survive cooking; editor struct GUIDs do not.
        for (const FStateTreeIndex16 BatchIndex:{Node->BindingsBatch,Node->OutputBindingsBatch})
        {
            if (!BatchIndex.IsValid() || BatchIndex.Get()>=Bindings.GetNumCopyBatches()) continue;
            const auto& Batch=Bindings.GetBatch(FPropertyBindingIndex16(BatchIndex.Get()));
            if (!Batch.BindingsBegin.IsValid() || !Batch.BindingsEnd.IsValid()) continue;
            Bindings.ForEachBinding(Batch.BindingsBegin,Batch.BindingsEnd,[&](const FPropertyBindingBinding& Binding,int32 BindingIndex)
            {
                const FConstStructView Handle=Binding.GetSourceDataHandleStruct();
                Target.Bindings+=GASCStateTreeDebug::Export(Handle.GetScriptStruct(),Handle.GetMemory())+TEXT(" | ")+Binding.GetSourcePath().ToString()+TEXT(" -> ")+Binding.GetTargetPath().ToString()+TEXT("\n");
            });
        }
    }
    for (const FCompactStateTreeState& State : Asset->GetStates())
    {
        auto& Target = Snapshot.States.AddDefaulted_GetRef();
        Target.Name = State.Name.ToString(); Target.Parent = State.Parent.IsValid() ? State.Parent.Index : INDEX_NONE;
        if (State.LinkedAsset) { Target.LinkedAsset=State.LinkedAsset->GetPathName(); ReferencedAssets.AddUnique(State.LinkedAsset); }
        if (State.LinkedState.IsValid()) Target.LinkedState=State.LinkedState.Index;
        Target.Definition = GASCStateTreeDebug::Export(FCompactStateTreeState::StaticStruct(), &State);
        for (int32 I = 0; I < State.TasksNum; ++I) Target.Tasks.Add(State.TasksBegin + I);
        for (int32 I = 0; I < State.EnterConditionsNum; ++I) Target.Conditions.Add(State.EnterConditionsBegin + I);
        for (int32 I = 0; I < State.UtilityConsiderationsNum; ++I) Target.Utility.Add(State.UtilityConsiderationsBegin + I);
        for (int32 I = 0; I < State.TransitionsNum; ++I)
        {
            const int32 Index = State.TransitionsBegin + I;
            const auto* Transition = Asset->GetTransitionFromIndex(FStateTreeIndex16(Index));
            if (!Transition) continue;
            auto& T = Target.Transitions.AddDefaulted_GetRef();
            T.Index = Index; T.Target = Transition->State.IsValid() ? Transition->State.Index : INDEX_NONE;
            T.Trigger = UEnum::GetValueOrBitfieldAsString(Transition->Trigger);
            T.Event = Transition->RequiredEvent.Tag.ToString();
            if (EnumHasAnyFlags(Transition->Trigger,EStateTreeTransitionTrigger::OnDelegate))
                T.Event=GASCStateTreeDebug::Export(FStateTreeDelegateDispatcher::StaticStruct(),&Transition->RequiredDelegateDispatcher);
            T.Definition = GASCStateTreeDebug::Export(FCompactStateTransition::StaticStruct(), Transition);
            for (int32 C = 0; C < Transition->ConditionsNum; ++C) T.Conditions.Add(Transition->ConditionsBegin + C);
        }
    }
    for (int32 I=0; I<Asset->GetGlobalTasksNum(); ++I) Snapshot.GlobalTasks.Add(Asset->GetGlobalTasksBegin()+I);
    for (int32 I=0; I<Asset->GetGlobalEvaluatorsNum(); ++I) Snapshot.Evaluators.Add(Asset->GetGlobalEvaluatorsBegin()+I);
    Assets.Add(Snapshot.Path, MoveTemp(Snapshot));
    // Insert before recursing so cyclic asset references remain finite.
    for (const UStateTree* Referenced:ReferencedAssets) CaptureAsset(Referenced);
}

void FGASC_StateTreeDebug::Append(const FStateTreeTraceEventVariantType& Variant, double TraceTime, uint64 Frame, uint64 Instance)
{
    if (bLimitReached) return;
    if (!Instance) Instance=Selected.Instance;
    auto& ReadState=InstanceReadStates.FindOrAdd(Instance);
    if (ReadState.Asset.IsEmpty())
    {
        if (const auto* Parallel=ParallelTrees.Find(Instance)) ReadState.Asset=Parallel->Asset;
        else
        {
            const auto* Candidate=RecordedCandidates.FindByPredicate([&](const auto& C){return C.Instance==Instance;});
            if (!Candidate) Candidate=Candidates.FindByPredicate([&](const auto& C){return C.Instance==Instance;});
            if (Candidate) ReadState.Asset=Candidate->AssetPath;
            else if (Selected.Instance==Instance && Selected.Asset.IsValid()) ReadState.Asset=Selected.Asset->GetPathName();
        }
    }
    FString& CurrentAsset=ReadState.Asset;
    int32& PhaseDepth=ReadState.Depth;
    int32& Evaluation=ReadState.Evaluation;
    TArray<int32>& PhaseStack=ReadState.Phases;
    FGASC_STDebugRow Row;
    Row.TraceTime = TraceTime; Row.Frame = Frame; Row.Instance=Instance;
    if (const auto* FrameEvent = Variant.TryGet<FStateTreeTraceInstanceFrameEvent>())
        if (const UStateTree* Asset = FrameEvent->WeakStateTree.Get()) { CaptureAsset(Asset); CurrentAsset = Asset->GetPathName(); }
    Row.Asset = CurrentAsset;
    const UStateTree* Asset = FindObject<UStateTree>(nullptr, *CurrentAsset);
    Visit([&](const auto& Event)
    {
        Row.Time = Event.RecordingWorldTime; Row.Event = Event.EventType;
        Row.Result = UEnum::GetValueAsString(Event.EventType);
        if (Asset) Row.Name = Event.GetValueString(*Asset);
        Row.Data = Event.GetDataAsText().Left(16384); Row.Debug = Event.GetDebugText().Left(16384);
    }, Variant);
    if (const auto* Phase = Variant.TryGet<FStateTreeTracePhaseEvent>())
    {
        Row.Kind = EGASC_STDebugKind::Phase;
        Row.bPush = Phase->EventType == EStateTreeTraceEventType::Push;
        Row.bPop = Phase->EventType == EStateTreeTraceEventType::Pop;
        if (Row.bPop) PhaseDepth = FMath::Max(0, PhaseDepth - 1);
        Row.Depth = PhaseDepth;
        if (Row.bPush) { PhaseStack.Add(Rows.Num()); ++PhaseDepth; }
        if (Row.bPop && !PhaseStack.IsEmpty())
        {
            const int32 Begin = PhaseStack.Pop();
            Row.Debug = FString::Printf(TEXT("Traced scope wall time: %.4f ms"), (TraceTime - Rows[Begin].TraceTime) * 1000.0);
        }
    }
    else Row.Depth = PhaseDepth;
    if (const auto* Node = Variant.TryGet<FStateTreeTraceTaskEvent>())
    {
        Row.Kind = EGASC_STDebugKind::Task; Row.Node = Node->Index.Get(); Row.Status = Node->Status;
        Row.Result += TEXT(" / ") + UEnum::GetValueAsString(Node->Status);
        Row.bFailed = Node->Status == EStateTreeRunStatus::Failed;
        Row.bPassed = Node->Status == EStateTreeRunStatus::Succeeded;
    }
    if (const auto* Node = Variant.TryGet<FStateTreeTraceConditionEvent>())
    {
        Row.Kind = EGASC_STDebugKind::Condition; Row.Node = Node->Index.Get();
        Row.bFailed = GASCStateTreeDebug::Failed(Node->EventType);
        Row.bPassed = Node->EventType == EStateTreeTraceEventType::Passed || Node->EventType == EStateTreeTraceEventType::ForcedSuccess;
    }
    if (const auto* Node = Variant.TryGet<FStateTreeTraceEvaluatorEvent>())
    {
        Row.Kind = Row.Debug.Contains(TEXT("[Utility]")) ? EGASC_STDebugKind::Utility : EGASC_STDebugKind::Other;
        Row.Node = Node->Index.Get();
    }
    if (const auto* State = Variant.TryGet<FStateTreeTraceStateEvent>())
    { Row.Kind = EGASC_STDebugKind::State; Row.State = State->GetStateHandle().Index; }
    if (const auto* Transition = Variant.TryGet<FStateTreeTraceTransitionEvent>())
    {
        Row.Kind = EGASC_STDebugKind::Transition;
        Row.Transition = Transition->TransitionSource.TransitionIndex.IsValid() ? Transition->TransitionSource.TransitionIndex.Get() : INDEX_NONE;
        Row.bPassed = Row.Event == EStateTreeTraceEventType::Passed || Row.Event == EStateTreeTraceEventType::OnRequesting || Row.Event == EStateTreeTraceEventType::OnTransition;
        Row.bFailed=Row.Event==EStateTreeTraceEventType::Failed;
        Row.TargetState=Transition->TransitionSource.TargetState.Index;
        if (const auto* Definition=Assets.Find(Row.Asset))
            for (int32 S=0; S<Definition->States.Num(); ++S) for (const auto& T:Definition->States[S].Transitions)
                if (T.Index==Row.Transition) { Row.SourceState=S; Row.Trigger=T.Trigger; Row.Result+=TEXT(" / ")+T.Trigger; }
        if (Row.Event == EStateTreeTraceEventType::OnEvaluating) { Evaluation = Rows.Num(); Row.Evaluation=Evaluation; }
        else for (int32 I=Rows.Num()-1; I>=0; --I)
            if (Rows[I].Instance==Instance && Rows[I].Kind==EGASC_STDebugKind::Transition && Rows[I].Event==EStateTreeTraceEventType::OnEvaluating && Rows[I].Asset==Row.Asset && Rows[I].Transition==Row.Transition)
            { Row.Evaluation=I; break; }
    }
    // Only associate conditions with the current transition if the compiled condition range matches.
    if (Row.Kind == EGASC_STDebugKind::Condition && Rows.IsValidIndex(Evaluation))
    {
        const auto& Attempt = Rows[Evaluation];
        const auto* Definition = Assets.Find(Row.Asset);
        if (Definition && Attempt.Asset == Row.Asset)
            for (const auto& State : Definition->States) for (const auto& Transition : State.Transitions)
                if (Transition.Index == Attempt.Transition && Transition.Conditions.Contains(Row.Node))
                { Row.Evaluation = Evaluation; Row.Transition = Attempt.Transition; Row.Trigger=Transition.Trigger; }
    }
    if (const auto* Log = Variant.TryGet<FStateTreeTraceLogEvent>())
    {
        Row.Name = Log->Message;
        if (Row.Name.StartsWith(TEXT("[Parameters] ")))
        { Row.Kind=EGASC_STDebugKind::Parameters; Row.Data=Row.Name.Mid(13); Row.Name=TEXT("Global parameters"); }
        if (Row.Name.StartsWith(TEXT("[Parallel.Tree]")))
        {
            uint64 Child=0; int32 Task=INDEX_NONE;
            FParse::Value(*Row.Name,TEXT("Child="),Child); FParse::Value(*Row.Name,TEXT("Node="),Task);
            const int32 AssetStart=Row.Name.Find(TEXT("Asset="));
            if (Child && Child!=Instance && Task!=INDEX_NONE && AssetStart!=INDEX_NONE)
            {
                const FString ChildAsset=Row.Name.Mid(AssetStart+6);
                ParallelTrees.Add(Child,{Instance,Task,Row.Asset,ChildAsset});
                Row.ParallelChild=Child; Row.Node=Task;
                Row.Name=TEXT("Run Parallel Tree: ")+FPackageName::GetShortName(ChildAsset);
                Row.Debug=ChildAsset+FString::Printf(TEXT("\nParallel instance: %llu | parent instance: %llu | task: %d"),Child,Instance,Task);
            }
        }
        if (Row.Name.StartsWith(TEXT("[Tag."))) Row.Kind = EGASC_STDebugKind::Tag;
        if (Row.Name.StartsWith(TEXT("[GAS.Event]"))) Row.Kind = EGASC_STDebugKind::Ability;
        if (Row.Name.StartsWith(TEXT("[Delegate."))) Row.Kind = EGASC_STDebugKind::Delegate;
        if (Row.Name.StartsWith(TEXT("[Input]"))) Row.Kind = EGASC_STDebugKind::Input;
        if (Row.Name.StartsWith(TEXT("[Ability]"))) Row.Kind = EGASC_STDebugKind::Ability;
    }
    if (const auto* Active = Variant.TryGet<FStateTreeTraceActiveStatesEvent>())
    {
        Row.Kind = EGASC_STDebugKind::State;
        Row.Name = TEXT("Active state hierarchy");
        for (const auto& PerAsset : Active->ActiveStates.PerAssetStates)
            if (const UStateTree* Tree = PerAsset.WeakStateTree.Get())
            {
                CaptureAsset(Tree);
                for (auto Handle : PerAsset.ActiveStates)
                    Row.ActiveStates.Add(Tree->GetPathName() + TEXT("#") + FString::FromInt(Handle.Index));
            }
        // Empty is meaningful: a stopped tree must not retain its previous active states.
        Row.bPush = true;
    }
    Row.Data.Shrink(); Row.Debug.Shrink(); Row.Name.Shrink();
    if (Row.Node!=INDEX_NONE && (Row.Name.IsEmpty() || Row.Name==TEXT("None")))
        if (const auto* Definition=Assets.Find(Row.Asset)) if (const auto* Node=Definition->Nodes.Find(Row.Node)) Row.Name=Node->Name;
    HistoryBytes += sizeof(Row) + Row.Name.GetAllocatedSize() + Row.Data.GetAllocatedSize() + Row.Debug.GetAllocatedSize() + Row.Asset.GetAllocatedSize();
    Rows.Add(MoveTemp(Row));
}

void FGASC_StateTreeDebug::TrimHistory(double LatestTime)
{
    const double Cutoff=LatestTime-FMath::Max(1.f,GetDefault<UGASC_StateTreeDebuggerSettings>()->HistoryLengthSeconds);
    int32 Remove=0;
    while (Remove<Rows.Num()-1 && (Rows[Remove].Time<Cutoff || Rows.Num()-Remove>MaxEvents || HistoryBytes>MaxHistoryBytes))
    {
        const auto& Old=Rows[Remove++];
        HistoryBytes-=sizeof(Old)+Old.Name.GetAllocatedSize()+Old.Data.GetAllocatedSize()+Old.Debug.GetAllocatedSize()+Old.Asset.GetAllocatedSize();
    }
    if (Remove)
    {
        ++HistoryRevision;
        Rows.RemoveAt(0,Remove,EAllowShrinking::No);
        for (auto& Kept:Rows) Kept.Evaluation=Kept.Evaluation>=Remove?Kept.Evaluation-Remove:INDEX_NONE;
        for (auto& Pair:InstanceReadStates)
        {
            Pair.Value.Evaluation=Pair.Value.Evaluation>=Remove?Pair.Value.Evaluation-Remove:INDEX_NONE;
            for (int32& Phase:Pair.Value.Phases) Phase=Phase>=Remove?Phase-Remove:INDEX_NONE;
            Pair.Value.Phases.Remove(INDEX_NONE);
        }
        Cursor=Cursor>=Remove?Cursor-Remove:0;
        if (ScrubTime<Rows[0].Time) ScrubTime=Rows[0].Time;
    }
    bLimitReached=false;
}

void FGASC_StateTreeDebug::ReadSession(const TraceServices::IAnalysisSession& Session, double TraceEnd)
{
    if (bOfflineRecording) return;
    if (bLimitReached) return;
    TraceServices::FAnalysisSessionReadScope Lock(Session);
    const auto* Provider = Session.ReadProvider<IStateTreeTraceProvider>(FStateTreeTraceProvider::ProviderName);
    if (!Provider) return;
    const auto& Frames = TraceServices::ReadFrameProvider(Session);
    // Merge all descendant timelines in trace order. Only commit complete game frames,
    // otherwise a child may be read before its parent's relationship record arrives.
    double End=LastRead;
    for (uint64 Count=Frames.GetFrameCount(TraceFrameType_Game); Count>0; --Count)
    {
        const auto* Frame=Frames.GetFrame(TraceFrameType_Game,Count-1);
        if (Frame && FMath::IsFinite(Frame->EndTime) && Frame->EndTime<=TraceEnd) { End=Frame->EndTime; break; }
    }
    if (End<=LastRead) return;
    struct FPendingEvent { double Time; uint64 Instance, Frame; FStateTreeTraceEventVariantType Event; };
    TArray<FPendingEvent> Pending;
    TArray<uint64> Instances;
    if (Selected.Instance) Instances.Add(Selected.Instance);
    for (const auto& Candidate:Candidates) if (Candidate.Instance) { Instances.AddUnique(Candidate.Instance); CaptureAsset(Candidate.Asset.Get()); }
    for (const auto& Candidate:RecordedCandidates) if (Candidate.Instance) Instances.AddUnique(Candidate.Instance);
    for (const auto& Pair:ParallelTrees) Instances.AddUnique(Pair.Key);
    for (int32 InstanceIndex=0; InstanceIndex<Instances.Num(); ++InstanceIndex)
    {
        const uint64 Instance=Instances[InstanceIndex];
        const double InstanceBegin=InstanceReadStates.Contains(Instance)?FMath::Max(0.,LastRead):FMath::Max(0.,End-GetDefault<UGASC_StateTreeDebuggerSettings>()->HistoryLengthSeconds);
        Provider->ReadTimelines(FStateTreeInstanceDebugId(Instance), [&](auto Id, const auto& Timeline)
        {
            Timeline.EnumerateEvents(InstanceBegin,End,[&](double Begin,double Finish,uint32 Depth,const FStateTreeTraceEventVariantType& Event)
            {
                if (Begin<InstanceBegin || Begin>=End) return TraceServices::EEventEnumerate::Continue;
                TraceServices::FFrame Frame;
                if (!Frames.GetFrameFromTime(TraceFrameType_Game,Begin,Frame) || !FMath::IsFinite(Frame.EndTime)) return TraceServices::EEventEnumerate::Continue;
                if (const auto* Log=Event.TryGet<FStateTreeTraceLogEvent>(); Log && Log->Message.StartsWith(TEXT("[Parallel.Tree]")))
                {
                    uint64 Child=0; int32 Task=INDEX_NONE;
                    FParse::Value(*Log->Message,TEXT("Child="),Child); FParse::Value(*Log->Message,TEXT("Node="),Task);
                    const int32 AssetStart=Log->Message.Find(TEXT("Asset="));
                    if (Child && Child!=Instance && Task!=INDEX_NONE && AssetStart!=INDEX_NONE)
                    {
                        ParallelTrees.FindOrAdd(Child)={Instance,Task,FString(),Log->Message.Mid(AssetStart+6)};
                        Instances.AddUnique(Child);
                    }
                }
                Pending.Add({Begin,Instance,Frame.Index,Event});
                if (Pending.Num()>=MaxEvents*2)
                {
                    Pending.StableSort([](const auto& A,const auto& B){return A.Time<B.Time;});
                    Pending.RemoveAt(0,Pending.Num()-MaxEvents,EAllowShrinking::No);
                }
                return TraceServices::EEventEnumerate::Continue;
            });
        });
    }
    Pending.StableSort([](const auto& A,const auto& B){return A.Time<B.Time;});
    if (Pending.Num()>MaxEvents) Pending.RemoveAt(0,Pending.Num()-MaxEvents,EAllowShrinking::No);
    for (const auto& Event:Pending) { Append(Event.Event,Event.Time,Event.Frame,Event.Instance); if (bLimitReached) break; }
    LastRead = End;
    if (!Rows.IsEmpty()) TrimHistory(Rows.Last().Time);
    if (bLive && (!bFollowRewind || !bRewindAttached) && !Rows.IsEmpty()) { Cursor = Rows.Num() - 1; ScrubTime = Rows.Last().Time; }
}

int32 FGASC_StateTreeDebug::FindAtTime(double Time) const
{
    int32 Found = INDEX_NONE;
    // World recording time can restart across travel; preserve trace order instead of assuming sorted times.
    for (int32 I = 0; I < Rows.Num(); ++I) if (Rows[I].Time <= Time + 1.e-7) Found = I;
    return Found;
}
int32 FGASC_StateTreeDebug::FindNode(int32 Through, const FString& Asset, int32 Node, uint64 Instance) const
{
    if (!Instance) Instance=Selected.Instance;
    for (int32 I = FMath::Min(Through, Rows.Num() - 1); I >= 0; --I) if (Rows[I].Instance==Instance && Rows[I].Asset == Asset && Rows[I].Node == Node && !Rows[I].ParallelChild) return I;
    return INDEX_NONE;
}
int32 FGASC_StateTreeDebug::FindActiveStates(int32 Through, uint64 Instance) const
{
    if (!Instance) Instance=Selected.Instance;
    for (int32 I = FMath::Min(Through, Rows.Num() - 1); I >= 0; --I)
        if (Rows[I].Instance==Instance && Rows[I].Kind == EGASC_STDebugKind::State && Rows[I].bPush) return I;
    return INDEX_NONE;
}
int32 FGASC_StateTreeDebug::FindParameters(int32 Through,const FString& Asset,uint64 Instance) const
{
    for (int32 I=FMath::Min(Through,Rows.Num()-1); I>=0; --I)
        if (Rows[I].Kind==EGASC_STDebugKind::Parameters && Rows[I].Asset==Asset && Rows[I].Instance==Instance) return I;
    return INDEX_NONE;
}
int32 FGASC_StateTreeDebug::GetTransitionVerdict(int32 Attempt, int32 Through) const
{
    if (!Rows.IsValidIndex(Attempt) || Attempt>Through) return 0;
    int32 Verdict=0;
    for (int32 I=Attempt; I<=Through && Rows.IsValidIndex(I); ++I)
    {
        const auto& Row=Rows[I];
        if (Row.Kind!=EGASC_STDebugKind::Transition || Row.Evaluation!=Attempt) continue;
        if (Row.bFailed) Verdict=-1;
        if (Row.bPassed) Verdict=1;
        if (Row.Event==EStateTreeTraceEventType::OnTransition) Verdict=2;
    }
    return Verdict;
}
bool FGASC_StateTreeDebug::IsStateTreeEvent(int32 Index) const
{
    if (!Rows.IsValidIndex(Index)) return false;
    const auto& Row=Rows[Index];
    if (!IsSelectedInstance(Row.Instance)) return false;
    return (Row.Kind==EGASC_STDebugKind::Transition && Row.Event==EStateTreeTraceEventType::OnEvaluating
            && (Row.Trigger.Contains(TEXT("OnEvent")) || Row.Trigger.Contains(TEXT("OnDelegate"))))
        || Row.Name.StartsWith(TEXT("[Tag.Sent]")) || Row.Name.StartsWith(TEXT("[Delegate.Broadcast]"));
}
bool FGASC_StateTreeDebug::IsSelectedInstance(uint64 Instance) const
{
    if (!Selected.Instance) return Candidates.IsEmpty() || Instance==0;
    for (int32 Depth=0; Depth<64; ++Depth)
    {
        if (Instance==Selected.Instance) return true;
        const auto* Parallel=ParallelTrees.Find(Instance); if (!Parallel) return false;
        Instance=Parallel->Parent;
    }
    return false;
}
int32 FGASC_StateTreeDebug::FindEventFrame(int32 Through,int32 Direction) const
{
    if (!Rows.IsValidIndex(Through) || !Direction) return INDEX_NONE;
    Direction=Direction<0?-1:1;
    const uint64 CurrentFrame=Rows[Through].Frame;
    for (int32 I=Through+Direction; Rows.IsValidIndex(I); I+=Direction)
        if (Rows[I].Frame!=CurrentFrame && IsStateTreeEvent(I))
        {
            const uint64 Frame=Rows[I].Frame;
            while (Rows.IsValidIndex(I+1) && Rows[I+1].Frame==Frame) ++I;
            return I; // Inspect the entire destination frame, including its outcomes.
        }
    return INDEX_NONE;
}
void FGASC_StateTreeDebug::BuildExecutionTree(int32 Through,TArray<FGASC_STDebugExecutionNode>& Nodes,TArray<int32>& Roots) const
{
    Nodes.Reset(); Roots.Reset();
    if (!Rows.IsValidIndex(Through)) return;
    int32 Begin=Through,End=Through;
    const uint64 Frame=Rows[Through].Frame;
    while (Begin>0 && Rows[Begin-1].Frame==Frame) --Begin;
    while (Rows.IsValidIndex(End+1) && Rows[End+1].Frame==Frame) ++End;
    TMap<uint64,TArray<int32>> Stacks;
    TMap<int32,int32> Evaluations;
    TMap<FString,int32> AssetBranches;
    TMap<uint64,int32> LastEvaluations;
    for (int32 I=Begin; I<=End; ++I)
    {
        const auto& Row=Rows[I];
        if (!IsSelectedInstance(Row.Instance)) continue;
        if (Row.ParallelChild) continue; // Relationship metadata is presented on its task/child branch.
        auto& Stack=Stacks.FindOrAdd(Row.Instance);
        int32& LastEvaluation=LastEvaluations.FindOrAdd(Row.Instance,INDEX_NONE);
        const bool Scope=Row.Kind==EGASC_STDebugKind::Phase || Row.Kind==EGASC_STDebugKind::State;
        if (Scope && Row.Event==EStateTreeTraceEventType::Pop) { if (!Stack.IsEmpty()) Stack.Pop(); continue; }
        if (Row.Kind==EGASC_STDebugKind::Other && Row.Node==INDEX_NONE) continue;
        if (Row.Kind==EGASC_STDebugKind::State && Row.bPush && Row.Event!=EStateTreeTraceEventType::Push) continue;
        int32 Parent=Stack.IsEmpty()?INDEX_NONE:Stack.Last();
        if (Row.Kind==EGASC_STDebugKind::Phase && Row.Event==EStateTreeTraceEventType::Push && Row.Name.Contains(TEXT("Transition")) && Row.Name.Contains(TEXT("Condition")) && LastEvaluation!=INDEX_NONE && Rows[Nodes[LastEvaluation].Row].Asset==Row.Asset)
            Parent=LastEvaluation;
        if (Row.Evaluation!=INDEX_NONE && Row.Evaluation!=I)
            if (const int32* Attempt=Evaluations.Find(Row.Evaluation))
                if (!(Row.Kind==EGASC_STDebugKind::Condition && Parent!=INDEX_NONE && Rows[Nodes[Parent].Row].Kind==EGASC_STDebugKind::Phase)) Parent=*Attempt;
        if (!Row.Asset.IsEmpty() && (Parent==INDEX_NONE || Rows[Nodes[Parent].Row].Asset!=Row.Asset))
        {
            const FString Key=FString::Printf(TEXT("%llu|%d|%s"),Row.Instance,Parent,*Row.Asset);
            int32* Existing=AssetBranches.Find(Key);
            if (Existing) Parent=*Existing;
            else
            {
                const int32 Boundary=Nodes.Num(); Nodes.Add({I,{},true});
                if (Parent!=INDEX_NONE) Nodes[Parent].Children.Add(Boundary); else Roots.Add(Boundary);
                AssetBranches.Add(Key,Boundary); Parent=Boundary;
            }
        }
        const int32 Index=Nodes.Num(); Nodes.Add({I,{},false});
        if (Parent!=INDEX_NONE) Nodes[Parent].Children.Add(Index); else Roots.Add(Index);
        if (Row.Kind==EGASC_STDebugKind::Transition && Row.Event==EStateTreeTraceEventType::OnEvaluating) { Evaluations.Add(I,Index); LastEvaluation=Index; }
        if (Scope && Row.Event==EStateTreeTraceEventType::Push) Stack.Add(Index);
    }
    // Retain inspectable child branches when scheduling leaves a running child idle this frame.
    for (const auto& Pair:ParallelTrees)
    {
        if (!IsSelectedInstance(Pair.Key)) continue;
        if (Nodes.ContainsByPredicate([&](const auto& N){return N.bAssetBoundary && Rows[N.Row].Instance==Pair.Key && Rows[N.Row].Asset==Pair.Value.Asset;})) continue;
        for (int32 I=Through; I>=0; --I)
            if (Rows[I].Instance==Pair.Key && Rows[I].Asset==Pair.Value.Asset)
            {
                Roots.Add(Nodes.Num()); Nodes.Add({I,{},true,true}); break;
            }
    }
    // Parallel contexts have separate phase stacks. Attach their asset branches to the
    // exact parent task, including when several tasks execute the same child asset.
    const TArray<int32> Unattached=Roots;
    for (int32 Root:Unattached)
    {
        const auto& ChildRow=Rows[Nodes[Root].Row];
        const auto* Parallel=ParallelTrees.Find(ChildRow.Instance);
        if (!Parallel) continue;
        int32 Owner=INDEX_NONE;
        double BestDistance=TNumericLimits<double>::Max();
        for (int32 N=0; N<Nodes.Num(); ++N)
        {
            if (Nodes[N].bAssetBoundary) continue;
            const auto& Candidate=Rows[Nodes[N].Row];
            if (Candidate.Instance!=Parallel->Parent || Candidate.Asset!=Parallel->ParentAsset || Candidate.Node!=Parallel->Task || Candidate.Kind!=EGASC_STDebugKind::Task) continue;
            const double Distance=FMath::Abs(Candidate.TraceTime-ChildRow.TraceTime);
            if (Distance<BestDistance) { Owner=N; BestDistance=Distance; }
        }
        if (Owner!=INDEX_NONE) { Nodes[Owner].Children.Add(Root); Roots.Remove(Root); }
    }
}
void FGASC_StateTreeDebug::BuildHierarchy(int32 Through,TArray<FGASC_STHierarchyNode>& Nodes,TArray<int32>& Roots,TArray<FGASC_STHierarchyEdge>& Edges) const
{
    Nodes.Reset(); Roots.Reset(); Edges.Reset();
    const uint64 Frame=Rows.IsValidIndex(Through)?Rows[Through].Frame:MAX_uint64;
    FString RootAsset=bOfflineRecording?ReplayRootAsset:Selected.Asset.IsValid()?Selected.Asset->GetPathName():!Selected.AssetPath.IsEmpty()?Selected.AssetPath:Rows.IsEmpty()?FString():Rows[0].Asset;
    auto ScopeKey=[](const FString& Asset,uint64 Instance){return FString::Printf(TEXT("%llu|%s"),Instance,*Asset);};
    TMap<FString,TMap<int32,int32>> Snapshots;
    TMap<FString,TArray<int32>> Attempts;
    TMap<int32,TArray<int32>> Checks;
    TMap<uint64,int32> ActiveByInstance;
    TSet<uint64> ObservedInstances;
    for (int32 I=0; I<=Through && Rows.IsValidIndex(I); ++I)
    {
        const auto& Row=Rows[I]; ObservedInstances.Add(Row.Instance);
        if (Row.ParallelChild) ObservedInstances.Add(Row.ParallelChild);
        if (Row.Kind==EGASC_STDebugKind::State && Row.bPush) ActiveByInstance.Add(Row.Instance,I);
        if (Row.Node!=INDEX_NONE && !Row.ParallelChild) Snapshots.FindOrAdd(ScopeKey(Row.Asset,Row.Instance)).Add(Row.Node,I);
        if (Row.Frame!=Frame) continue;
        if (Row.Kind==EGASC_STDebugKind::Transition && Row.Event==EStateTreeTraceEventType::OnEvaluating) Attempts.FindOrAdd(ScopeKey(Row.Asset,Row.Instance)).Add(I);
        if (Row.Kind==EGASC_STDebugKind::Condition && Row.Evaluation!=INDEX_NONE) Checks.FindOrAdd(Row.Evaluation).Add(I);
    }
    TSet<FString> Path;
    auto Add=[&](EGASC_STHierarchyKind Kind,const FString& Asset,uint64 Instance,const FString& Label,int32 Parent,bool HasInstance)
    {
        const int32 Index=Nodes.Num();
        FGASC_STHierarchyNode N; N.Kind=Kind; N.Asset=Asset; N.Instance=Instance; N.Label=Label; N.bHasInstance=HasInstance;
        Nodes.Add(MoveTemp(N));
        if (Parent!=INDEX_NONE) Nodes[Parent].Children.Add(Index); else Roots.Add(Index);
        return Index;
    };
    TFunction<void(const FString&,uint64,int32,int32,bool,const FString&,int32)> AddAsset;
    AddAsset=[&](const FString& AssetPath,uint64 Instance,int32 Parent,int32 Subtree,bool HasInstance,const FString& Prefix,int32 Depth)
    {
        if (Depth>48 || Nodes.Num()>20000) return;
        const auto* Asset=Assets.Find(AssetPath);
        const FString Label=Prefix+(Asset?Asset->Name:FPackageName::GetShortName(AssetPath))
            +(HasInstance?FString():TEXT(" [not instantiated at playhead]"));
        const int32 Header=Add(EGASC_STHierarchyKind::Asset,AssetPath,Instance,Label,Parent,HasInstance);
        const FString Key=FString::Printf(TEXT("%llu|%s|%d"),Instance,*AssetPath,Subtree);
        if (!Asset || Path.Contains(Key)) { Add(EGASC_STHierarchyKind::Group,AssetPath,Instance,Asset?TEXT("Recursive reference (expand at its original location)"):TEXT("Asset definition unavailable"),Header,false); return; }
        Path.Add(Key);
        const int32* ActiveIndex=HasInstance?ActiveByInstance.Find(Instance):nullptr;
        const int32 Active=ActiveIndex?*ActiveIndex:INDEX_NONE;
        const FString Scope=ScopeKey(AssetPath,Instance);
        const auto* ScopeSnapshots=HasInstance?Snapshots.Find(Scope):nullptr;
        const auto* ScopeAttempts=HasInstance?Attempts.Find(Scope):nullptr;
        TMap<int32,int32> StateNodes;
        auto AddNode=[&](int32 NodeIndex,EGASC_STHierarchyKind Kind,int32 Owner,int32 State,bool StateActive)
        {
            const auto* Definition=Asset->Nodes.Find(NodeIndex);
            const int32 N=Add(Kind,AssetPath,Instance,Definition?Definition->Name:FString::Printf(TEXT("Node %d"),NodeIndex),Owner,HasInstance);
            Nodes[N].Node=NodeIndex; Nodes[N].State=State;
            if (ScopeSnapshots) if (const int32* Snapshot=ScopeSnapshots->Find(NodeIndex)) Nodes[N].Row=*Snapshot;
            if (Rows.IsValidIndex(Nodes[N].Row))
            {
                const auto& Snapshot=Rows[Nodes[N].Row];
                Nodes[N].bActive=StateActive && Snapshot.Status==EStateTreeRunStatus::Running && Snapshot.Event!=EStateTreeTraceEventType::OnExited;
            }
            return N;
        };
        TFunction<void(int32,int32)> AddTask;
        AddTask=[&](int32 Task,int32 Owner)
        {
            const int32 State=Nodes[Owner].State;
            const bool StateActive=Nodes[Owner].bActive;
            const auto* Definition=Asset->Nodes.Find(Task);
            bool Parallel=Definition && !Definition->ParallelAsset.IsEmpty();
            for (const auto& Pair:ParallelTrees) if (Pair.Value.Parent==Instance && Pair.Value.ParentAsset==AssetPath && Pair.Value.Task==Task) Parallel=true;
            const int32 N=Parallel?Owner:AddNode(Task,EGASC_STHierarchyKind::Task,Owner,State,StateActive);
            auto AddParallel=[&](const FString& ChildAsset,uint64 ChildInstance,bool Recorded)
            {
                const int32 HeaderIndex=Nodes.Num();
                AddAsset(ChildAsset,ChildInstance,N,INDEX_NONE,Recorded,TEXT("Parallel StateTree: "),Depth+1);
                if (Nodes.IsValidIndex(HeaderIndex))
                {
                    const int32 Details=AddNode(Task,EGASC_STHierarchyKind::Task,HeaderIndex,State,StateActive);
                    Nodes[Details].Asset=AssetPath; Nodes[Details].Instance=Instance;
                    Nodes[Details].Label=TEXT("Parallel runner task details");
                }
            };
            bool HaveRecordedChild=false;
            if (HasInstance)
                for (const auto& Pair:ParallelTrees)
                {
                    const auto& Child=Pair.Value;
                    if (Child.Parent!=Instance || Child.ParentAsset!=AssetPath || Child.Task!=Task) continue;
                    if (!ObservedInstances.Contains(Pair.Key)) continue;
                    AddParallel(Child.Asset,Pair.Key,true); HaveRecordedChild=true;
                }
            if (!HaveRecordedChild)
                if (Definition && !Definition->ParallelAsset.IsEmpty()) AddParallel(Definition->ParallelAsset,0,false);
        };
        if (Subtree==INDEX_NONE && (!Asset->GlobalTasks.IsEmpty() || !Asset->Evaluators.IsEmpty()))
        {
            const int32 Globals=Add(EGASC_STHierarchyKind::Group,AssetPath,Instance,TEXT("Global tasks & evaluators"),Header,HasInstance);
            Nodes[Globals].bActive=Rows.IsValidIndex(Active) && !Rows[Active].ActiveStates.IsEmpty();
            for (int32 Task:Asset->GlobalTasks) AddTask(Task,Globals);
            for (int32 Evaluator:Asset->Evaluators) AddNode(Evaluator,EGASC_STHierarchyKind::Utility,Globals,INDEX_NONE,Nodes[Globals].bActive);
        }
        TFunction<void(int32,int32,int32)> AddState;
        AddState=[&](int32 StateIndex,int32 Owner,int32 StateDepth)
        {
            if (StateDepth>64 || Nodes.Num()>20000 || !Asset->States.IsValidIndex(StateIndex)) return;
            const auto& State=Asset->States[StateIndex];
            const int32 N=Add(EGASC_STHierarchyKind::State,AssetPath,Instance,State.Name,Owner,HasInstance);
            Nodes[N].State=StateIndex;
            Nodes[N].bActive=Rows.IsValidIndex(Active) && Rows[Active].ActiveStates.Contains(AssetPath+TEXT("#")+FString::FromInt(StateIndex));
            Nodes[Header].bActive|=Nodes[N].bActive;
            StateNodes.Add(StateIndex,N);
            auto Group=[&](const TCHAR* Name){const int32 G=Add(EGASC_STHierarchyKind::Group,AssetPath,Instance,Name,N,HasInstance); Nodes[G].State=StateIndex; Nodes[G].bActive=Nodes[N].bActive; return G;};
            if (!State.Conditions.IsEmpty()) { const int32 G=Group(TEXT("Enter conditions")); for (int32 Condition:State.Conditions) AddNode(Condition,EGASC_STHierarchyKind::Condition,G,StateIndex,Nodes[N].bActive); }
            if (!State.Tasks.IsEmpty()) { const int32 G=Group(TEXT("Tasks")); for (int32 Task:State.Tasks) AddTask(Task,G); }
            if (!State.Transitions.IsEmpty())
            {
                const int32 G=Group(TEXT("Transitions"));
                for (const auto& T:State.Transitions)
                {
                    bool Attempted=false;
                    if (ScopeAttempts) for (int32 I:*ScopeAttempts)
                    {
                        const auto& R=Rows[I];
                        if (R.Frame==Frame && R.Instance==Instance && R.Asset==AssetPath && R.Transition==T.Index && R.Kind==EGASC_STDebugKind::Transition && R.Event==EStateTreeTraceEventType::OnEvaluating) { Attempted=true; break; }
                    }
                    if (!Attempted) continue;
                    const FString Target=Asset->States.IsValidIndex(T.Target)?Asset->States[T.Target].Name:TEXT("Completion / special target");
                    const int32 TN=Add(EGASC_STHierarchyKind::Transition,AssetPath,Instance,T.Trigger+TEXT(" ")+T.Event+TEXT(" -> ")+Target,G,HasInstance);
                    Nodes[TN].State=StateIndex; Nodes[TN].Transition=T.Index;
                    for (int32 Condition:T.Conditions) AddNode(Condition,EGASC_STHierarchyKind::Condition,TN,StateIndex,false);
                    if (ScopeAttempts)
                        for (int32 I:*ScopeAttempts)
                        {
                            const auto& Row=Rows[I];
                            if (Row.Frame!=Frame || Row.Instance!=Instance || Row.Asset!=AssetPath || Row.Transition!=T.Index || Row.Kind!=EGASC_STDebugKind::Transition || Row.Event!=EStateTreeTraceEventType::OnEvaluating) continue;
                            const int32 Attempt=Add(EGASC_STHierarchyKind::Step,AssetPath,Instance,FString::Printf(TEXT("Attempt at %.5f s"),Row.Time),TN,true);
                            Nodes[Attempt].Row=I; Nodes[Attempt].State=StateIndex; Nodes[Attempt].Transition=T.Index; Nodes[TN].Row=I;
                            if (const auto* ConditionChecks=Checks.Find(I)) for (int32 C:*ConditionChecks)
                                { const int32 Check=Add(EGASC_STHierarchyKind::Step,AssetPath,Instance,Rows[C].Name,Attempt,true); Nodes[Check].Row=C; Nodes[Check].Node=Rows[C].Node; Nodes[Check].State=StateIndex; }
                        }
                }
            }
            if (!State.Utility.IsEmpty()) { const int32 G=Group(TEXT("Utility considerations")); for (int32 Utility:State.Utility) AddNode(Utility,EGASC_STHierarchyKind::Utility,G,StateIndex,Nodes[N].bActive); }
            if (!State.LinkedAsset.IsEmpty()) AddAsset(State.LinkedAsset,Instance,N,INDEX_NONE,HasInstance,TEXT("Linked StateTree: "),Depth+1);
            if (State.LinkedState!=INDEX_NONE) AddAsset(AssetPath,Instance,N,State.LinkedState,HasInstance,TEXT("Linked subtree: "),Depth+1);
            for (int32 C=0; C<Asset->States.Num(); ++C) if (Asset->States[C].Parent==StateIndex) AddState(C,N,StateDepth+1);
        };
        if (Subtree!=INDEX_NONE) AddState(Subtree,Header,0);
        else for (int32 S=0; S<Asset->States.Num(); ++S) if (Asset->States[S].Parent==INDEX_NONE) AddState(S,Header,0);
        if (ScopeAttempts)
            for (int32 I:*ScopeAttempts)
            {
                const auto& Row=Rows[I];
                if (Row.Frame!=Frame || Row.Instance!=Instance || Row.Asset!=AssetPath || Row.Kind!=EGASC_STDebugKind::Transition || Row.Event!=EStateTreeTraceEventType::OnEvaluating) continue;
                const int32* Source=StateNodes.Find(Row.SourceState); if (!Source) continue;
                const int32 SourceNode=*Source;
                int32 Target=INDEX_NONE;
                if (const int32* Found=StateNodes.Find(Row.TargetState)) Target=*Found;
                else if (!Asset->States.IsValidIndex(Row.TargetState))
                {
                    const FString TargetLabel=Row.TargetState>=0?FStateTreeStateHandle(static_cast<uint16>(Row.TargetState)).Describe():TEXT("Completion");
                    Target=Add(EGASC_STHierarchyKind::State,AssetPath,Instance,TargetLabel,Header,HasInstance);
                    Nodes[Target].State=Row.TargetState; StateNodes.Add(Row.TargetState,Target);
                }
                if (Target!=INDEX_NONE) Edges.Add({SourceNode,Target,I,GetTransitionVerdict(I,Through)});
            }
        Path.Remove(Key);
    };
    if (!RootAsset.IsEmpty()) AddAsset(RootAsset,Selected.Instance,INDEX_NONE,INDEX_NONE,true,TEXT("StateTree: "),0);
    // Preserve the native chronological phase/step sequence inside the same hierarchy.
    if (Rows.IsValidIndex(Through) && !Roots.IsEmpty())
    {
        const int32 Sequence=Add(EGASC_STHierarchyKind::Group,RootAsset,Selected.Instance,TEXT("Frame execution sequence"),Roots[0],true);
        Nodes[Sequence].bExecutionSequence=true;
        TArray<FGASC_STDebugExecutionNode> Execution; TArray<int32> ExecutionRoots;
        BuildExecutionTree(Through,Execution,ExecutionRoots);
        TFunction<void(int32,int32)> Copy=[&](int32 Index,int32 Parent)
        {
            const auto& Source=Execution[Index]; if (Source.Row>Through || Source.bNoExecutionThisFrame) return;
            const auto& Row=Rows[Source.Row];
            const int32 N=Add(Source.bAssetBoundary?EGASC_STHierarchyKind::Group:EGASC_STHierarchyKind::Step,Row.Asset,Row.Instance,
                Source.bAssetBoundary?TEXT("Execution: ")+FPackageName::GetShortName(Row.Asset):Row.Name,Parent,true);
            Nodes[N].Row=Source.Row; Nodes[N].State=Row.State; Nodes[N].Node=Row.Node; Nodes[N].Transition=Row.Transition;
            Nodes[N].bExecutionSequence=true;
            for (int32 Child:Source.Children) Copy(Child,N);
        };
        for (int32 Root:ExecutionRoots) Copy(Root,Sequence);
    }
}

int32 FGASC_StateTreeDebug::BuildHierarchyFocus(int32 Through,const TArray<FGASC_STHierarchyNode>& Nodes,const TArray<FGASC_STHierarchyEdge>& Edges,TArray<bool>& Expand,TArray<bool>& Targets) const
{
    Expand.Init(false,Nodes.Num()); Targets.Init(false,Nodes.Num());
    TArray<int32> Parents; Parents.Init(INDEX_NONE,Nodes.Num());
    for (int32 N=0; N<Nodes.Num(); ++N) for (int32 Child:Nodes[N].Children) if (Parents.IsValidIndex(Child)) Parents[Child]=N;
    int32 Primary=INDEX_NONE,LatestAttempt=INDEX_NONE;
    for (int32 N=0; N<Nodes.Num(); ++N)
    {
        const auto& Node=Nodes[N];
        if (Node.Kind==EGASC_STHierarchyKind::State && Node.bActive) Targets[N]=true;
        if (!Node.bExecutionSequence && Node.Kind==EGASC_STHierarchyKind::Step && Rows.IsValidIndex(Node.Row)
            && Rows[Node.Row].Kind==EGASC_STDebugKind::Transition && Rows[Node.Row].Event==EStateTreeTraceEventType::OnEvaluating)
        {
            Targets[N]=true;
            if (Node.Row>LatestAttempt) { LatestAttempt=Node.Row; Primary=N; }
        }
    }
    for (const auto& Edge:Edges)
    {
        if (Targets.IsValidIndex(Edge.Source)) Targets[Edge.Source]=true;
        if (Targets.IsValidIndex(Edge.Target)) Targets[Edge.Target]=true;
    }
    // Prefer the state-owned attempt/check over its duplicate in the chronological sequence.
    bool SelectedStep=false;
    for (int32 N=0; N<Nodes.Num(); ++N)
        if (!Nodes[N].bExecutionSequence && Nodes[N].Kind==EGASC_STHierarchyKind::Step
            && (Nodes[N].Row==Through || (Rows.IsValidIndex(Through) && Rows[Through].Kind==EGASC_STDebugKind::Transition && Nodes[N].Row==Rows[Through].Evaluation)))
        { Targets[N]=true; Primary=N; SelectedStep=true; break; }
    if (!SelectedStep)
        for (int32 N=0; N<Nodes.Num(); ++N)
            if (Nodes[N].Kind==EGASC_STHierarchyKind::Step && Nodes[N].Row==Through) { Targets[N]=true; Primary=N; break; }
    if (Primary==INDEX_NONE)
    {
        int32 BestDepth=-1,BestScope=-1;
        for (int32 N=0; N<Nodes.Num(); ++N)
        {
            if (!Targets[N]) continue;
            int32 Depth=0; for (int32 P=Parents[N]; P!=INDEX_NONE && Depth<128; P=Parents[P]) ++Depth;
            const int32 Scope=Rows.IsValidIndex(Through) && Nodes[N].Instance==Rows[Through].Instance && Nodes[N].Asset==Rows[Through].Asset?1:0;
            if (Scope>BestScope || (Scope==BestScope && Depth>BestDepth)) { BestScope=Scope; BestDepth=Depth; Primary=N; }
        }
    }
    for (int32 N=0; N<Nodes.Num(); ++N)
        if (Nodes[N].bActive && Nodes[N].Kind==EGASC_STHierarchyKind::Group) Expand[N]=true;
    for (int32 N=0; N<Nodes.Num(); ++N)
        if (Targets[N])
        {
            Expand[N]=true;
            for (int32 P=Parents[N],Depth=0; P!=INDEX_NONE && Depth<128; P=Parents[P],++Depth) Expand[P]=true;
        }
    return Primary;
}

void FGASC_StateTreeDebug::SeekRow(int32 Row,bool AutoScrollHierarchy)
{
    if (!Rows.IsValidIndex(Row)) return;
    bAutoScrollHierarchy=AutoScrollHierarchy; ++SeekRevision;
    SetPlaybackPaused(true);
    Cursor = Row; ScrubTime = Rows[Row].Time; bLive = false;
    if (!bOfflineRecording && bFollowRewind && bRewindAttached && RewindSeek) PendingRewindSeek=RewindSeek(ScrubTime)?-1:ScrubTime;
}
void FGASC_StateTreeDebug::GetTimelineRange(double& Min, double& Max) const
{
    Min=Rows.IsEmpty()?0:Rows[0].Time;
    Max=FMath::Max(Min,TimelineEnd);
    if (!Rows.IsEmpty()) Max=FMath::Max(Max,Rows.Last().Time);
    if (!RecordedFrames.IsEmpty())
    {
        Min=FMath::Min(Min,RecordedFrames[0].Time);
        Max=FMath::Max(Max,RecordedFrames.Last().Time);
    }
}
void FGASC_StateTreeDebug::GetFrameRange(uint64& Min, uint64& Max) const
{
    Min=!RecordedFrames.IsEmpty()?RecordedFrames[0].Frame:(!Rows.IsEmpty()?Rows[0].Frame:0);
    Max=!RecordedFrames.IsEmpty()?RecordedFrames.Last().Frame:(!Rows.IsEmpty()?Rows.Last().Frame:Min);
}
uint64 FGASC_StateTreeDebug::GetScrubFrame() const
{
    if (!RecordedFrames.IsEmpty())
    {
        uint64 Frame=RecordedFrames[0].Frame;
        for (const auto& Recorded:RecordedFrames) if (Recorded.Time<=ScrubTime+1.e-7) Frame=Recorded.Frame;
        return Frame;
    }
    return Rows.IsValidIndex(Cursor)?Rows[Cursor].Frame:(!Rows.IsEmpty()?Rows[0].Frame:0);
}
void FGASC_StateTreeDebug::SeekTime(double Time)
{
    if (!FMath::IsFinite(Time) || (Rows.IsEmpty() && RecordedFrames.IsEmpty())) return;
    double Min,Max; GetTimelineRange(Min,Max);
    SetPlaybackPaused(true);
    bAutoScrollHierarchy=true; ++SeekRevision;
    ScrubTime=FMath::Clamp(Time,Min,Max); Cursor=FindAtTime(ScrubTime);
    if (!bOfflineRecording && bFollowRewind && bRewindAttached && RewindSeek)
        PendingRewindSeek=RewindSeek(ScrubTime)?-1:ScrubTime;
}
void FGASC_StateTreeDebug::SeekFrame(uint64 Frame)
{
    if (!RecordedFrames.IsEmpty())
    {
        double Time=RecordedFrames[0].Time;
        for (const auto& Recorded:RecordedFrames) if (Recorded.Frame<=Frame) Time=Recorded.Time;
        SeekTime(Time);
        return;
    }
    int32 Row=Rows.IsEmpty()?INDEX_NONE:0;
    for (int32 I=0; I<Rows.Num(); ++I) if (Rows[I].Frame<=Frame) Row=I;
    SeekRow(Row);
}
void FGASC_StateTreeDebug::SetPlaybackPaused(bool Paused)
{
    bLive=!Paused;
    if (bOfflineRecording) return;
    if (!Paused) PendingRewindSeek=-1;
    if (bFollowRewind && RewindPause && RewindPause(Paused))
    {
        if (!Paused) if (UWorld* W=World.Get()) UGameplayStatics::SetGamePaused(W,false);
    }
    else if (UWorld* W=World.Get()) UGameplayStatics::SetGamePaused(W,Paused);
}
void FGASC_StateTreeDebug::StepFrame(int32 Direction)
{
    bAutoScrollHierarchy=true; ++SeekRevision;
    SetPlaybackPaused(true);
    if (!bOfflineRecording && bFollowRewind && bRewindAttached && RewindStep && RewindStep(Direction)) return;
    if (!RecordedFrames.IsEmpty())
    {
        int32 Current=INDEX_NONE;
        for (int32 I=0; I<RecordedFrames.Num(); ++I) if (RecordedFrames[I].Time<=ScrubTime+1.e-7) Current=I;
        const int32 Next=FMath::Clamp(Current+Direction,0,RecordedFrames.Num()-1);
        ScrubTime=RecordedFrames[Next].Time; Cursor=FindAtTime(ScrubTime); bLive=false;
        return;
    }
    if (!Rows.IsValidIndex(Cursor)) return;
    const uint64 Frame = Rows[Cursor].Frame;
    int32 I = Cursor;
    while (Rows.IsValidIndex(I) && Rows[I].Frame == Frame) I += Direction;
    if (Rows.IsValidIndex(I)) SeekRow(I);
}
void FGASC_StateTreeDebug::StartStandalone()
{
    if (bOfflineRecording) return;
    if (RewindRecord && RewindRecord()) return;
    if (bStandaloneRecording) return;
    bRewindAttached=false; bRewindRecording=false; bRewindSimulating=false;
    StopStandalone();
    Clear(); bLive = true;
    if (World.IsValid()) RefreshCandidates(World.Get());
#if UE_TRACE_SERVER_CONTROLS_ENABLED
    if (!FTraceServerControls::Start())
    { Notice=TEXT("Unable to start Unreal Trace Server. Verify UnrealTraceServer.exe is staged next to the game executable."); return; }
#endif
    UpdateSubscriptions();
    bOwnsTrace = !IStateTreeModule::Get().IsTracing();
    Standalone = MakeUnique<FStateTreeDebugger>();
    Standalone->bAnalyzeStateTreeOnly=true;
    bStandaloneRecording = Standalone->RequestAnalysisOfEditorSession();
    if (bStandaloneRecording && World.IsValid()) RefreshCandidates(World.Get());
    Notice = bStandaloneRecording ? TEXT("Connecting to local Unreal Trace Server...") : TEXT("Unable to connect to Unreal Trace Server. Start UnrealInsights.exe and retry.");
}
void FGASC_StateTreeDebug::StopStandalone(bool KeepTrace)
{
    if (KeepTrace) bOwnsTrace=false;
    if (bStandaloneRecording) UE_LOG(LogTemp,Display,TEXT("StateTree debugger stopped: %d recorded events, %d character candidates, %d assets, %.2f MiB poses."),Rows.Num(),Candidates.Num(),Assets.Num(),double(GhostBytes)/(1024*1024));
    bStandaloneRecording = false;
    if (Standalone) Standalone->StopSessionAnalysis();
    Standalone.Reset();
    if (bOwnsTrace && IStateTreeModule::IsAvailable()) IStateTreeModule::Get().StopTraces();
    bOwnsTrace = false;
}

void FGASC_StateTreeDebug::UpdateSubscriptions()
{
    UGameplayMessageSubsystem* Router=World.IsValid() && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UGameplayMessageSubsystem>() : nullptr;
    if (MessageRouter.Get()!=Router)
    {
        if (auto* Previous=MessageRouter.Get()) Previous->OnDebugMessageBroadcast.Remove(MessageBroadcast);
        MessageRouter=Router;
        if (Router) MessageBroadcast=Router->OnDebugMessageBroadcast.AddLambda([this](FGameplayTag Tag,const UScriptStruct* Type,const void* Payload)
        {
            TSet<AActor*> Seen;
            const FString Text=TEXT("World broadcast | ")+Tag.ToString()+TEXT(" | ")+GASCStateTreeDebug::Export(Type,Payload);
            for (const auto& Candidate:Candidates) if (Candidate.Actor.IsValid() && !Seen.Contains(Candidate.Actor.Get()))
            { Seen.Add(Candidate.Actor.Get()); RecordDiagnostic(Candidate.Actor.Get(),TEXT("Tag.GameplayMessage"),Text); }
        });
    }
    TSet<UAbilitySystemComponent*> Relevant;
    for (const auto& Candidate : Candidates)
        if (auto* Actor = Candidate.Actor.Get())
            if (auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor)) Relevant.Add(ASC);
    for (int32 I = ASCSubscriptions.Num() - 1; I >= 0; --I)
        if (!ASCSubscriptions[I].ASC.IsValid() || !Relevant.Contains(ASCSubscriptions[I].ASC.Get()))
        {
            if (auto* ASC = ASCSubscriptions[I].ASC.Get())
            {
                ASC->RemoveGameplayEventTagContainerDelegate({}, ASCSubscriptions[I].Event);
                ASC->AbilityActivatedCallbacks.Remove(ASCSubscriptions[I].Activated);
                ASC->AbilityFailedCallbacks.Remove(ASCSubscriptions[I].Failed);
                ASC->AbilityEndedCallbacks.Remove(ASCSubscriptions[I].Ended);
            }
            ASCSubscriptions.RemoveAt(I);
        }
    for (auto* ASC : Relevant)
    {
        if (ASCSubscriptions.ContainsByPredicate([ASC](const auto& S) { return S.ASC == ASC; })) continue;
        auto& S = ASCSubscriptions.AddDefaulted_GetRef(); S.ASC = ASC;
        S.Event = ASC->AddGameplayEventTagContainerDelegate({}, FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda([this, WeakASC = TWeakObjectPtr<UAbilitySystemComponent>(ASC)](FGameplayTag Tag, const FGameplayEventData* Payload)
        {
            if (auto* Component = WeakASC.Get()) RecordDiagnostic(Component->GetAvatarActor(), TEXT("GAS.Event"), Tag.ToString() + TEXT(" | ") + GASCStateTreeDebug::Export(FGameplayEventData::StaticStruct(), Payload));
        }));
        S.Activated = ASC->AbilityActivatedCallbacks.AddLambda([this, WeakASC = TWeakObjectPtr<UAbilitySystemComponent>(ASC)](UGameplayAbility* Ability)
        { if (auto* Component = WeakASC.Get()) RecordDiagnostic(Component->GetAvatarActor(), TEXT("Ability"), TEXT("Activated ") + GetNameSafe(Ability)); });
        S.Failed = ASC->AbilityFailedCallbacks.AddLambda([this, WeakASC = TWeakObjectPtr<UAbilitySystemComponent>(ASC)](const UGameplayAbility* Ability, const FGameplayTagContainer& Tags)
        { if (auto* Component = WeakASC.Get()) RecordDiagnostic(Component->GetAvatarActor(), TEXT("Ability"), TEXT("Failed ") + GetNameSafe(Ability) + TEXT(" | ") + Tags.ToString()); });
        S.Ended = ASC->AbilityEndedCallbacks.AddLambda([this, WeakASC = TWeakObjectPtr<UAbilitySystemComponent>(ASC)](UGameplayAbility* Ability)
        { if (auto* Component = WeakASC.Get()) RecordDiagnostic(Component->GetAvatarActor(), TEXT("Ability"), TEXT("Ended ") + GetNameSafe(Ability)); });
    }
}

void FGASC_StateTreeDebug::RecordDiagnostic(const UObject* Source, const TCHAR* Kind, const FString& Message)
{
    if (!IsInGameThread() || !UE_TRACE_CHANNELEXPR_IS_ENABLED(StateTreeDebugChannel) || !Source) return;
    const AActor* Actor = Cast<AActor>(Source);
    if (!Actor) if (const auto* Component = Cast<UActorComponent>(Source)) Actor = Component->GetOwner();
    if (!Actor) return;
    for (const auto& Candidate : Candidates)
    {
        const auto* Component = Candidate.Component.Get();
        if (!Component || (Candidate.Actor != Actor && Component->GetOwner() != Actor)) continue;
        const auto* Ref = GASCStateTreeDebug::ComponentStruct<FStateTreeReference>(Component, TEXT("StateTreeRef"));
        const auto* Data = GASCStateTreeDebug::ComponentStruct<FStateTreeInstanceData>(Component, TEXT("InstanceData"));
        if (!Ref || !Ref->GetStateTree() || !Data) continue;
        FStateTreeReadOnlyExecutionContext Context(Component->GetOwner(), Ref->GetStateTree(), const_cast<FStateTreeInstanceData&>(*Data));
        UE::StateTreeTrace::OutputLogEventTrace(&Context, ELogVerbosity::Log, TEXT("[%s] %s | frame=%llu"), Kind, *Message, GFrameCounter);
    }
}
void GASC_StateTreeDiagnostic(const UObject* Source, const TCHAR* Kind, const FString& Message)
{ FGASC_StateTreeDebug::Get()->RecordDiagnostic(Source, Kind, Message); }

void FGASC_StateTreeDebug::Tick(float DeltaTime)
{
    if (bOfflineRecording)
    {
        if (bLive && !Rows.IsEmpty())
        {
            ScrubTime=FMath::Min(ScrubTime+DeltaTime,TimelineEnd); Cursor=FindAtTime(ScrubTime);
            if (ScrubTime>=TimelineEnd) bLive=false;
        }
        DrawGhost(); return;
    }
    UWorld* CurrentWorld = World.Get();
    if (!CurrentWorld || CurrentWorld->bIsTearingDown) { GhostRenderer.ClearGhostMeshes(); return; }
    const double Now = FPlatformTime::Seconds();
    const double DiscoveryPeriod=(bStandaloneRecording || bRewindRecording)?.1:.5;
    if (Now - LastDiscovery > DiscoveryPeriod) { RefreshCandidates(CurrentWorld); UpdateSubscriptions(); LastDiscovery = Now; }
    if (Standalone && Standalone->GetAnalysisSession())
    {
        double End;
        { TraceServices::FAnalysisSessionReadScope Lock(*Standalone->GetAnalysisSession()); End = Standalone->GetAnalysisSession()->GetDurationSeconds(); }
        ReadSession(*Standalone->GetAnalysisSession(), End);
    }
    const bool Recording = bStandaloneRecording || (bRewindRecording && bRewindSimulating);
    if (Recording && !CurrentWorld->IsPaused())
    {
        TimelineEnd=FObjectTrace::GetWorldElapsedTime(CurrentWorld);
        TrimHistory(TimelineEnd);
        if (bLive && (!bFollowRewind || !bRewindAttached)) { ScrubTime=TimelineEnd; Cursor=FindAtTime(ScrubTime); }
        if (RecordedFrames.IsEmpty() || RecordedFrames.Last().Frame!=GFrameCounter)
            RecordedFrames.Add({FObjectTrace::GetWorldElapsedTime(CurrentWorld),GFrameCounter});
        const double Cutoff=TimelineEnd-FMath::Max(1.f,GetDefault<UGASC_StateTreeDebuggerSettings>()->HistoryLengthSeconds);
        int32 Expired=0; while (Expired<RecordedFrames.Num() && RecordedFrames[Expired].Time<Cutoff) ++Expired;
        if (Expired) RecordedFrames.RemoveAt(0,Expired,EAllowShrinking::No);
    }
    if (Recording && bRecordGhosts && !CurrentWorld->IsPaused())
    {
        const double Deadline = Now + .002;
        TSet<AActor*> Seen;
        for (int32 N = 0; N < Candidates.Num(); ++N)
        {
            const int32 I = (CaptureOffset + N) % Candidates.Num();
            AActor* Actor = Candidates[I].Actor.Get();
            if (!Actor || Seen.Contains(Actor)) continue;
            Seen.Add(Actor);
            if (FPlatformTime::Seconds() >= Deadline) { DroppedGhosts += Candidates.Num() - N; CaptureOffset = I; break; }
            bool Truncated = false;
            auto Pose = GASC_CaptureRewindActor(Actor, Truncated, Deadline);
            const SIZE_T Bytes = Pose.Bytes();
            if (Truncated) ++DroppedGhosts;
            GhostBytes += Bytes;
            GhostFrames.Add({FObjectTrace::GetWorldElapsedTime(CurrentWorld), GFrameCounter, Candidates[I].Instance, MoveTemp(Pose)});
        }
        const double Cutoff=TimelineEnd-FMath::Max(1.f,GetDefault<UGASC_StateTreeDebuggerSettings>()->HistoryLengthSeconds);
        while (!GhostFrames.IsEmpty() && (GhostBytes > MaxHistoryBytes || GhostFrames.Num() > 14400 || GhostFrames[0].Time<Cutoff))
        { GhostBytes -= GhostFrames[0].Pose.Bytes(); GhostFrames.RemoveAt(0, 1, EAllowShrinking::No); }
    }
    DrawGhost();
}
void FGASC_StateTreeDebug::DrawGhost()
{
    GhostNotice.Reset();
    if (!bGhosts || (!bOfflineRecording && (bLive || (bFollowRewind && bRewindSimulating)))) { GhostRenderer.ClearGhostMeshes(); return; }
    for (int32 I = GhostFrames.Num() - 1; I >= 0; --I)
        if ((GhostFrames[I].Instance==Selected.Instance || (Selected.Actor.IsValid() && GhostFrames[I].Pose.Actor == Selected.Actor)) && GhostFrames[I].Time <= ScrubTime)
        {
            const double Age=ScrubTime-GhostFrames[I].Time;
            if (Age > .1) break;
            if (Age > .0001) GhostNotice=FString::Printf(TEXT("Ghost uses the nearest earlier pose (%.1f ms before playhead)."),Age*1000.0);
            GhostRenderer.Show(World.Get(), GhostFrames[I].Frame ^ Selected.Instance, GhostFrames[I].Pose.Meshes, 8);
            return;
        }
    GhostRenderer.ClearGhostMeshes();
    GhostNotice=TEXT("No pose captured for this character at the selected time (outside history or capture budget).");
}
#endif
