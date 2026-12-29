#include "Debugging/GASC_StateTreeRewindExtension.h"
#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
#include "IRewindDebugger.h"
#include "Editor.h"
#include "Kismet2/DebuggerCommands.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "Game/Systems/Debugging/Panels/FGASC_StateTreeDebugPanel.h"
#include "ImGuiModule.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "StateTreeModule.h"
#include "Debugger/StateTreeTraceProvider.h"
#include "TraceServices/ITraceServicesModule.h"
#include "TraceServices/ModuleService.h"

static FAutoConsoleCommand GASCOpenCaptureViewer(TEXT("gasc.StateTreeDebug.Viewer"),TEXT("Open the editor StateTree Capture Viewer without PIE."),FConsoleCommandDelegate::CreateLambda([]
{
    FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("GASCStateTreeCapture")));
}));

FGASC_StateTreeRewindExtension::FGASC_StateTreeRewindExtension()
{
    auto Model=FGASC_StateTreeDebug::Get();
    Model->ResolveLiveWorld=[](UWorld* Preferred)->UWorld*
    {
        auto Live=[](UWorld* W){return W && !W->bIsTearingDown && W->IsGameWorld() && GEngine && GEngine->GetWorldContextFromWorld(W);};
        if (Live(Preferred)) return Preferred;
        if (GEditor && Live(GEditor->PlayWorld)) return GEditor->PlayWorld;
        if (GEngine) for (const auto& Context:GEngine->GetWorldContexts()) if (Context.WorldType==EWorldType::PIE && Live(Context.World())) return Context.World();
        return GEditor?GEditor->GetEditorWorldContext().World():Preferred;
    };
    Model->RewindRecord=[]
    {
        const auto Model=FGASC_StateTreeDebug::Get();
        if (!Model->World.IsValid() || Model->World->WorldType!=EWorldType::PIE) return false;
        if (auto* D=IRewindDebugger::Instance())
        {
            if (!D->IsRecording() && D->CanStartRecording()) D->StartRecording();
            return D->IsRecording();
        }
        return false;
    };
    Model->RewindSeek=[](double Time) { auto* D=IRewindDebugger::Instance(); return D && D->RequestScrubTime(Time); };
    Model->RewindStep=[](int32 Frames) { auto* D=IRewindDebugger::Instance(); return D && D->RequestStepFrames(Frames); };
    Model->RewindPause=[](bool Paused)
    {
        if (GEditor && GEditor->PlayWorld)
        {
            if (Paused) FPlayWorldCommandCallbacks::PausePlaySession_Clicked();
            else FPlayWorldCommandCallbacks::ResumePlaySession_Clicked();
            return true;
        }
        auto* D=IRewindDebugger::Instance(); return D && D->RequestPlaybackPaused(Paused);
    };
    FGlobalTabmanager::Get()->RegisterNomadTabSpawner("GASCStateTreeCapture",FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
    {
        UWorld* World=GEditor?GEditor->GetEditorWorldContext().World():nullptr;
        CapturePanel=MakeShared<FGASC_StateTreeDebugPanel>(World,true); bCapturePanelOpen=true;
        if (CaptureDraw.IsValid()) FImGuiModule::Get().RemoveImGuiDelegate(CaptureDraw);
        CaptureDraw=FImGuiModule::Get().AddEditorImGuiDelegate(FImGuiDelegate::CreateLambda([this]
        {
            if (CapturePanel)
            {
                if (CapturePanel->ConsumeAutoOpenRequest()) bCapturePanelOpen=true;
                if (FGASC_StateTreeDebug::Get()->bOfflineRecording && GEditor) FGASC_StateTreeDebug::Get()->World=GEditor->GetEditorWorldContext().World();
                if (bCapturePanelOpen) CapturePanel->DrawDebugPanel(bCapturePanelOpen);
            }
        }));
        const auto Tab=SNew(SDockTab).TabRole(ETabRole::NomadTab)[FImGuiModule::Get().CreateEditorDebugWidget()];
        CaptureTab=Tab;
        return Tab;
    })).SetDisplayName(FText::FromString(TEXT("StateTree Capture Viewer")))
        .SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());
    FGASC_StateTreeDebug::Get()->OpenAsset=[](const FString& Path)
    {
        if (GEditor) if (UObject* Asset=LoadObject<UObject>(nullptr,*Path))
            GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
    };
}

