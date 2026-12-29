#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/Character/NPC/GASCourseNPC_Base.h"
#include "Game/Character/Components/GASCourseMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "Slate/SWorldWidgetScreenLayer.h"
#include "Widgets/SInvalidationPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Rendering/DrawElements.h"
#include "Types/PaintArgs.h"
#include "Input/HittestGrid.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCNPCFloorCacheTest, "GASCourse.Performance.NPC.StationaryFloorCache",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCNPCFloorCacheTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    IConsoleVariable* Policy = IConsoleManager::Get().FindConsoleVariable(TEXT("gasc.NPC.StationaryFloorCache"));
    const int32 SavedPolicy = Policy->GetInt();
    ON_SCOPE_EXIT { Policy->Set(SavedPolicy, ECVF_SetByCode); };
    Policy->Set(1, ECVF_SetByCode);

    AActor* Ground = World->SpawnActor<AActor>();
    UBoxComponent* Floor = NewObject<UBoxComponent>(Ground);
    Ground->SetRootComponent(Floor);
    Floor->SetMobility(EComponentMobility::Static);
    Floor->SetBoxExtent(FVector(10000, 10000, 10));
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Ground->SetActorLocation(FVector(0, 0, -10));
    Floor->RegisterComponent();
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AGASCourseNPC_Base* NPC = World->SpawnActor<AGASCourseNPC_Base>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
    auto* Move = CastChecked<UGASCourseMovementComponent>(NPC->GetCharacterMovement());
    Move->bRunPhysicsWithNoController = true;
    Move->SetMovementMode(MOVE_Walking);
    for (int32 Frame = 0; Frame < 12; ++Frame)
        Move->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
    if (!TestTrue(TEXT("NPC settled on static floor"), Move->CurrentFloor.IsWalkableFloor())) return false;
    const FVector Position = NPC->GetActorLocation();
    FFindFloorResult Result;
    Move->bForceNextFloorCheck = false;
    Move->bJustTeleported = false;
    Move->FindFloor(Position, Result, false); // Seed an explicitly checked location.
    const uint64 Before = Move->GetFloorDistanceQueryCount();
    for (int32 Query = 0; Query < 20; ++Query) Move->FindFloor(Position, Result, true);
    TestEqual(TEXT("Stationary queries reuse the floor without physics sweeps"), Move->GetFloorDistanceQueryCount(), Before);
    TestTrue(TEXT("Reuse is recorded"), Move->GetStationaryFloorReuseCount() >= 20);
    TestTrue(TEXT("Authored always-check setting is restored"), bool(Move->bAlwaysCheckFloor));
    TestEqual(TEXT("NPC movement cadence is unchanged"), Move->PrimaryComponentTick.TickInterval, 0.f);

    NPC->bAllowStationaryFloorCaching = false;
    Move->FindFloor(Position, Result, true);
    TestTrue(TEXT("Per-NPC opt-out performs a fresh query"), Move->GetFloorDistanceQueryCount() > Before);
    NPC->bAllowStationaryFloorCaching = true;
    uint64 Count = Move->GetFloorDistanceQueryCount();
    Move->Velocity = FVector(100, 0, 0);
    Move->FindFloor(Position, Result, true);
    TestTrue(TEXT("Moving NPC cannot reuse"), Move->GetFloorDistanceQueryCount() > Count);
    Move->Velocity = FVector::ZeroVector;
    Count = Move->GetFloorDistanceQueryCount();
    Move->AddImpulse(FVector(100, 0, 0), true);
    Move->FindFloor(Position, Result, true);
    TestTrue(TEXT("Pending knockback cannot reuse"), Move->GetFloorDistanceQueryCount() > Count);
    Move->ClearAccumulatedForces();
    Count = Move->GetFloorDistanceQueryCount();
    Move->bForceNextFloorCheck = true;
    Move->FindFloor(Position, Result, true);
    TestTrue(TEXT("Forced checks perform a fresh query"), Move->GetFloorDistanceQueryCount() > Count);
    Count = Move->GetFloorDistanceQueryCount();
    Move->FindFloor(Position + FVector(100, 0, 0), Result, true);
    TestTrue(TEXT("Changed capsule location cannot reuse"), Move->GetFloorDistanceQueryCount() > Count);
    Floor->SetMobility(EComponentMobility::Movable);
    Count = Move->GetFloorDistanceQueryCount();
    Move->FindFloor(Position, Result, true);
    TestTrue(TEXT("Moving platforms perform fresh queries"), Move->GetFloorDistanceQueryCount() > Count);
    Floor->SetMobility(EComponentMobility::Static);
    Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Move->FindFloor(Position, Result, true);
    TestFalse(TEXT("Removed ground is detected"), Result.IsWalkableFloor());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCHealthBarViewportTest, "GASCourse.Performance.UI.HealthBarViewportBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCHealthBarViewportTest::RunTest(const FString& Parameters)
{
    const FSlateRect View(0, 0, 1920, 1080);
    const FVector2D Size(200, 40), Pivot(.5f, .5f);
    auto Visible = [&](FVector2D Position, FVector2D InSize = FVector2D(200, 40), float Padding = 128.f)
    { return SWorldWidgetScreenLayer::IsWidgetWithinViewport(Position, InSize, Pivot, View, Padding); };
    TestTrue(TEXT("Onscreen bar is visible"), Visible(FVector2D(960, 540)));
    TestTrue(TEXT("Overlapping bar is visible even if its anchor is outside"), Visible(FVector2D(-90, 540), Size, 0));
    TestTrue(TEXT("Padding avoids popping at the edge"), Visible(FVector2D(-220, 540)));
    TestFalse(TEXT("Fully left of padding is culled"), Visible(FVector2D(-240, 540)));
    TestFalse(TEXT("Fully right of padding is culled"), Visible(FVector2D(2200, 540)));
    TestFalse(TEXT("Fully above padding is culled"), Visible(FVector2D(960, -160)));
    TestFalse(TEXT("Fully below padding is culled"), Visible(FVector2D(960, 1240)));
    TestTrue(TEXT("Unknown desired size gets a first prepass"), Visible(FVector2D(-1000, 540), FVector2D::ZeroVector));
    TestTrue(TEXT("Large health text stays visible while overlapping"), Visible(FVector2D(-400, 540), FVector2D(1000, 80), 0));
    const FSlateRect ScaledView(30, 20, 990, 560);
    TestTrue(TEXT("Offset/DPI-scaled viewport uses layer-local coordinates"),
        SWorldWidgetScreenLayer::IsWidgetWithinViewport(FVector2D(980, 300), FVector2D(100, 20), Pivot, ScaledView, 0));
    TestFalse(TEXT("Offset/DPI-scaled viewport rejects outside bounds"),
        SWorldWidgetScreenLayer::IsWidgetWithinViewport(FVector2D(1100, 300), FVector2D(100, 20), Pivot, ScaledView, 0));
    return true;
}

