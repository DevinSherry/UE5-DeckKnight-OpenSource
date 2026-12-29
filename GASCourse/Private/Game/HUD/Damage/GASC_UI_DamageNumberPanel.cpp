#include "Game/HUD/Damage/GASC_UI_DamageNumberPanel.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/PlayerController.h"
#include "Game/DeveloperSettings/UGASC_AbilitySystemSettings.h"
#include "Game/GameplayAbilitySystem/AttributeSets/GASCourseHealthAttributeSet.h"
#include "Game/Systems/Damage/Pipeline/GASC_ResourcePipelineSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FGASC_DamageNumberContext::FGASC_DamageNumberContext(const FResourceModificationContext& Source)
    : Context(Source)
{
    // Pipeline tag pointers can refer to a caller's stack. A displayed/queued number outlives it.
    if (Source.HitContext.HitTargetTagsContainer)
    {
        TargetTags = MakeShared<FGameplayTagContainer>(*Source.HitContext.HitTargetTagsContainer);
        Context.HitContext.HitTargetTagsContainer = TargetTags.Get();
    }
    if (Source.HitContext.HitInstigatorTagsContainer)
    {
        InstigatorTags = MakeShared<FGameplayTagContainer>(*Source.HitContext.HitInstigatorTagsContainer);
        Context.HitContext.HitInstigatorTagsContainer = InstigatorTags.Get();
    }
    if (!Source.HitContext.HitContextTagsContainer.IsEmpty())
    {
        Context.HitContext.SetOwnedHitContextTags(Source.HitContext.HitContextTagsContainer);
    }
}

void UGASC_UI_DamageNumberPanel::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    if (!DamageNumberPanel && WidgetTree)
    {
        DamageNumberPanel = Cast<UCanvasPanel>(WidgetTree->FindWidget(TEXT("DamageNumberPanel")));
        if (!DamageNumberPanel && !WidgetTree->RootWidget)
        {
            DamageNumberPanel = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("DamageNumberPanel"));
            WidgetTree->RootWidget = DamageNumberPanel;
        }
    }
}

void UGASC_UI_DamageNumberPanel::NativeConstruct()
{
    Super::NativeConstruct();
    // Slate reconstruction must not create duplicate subscriptions or pools.
    if (bConstructed)
    {
        return;
    }
    bConstructed = true;
    const uint32 Generation = ++LifecycleGeneration;
    OwningPlayerController = GetOwningPlayer();
    if (!DamageNumberPanel || !DamageNumberClass)
    {
        UE_LOG(LogTemp, Error, TEXT("DamageNumberPanel requires a DamageNumberPanel canvas and DamageNumberClass."));
        return;
    }
    if (bAutoSubscribeToPipeline)
    {
        if (UGASC_ResourcePipelineSubsystem* Pipeline = GetWorld()->GetSubsystem<UGASC_ResourcePipelineSubsystem>())
        {
            const FGameplayAttribute Health = UGASCourseHealthAttributeSet::GetCurrentHealthAttribute();
            FOnResourceModifiedNative Damage;
            Damage.BindUObject(this, &ThisClass::OnDamageApplied_Event);
            Pipeline->RegisterResourceListener(this, Health, EResourceModificationEventDirection::Applied, MoveTemp(Damage));
            FOnResourceModifiedNative Healing;
            Healing.BindUObject(this, &ThisClass::OnHealingReceived_Event);
            Pipeline->RegisterResourceListener(this, Health, EResourceModificationEventDirection::Received, MoveTemp(Healing));
        }
    }
    if (DamageTypeUIData)
    {
        CompleteInitialization(Generation);
        return;
    }
    const auto Asset = UGASC_AbilitySystemSettings::Get()->DamageTypeUIData;
    if (Asset.IsNull())
    {
        UE_LOG(LogTemp, Error, TEXT("DamageNumberPanel: configure DamageTypeUIData or AbilitySystemSettings.DamageTypeUIData."));
        return;
    }
    if (Asset.IsValid())
    {
        DamageTypeUIData = Asset.Get();
        CompleteInitialization(Generation);
        return;
    }
    LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Asset.ToSoftObjectPath(),
        FStreamableDelegate::CreateWeakLambda(this, [this, Asset, Generation]()
        {
            if (!bConstructed || LifecycleGeneration != Generation)
            {
                return;
            }
            DamageTypeUIData = Asset.Get();
            if (!DamageTypeUIData)
            {
                PendingContexts.Reset();
                UE_LOG(LogTemp, Error, TEXT("DamageNumberPanel: failed to load %s"), *Asset.ToString());
                return;
            }
            CompleteInitialization(Generation);
        }));
}

