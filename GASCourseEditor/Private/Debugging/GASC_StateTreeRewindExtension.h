#pragma once
#include "IRewindDebuggerExtension.h"
#include "ImGuiDelegates.h"

class FGASC_StateTreeRewindExtension : public IRewindDebuggerExtension
{
public:
    FGASC_StateTreeRewindExtension();
    virtual void RecordingStarted(IRewindDebugger* Debugger) override;
    virtual void RecordingStopped(IRewindDebugger* Debugger) override;
    virtual void Update(float DeltaTime, IRewindDebugger* Debugger) override;
    virtual void Clear(IRewindDebugger* Debugger) override;
    virtual ~FGASC_StateTreeRewindExtension();
private:
    TSharedPtr<class FGASC_StateTreeDebugPanel> CapturePanel;
    TWeakPtr<class SDockTab> CaptureTab;
    FImGuiDelegateHandle CaptureDraw;
    bool bCapturePanelOpen = true;
    const void* SessionIdentity = nullptr;
    uint64 LastSeekRevision = 0;
};
