#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEPerformance.h"
#include "DrawDebugHelpers.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "SceneView.h"
#include "SceneInterface.h"
#include "GlobalRenderResources.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "String/LexFromString.h"

void UGASC_AoESubsystem::CaptureDebugEvent(const FAoEContext &Context, const FString &DefinitionName)
{
#if !UE_BUILD_SHIPPING
    const double CaptureStart = FPlatformTime::Seconds();
    FAoECPUScope ExcludeDebug(nullptr, TEXT(""), EAoECPUStage::Callbacks);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DebugEventCapture);
    if (bWorldEventText || bShowEventFeed)
    {
        // Capture actual emitted events, not history snapshots (which also record edits and inspection).
        // Copy scalar/text data so ended bursts remain visible without retaining gameplay objects.
        if (DebugEventTexts.Num() >= 128)
            DebugEventTexts.RemoveAt(0);
        FAoEDebugEventText &Entry = DebugEventTexts.AddDefaulted_GetRef();
        Entry.InstanceId = Context.Handle.Id;
        Entry.Trigger = Context.Trigger;
        Entry.Position = Context.Transform.GetLocation();
        Entry.CreatedAt = FPlatformTime::Seconds();
        Entry.Color = Context.Trigger == EAoETrigger::Telegraph ? FColor::Yellow :
                      Context.Trigger == EAoETrigger::Ended ? FColor::Orange :
                      Context.Trigger == EAoETrigger::OwnershipChanged ? FColor::Magenta :
                      Context.Trigger == EAoETrigger::Pulse ? FColor::Cyan : FColor::Green;
        Entry.Text = FString::Printf(TEXT("%s [%s] %s | selected=%d membership=%d"), *DefinitionName,
            *Entry.InstanceId.ToString().Left(8), *StaticEnum<EAoETrigger>()->GetNameStringByValue(int64(Context.Trigger)),
            Context.Targets.Num(), Context.MembershipTargets.Num());
        if (Context.Trigger == EAoETrigger::Ended)
            Entry.Text += TEXT(" | ") + StaticEnum<EAoEEndReason>()->GetNameStringByValue(int64(Context.EndReason));
    }
    DebugEventSeconds += FPlatformTime::Seconds() - CaptureStart;
#endif
}
void UGASC_AoESubsystem::CaptureDebugHits(FAoEHandle Handle, EAoETrigger Trigger,
    const TArray<FAoETargetRecord>& Targets, const FString& DefinitionName)
{
#if !UE_BUILD_SHIPPING
    const double CaptureStart = FPlatformTime::Seconds();
    FAoECPUScope ExcludeDebug(nullptr, TEXT(""), EAoECPUStage::Callbacks);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DebugHitCapture);
    if (bDrawHitSquares || bShowEventFeed || OnDebugHitCaptured.IsBound())
        for (const FAoETargetRecord& Target : Targets)
        {
            if (DebugHitEvents.Num() >= 512) DebugHitEvents.RemoveAt(0);
            FAoEDebugEventText& Entry = DebugHitEvents.AddDefaulted_GetRef();
            Entry.InstanceId = Handle.Id;
            Entry.Trigger = Trigger;
            Entry.CreatedAt = FPlatformTime::Seconds();
            // An overlap has no unique surface impact. Never draw at an uninitialized ImpactPoint;
            // use the acquired target center unless contact refinement supplied a genuine hit.
            Entry.Position = Target.HitSource == EAoEHitSource::Contact ? Target.Hit.ImpactPoint : Target.TargetCenter;
            Entry.Color = Target.bDamageSubmitted || Target.bHealingSubmitted ? FColor::Red : FColor::White;
            Entry.Text = FString::Printf(TEXT("%s [%s] %s -> %s | damage submitted=%s | healing submitted=%s | %s"),
                *DefinitionName, *Handle.Id.ToString().Left(8), *StaticEnum<EAoETrigger>()->GetNameStringByValue(int64(Trigger)),
                *GetNameSafe(Target.Target), Target.bDamageSubmitted ? TEXT("yes") : TEXT("no"),
                Target.bHealingSubmitted ? TEXT("yes") : TEXT("no"), *Target.PayloadNotes);
            OnDebugHitCaptured.Broadcast(Entry);
        }
    DebugEventSeconds += FPlatformTime::Seconds() - CaptureStart;
