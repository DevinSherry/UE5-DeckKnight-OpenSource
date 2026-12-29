#pragma once

#include "Components/Image.h"
#include "Blueprint/UserWidget.h"
#include "Game/Systems/Damage/Data/GASCourseDamageTypeUIData.h"
#include "Game/Systems/Damage/Pipeline/GASC_ResourcePipelineTypes.h"
#include "Components/CanvasPanelSlot.h"
#include "GASC_UI_DamageNumber.generated.h"

class UGASC_UI_DamageNumber;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDamageNumberRemoved, UGASC_UI_DamageNumber*, DamageNumber);

/** Pooled damage-number widget with reusable presentation and guarded display lifetime. */
UCLASS(Blueprintable)
class GASCOURSE_API UGASC_UI_DamageNumber : public UUserWidget
{
    GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, EditAnywhere, meta=(BindWidget))
	class UTextBlock* DamageText;
	
	UPROPERTY(BlueprintReadOnly, EditAnywhere, meta=(BindWidget))
	class UImage* DamageResistanceIcon;

	UPROPERTY(BlueprintReadOnly, Category = "DamageNumber", meta=(ExposeOnSpawn=true))
	FResourceModificationContext DamageModContext;

	UPROPERTY(BlueprintReadOnly, Category = "DamageNumber", meta=(ExposeOnSpawn=true))
	bool bIsCriticalHit = false;

	UPROPERTY()
	UGASCourseDamageTypeUIData* DamageTypeUIData;

	UFUNCTION(BlueprintNativeEvent, Category = "DamageNumber")
	void SetDamageTextValue();

	UFUNCTION(BlueprintNativeEvent, Category = "DamageNumber")
	void SetCriticalHitText();
	
	UFUNCTION(BlueprintCallable)
	void BroadcastOnDamageNumberRemoved();

	UPROPERTY(BlueprintAssignable, Category="Events")
	FOnDamageNumberRemoved OnDamageNumberRemovedDelegate;


    /** Preferred animation-finished endpoint. Safe to call more than once per display. */
    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void FinishDisplay();

    UFUNCTION(BlueprintPure, Category="Damage Number")
    bool IsDisplayActive() const { return bDisplayActive; }

    /** Increments on reuse; capture this when starting external async work. */
    UFUNCTION(BlueprintPure, Category="Damage Number")
    int32 GetDisplayGeneration() const { return DisplayGeneration; }

    UFUNCTION(BlueprintCallable, Category="Damage Number")
    void FinishDisplayForGeneration(int32 ExpectedGeneration);

    /** Zero preserves Blueprint-controlled lifetime; >0 enables a panel-driven timeout. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage Number", meta=(ClampMin="0"))
    float MaximumDisplayDuration = 0.f;

    /** Runs after the SetDamageTextValue/SetCriticalHitText event. */
    UFUNCTION(BlueprintImplementableEvent, Category="Damage Number")
    void OnDisplayStarted();

    /** Reset custom Blueprint state/timers here. Do not start another display in this event. */
    UFUNCTION(BlueprintImplementableEvent, Category="Damage Number")
    void OnDisplayReleased();

    // Called by the panel only; text/color/critical Blueprint overrides remain intact.
    void PrepareForDisplay(const FResourceModificationContext& Context, bool bCritical,
        UGASCourseDamageTypeUIData* UIData);
    void ReleaseDisplay();

private:
    bool bReleasePending = false;
    bool bCapturedDefaults = false;
    bool bDisplayActive = false;
    int32 DisplayGeneration = 0;
    FWidgetTransform InitialTransform;
    float InitialOpacity = 1.f;
    FAnchorData InitialSlotLayout;
    bool bInitialAutoSize = false;
    FVector2D InitialPivot = FVector2D::ZeroVector;
};
