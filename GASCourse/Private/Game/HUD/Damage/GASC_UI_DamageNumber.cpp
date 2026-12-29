#include "Game/HUD/Damage/GASC_UI_DamageNumber.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"

void UGASC_UI_DamageNumber::PrepareForDisplay(const FResourceModificationContext& Context,
    bool bCritical, UGASCourseDamageTypeUIData* UIData)
{
    if (!bCapturedDefaults)
    {
        InitialTransform = GetRenderTransform();
        InitialOpacity = GetRenderOpacity();
        InitialPivot = GetRenderTransformPivot();
        if (const UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
        {
            InitialSlotLayout = CanvasSlot->GetLayout();
            bInitialAutoSize = CanvasSlot->GetAutoSize();
        }
        bCapturedDefaults = true;
    }
    StopAllAnimations();
    SetRenderTransform(InitialTransform);
    SetRenderOpacity(InitialOpacity);
    SetRenderTransformPivot(InitialPivot);
    if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
    {
        CanvasSlot->SetLayout(InitialSlotLayout);
        CanvasSlot->SetAutoSize(bInitialAutoSize);
    }
    if (DamageResistanceIcon)
    {
        DamageResistanceIcon->SetVisibility(ESlateVisibility::Hidden);
        DamageResistanceIcon->SetColorAndOpacity(FLinearColor::White);
    }
    if (DamageText)
    {
        DamageText->SetText(FText::GetEmpty());
    }
    DamageModContext = Context;
    DamageTypeUIData = UIData;
    bIsCriticalHit = bCritical;
    bDisplayActive = true;
    bReleasePending = true;
    DisplayGeneration = DisplayGeneration == MAX_int32 ? 1 : DisplayGeneration + 1;
}

void UGASC_UI_DamageNumber::ReleaseDisplay()
{
    const bool bWasActive = bReleasePending;
    bReleasePending = false;
    bDisplayActive = false; // Blueprint cleanup cannot finish the same display twice.
    StopAllAnimations();
    CancelLatentActions();
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearAllTimersForObject(this);
    }
    if (bWasActive)
    {
        OnDisplayReleased();
    }
    if (DamageResistanceIcon)
    {
        DamageResistanceIcon->SetVisibility(ESlateVisibility::Hidden);
    }
    DamageModContext = FResourceModificationContext();
    bIsCriticalHit = false;
}

void UGASC_UI_DamageNumber::FinishDisplay()
{
    if (!bDisplayActive)
    {
        return;
    }
    bDisplayActive = false;
    if (DamageResistanceIcon)
    {
        DamageResistanceIcon->SetVisibility(ESlateVisibility::Hidden);
    }
    // Panel release runs synchronously. Do not mutate widget state after broadcast.
    OnDamageNumberRemovedDelegate.Broadcast(this);
}

void UGASC_UI_DamageNumber::FinishDisplayForGeneration(int32 ExpectedGeneration)
{
    if (ExpectedGeneration == DisplayGeneration)
    {
        FinishDisplay();
    }
}

void UGASC_UI_DamageNumber::SetDamageTextValue_Implementation()
{
    if (!DamageText || !DamageTypeUIData)
    {
        return;
    }
    const int32 Rounded = FMath::RoundToInt(DamageModContext.DeltaValue);
    if (Rounded == 0 && !DamageModContext.bResourceResisted)
    {
        return;
    }
    DamageText->SetText(DamageModContext.DamageType == DamageType_Healing
        ? FText::FromString(FString::Printf(TEXT("+%d"), Rounded)) : FText::AsNumber(Rounded));
    const FLinearColor* FoundColor = DamageTypeUIData->DamageTypeColors.Find(DamageModContext.DamageType);
    const FLinearColor Color = FoundColor ? *FoundColor : FLinearColor::Gray;
    DamageText->SetColorAndOpacity(Color);
    if (DamageResistanceIcon)
    {
        DamageResistanceIcon->SetColorAndOpacity(Color);
        DamageResistanceIcon->SetVisibility(DamageModContext.bResourceResisted
            ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
    }
}

void UGASC_UI_DamageNumber::BroadcastOnDamageNumberRemoved()
{
    FinishDisplay();
}

void UGASC_UI_DamageNumber::SetCriticalHitText_Implementation()
{
	if (!DamageTypeUIData)
	{
		UE_LOG(LogTemp, Warning, TEXT("DamageNumber: DamageTypeUIData is NULL in SetCriticalHitText."));
		return;
	}

	if (DamageText)
	{
		DamageText->SetColorAndOpacity(DamageTypeUIData->CriticalDamageColor);
		DamageText->SetText(DamageTypeUIData->CriticalDamageText);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("DamageNumber: DamageText is NULL in SetCriticalHitText."));
	}
}