#endif
}
void UGASC_AoESubsystem::DrawHitOverlay(UCanvas* Canvas, APlayerController* PlayerController)
{
#if !UE_BUILD_SHIPPING
    // The draw service is global. Filter by the actual view's world so PIE instances do not
    // paint into one another, including views where no player controller is supplied.
    if (!bDrawHitSquares || !Canvas || !Canvas->Canvas || !Canvas->SceneView ||
        !Canvas->SceneView->Family || !Canvas->SceneView->Family->Scene ||
        Canvas->SceneView->Family->Scene->GetWorld() != GetWorld() || !GetWorld() || GetWorld()->bIsTearingDown)
        return;
    FAoECPUScope ExcludeDebug(nullptr, TEXT(""), EAoECPUStage::Callbacks);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DebugHitOverlay);
    const double CurrentTime = FPlatformTime::Seconds();
    const float Duration = FMath::Clamp(HitSquareSeconds, .1f, 30.f);
    const float HalfSize = FMath::Clamp(HitSquareSize, 1.f, 500.f) * .5f;
    TArray<FCanvasUVTri> Triangles;
    Triangles.Reserve(DebugHitEvents.Num() * 2);
    for (const FAoEDebugEventText& Entry : DebugHitEvents)
    {
        if (CurrentTime - Entry.CreatedAt > Duration ||
            (EventTextFilter >= 0 && EventTextFilter != int32(Entry.Trigger))) continue;
        const FVector WorldCorners[] = {Entry.Position + FVector(-HalfSize, -HalfSize, 0),
            Entry.Position + FVector(HalfSize, -HalfSize, 0), Entry.Position + FVector(HalfSize, HalfSize, 0),
            Entry.Position + FVector(-HalfSize, HalfSize, 0)};
        FVector2D ScreenCorners[4];
        bool bVisibleProjection = true;
        for (int32 CornerIndex = 0; CornerIndex < 4; ++CornerIndex)
        {
            // Reject squares crossing/behind the camera instead of mirroring or stretching them.
            if (Canvas->SceneView->WorldToScreen(WorldCorners[CornerIndex]).W <= UE_SMALL_NUMBER)
            { bVisibleProjection = false; break; }
            const FVector Projected = Canvas->Project(WorldCorners[CornerIndex]);
            ScreenCorners[CornerIndex] = FVector2D(Projected.X, Projected.Y);
        }
        if (!bVisibleProjection) continue;
        for (int32 TriangleIndex = 0; TriangleIndex < 2; ++TriangleIndex)
        {
            FCanvasUVTri& Triangle = Triangles.AddDefaulted_GetRef();
            Triangle.V0_Pos = ScreenCorners[0];
            Triangle.V1_Pos = ScreenCorners[TriangleIndex + 1];
            Triangle.V2_Pos = ScreenCorners[TriangleIndex + 2];
            Triangle.V0_Color = Triangle.V1_Color = Triangle.V2_Color = FLinearColor(Entry.Color);
        }
    }
    if (!Triangles.IsEmpty())
    {
        // Canvas overlay triangles never test against scene depth. Unlike foreground debug meshes,
        // characters and terrain therefore cannot occlude the filled marker.
        FCanvasTriangleItem MarkerItem(Triangles, GWhiteTexture);
        MarkerItem.BlendMode = SE_BLEND_Opaque;
        Canvas->DrawItem(MarkerItem);
    }
