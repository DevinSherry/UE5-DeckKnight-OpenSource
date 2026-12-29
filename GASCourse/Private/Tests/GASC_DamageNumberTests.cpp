#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Game/HUD/Damage/GASC_UI_DamageNumberPanel.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDamageNumberTest, "GASCourse.UI.DamageNumbers.PoolingAndParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FGASCDamageNumberTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    auto* Panel = CreateWidget<UGASC_UI_DamageNumberPanel>(World, UGASC_UI_DamageNumberPanel::StaticClass());
    if (!TestNotNull(TEXT("Panel created"), Panel)) return false;
    Panel->bAutoSubscribeToPipeline = false;
    Panel->PoolSize = 3;
    Panel->DamageNumberClass = UGASC_UI_DamageNumber::StaticClass();
    Panel->DamageTypeUIData = NewObject<UGASCourseDamageTypeUIData>(Panel);
    // No local player in this isolated test world; supply the optional canvas explicitly.
    Panel->DamageNumberPanel = Panel->WidgetTree->ConstructWidget<UCanvasPanel>();
    Panel->WidgetTree->RootWidget = Panel->DamageNumberPanel;
    const TSharedRef<SWidget> SlatePanel = Panel->TakeWidget();
    Panel->NativeConstruct();
    TestTrue(TEXT("Configured panel becomes ready"), Panel->IsReady());
    TestEqual(TEXT("Prewarm capacity"), Panel->GetPoolCapacity(), 3);
    TestEqual(TEXT("Idle pool contributes no canvas children"), Panel->DamageNumberPanel->GetChildrenCount(), 0);
    AActor* Target = World->SpawnActor<AActor>();
    FResourceModificationContext Context;
    Context.HitContext.HitTarget = Target;
    Context.DamageType = DamageType_Physical;
    Context.DeltaValue = 12.4f;
    Panel->OnDamageApplied_Event(Context);
    TestEqual(TEXT("Normal damage creates one number"), Panel->GetActiveNumberCount(), 1);
    auto* Container = Cast<UCanvasPanel>(Panel->DamageNumberPanel->GetChildAt(0));
    auto* Number = Container ? Cast<UGASC_UI_DamageNumber>(Container->GetChildAt(0)) : nullptr;
    if (!TestNotNull(TEXT("Pooled number attached"), Number)) return false;
    const int32 OldGeneration = Number->GetDisplayGeneration();
    Number->BroadcastOnDamageNumberRemoved();
    Number->FinishDisplay();
    Number->BroadcastOnDamageNumberRemoved();
    TestEqual(TEXT("Legacy endpoint and duplicate finish cannot duplicate free entries"), Panel->GetActiveNumberCount(), 0);
    TestEqual(TEXT("Finished wrapper detached"), Panel->DamageNumberPanel->GetChildrenCount(), 0);
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Reuse does not grow pool"), Panel->GetPoolCapacity(), 3);
    Number->FinishDisplayForGeneration(OldGeneration);
    TestEqual(TEXT("Stale completion cannot retire reused number"), Panel->GetActiveNumberCount(), 1);
    Number->FinishDisplay();
    Context.bCriticalModification = true;
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Critical includes numeric value plus label"), Panel->GetActiveNumberCount(), 2);
    Context.bCriticalModification = false;
    Context.DeltaValue = 0.1f;
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Rounded zero without resistance suppressed"), Panel->GetActiveNumberCount(), 2);
    Context.bResourceResisted = true;
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Resisted zero retained"), Panel->GetActiveNumberCount(), 3);
    Context.bResourceResisted = false;
    Context.bCriticalModification = true;
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Zero critical retains secondary label"), Panel->GetActiveNumberCount(), 4);
    TestEqual(TEXT("Pool grows without dropping events"), Panel->GetPoolCapacity(), 4);
    auto* MiddleContainer = Cast<UCanvasPanel>(Panel->DamageNumberPanel->GetChildAt(1));
    auto* MiddleNumber = Cast<UGASC_UI_DamageNumber>(MiddleContainer->GetChildAt(0));
    MiddleNumber->FinishDisplay();
    TestEqual(TEXT("Middle removal updates compact active indices"), Panel->GetActiveNumberCount(), 3);
    Panel->DisplayResourceModification(Context);
    TestEqual(TEXT("Reuse after swap removal"), Panel->GetActiveNumberCount(), 4);
    TestEqual(TEXT("Swap removal does not lose a free slot"), Panel->GetPoolCapacity(), 4);
    Panel->ClearDamageNumbers();
    TestEqual(TEXT("Clear detaches all active children"), Panel->DamageNumberPanel->GetChildrenCount(), 0);
    TestEqual(TEXT("Clear retains prewarmed pool"), Panel->GetPoolCapacity(), 4);
    Context.bCriticalModification = false;
    Context.DeltaValue = 3;
    Context.DamageType = DamageType_Healing;
    Panel->OnDamageApplied_Event(Context);
    TestEqual(TEXT("Applied listener ignores healing"), Panel->GetActiveNumberCount(), 0);
    Panel->OnHealingReceived_Event(Context);
    TestEqual(TEXT("Received listener accepts healing"), Panel->GetActiveNumberCount(), 1);
    Container = Cast<UCanvasPanel>(Panel->DamageNumberPanel->GetChildAt(0));
    Number = Cast<UGASC_UI_DamageNumber>(Container->GetChildAt(0));
    Number->MaximumDisplayDuration = .1f;
    Panel->NativeTick(FGeometry(), .2f);
    TestEqual(TEXT("Optional panel timeout releases number"), Panel->GetActiveNumberCount(), 0);
    Number->MaximumDisplayDuration = 0;
    Panel->DisplayResourceModification(Context);
    World->DestroyActor(Target);
    Panel->NativeTick(FGeometry(), .1f);
    TestEqual(TEXT("Destroyed target is retired"), Panel->GetActiveNumberCount(), 0);
    Panel->NativeDestruct();
    TestEqual(TEXT("Teardown drops pool"), Panel->GetPoolCapacity(), 0);
    Panel->NativeConstruct();
    Panel->NativeConstruct();
    TestEqual(TEXT("Reconstruction is idempotent"), Panel->GetPoolCapacity(), 3);
    Panel->NativeDestruct();
    TWeakObjectPtr<UGASC_UI_DamageNumber> ReleasedNumber = Number;
    CollectGarbage(RF_NoFlags);
    TestFalse(TEXT("Detached reserve Slate trees do not keep numbers alive after teardown"), ReleasedNumber.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCDamageNumberFormattingTest, "GASCourse.UI.DamageNumbers.FormattingAndContextLifetime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FGASCDamageNumberFormattingTest::RunTest(const FString& Parameters)
{
    auto* Number = NewObject<UGASC_UI_DamageNumber>();
    Number->DamageText = NewObject<UTextBlock>(Number);
    Number->DamageResistanceIcon = NewObject<UImage>(Number);
    auto* Data = NewObject<UGASCourseDamageTypeUIData>(Number);
    Data->DamageTypeColors.Add(DamageType_Physical, FLinearColor::Yellow);
    Data->DamageTypeColors.Add(DamageType_Healing, FLinearColor::Green);
    FResourceModificationContext Context;
    Context.DeltaValue = 12.4f;
    Context.DamageType = DamageType_Physical;
    Number->PrepareForDisplay(Context, false, Data);
    Number->SetDamageTextValue();
    TestEqual(TEXT("Damage text uses original rounding"), Number->DamageText->GetText().ToString(), FText::AsNumber(12).ToString());
    TestEqual(TEXT("Type color"), Number->DamageText->GetColorAndOpacity().GetSpecifiedColor(), FLinearColor::Yellow);
    Number->SetRenderOpacity(0);
    Number->ReleaseDisplay();
    Context.DamageType = DamageType_Healing;
    Context.bResourceResisted = true;
    Number->PrepareForDisplay(Context, false, Data);
    Number->SetDamageTextValue();
    TestEqual(TEXT("Healing sign"), Number->DamageText->GetText().ToString(), FString(TEXT("+12")));
    TestEqual(TEXT("Opacity restored after reuse"), Number->GetRenderOpacity(), 1.f);
    TestEqual(TEXT("Resistance icon shown"), Number->DamageResistanceIcon->GetVisibility(), ESlateVisibility::Visible);
    Number->ReleaseDisplay();
    Number->PrepareForDisplay(Context, true, Data);
    Number->SetCriticalHitText();
    TestTrue(TEXT("Critical localized label preserved"), Number->DamageText->GetText().EqualTo(Data->CriticalDamageText));
    TestEqual(TEXT("Critical color preserved"), Number->DamageText->GetColorAndOpacity().GetSpecifiedColor(), Data->CriticalDamageColor);
    TestEqual(TEXT("No leaked resistance icon on critical reuse"), Number->DamageResistanceIcon->GetVisibility(), ESlateVisibility::Hidden);
    Number->ReleaseDisplay();
    Data->DamageTypeColors.Reset();
    Number->PrepareForDisplay(Context, false, Data);
    Number->SetDamageTextValue();
    TestEqual(TEXT("Missing color mapping safely falls back"), Number->DamageText->GetColorAndOpacity().GetSpecifiedColor(), FLinearColor::Gray);
    Number->ReleaseDisplay();
    FGameplayTagContainer LocalTags(DamageType_Physical);
    Context.HitContext.HitTargetTagsContainer = &LocalTags;
    Context.HitContext.HitInstigatorTagsContainer = &LocalTags;
    Context.HitContext.HitContextTagsContainer = LocalTags;
    FGASC_DamageNumberContext Snapshot(Context);
    LocalTags.Reset();
    TestTrue(TEXT("Target tags owned across delayed display"), Snapshot.Context.HitContext.HitTargetTagsContainer->HasTagExact(DamageType_Physical));
    TestTrue(TEXT("Instigator tags owned"), Snapshot.Context.HitContext.HitInstigatorTagsContainer->HasTagExact(DamageType_Physical));
    TestTrue(TEXT("Context tags owned"), Snapshot.Context.HitContext.HitContextTagsContainer.HasTagExact(DamageType_Physical));
    return true;
}
#endif

