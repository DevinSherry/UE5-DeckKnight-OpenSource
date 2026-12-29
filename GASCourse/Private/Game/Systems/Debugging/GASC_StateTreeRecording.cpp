#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Crc.h"
#include "HAL/FileManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "StateTree.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Microsoft/COMPointer.h"
#include <shlobj.h>
#endif

namespace GASCRecording
{
    constexpr int32 Version=2;
    constexpr int64 MaxFileBytes=512ll*1024*1024;
    struct FReader : FMemoryReader
    {
        explicit FReader(const TArray<uint8>& Bytes) : FMemoryReader(Bytes,true) { ArMaxSerializeSize=2*1024*1024; }
    };
    struct FCodec
    {
        FArchive& Ar;
        template<typename T> void Value(T& V) { if (!Ar.IsError()) Ar << V; }
        template<typename T> void List(TArray<T>& Items,int32 Maximum=100000)
        {
            int32 Count=Items.Num(); Value(Count);
            if (Ar.IsError() || Count<0 || Count>Maximum || (Ar.IsLoading() && Count>Ar.TotalSize()-Ar.Tell())) { Ar.SetError(); return; }
            if (Ar.IsLoading()) Items.SetNum(Count);
            for (auto& Item:Items) { Value(Item); if (Ar.IsError()) break; }
        }
        template<typename K,typename V> void Map(TMap<K,V>& Items,int32 Maximum=16384)
        {
            int32 Count=Items.Num(); Value(Count);
            if (Ar.IsError() || Count<0 || Count>Maximum) { Ar.SetError(); return; }
            if (Ar.IsLoading())
                for (int32 I=0; I<Count && !Ar.IsError(); ++I) { K Key{}; V Entry{}; Value(Key); Value(Entry); Items.Add(MoveTemp(Key),MoveTemp(Entry)); }
            else for (auto& Pair:Items) { K Key=Pair.Key; Value(Key); Value(Pair.Value); }
        }
        void Value(FGASC_STDebugRow& R)
        {
            Value(R.Time); Value(R.TraceTime); Value(R.Frame); Value(R.Instance); Value(R.ParallelChild);
            Value(R.Depth); Value(R.Node); Value(R.State); Value(R.Transition); Value(R.Evaluation); Value(R.SourceState); Value(R.TargetState);
            uint8 Kind=uint8(R.Kind),Event=uint8(R.Event),Status=uint8(R.Status);
            Value(Kind); Value(Event); Value(Status);
            if (Kind>uint8(EGASC_STDebugKind::Parameters)) Ar.SetError();
            if (Ar.IsLoading()) { R.Kind=EGASC_STDebugKind(Kind); R.Event=EStateTreeTraceEventType(Event); R.Status=EStateTreeRunStatus(Status); }
            Value(R.Asset); Value(R.Name); Value(R.Result); Value(R.Data); Value(R.Debug); Value(R.Trigger);
            Value(R.bFailed); Value(R.bPassed); Value(R.bPush); Value(R.bPop); List(R.ActiveStates,4096);
        }
        void Value(FGASC_STDebugNode& N) { Value(N.Name); Value(N.Type); Value(N.Definition); Value(N.Bindings); Value(N.ParallelAsset); Value(N.DefaultInstanceValues); }
        void Value(FGASC_STDebugTransition& T) { Value(T.Index); Value(T.Target); Value(T.Trigger); Value(T.Event); Value(T.Definition); List(T.Conditions,4096); }
        void Value(FGASC_STDebugState& S)
        {
            Value(S.Name); Value(S.Definition); Value(S.Parent); Value(S.LinkedAsset); Value(S.LinkedState);
            List(S.Tasks,4096); List(S.Conditions,4096); List(S.Utility,4096); List(S.Transitions,4096);
        }
        void Value(FGASC_STDebugAsset& A) { Value(A.Name); Value(A.Path); Value(A.DefaultParameters); List(A.States,16384); Map(A.Nodes); List(A.GlobalTasks,4096); List(A.Evaluators,4096); }
        void Value(FGASC_STDebugParallelTree& P) { Value(P.Parent); Value(P.Task); Value(P.ParentAsset); Value(P.Asset); }
        void Value(TSharedPtr<FGASC_RewindMeshPose>& Mesh)
        {
            bool Present=Mesh.IsValid(); Value(Present); if (!Present || Ar.IsError()) return;
            if (Ar.IsLoading()) Mesh=MakeShared<FGASC_RewindMeshPose>();
            FString Skeletal=Mesh && Mesh->SkeletalMesh.IsValid()?Mesh->SkeletalMesh->GetPathName():FString();
            FString Static=Mesh && Mesh->StaticMesh.IsValid()?Mesh->StaticMesh->GetPathName():FString();
            Value(Skeletal); Value(Static);
            if (Ar.IsLoading() && !Ar.IsError())
            {
                if (!Skeletal.IsEmpty()) Mesh->SkeletalMesh.Reset(LoadObject<USkeletalMesh>(nullptr,*Skeletal));
                if (!Static.IsEmpty()) Mesh->StaticMesh.Reset(LoadObject<UStaticMesh>(nullptr,*Static));
            }
            Value(Mesh->Transform); List(Mesh->LocalBones,4096);
        }
        void Value(FGASC_RewindActorPose& P) { Value(P.Name); Value(P.Transform); Value(P.Center); Value(P.Extent); List(P.Meshes,128); }
    };
}