void FGASC_StateTreeRewindExtension::RecordingStarted(IRewindDebugger* Debugger)
{
    // ModuleService snapshots registered analyzers on first use. Wait until recording,
    // after editor plugins have registered their gameplay and animation analyzers.
    if (const auto Modules=FModuleManager::LoadModuleChecked<ITraceServicesModule>("TraceServices").GetModuleService())
        Modules->SetModuleEnabled(FName(TEXT("TraceModule_StateTree")),true);
    if (FGASC_StateTreeDebug::Get()->bOfflineRecording) return;
    auto Model=FGASC_StateTreeDebug::Get();
    Model->StopStandalone(true); Model->Clear(); Model->bRewindRecording=true; Model->bRewindAttached=true; Model->bLive=true;
    if (!IStateTreeModule::Get().IsTracing()) { int32 TraceId=0; IStateTreeModule::Get().StartTraces(TraceId); }
    SessionIdentity = nullptr;
}
void FGASC_StateTreeRewindExtension::RecordingStopped(IRewindDebugger* Debugger)
{
    if (FGASC_StateTreeDebug::Get()->bOfflineRecording) return;
    auto Model=FGASC_StateTreeDebug::Get(); Model->bRewindRecording=false; Model->bRewindSimulating=false; Model->bLive=false;
}
void FGASC_StateTreeRewindExtension::Clear(IRewindDebugger* Debugger)
{ if (!FGASC_StateTreeDebug::Get()->bOfflineRecording) FGASC_StateTreeDebug::Get()->Clear(); SessionIdentity=nullptr; }
FGASC_StateTreeRewindExtension::~FGASC_StateTreeRewindExtension()
{
    if (const auto Tab=CaptureTab.Pin()) Tab->RequestCloseTab();
    if (CaptureDraw.IsValid() && FImGuiModule::IsAvailable()) FImGuiModule::Get().RemoveImGuiDelegate(CaptureDraw);
    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner("GASCStateTreeCapture");
    auto Model=FGASC_StateTreeDebug::Get();
    Model->RewindSeek=nullptr; Model->RewindStep=nullptr; Model->RewindPause=nullptr; Model->RewindRecord=nullptr;
    Model->ResolveLiveWorld=nullptr;
    Model->OpenAsset=nullptr;
    Model->bRewindAttached=false; Model->bRewindSimulating=false;
}
void FGASC_StateTreeRewindExtension::Update(float DeltaTime, IRewindDebugger* Debugger)
{
    if (!Debugger) return;
    if (FGASC_StateTreeDebug::Get()->bOfflineRecording) return;
    auto Model=FGASC_StateTreeDebug::Get();
    if (Model->bStandaloneRecording && !Debugger->IsRecording()) { Model->bRewindAttached=false; return; }
    UWorld* World=Model->ResolveLiveWorld?Model->ResolveLiveWorld(Model->World.Get()):Debugger->GetWorldToVisualize();
    if (World && World!=Model->World.Get()) Model->RefreshCandidates(World);
    const auto* Session=Debugger->GetAnalysisSession();
    bool HasProvider=false;
    if (Session) { TraceServices::FAnalysisSessionReadScope Lock(*Session); HasProvider=Session->ReadProvider<IStateTreeTraceProvider>(FStateTreeTraceProvider::ProviderName)!=nullptr; }
    Model->bRewindRecording=Debugger->IsRecording();
    Model->bRewindAttached=Model->bRewindRecording || HasProvider;
    Model->bRewindSimulating=Model->bRewindRecording && Debugger->IsPIESimulating();
    if (!HasProvider) return;
    if (SessionIdentity!=Session) { Model->ResetTrace(); SessionIdentity=Session; }
    double End;
    { TraceServices::FAnalysisSessionReadScope Lock(*Session); End=Session->GetDurationSeconds(); }
    Model->ReadSession(*Session,End);
    if (Model->PendingRewindSeek>=0)
    {
        if (!Model->RewindSeek(Model->PendingRewindSeek)) return; // Let PIE's pause propagate before seeking.
        Model->PendingRewindSeek=-1;
    }
    if (Model->bFollowRewind && !Model->bTimelineScrubbing)
    {
        const double Time=Debugger->GetScrubTime();
        const bool ExplicitSeek=LastSeekRevision!=Model->SeekRevision;
        LastSeekRevision=Model->SeekRevision;
        Model->TimelineEnd=FMath::Max(Model->TimelineEnd,Time);
        // Keep a local intra-frame event selection until Rewind actually changes frames/time.
        if (!FMath::IsNearlyEqual(Time,Model->ScrubTime,1.e-7) || Model->bRewindSimulating)
        {
            if (!ExplicitSeek && !Model->bRewindSimulating) Model->bAutoScrollHierarchy=true;
            Model->ScrubTime=Time; Model->Cursor=Model->FindAtTime(Time);
        }
        Model->bLive=Model->bRewindSimulating;
    }
}