void UGASC_UI_DamageNumberPanel::CompleteInitialization(uint32 ExpectedGeneration)
{
    if (!bConstructed || LifecycleGeneration != ExpectedGeneration || !DamageTypeUIData)
    {
        return;
    }
    bReady = true;
    PrewarmPool(PoolSize);
    TArray<FGASC_DamageNumberContext> Queued = MoveTemp(PendingContexts);
    PendingContexts.Reset();
    for (const auto& Item : Queued)
    {
        if (!bConstructed || LifecycleGeneration != ExpectedGeneration)
        {
            break;
        }
        DisplayResourceModification(Item.Context);
    }
}

int32 UGASC_UI_DamageNumberPanel::CreateSlot()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(GASC_DamageNumbers_CreateSlot);
    if (!DamageNumberClass || !DamageNumberPanel || !GetWorld())
    {
        return INDEX_NONE;
    }
    UGASC_UI_DamageNumber* Number = OwningPlayerController
        ? CreateWidget<UGASC_UI_DamageNumber>(OwningPlayerController, DamageNumberClass)
        : CreateWidget<UGASC_UI_DamageNumber>(GetWorld(), DamageNumberClass);
    if (!Number)
    {
        return INDEX_NONE;
    }
    UCanvasPanel* Container = NewObject<UCanvasPanel>(this);
    Container->AddChildToCanvas(Number); // Preserve legacy canvas-slot animation semantics.
    Container->SetVisibility(ESlateVisibility::Collapsed);
    Number->SetVisibility(ESlateVisibility::Collapsed);
    Number->DamageTypeUIData = DamageTypeUIData;
    // Build Slate during prewarm, not on first hit. Retain it while detached.
    TSharedRef<SWidget> SlateContainer = Container->TakeWidget();
    Number->OnDamageNumberRemovedDelegate.AddUniqueDynamic(this, &ThisClass::OnDamageNumberRemoved);
    const int32 Index = Slots.AddDefaulted();
    Slots[Index].Number = Number;
    Slots[Index].Container = Container;
    Slots[Index].SlateContainer = SlateContainer;
    SlotByWidget.Add(Number, Index);
    return Index;
}

void UGASC_UI_DamageNumberPanel::PrewarmPool(int32 DesiredCapacity)
{
    if (!bReady || bClearing)
    {
        return;
    }
    DesiredCapacity = FMath::Max(0, DesiredCapacity);
    Slots.Reserve(DesiredCapacity);
    FreeSlots.Reserve(DesiredCapacity);
    ActiveSlots.Reserve(DesiredCapacity);
    while (Slots.Num() < DesiredCapacity)
    {
        const int32 Index = CreateSlot();
        if (Index == INDEX_NONE)
        {
            break;
        }
        FreeSlots.Add(Index);
    }
}

void UGASC_UI_DamageNumberPanel::OnDamageApplied_Event(const FResourceModificationContext& Context)
{
    if (Context.DamageType != DamageType_Healing)
    {
        DisplayResourceModification(Context);
    }
}

void UGASC_UI_DamageNumberPanel::OnHealingReceived_Event(const FResourceModificationContext& Context)
{
    if (Context.DamageType == DamageType_Healing)
    {
        DisplayResourceModification(Context);
    }
}

void UGASC_UI_DamageNumberPanel::DisplayResourceModification(const FResourceModificationContext& Context)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(GASC_DamageNumbers_Display);
    // UObject/UMG and the resource pipeline are game-thread APIs. Never queue a raw 'this' capture.
    if (!ensureMsgf(IsInGameThread(), TEXT("DisplayResourceModification must run on the game thread")))
    {
        return;
    }
    if (!bConstructed || bClearing || !Context.HitContext.HitTarget.IsValid())
    {
        return;
    }
    if (!bReady)
    {
        // Queue only while an actual asset load is in flight; invalid configuration cannot grow forever.
        if (LoadHandle && !LoadHandle->HasLoadCompleted())
        {
            PendingContexts.Emplace(Context);
        }
        return;
    }
    const uint32 Generation = LifecycleGeneration;
    if (FMath::RoundToInt(Context.DeltaValue) != 0 || Context.bResourceResisted)
    {
        AddNumber(Context, false);
    }
    // Preserve the legacy extra critical label even when the rounded numeric value is zero.
    if (Context.bCriticalModification && bConstructed && Generation == LifecycleGeneration && !bClearing)
    {
        AddNumber(Context, true);
    }
}