void FGASC_StateTreeDebug::SerializeRecording(FArchive& Ar,int32 Version)
{
    GASCRecording::FCodec C{Ar};
    C.Value(Selected.Name); C.Value(Selected.Instance); C.Value(ReplayRootAsset);
    C.Value(TimelineEnd); C.Value(ScrubTime); C.Value(Cursor);
    C.List(Rows); C.Map(Assets,1024); C.Map(ParallelTrees,4096);
    int32 FrameCount=RecordedFrames.Num(); C.Value(FrameCount);
    if (FrameCount<0 || FrameCount>1000000) { Ar.SetError(); return; }
    if (Ar.IsLoading()) RecordedFrames.SetNum(FrameCount);
    for (auto& Frame:RecordedFrames) { C.Value(Frame.Time); C.Value(Frame.Frame); if (Ar.IsError()) return; }
    int32 PoseCount=GhostFrames.Num(); C.Value(PoseCount);
    if (PoseCount<0 || PoseCount>14400) { Ar.SetError(); return; }
    if (Ar.IsLoading()) GhostFrames.SetNum(PoseCount);
    for (auto& Frame:GhostFrames) { C.Value(Frame.Time); C.Value(Frame.Frame); C.Value(Frame.Instance); C.Value(Frame.Pose); if (Ar.IsError()) return; }
    if (Version>=2)
    {
        int32 Count=RecordedCandidates.Num(); C.Value(Count);
        if (Count<0 || Count>4096) { Ar.SetError(); return; }
        if (Ar.IsLoading()) RecordedCandidates.SetNum(Count);
        for (auto& Candidate:RecordedCandidates) { C.Value(Candidate.Name); C.Value(Candidate.Instance); C.Value(Candidate.AssetPath); }
    }
}

FString FGASC_StateTreeDebug::RecordingDirectory()
{
#if WITH_EDITOR
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Tools/StateTree"));
#else
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("StateTree"));
#endif
}

bool FGASC_StateTreeDebug::SaveRecording(const FString& Path)
{
    if (Rows.IsEmpty()) { Notice=TEXT("No StateTree history to save."); return false; }
    if (!bOfflineRecording) ReplayRootAsset=Selected.Asset.IsValid()?Selected.Asset->GetPathName():!Selected.AssetPath.IsEmpty()?Selected.AssetPath:Rows[0].Asset;
    if (!bOfflineRecording)
    {
        for (auto Candidate:Candidates)
        {
            if (Candidate.AssetPath.IsEmpty() && Candidate.Asset.IsValid()) Candidate.AssetPath=Candidate.Asset->GetPathName();
            CaptureAsset(Candidate.Asset.Get());
            if (!RecordedCandidates.ContainsByPredicate([&](const auto& C){return Candidate.Instance?C.Instance==Candidate.Instance:C.Instance==0 && C.Name==Candidate.Name;})) RecordedCandidates.Add(Candidate);
        }
    }
    if (RecordedCandidates.IsEmpty()) { auto Candidate=Selected; Candidate.AssetPath=ReplayRootAsset; RecordedCandidates.Add(Candidate); }
    FBufferArchive Payload; SerializeRecording(Payload);
    if (Payload.IsError() || Payload.Num()>GASCRecording::MaxFileBytes) { Notice=TEXT("Capture exceeds the supported file size."); return false; }
    FBufferArchive File;
    uint32 Magic=0x53544350,CRC=FCrc::MemCrc32(Payload.GetData(),Payload.Num()); int32 Version=GASCRecording::Version;
    File << Magic << Version << CRC; File.Append(Payload);
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true);
    const FString Temporary=Path+TEXT(".tmp");
    if (!FFileHelper::SaveArrayToFile(File,*Temporary) || !IFileManager::Get().Move(*Path,*Temporary,true,true))
    { Notice=TEXT("Could not save capture: ")+Path; return false; }
    Notice=TEXT("Saved capture: ")+Path; return true;
}