#endif
}
void UGASC_AoESubsystem::DrawDebugEvents()
{
#if !UE_BUILD_SHIPPING
    FAoECPUScope ExcludeDebug(nullptr, TEXT(""), EAoECPUStage::Callbacks);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_DebugEventDrawing);
    const double CurrentTime = FPlatformTime::Seconds();
    const float Duration = FMath::Clamp(EventTextSeconds, .1f, 30.f);
    DebugEventTexts.RemoveAll([CurrentTime, Duration](const FAoEDebugEventText &Entry) {
        return CurrentTime - Entry.CreatedAt > Duration;
    });
    if (!bWorldEventText || !GetWorld() || GetWorld()->bIsTearingDown)
        return;
    TMap<FGuid, int32> LinesPerInstance;
    for (int32 EventIndex = DebugEventTexts.Num() - 1; EventIndex >= 0; --EventIndex)
    {
        const FAoEDebugEventText &Entry = DebugEventTexts[EventIndex];
        if (EventTextFilter >= 0 && EventTextFilter != int32(Entry.Trigger))
            continue;
        int32 &Line = LinesPerInstance.FindOrAdd(Entry.InstanceId);
        if (Line >= 6)
            continue;
        // Zero-duration strings are redrawn while retained; disabling/clearing does not leave stale persistent text.
        DrawDebugString(GetWorld(), Entry.Position + FVector(0, 0, 60 + 22 * Line++), Entry.Text,
                        nullptr, Entry.Color, 0.f, true);
    }
#endif
}

#if !UE_BUILD_SHIPPING
namespace
{
void SetEventDebug(const TArray<FString> &Arguments, UWorld *World, int32 Operation)
{
    auto *Subsystem = World ? World->GetSubsystem<UGASC_AoESubsystem>() : nullptr;
    if (!Subsystem)
        return;
    if (Operation == 4)
    {
        Subsystem->DebugEventTexts.Reset();
        return;
    }
    if (Arguments.Num() != 1)
    {
        UE_LOG(LogTemp, Display, TEXT("AoE event commands: WorldText/Feed <0|1>, Duration <0.1..30>, Filter <All|Telegraph|Activation|Pulse|Ended|OwnershipChanged|Enter|Exit>, Clear"));
        return;
    }
    if (Operation == 0 || Operation == 1)
    {
        if (Arguments[0] != TEXT("0") && Arguments[0] != TEXT("1"))
            return;
        (Operation == 0 ? Subsystem->bWorldEventText : Subsystem->bShowEventFeed) = Arguments[0] == TEXT("1");
    }
    else if (Operation == 2)
    {
        float Duration = 0;
        if (LexTryParseString(Duration, *Arguments[0]) && FMath::IsFinite(Duration))
            Subsystem->EventTextSeconds = FMath::Clamp(Duration, .1f, 30.f);
    }
    else if (Operation == 3)
    {
        if (Arguments[0].Equals(TEXT("All"), ESearchCase::IgnoreCase))
            Subsystem->EventTextFilter = -1;
        else
        {
            const int64 Trigger = StaticEnum<EAoETrigger>()->GetValueByNameString(Arguments[0]);
            if (Trigger >= 0 && Trigger <= int64(EAoETrigger::Exit))
                Subsystem->EventTextFilter = int32(Trigger);
        }
    }
}
FAutoConsoleCommandWithWorldAndArgs WorldTextCommand(TEXT("AoE.Events.WorldText"), TEXT("Show world event text: 0 or 1 (default 1)."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Arguments, UWorld *World) { SetEventDebug(Arguments, World, 0); }));
FAutoConsoleCommandWithWorldAndArgs FeedCommand(TEXT("AoE.Events.Feed"), TEXT("Show ImGui live event feed: 0 or 1 (default 1)."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Arguments, UWorld *World) { SetEventDebug(Arguments, World, 1); }));
FAutoConsoleCommandWithWorldAndArgs DurationCommand(TEXT("AoE.Events.Duration"), TEXT("Event text retention in real seconds: 0.1 to 30 (default 4)."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Arguments, UWorld *World) { SetEventDebug(Arguments, World, 2); }));
FAutoConsoleCommandWithWorldAndArgs FilterCommand(TEXT("AoE.Events.Filter"), TEXT("Filter both displays: All or an AoE trigger name."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Arguments, UWorld *World) { SetEventDebug(Arguments, World, 3); }));
FAutoConsoleCommandWithWorldAndArgs ClearCommand(TEXT("AoE.Events.Clear"), TEXT("Clear recent event text without changing gameplay/history."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Arguments, UWorld *World) { SetEventDebug(Arguments, World, 4); }));
}
#endif

