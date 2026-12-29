#pragma once
#include "Game/Systems/Debugging/Interface/IGASCDebugPanel.h"
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/GameInstance.h"
class UWorld;
struct FStreamableHandle;
class FGASC_AoEDraftPreparation;
class FGASC_AoEDebugPanel : public IIGASCDebugPanel
{
  public:
    explicit FGASC_AoEDebugPanel(UGameInstance *InGameInstance) : GameInstance(InGameInstance)
    {
    }
    virtual const char *GetDebugPanelName() const override
    {
        return "AoE System";
    }
    virtual ~FGASC_AoEDebugPanel() override;
    virtual void DrawDebugPanel(bool &bOpen) override;
    virtual void DrawAuxiliaryPanels() override;
    virtual void UpdateCachedPawns(TArray<TWeakObjectPtr<APawn>> Pawns) override
    {
        CachedPawns = MoveTemp(Pawns);
    }

  private:
    // Independent panel history, with no actor references and no time-based eviction.
    int32 HitEventCapacity = 50;
    TArray<FAoEDebugEventText> HitEventHistory;
    TWeakObjectPtr<UGASC_AoESubsystem> HitEventSource;
    FDelegateHandle HitEventSubscription;
    void BindHitEventSource(UGASC_AoESubsystem* Subsystem);

    void DrawDraftBuilder(UGASC_AoEDefinition *SelectedDefinition, const FAoESpawnRequest &SpawnSettings);
    TStrongObjectPtr<UGASC_AoEDefinition> Draft;
    TStrongObjectPtr<UGASC_AoEDefinition> DraftBaseline;
    bool bOnlyModifiedDraftProperties = false;
    bool bSpawnDraftAsGroup = false;
    FAoEGroupRequest DraftGroupSettings;
    TWeakObjectPtr<USplineComponent> DraftGroupSpline;
    FGuid LastDraftGroup;
    TMap<FString, TArray<ANSICHAR>> DraftTextBuffers;
    TMap<FString, TSharedPtr<FStreamableHandle>> DraftAssetLoads;
    // Completed handles remain held while editing so validated soft assets cannot be garbage-collected.
    TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> DraftSoftAssetLoads;
    TWeakObjectPtr<UGASC_AoEDefinition> DraftLoadingDefinition;
    FString DraftValidationSignature;
    bool bDraftValidationPending = false;
    bool bDraftValidated = false;
    TSharedPtr<FGASC_AoEDraftPreparation> DraftRenderPreparation;
    int32 DraftTypeIndex = 0;
    bool bSaveDraftRequested = false;
    bool bDraftBuilderOpen = false;
    bool bFocusDraftBuilder = false;
    TWeakObjectPtr<UGameInstance> GameInstance;
    TWeakObjectPtr<UWorld> World;
    UWorld *ResolveCurrentWorld()
    {
        // GameInstance initializes before the packaged game's world exists and survives map travel.
        UWorld *CurrentWorld = GameInstance.IsValid() ? GameInstance->GetWorld() : nullptr;
        if (World.Get() != CurrentWorld)
        {
            World = CurrentWorld;
            Selected.Invalidate();
            Preview.Invalidate();
            HistoryIndex = -1;
            PositionOwner.Reset();
        }
        return CurrentWorld;
    }
    FGuid Selected;
    FGuid Preview;
    int32 FragmentView = 0;
    bool bHistoricalWorld = false;
    TArray<FAoEFragmentEntry> SpawnOverrides;
    int32 TargetIndex = -1;
    int32 DefinitionIndex = 0, OwnerIndex = 0, FragmentIndex = 0, HistoryIndex = -1;
    bool bFreezeHistory = false, bScopeOwner = false;
    TWeakObjectPtr<APawn> PositionOwner;
    void SyncOwnerPosition(APawn *Owner);
    bool ResolveSpawnPosition(FAoESpawnRequest &Request);
    bool bUseOwnerPosition = true;
    float Position[3] = {0, 0, 0};
    float Level = 1, TransferSeconds = 5;
    FString Error;
    TStrongObjectPtr<UGASC_AoEDefinition> FragmentEditDraft;
    TMap<FString, TArray<ANSICHAR>> FragmentEditBuffers;
    TMap<FString, TSharedPtr<FStreamableHandle>> FragmentEditLoads;
    TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> FragmentEditSoftLoads;
    void DrawFragmentEditor(const FAoESpawnRequest &SpawnSettings);
};