bool FGASC_StateTreeDebug::LoadRecording(const FString& Path)
{
    const int64 Size=IFileManager::Get().FileSize(*Path);
    if (Size<12 || Size>GASCRecording::MaxFileBytes+12) { Notice=TEXT("Invalid or oversized StateTree capture."); return false; }
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes,*Path)) { Notice=TEXT("Cannot read capture: ")+Path; return false; }
    GASCRecording::FReader Reader(Bytes);
    uint32 Magic=0,CRC=0; int32 Version=0; Reader << Magic << Version << CRC;
    if (Magic!=0x53544350 || Version<1 || Version>GASCRecording::Version || FCrc::MemCrc32(Bytes.GetData()+12,Bytes.Num()-12)!=CRC)
    { Notice=TEXT("Unsupported or damaged StateTree capture. Use a .stcapture saved by this debugger."); return false; }
    FGASC_StateTreeDebug Loaded; Loaded.SerializeRecording(Reader,Version);
    bool Valid=!Reader.IsError() && Reader.AtEnd() && !Loaded.Rows.IsEmpty() && FMath::IsFinite(Loaded.TimelineEnd);
    for (int32 I=0; Valid && I<Loaded.Rows.Num(); ++I)
    {
        const auto& R=Loaded.Rows[I];
        Valid=FMath::IsFinite(R.Time) && FMath::IsFinite(R.TraceTime) && R.Evaluation>=INDEX_NONE && R.Evaluation<=I;
    }
    for (const auto& Pair:Loaded.Assets)
        for (int32 I=0; Valid && I<Pair.Value.States.Num(); ++I)
        { const auto& S=Pair.Value.States[I]; Valid=S.Parent>=INDEX_NONE && S.Parent<I && S.LinkedState>=INDEX_NONE && S.LinkedState<Pair.Value.States.Num(); }
    for (const auto& Frame:Loaded.GhostFrames)
    {
        Valid&=FMath::IsFinite(Frame.Time) && !Frame.Pose.Transform.ContainsNaN();
        for (const auto& Mesh:Frame.Pose.Meshes)
        {
            if (!Mesh.IsValid()) { Valid=false; break; }
            Valid&=!Mesh->Transform.ContainsNaN();
            for (const auto& Bone:Mesh->LocalBones) Valid&=!Bone.ContainsNaN();
        }
    }
    if (!Valid) { Notice=TEXT("Capture is malformed; current recording was kept."); return false; }
    StopStandalone(); Clear(); bOfflineRecording=true; RecordingPath=Path;
    Rows=MoveTemp(Loaded.Rows); Assets=MoveTemp(Loaded.Assets); ParallelTrees=MoveTemp(Loaded.ParallelTrees);
    GhostFrames=MoveTemp(Loaded.GhostFrames); RecordedFrames=MoveTemp(Loaded.RecordedFrames);
    Selected=Loaded.Selected; Selected.bRecordedOnly=true; ReplayRootAsset=Loaded.ReplayRootAsset;
    Selected.Asset=FindObject<UStateTree>(nullptr,*ReplayRootAsset);
    Selected.AssetPath=ReplayRootAsset;
    RecordedCandidates=MoveTemp(Loaded.RecordedCandidates);
    if (RecordedCandidates.IsEmpty()) RecordedCandidates.Add(Selected); // Version 1 contained one candidate.
    Candidates=RecordedCandidates;
    for (auto& Candidate:Candidates) { Candidate.bRecordedOnly=true; Candidate.Asset=FindObject<UStateTree>(nullptr,*Candidate.AssetPath); }
    bLive=false; PendingRewindSeek=-1; TimelineEnd=Loaded.TimelineEnd;
    double Min,Max; GetTimelineRange(Min,Max);
    ScrubTime=FMath::Clamp(Loaded.ScrubTime,Min,Max);
    Cursor=Rows.IsValidIndex(Loaded.Cursor) && FMath::IsNearlyEqual(Rows[Loaded.Cursor].Time,ScrubTime,1.e-7)
        ? Loaded.Cursor:FindAtTime(ScrubTime);
    for (const auto& R:Rows) HistoryBytes+=sizeof(R)+R.Name.GetAllocatedSize()+R.Data.GetAllocatedSize()+R.Debug.GetAllocatedSize()+R.Asset.GetAllocatedSize();
    int32 Missing=0;
    for (const auto& F:GhostFrames) { GhostBytes+=F.Pose.Bytes(); for (const auto& M:F.Pose.Meshes) if (!M->SkeletalMesh.IsValid() && !M->StaticMesh.IsValid()) ++Missing; }
    ++HistoryRevision; bOpenRequested=true;
    Notice=TEXT("Loaded read-only capture: ")+Path+TEXT(". Asset definitions and values are from the captured session.");
    if (Missing) Notice+=TEXT(" Some ghost meshes are unavailable in this project; execution data remains inspectable.");
    return true;
}