namespace
{
class SHealthBarPaintProbe : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SHealthBarPaintProbe) {} SLATE_END_ARGS()
    void Construct(const FArguments&) {}
    mutable int32 PaintCount = 0;
    FVector2D BodySize = FVector2D(200, 40);
    virtual FVector2D ComputeDesiredSize(float) const override { return BodySize; }
    virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&,
        FSlateWindowElementList&, int32 LayerId, const FWidgetStyle&, bool) const override
    { ++PaintCount; return LayerId; }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCHealthBarCacheTest, "GASCourse.Performance.UI.HealthBarCacheInvalidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCHealthBarCacheTest::RunTest(const FString& Parameters)
{
    IConsoleVariable* Global = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.EnableGlobalInvalidation"));
    const int32 SavedGlobal = Global->GetInt();
    Global->Set(0, ECVF_SetByCode);
    ON_SCOPE_EXIT { Global->Set(SavedGlobal, ECVF_SetByCode); };
    const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(640, 480));
    const TSharedRef<SHealthBarPaintProbe> Body = SNew(SHealthBarPaintProbe);
    const TSharedRef<SInvalidationPanel> Cache = SNew(SInvalidationPanel)[Body];
    Window->SetContent(Cache);
    FHittestGrid Grid;
    Grid.SetHittestArea(FVector2D::ZeroVector, FVector2D(640, 480), FVector2D::ZeroVector);
    auto Paint = [&](float Scale = 1.f)
    {
        Cache->SlatePrepass(Scale);
        FSlateWindowElementList Elements(Window);
        FPaintArgs Args(&Window.Get(), Grid, FVector2D::ZeroVector, FPlatformTime::Seconds(), 1.f / 60.f);
        Cache->Paint(Args, FGeometry::MakeRoot(Body->BodySize, FSlateLayoutTransform(Scale)),
            FSlateRect(0, 0, 640, 480), Elements, 0, FWidgetStyle(), true);
    };
    Paint(); Paint(); // Establish the invalidation root and its first cached geometry.
    const int32 InitialPaints = Body->PaintCount;
    for (int32 Frame = 0; Frame < 20; ++Frame) Paint();
    TestEqual(TEXT("Unchanged content reuses its paint cache"), Body->PaintCount, InitialPaints);
    Body->Invalidate(EInvalidateWidgetReason::Paint);
    Paint();
    TestTrue(TEXT("Health/style paint changes invalidate cached content"), Body->PaintCount > InitialPaints);
    const int32 BeforeResize = Body->PaintCount;
    Body->BodySize = FVector2D(350, 50);
    Body->Invalidate(EInvalidateWidgetReason::Layout);
    Paint();
    TestTrue(TEXT("Health text/layout resizing is reflected"), Body->PaintCount > BeforeResize);
    TestEqual(TEXT("Cached desired size follows layout changes"), FVector2D(Cache->GetDesiredSize()), Body->BodySize);
    const int32 BeforeDPI = Body->PaintCount;
    Paint(1.5f);
    TestTrue(TEXT("DPI change repaints instead of retaining stale geometry"), Body->PaintCount > BeforeDPI);
    Cache->SetCanCache(false);
    const int32 BeforeDisable = Body->PaintCount;
    Paint(); Paint();
    TestTrue(TEXT("A/B switch restores ordinary painting"), Body->PaintCount >= BeforeDisable + 2);
    return true;
}
#endif