void UGASC_UI_DamageNumberPanel::AddNumber(const FResourceModificationContext& Context, bool bCritical)
{
    const AActor* Target = Context.HitContext.HitTarget.Get();
    if (!IsValid(Target))
    {
        return;
    }
    const int32 Index = FreeSlots.IsEmpty() ? CreateSlot() : FreeSlots.Pop(EAllowShrinking::No);
    if (Index == INDEX_NONE)
    {
        return;
    }
    UGASC_UI_DamageNumber* Number = Slots[Index].Number;
    UCanvasPanel* Container = Slots[Index].Container;
    Slots[Index].RetainedContext = FGASC_DamageNumberContext(Context);
    Slots[Index].ActiveIndex = ActiveSlots.Add(Index);
    Slots[Index].Age = 0.f;
    Slots[Index].bHasPosition = false;
    const uint32 DisplayId = ++Slots[Index].DisplayId;
    FVector Position = Context.HitContext.HitResult.bBlockingHit
        ? FVector(Context.HitContext.HitResult.ImpactPoint) : Target->GetActorLocation();
    if (bCritical)
    {
        Position = Target->GetActorLocation() + FVector(0, 0, 130);
    }
    else
    {
        Position.X += FMath::FRandRange(-20.f, 20.f);
        Position.Y += FMath::FRandRange(-20.f, 20.f);
        Position.Z += FMath::FRandRange(20.f, 60.f);
    }
    Slots[Index].WorldPosition = Position;
    Container->SetVisibility(ESlateVisibility::Hidden);
    DamageNumberPanel->AddChildToCanvas(Container);
    Number->PrepareForDisplay(Slots[Index].RetainedContext.Context, bCritical, DamageTypeUIData);
    Number->SetVisibility(ESlateVisibility::Visible);
    if (Number->DamageText)
    {
        if (bCritical) Number->SetCriticalHitText();
        else Number->SetDamageTextValue();
    }
    // Blueprint text overrides may synchronously finish, clear, or destroy the panel.
    if (Slots.IsValidIndex(Index) && Slots[Index].Number == Number &&
        Slots[Index].DisplayId == DisplayId && Slots[Index].ActiveIndex != INDEX_NONE)
    {
        Number->OnDisplayStarted();
    }
}

void UGASC_UI_DamageNumberPanel::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);
    TRACE_CPUPROFILER_EVENT_SCOPE(GASC_DamageNumbers_Update);
    if (!bReady || ActiveSlots.IsEmpty() || bClearing)
    {
        return;
    }
    if (!IsValid(OwningPlayerController))
    {
        OwningPlayerController = GetOwningPlayer();
    }
    // Match the original full-screen/DPI conversion. Only shared geometry is computed once.
    const FGeometry PanelGeometry = GetCachedGeometry();
    const float ViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
    const uint32 Generation = LifecycleGeneration;
    TArray<TPair<int32, uint32>, TInlineAllocator<16>> Expired;
    for (const int32 Index : ActiveSlots)
    {
        FGASC_DamageNumberSlot& Entry = Slots[Index];
        UGASC_UI_DamageNumber* Number = Entry.Number;
        const AActor* Target = Number->DamageModContext.HitContext.HitTarget.Get();
        Entry.Age += InDeltaTime;
        if (!IsValid(Target) || (Number->MaximumDisplayDuration > 0 && Entry.Age >= Number->MaximumDisplayDuration))
        {
            Expired.Emplace(Index, Entry.DisplayId);
            continue;
        }
        const FVector TargetLocation = Target->GetActorLocation();
        const FVector WorldPosition(TargetLocation.X, TargetLocation.Y, Entry.WorldPosition.Z);
        FVector2D Screen;
        if (!OwningPlayerController || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
            OwningPlayerController, WorldPosition, Screen, true))
        {
            if (Entry.Container->GetVisibility() != ESlateVisibility::Hidden)
                Entry.Container->SetVisibility(ESlateVisibility::Hidden);
            continue;
        }
        const FVector2D SizeOffset = Number->GetDesiredSize() * (Number->bIsCriticalHit ? .5f : 1.f);
        Screen = (Screen - SizeOffset) * ViewportScale;
        FVector2D Local;
        USlateBlueprintLibrary::ScreenToWidgetLocal(this, PanelGeometry, Screen, Local, false);
        if (!Entry.bHasPosition || Entry.LastPosition != Local)
        {
            Entry.Container->SetRenderTranslation(Local);
            Entry.LastPosition = Local;
            Entry.bHasPosition = true;
        }
        if (Entry.Container->GetVisibility() != ESlateVisibility::SelfHitTestInvisible)
            Entry.Container->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }
    // Release outside traversal: Blueprint cleanup can alter active entries.
    for (const auto& Item : Expired)
    {
        if (Generation != LifecycleGeneration) break;
        if (Slots.IsValidIndex(Item.Key) && Slots[Item.Key].DisplayId == Item.Value)
            ReleaseSlot(Item.Key);
    }
}

