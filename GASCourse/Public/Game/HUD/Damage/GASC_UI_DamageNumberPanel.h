#pragma once

#include "Blueprint/UserWidget.h"
#include "Game/HUD/Damage/GASC_UI_DamageNumber.h"
#include "GASC_UI_DamageNumberPanel.generated.h"

class UCanvasPanel;
struct FStreamableHandle;
class SWidget;

USTRUCT()
struct FGASC_DamageNumberContext
{
    GENERATED_BODY()
    UPROPERTY(Transient) FResourceModificationContext Context;
    TSharedPtr<const FGameplayTagContainer> TargetTags;
    TSharedPtr<const FGameplayTagContainer> InstigatorTags;
    FGASC_DamageNumberContext() = default;
    explicit FGASC_DamageNumberContext(const FResourceModificationContext& Source);
};

USTRUCT()
struct FGASC_DamageNumberSlot
{
    GENERATED_BODY()
    UPROPERTY(Transient) TObjectPtr<UGASC_UI_DamageNumber> Number;
    UPROPERTY(Transient) TObjectPtr<UCanvasPanel> Container;
    // Keep the prewarmed Slate subtree alive while its container is detached from the visible panel.
    TSharedPtr<SWidget> SlateContainer;
    UPROPERTY(Transient) FGASC_DamageNumberContext RetainedContext;
    uint32 DisplayId = 0;
    FVector WorldPosition = FVector::ZeroVector;
    FVector2D LastPosition = FVector2D::ZeroVector;
    float Age = 0.f;
    int32 ActiveIndex = INDEX_NONE;
    bool bHasPosition = false;
};

/** Pooled panel: only active numbers are attached to its canvas. */
UCLASS(Blueprintable)
class GASCOURSE_API UGASC_UI_DamageNumberPanel : public UUserWidget
{
    GENERATED_BODY()
public:
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
    virtual void NativeConstruct() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    virtual void NativeDestruct() override;

    /** Keep the original Blueprint canvas name. A native-only panel creates this canvas itself. */
    UPROPERTY(BlueprintReadOnly, EditAnywhere, Category="Damage", meta=(BindWidgetOptional))
    TObjectPtr<UCanvasPanel> DamageNumberPanel;
    UPROPERTY(BlueprintReadOnly, EditAnywhere, Category="Damage", meta=(ClampMin="0"))
    int32 PoolSize = 100;
    /** Number Blueprint class derived from UGASC_UI_DamageNumber. */
    UPROPERTY(BlueprintReadOnly, EditAnywhere, Category="Damage")
    TSubclassOf<UGASC_UI_DamageNumber> DamageNumberClass;
    UPROPERTY(BlueprintReadWrite, EditAnywhere, Category="Damage Number", meta=(ExposeOnSpawn="true"))
    bool bAutoSubscribeToPipeline = true;
    /** Optional hard reference; otherwise loads AbilitySystemSettings.DamageTypeUIData asynchronously. */
    UPROPERTY(BlueprintReadWrite, EditAnywhere, Category="Damage Number", meta=(ExposeOnSpawn="true"))
    TObjectPtr<UGASCourseDamageTypeUIData> DamageTypeUIData;

    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void OnDamageApplied_Event(const FResourceModificationContext& DamageContext);
    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void OnHealingReceived_Event(const FResourceModificationContext& HealingContext);
    /** Manual injection, including optional secondary critical label. Call on the game thread. */
    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void DisplayResourceModification(const FResourceModificationContext& Context);
    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void ClearDamageNumbers();
    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void PrewarmPool(int32 DesiredCapacity);
    UFUNCTION(BlueprintPure, Category="Damage Number")
    int32 GetActiveNumberCount() const { return ActiveSlots.Num(); }
    UFUNCTION(BlueprintPure, Category="Damage Number")
    int32 GetPoolCapacity() const { return Slots.Num(); }
    UFUNCTION(BlueprintPure, Category="Damage Number")
    bool IsReady() const { return bReady; }

protected:
    virtual void NativeOnInitialized() override;

private:
    UPROPERTY(Transient) TArray<FGASC_DamageNumberSlot> Slots;
    UPROPERTY(Transient) TArray<FGASC_DamageNumberContext> PendingContexts;
    UPROPERTY(Transient) TObjectPtr<APlayerController> OwningPlayerController;
    TArray<int32> ActiveSlots;
    TArray<int32> FreeSlots;
    TMap<UGASC_UI_DamageNumber*, int32> SlotByWidget;
    TSharedPtr<FStreamableHandle> LoadHandle;
    uint32 LifecycleGeneration = 0;
    bool bConstructed = false;
    bool bReady = false;
    bool bClearing = false;

    void CompleteInitialization(uint32 ExpectedGeneration);
    int32 CreateSlot();
    void AddNumber(const FResourceModificationContext& Context, bool bCritical);
    void ReleaseSlot(int32 SlotIndex);
    UFUNCTION() void OnDamageNumberRemoved(UGASC_UI_DamageNumber* Number);
};