void FGASC_StateTreeDebug::ReturnToLive()
{
    bOfflineRecording=false; RecordingPath.Reset(); ReplayRootAsset.Reset(); Selected={}; Clear(); Candidates.Reset();
    bLive=true; bFollowRewind=true; bRewindAttached=false; ++HistoryRevision;
    if (World.IsValid()) { RefreshCandidates(World.Get()); StartStandalone(); }
}

FString FGASC_StateTreeDebug::RecordingFileDialog(bool Save)
{
    const FString Directory=RecordingDirectory(); IFileManager::Get().MakeDirectory(*Directory,true);
#if PLATFORM_WINDOWS
    TComPtr<IFileDialog> Dialog;
    if (FAILED(CoCreateInstance(Save?CLSID_FileSaveDialog:CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,Save?IID_IFileSaveDialog:IID_IFileOpenDialog,IID_PPV_ARGS_Helper(&Dialog)))) return FString();
    FString WindowsDirectory=Directory.Replace(TEXT("/"),TEXT("\\"));
    TComPtr<IShellItem> Folder;
    if (SUCCEEDED(SHCreateItemFromParsingName(*WindowsDirectory,nullptr,IID_PPV_ARGS(&Folder))))
    {
        // SetFolder deliberately overrides Windows' remembered folder on every invocation.
        Dialog->SetDefaultFolder(Folder); Dialog->SetFolder(Folder);
    }
    const COMDLG_FILTERSPEC Filter={L"StateTree captures (*.stcapture)",L"*.stcapture"};
    Dialog->SetFileTypes(1,&Filter); Dialog->SetDefaultExtension(L"stcapture");
    Dialog->SetTitle(Save?L"Save StateTree capture":L"Load StateTree capture");
    DWORD Options=0; Dialog->GetOptions(&Options);
    Dialog->SetOptions(Options|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(Save?FOS_OVERWRITEPROMPT:FOS_FILEMUSTEXIST));
    if (Save) Dialog->SetFileName(*(TEXT("StateTree_")+FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))+TEXT(".stcapture")));
    if (SUCCEEDED(Dialog->Show(GetActiveWindow())))
    {
        TComPtr<IShellItem> Result;
        if (SUCCEEDED(Dialog->GetResult(&Result)))
        {
            PWSTR Filename=nullptr;
            if (SUCCEEDED(Result->GetDisplayName(SIGDN_FILESYSPATH,&Filename)))
            { FString Path(Filename); CoTaskMemFree(Filename); return Path; }
        }
    }
#endif
    return FString();
}
#endif