void UGASC_UI_DamageNumberPanel::OnDamageNumberRemoved(UGASC_UI_DamageNumber* Number)
{
    if (const int32* Index = SlotByWidget.Find(Number))
    {
        ReleaseSlot(*Index);
    }
}

void UGASC_UI_DamageNumberPanel::ReleaseSlot(int32 Index)
{
    if (!Slots.IsValidIndex(Index) || Slots[Index].ActiveIndex == INDEX_NONE)
    {
        return;
    }
    const int32 ActiveIndex = Slots[Index].ActiveIndex;
    ActiveSlots.RemoveAtSwap(ActiveIndex, 1, EAllowShrinking::No);
    if (ActiveSlots.IsValidIndex(ActiveIndex))
    {
        Slots[ActiveSlots[ActiveIndex]].ActiveIndex = ActiveIndex;
    }
    Slots[Index].ActiveIndex = INDEX_NONE;
    UGASC_UI_DamageNumber* Number = Slots[Index].Number;
    UCanvasPanel* Container = Slots[Index].Container;
    Container->SetVisibility(ESlateVisibility::Collapsed);
    Container->RemoveFromParent();
    Number->SetVisibility(ESlateVisibility::Collapsed);
    // Do not publish the free slot until Blueprint cleanup has completed.
    const uint32 Generation = LifecycleGeneration;
    Number->ReleaseDisplay();
    if (Generation == LifecycleGeneration && Slots.IsValidIndex(Index))
    {
        Slots[Index].RetainedContext = FGASC_DamageNumberContext();
        FreeSlots.Add(Index);
    }
}

void UGASC_UI_DamageNumberPanel::ClearDamageNumbers()
{
    if (bClearing)
    {
        return;
    }
    TGuardValue<bool> Guard(bClearing, true);
    PendingContexts.Reset();
    while (!ActiveSlots.IsEmpty())
    {
        ReleaseSlot(ActiveSlots.Last());
    }
}

void UGASC_UI_DamageNumberPanel::NativeDestruct()
{
    bConstructed = false;
    bReady = false;
    ++LifecycleGeneration;
    if (LoadHandle)
    {
        LoadHandle->CancelHandle();
        LoadHandle.Reset();
    }
    if (UWorld* World = GetWorld())
    {
        if (auto* Pipeline = World->GetSubsystem<UGASC_ResourcePipelineSubsystem>())
            Pipeline->UnregisterAllForListener(this);
    }
    ClearDamageNumbers();
    for (auto& Entry : Slots)
    {
        Entry.Number->OnDamageNumberRemovedDelegate.RemoveDynamic(this, &ThisClass::OnDamageNumberRemoved);
        Entry.SlateContainer.Reset();
        Entry.Container->ReleaseSlateResources(true);
    }
    SlotByWidget.Reset();
    Slots.Reset();
    ActiveSlots.Reset();
    FreeSlots.Reset();
    OwningPlayerController = nullptr;
    Super::NativeDestruct();
}

void UGASC_UI_DamageNumberPanel::ReleaseSlateResources(bool bReleaseChildren)
{
    // Retained detached Slate trees must be released before UObject GC, just like FUserWidgetPool.
    for (auto& Entry : Slots)
    {
        Entry.SlateContainer.Reset();
        if (Entry.Container)
        {
            Entry.Container->ReleaseSlateResources(true);
        }
    }
    Super::ReleaseSlateResources(bReleaseChildren);
}
