#pragma once

#if !UE_BUILD_SHIPPING
#include "Game/Systems/Debugging/Interface/IGASCDebugPanel.h"
#include "Engine/GameInstance.h"

/** Uses the Shake Character panel's tiled cards, graph palette and sizing controls. */
class FGASC_TimeDilationDebugPanel : public IIGASCDebugPanel
{
public:
    explicit FGASC_TimeDilationDebugPanel(UGameInstance* InGameInstance) : GameInstance(InGameInstance) {}
    virtual const char* GetDebugPanelName() const override { return "Time Dilation"; }
    virtual void DrawDebugPanel(bool& bOpen) override;
    virtual void UpdateCachedPawns(TArray<TWeakObjectPtr<APawn>> Pawns) override {}
private:
    TWeakObjectPtr<UGameInstance> GameInstance;
    float MinimumCardWidth = 360.0f;
    float GraphHeight = 110.0f;
};
#endif
