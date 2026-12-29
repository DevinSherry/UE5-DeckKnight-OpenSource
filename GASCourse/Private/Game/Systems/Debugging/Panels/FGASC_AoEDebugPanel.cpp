#include "Game/Systems/Debugging/Panels/FGASC_AoEDebugPanel.h"
FGASC_AoEDebugPanel::~FGASC_AoEDebugPanel()
{
    if (auto* Source = HitEventSource.Get()) Source->OnDebugHitCaptured.Remove(HitEventSubscription);
}
void FGASC_AoEDebugPanel::BindHitEventSource(UGASC_AoESubsystem* Subsystem)
{
    if (HitEventSource.Get() == Subsystem) return;
    if (auto* PreviousSource = HitEventSource.Get()) PreviousSource->OnDebugHitCaptured.Remove(HitEventSubscription);
    HitEventSource = Subsystem;
    HitEventHistory.Reset();
    // Seed a newly opened panel from the bounded world buffer; subsequent hits are delivered even
    // while the window is collapsed/closed, without making one panel's cap affect another panel.
    for (const auto& Entry : Subsystem->DebugHitEvents) HitEventHistory.Add(Entry);
    if (HitEventHistory.Num() > HitEventCapacity) HitEventHistory.RemoveAt(0, HitEventHistory.Num() - HitEventCapacity);
    HitEventSubscription = Subsystem->OnDebugHitCaptured.AddLambda([this](const FAoEDebugEventText& Entry) {
        HitEventHistory.Add(Entry);
        if (HitEventHistory.Num() > HitEventCapacity) HitEventHistory.RemoveAt(0, HitEventHistory.Num() - HitEventCapacity);
    });
}
#if !UE_BUILD_SHIPPING
#include "GASC_AoEAssetWidgets.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "GameFramework/Pawn.h"
#include "imgui.h"
#include "Game/Systems/AoE/GASC_AoEDebugAuthoring.h"

void FGASC_AoEDebugPanel::SyncOwnerPosition(APawn *Owner)
{
    if (!bUseOwnerPosition && PositionOwner.Get() == Owner)
        return;
    PositionOwner = Owner;
    if (!Owner)
        return;
    const FVector OwnerPosition = Owner->GetActorLocation();
    Position[0] = OwnerPosition.X;
    Position[1] = OwnerPosition.Y;
    Position[2] = OwnerPosition.Z;
}

bool FGASC_AoEDebugPanel::ResolveSpawnPosition(FAoESpawnRequest &Request)
{
    if (bUseOwnerPosition)
    {
        // Resolve at the action boundary: selecting or validating a draft must not cache a moving pawn's location.
        if (!IsValid(Request.Instigator))
        {
            Error = TEXT("Use owner position requires a valid selected instigator.");
            return false;
        }
        const FVector InstigatorPosition = Request.Instigator->GetActorLocation();
        Position[0] = InstigatorPosition.X;
        Position[1] = InstigatorPosition.Y;
        Position[2] = InstigatorPosition.Z;
        Request.Transform.SetLocation(InstigatorPosition);
    }
    else
        Request.Transform.SetLocation(FVector(Position[0], Position[1], Position[2]));
    return true;
}

void FGASC_AoEDebugPanel::DrawDebugPanel(bool &Open)
{
    UWorld *CurrentWorld = ResolveCurrentWorld();
    if (!IsValid(CurrentWorld) || CurrentWorld->bIsTearingDown || CurrentWorld->IsBeingCleanedUp())
        return;
    auto *Subsystem = CurrentWorld->GetSubsystem<UGASC_AoESubsystem>();
    if (!IsValid(Subsystem) || !Subsystem->IsInitialized() || !ImGui::GetCurrentContext())
        return;
    BindHitEventSource(Subsystem);
    if (!ImGui::Begin("AoE System", &Open))
    {
        ImGui::End();
        return;
    }
    TArray<FAssetData> Assets;
    FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry")
        .Get()
        .GetAssetsByClass(UGASC_AoEDefinition::StaticClass()->GetClassPathName(), Assets, true);
    Assets.Sort([](const auto &LeftAsset, const auto &RightAsset) {
        return LeftAsset.AssetName.LexicalLess(RightAsset.AssetName);
    });
    DefinitionIndex = FMath::Clamp(DefinitionIndex, 0, FMath::Max(0, Assets.Num() - 1));
    if (ImGui::BeginCombo("Definition", Assets.IsValidIndex(DefinitionIndex)
                                            ? TCHAR_TO_UTF8(*Assets[DefinitionIndex].AssetName.ToString())
                                            : "No AoE definitions"))
    {
        for (int32 AssetIndex = 0; AssetIndex < Assets.Num(); ++AssetIndex)
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Assets[AssetIndex].AssetName.ToString()),
                                  AssetIndex == DefinitionIndex))
                DefinitionIndex = AssetIndex;
        ImGui::EndCombo();
    }
    GASC_AoEAssetWidgets::DrawBrowseButton(Assets.IsValidIndex(DefinitionIndex) ? Assets[DefinitionIndex].GetSoftObjectPath() : FSoftObjectPath());
    TArray<APawn *> Pawns;
    for (TActorIterator<APawn> It(CurrentWorld); It; ++It)
        Pawns.Add(*It);
    OwnerIndex = FMath::Clamp(OwnerIndex, 0, FMath::Max(0, Pawns.Num() - 1));
    APawn *Owner = Pawns.IsValidIndex(OwnerIndex) ? Pawns[OwnerIndex] : nullptr;
    if (ImGui::BeginCombo("Owner / instigator", Owner ? TCHAR_TO_UTF8(*Owner->GetName()) : "None"))
    {
        for (int32 PawnIndex = 0; PawnIndex < Pawns.Num(); ++PawnIndex)
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Pawns[PawnIndex]->GetName()), PawnIndex == OwnerIndex))
                OwnerIndex = PawnIndex;
        ImGui::EndCombo();
    }
    Owner = Pawns.IsValidIndex(OwnerIndex) ? Pawns[OwnerIndex] : nullptr;
    SyncOwnerPosition(Owner);
    if (ImGui::BeginCombo("Movement target", Pawns.IsValidIndex(TargetIndex)
                                                 ? TCHAR_TO_UTF8(*Pawns[TargetIndex]->GetName())
                                                 : "Use target preset"))
    {
        if (ImGui::Selectable("Use target preset", TargetIndex < 0))
            TargetIndex = -1;
        for (int32 PawnIndex = 0; PawnIndex < Pawns.Num(); ++PawnIndex)
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Pawns[PawnIndex]->GetName()), TargetIndex == PawnIndex))
                TargetIndex = PawnIndex;
        ImGui::EndCombo();
    }
    ImGui::Checkbox("Use owner position", &bUseOwnerPosition);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Use the selected instigator location at validation/spawn time. Disable to enter a fixed world position.");
    ImGui::BeginDisabled(bUseOwnerPosition);
    ImGui::InputFloat3("World position", Position);
    ImGui::EndDisabled();
    ImGui::InputFloat("Evaluation level", &Level);

    auto Request = [&]() {
        FAoESpawnRequest SpawnRequest;
        SpawnRequest.Definition = Assets.IsValidIndex(DefinitionIndex)
                                      ? Cast<UGASC_AoEDefinition>(Assets[DefinitionIndex].GetAsset())
                                      : nullptr;
        SpawnRequest.Owner = SpawnRequest.Instigator = Owner;
        SpawnRequest.Transform.SetLocation(FVector(Position[0], Position[1], Position[2]));
        SpawnRequest.EvaluationLevel = Level;
        SpawnRequest.bSustained = true;
        SpawnRequest.Overrides = SpawnOverrides;
        SpawnRequest.ExplicitTarget = Pawns.IsValidIndex(TargetIndex) ? Pawns[TargetIndex] : nullptr;
        return SpawnRequest;
    };
    if (ImGui::Button("Construct AoE / Draft Builder..."))
    {
        bDraftBuilderOpen = true;
        bFocusDraftBuilder = true;
    }
    if (ImGui::Button("Spawn"))
    {
        auto SpawnRequest = Request();
        if (ResolveSpawnPosition(SpawnRequest))
        {
            auto *Instance = Subsystem->Spawn(SpawnRequest);
            Selected = Instance->Handle.Id;
            Error = Instance->LastError;
            HistoryIndex = -1;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Preview telegraph"))
    {
        FAoEHandle PreviewHandle;
        PreviewHandle.Id = Preview;
        Subsystem->StopPreview(PreviewHandle);
        auto PreviewRequest = Request();
        if (ResolveSpawnPosition(PreviewRequest))
            Preview = Subsystem->PreviewTelegraph(PreviewRequest).Id;
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop preview"))
    {
        FAoEHandle PreviewHandle;
        PreviewHandle.Id = Preview;
        Subsystem->StopPreview(PreviewHandle);
    }
    ImGui::Checkbox("World shapes", &Subsystem->bDrawShapes);
    ImGui::SliderFloat("Minimum debug draw lifetime (seconds)", &Subsystem->MinimumDebugDrawLifetime, 0.f, 30.f, "%.2f");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Keeps instant and short-lived AoE shapes visible for the remaining minimum duration after ending. Does not extend gameplay. 0 disables retention.");
    ImGui::Checkbox("World event text", &Subsystem->bWorldEventText);
    ImGui::SameLine();
    ImGui::Checkbox("Live event feed", &Subsystem->bShowEventFeed);
    ImGui::SliderFloat("Event text seconds", &Subsystem->EventTextSeconds, .1f, 30.f, "%.1f");
    const char *EventNames[] = {"All", "Telegraph", "Activation", "Pulse", "Ended", "OwnershipChanged", "Enter", "Exit"};
    int32 EventSelection = Subsystem->EventTextFilter + 1;
    if (ImGui::Combo("Event text filter", &EventSelection, EventNames, UE_ARRAY_COUNT(EventNames)))
        Subsystem->EventTextFilter = EventSelection - 1;
    if (ImGui::Button("Clear event text"))
        Subsystem->DebugEventTexts.Reset();
    ImGui::Checkbox("Target hit squares", &Subsystem->bDrawHitSquares);
    ImGui::SliderFloat("Hit square seconds", &Subsystem->HitSquareSeconds, .1f, 30.f, "%.1f");
    ImGui::SliderFloat("Hit square size (cm)", &Subsystem->HitSquareSize, 1.f, 100.f, "%.0f");
    if (Subsystem->bShowEventFeed && ImGui::BeginTabBar("AoELiveEventTabs"))
    {
        for (bool bHitTab : {false, true})
        {
            if (!ImGui::BeginTabItem(bHitTab ? "Hit Events" : "Live AoE Events")) continue;
            if (bHitTab)
            {
                ImGui::TextWrapped("White: no resource submission. Red: damage and/or healing submitted. Submission does not guarantee a health change.");
                if (ImGui::InputInt("Hit event capacity", &HitEventCapacity))
                {
                    HitEventCapacity = FMath::Clamp(HitEventCapacity, 1, 10000);
                    if (HitEventHistory.Num() > HitEventCapacity) HitEventHistory.RemoveAt(0, HitEventHistory.Num() - HitEventCapacity);
                }
                ImGui::Text("Retained: %d / %d (no expiry)", HitEventHistory.Num(), HitEventCapacity);
                if (ImGui::Button("Clear hit events")) HitEventHistory.Reset();
            }
            ImGui::BeginChild(bHitTab ? "AoEHitEvents" : "AoELiveEvents", ImVec2(0, 150), true);
            const double CurrentTime = FPlatformTime::Seconds();
            const auto& EventEntries = bHitTab ? HitEventHistory : Subsystem->DebugEventTexts;
            for (int32 EventIndex = EventEntries.Num() - 1; EventIndex >= 0; --EventIndex)
            {
                const auto& Entry = EventEntries[EventIndex];
                if ((!bHitTab && CurrentTime - Entry.CreatedAt > Subsystem->EventTextSeconds) ||
                    (Subsystem->EventTextFilter >= 0 && Subsystem->EventTextFilter != int32(Entry.Trigger))) continue;
                const FLinearColor Color(Entry.Color);
                ImGui::TextColored(ImVec4(Color.R, Color.G, Color.B, 1), "%.1fs  %s",
                    CurrentTime - Entry.CreatedAt, TCHAR_TO_UTF8(*Entry.Text));
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::SameLine();
    ImGui::Checkbox("Record", &Subsystem->bRecordHistory);
    ImGui::SameLine();
    bFreezeHistory = Subsystem->IsHistoryFrozen();
    if (ImGui::Checkbox("Freeze history", &bFreezeHistory))
        Subsystem->SetHistoryFrozen(bFreezeHistory);
    ImGui::SameLine();
    if (ImGui::Button("Clear history"))
    {
        Subsystem->ClearHistory();
        HistoryIndex = -1;
    }
    ImGui::InputFloat("AoE CPU budget ms (tune by profiling)", &Subsystem->CPUBudgetMs);
    Subsystem->CPUBudgetMs = FMath::Max(.01f, Subsystem->CPUBudgetMs);
    float Ratio = Subsystem->FrameCPUTimeMs / Subsystem->CPUBudgetMs;
    ImGui::TextColored(Ratio > 1     ? ImVec4(1, .2, .2, 1)
                       : Ratio >= .8 ? ImVec4(1, .8, .1, 1)
                                     : ImVec4(.2, 1, .3, 1),
                       "AoE CPU %.3f ms / %.2f ms | 60 FPS frame budget: 16.67 ms", Subsystem->FrameCPUTimeMs,
                       Subsystem->CPUBudgetMs);
    ImGui::Text("Shared scheduler / feedback CPU: %.3f ms", Subsystem->SharedCPUTimeMs);
    ImGui::TextDisabled("AoE CPU excludes debug drawing and ImGui; CPU submission only, not GPU/async worker cost.");
    if (ImGui::CollapsingHeader("Performance threshold history"))
    {
        if (ImGui::Button("Clear performance history"))
        {
            Subsystem->PerformanceOverruns.Reset();
            Subsystem->DroppedPerformancePresets = 0;
        }
        ImGui::TextWrapped("Session records survive target-history expiry. Costs combine all instances of each preset "
                           "per frame. Contributors to a shared over-budget frame are distinguished from presets "
                           "exceeding the budget themselves.");
        ImGui::Text("Presets: %d / 256 | omitted samples at capacity: %d", Subsystem->PerformanceOverruns.Num(),
                    Subsystem->DroppedPerformancePresets);
        const char *StageNames[] = {"Lifecycle / movement / setup",
                                    "Queries / selection / arbitration",
                                    "Gameplay payloads",
                                    "Event callbacks",
                                    "Presentation CPU",
                                    "Scheduling"};
        for (const auto &Record : Subsystem->PerformanceOverruns)
        {
            ImGui::PushID(TCHAR_TO_UTF8(*Record.Preset));
            const FString DisplayName =
                Record.Preset == TEXT("custom") ? Record.Preset : FPaths::GetBaseFilename(Record.Preset);
            if (ImGui::TreeNode("record", "%s | peak %.3f ms | %llu over-budget frames", TCHAR_TO_UTF8(*DisplayName),
                                Record.Peak.TotalMs, Record.OverBudgetFrames))
            {
                ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Record.Preset));
                ImGui::Text("Exceeded alone: %llu frames | combined CPU at peak %.3f ms | budget %.3f ms",
                            Record.IndividuallyOverBudgetFrames, Record.CombinedMsAtPeak, Record.BudgetAtPeak);
                int32 DominantStage = 0;
                for (int32 StageIndex = 1; StageIndex < static_cast<int32>(EAoECPUStage::Count); ++StageIndex)
                    if (Record.Peak.Stages[StageIndex] > Record.Peak.Stages[DominantStage])
                        DominantStage = StageIndex;
                ImGui::Text("Largest measured cost at peak: %s", StageNames[DominantStage]);
                for (int32 StageIndex = 0; StageIndex < static_cast<int32>(EAoECPUStage::Count); ++StageIndex)
                    ImGui::Text("%s: %.3f ms", StageNames[StageIndex], Record.Peak.Stages[StageIndex]);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::Checkbox("Scope by selected instigator", &bScopeOwner);
    TSet<FGuid> Scoped;
    for (const auto &HistoryEntry : Subsystem->History)
        if (HistoryEntry.Context.Instigator == Owner || HistoryEntry.Spawn.Instigator == Owner)
            Scoped.Add(HistoryEntry.Handle.Id);
    if (ImGui::BeginChild("AoEs", ImVec2(0, 150), true))
        for (auto Handle : Subsystem->Query())
            if (auto *Instance = Subsystem->Find(Handle);
                Instance &&
                (!bScopeOwner || Scoped.Contains(Handle.Id) || Instance->GetSnapshot().Context.Instigator == Owner))
            {
                auto Snapshot = Instance->GetSnapshot();
                FString Label =
                    Handle.Id.ToString(EGuidFormats::Short) + TEXT(" | ") + UEnum::GetValueAsString(Instance->State);
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Label), Handle.Id == Selected))
                {
                    Selected = Handle.Id;
                    HistoryIndex = -1;
                }
            }
    ImGui::EndChild();
    FAoEHandle Handle;
    Handle.Id = Selected;
    auto *Instance = Subsystem->Find(Handle);
    if (Instance)
    {
        auto Snapshot = Instance->GetSnapshot();
        if (ImGui::Button(Snapshot.bPaused ? "Resume" : "Pause"))
            Instance->SetPaused(!Snapshot.bPaused);
        ImGui::SameLine();
        if (ImGui::Button("Step pulse"))
            Instance->ManualPulse();
        ImGui::SameLine();
        if (ImGui::Button("Force activate"))
            Instance->ForceActivate();
        ImGui::SameLine();
        if (ImGui::Button("Force cancel"))
            Instance->End(EAoEEndReason::Cancelled, true);
        ImGui::InputFloat("Transfer seconds", &TransferSeconds);
        if (ImGui::Button("Transfer to selected owner"))
            Instance->Transfer(Owner, Owner, TransferSeconds);
        ImGui::SameLine();
        if (ImGui::Button("Release sustain"))
            Instance->ReleaseSustain();
        if (ImGui::Button("Respawn current definition"))
        {
            auto SpawnRequest = Snapshot.Spawn;
            SpawnRequest.Owner = SpawnRequest.Instigator = Owner;
            SpawnRequest.Overrides.Reset();
            Selected = Subsystem->Spawn(SpawnRequest)->Handle.Id;
        }
    }
    if (!Subsystem->History.IsEmpty())
    {
        // History can shrink as entries expire; never retain an out-of-range selection.
        if (HistoryIndex >= 0)
            HistoryIndex = FMath::Min(HistoryIndex, Subsystem->History.Num() - 1);
        int32 Index = FMath::Max(HistoryIndex, 0);
        if (ImGui::SliderInt("Timeline event", &Index, 0, Subsystem->History.Num() - 1, "%d",
                             ImGuiSliderFlags_AlwaysClamp) &&
            Subsystem->History.IsValidIndex(Index))
        {
            HistoryIndex = Index;
            Selected = Subsystem->History[Index].Handle.Id;
        }
        if (HistoryIndex >= 0 && Subsystem->History.IsValidIndex(HistoryIndex) &&
            ImGui::Button("Respawn historical definition (current settings)"))
        {
            auto SpawnRequest = Subsystem->History[HistoryIndex].Spawn;
            SpawnRequest.Owner = SpawnRequest.Instigator = Owner;
            SpawnRequest.Overrides.Reset();
            Selected = Subsystem->Spawn(SpawnRequest)->Handle.Id;
            HistoryIndex = -1;
        }
    }
    else
        HistoryIndex = -1;
    if (ImGui::CollapsingHeader("Groups"))
        for (auto Id : Subsystem->QueryGroups())
        {
            const auto GroupSnapshot = Subsystem->GetGroupSnapshot(Id);
            ImGui::PushID(TCHAR_TO_UTF8(*Id.ToString()));
            ImGui::Text("%s | spawning complete %d | ended %d", TCHAR_TO_UTF8(*Id.ToString(EGuidFormats::Short)),
                        GroupSnapshot.bSpawningComplete, GroupSnapshot.bEnded);
            if (ImGui::Button("Cancel group"))
                Subsystem->CancelGroup(Id);
            for (int32 HistoryEntryIndex = 0; HistoryEntryIndex < GroupSnapshot.Outcomes.Num(); ++HistoryEntryIndex)
                ImGui::BulletText("%d: %s", HistoryEntryIndex,
                                  TCHAR_TO_UTF8(*GroupSnapshot.Outcomes[HistoryEntryIndex]));
            ImGui::PopID();
        }
    ImGui::Combo("Fragment view", &FragmentView,
                 "Current runtime\0Resolved at spawn\0Current definition\0Historical\0");
    FAoESnapshot View;
    if (HistoryIndex >= 0 && Subsystem->History.IsValidIndex(HistoryIndex))
        View = Subsystem->History[HistoryIndex];
    else if (Instance)
        View = Instance->GetSnapshot();
    if (Instance && FragmentView == 1)
        View.Fragments = Instance->GetSpawnFragments();
    if (FragmentView == 2)
    {
        auto SpawnRequest = Request();
        if (SpawnRequest.Definition)
            SpawnRequest.Definition->Resolve(View.Fragments, Error);
    }
    ImGui::Checkbox("Historical world overlay", &bHistoricalWorld);
    if (bHistoricalWorld && HistoryIndex >= 0)
        UGASC_AoESubsystem::DrawSnapshot(CurrentWorld, View, FColor::Purple);
    ImGui::Text("Age %.2f | revision %d | CPU %.3f ms | targets %d", View.Age, View.Revision, View.CPUTimeMs,
                View.Context.Targets.Num());
    if (ImGui::CollapsingHeader("Motion tracks"))
    {
        ImGui::Text("Lifecycle phase: %s", TCHAR_TO_UTF8(*StaticEnum<EAoEState>()->GetNameStringByValue(int64(View.State))));
        ImGui::TextWrapped("Gameplay transform: %s", TCHAR_TO_UTF8(*View.Transform.ToHumanReadableString()));
        const auto DrawTrack = [](const char *Label, const FAoEMotionSnapshot &Track) {
            if (!Track.bStarted) { ImGui::Text("%s: not started", Label); return; }
            ImGui::Text("%s | %s | %s | %.3f / %.3f s | normalized %.3f", Label,
                TCHAR_TO_UTF8(*StaticEnum<EAoEMotionTrigger>()->GetNameStringByValue(int64(Track.Trigger))),
                Track.bRunning ? "Running" : "Held", Track.Elapsed, Track.Duration, Track.NormalizedTime);
            ImGui::TextWrapped("Baseline: %s", TCHAR_TO_UTF8(*Track.Baseline.ToHumanReadableString()));
        };
        DrawTrack("Translation", View.TranslationMotion);
        DrawTrack("Scaling", View.ScalingMotion);
        DrawTrack("Ending translation (presentation)", View.EndingTranslationMotion);
        DrawTrack("Ending scaling (presentation)", View.EndingScalingMotion);
    }
    if (ImGui::CollapsingHeader("Captured magnitudes"))
        for (const auto &Amount : View.CapturedAmounts)
            ImGui::BulletText("%s: %.3f per weight | accounted %.3f", TCHAR_TO_UTF8(*Amount.Key), Amount.Value,
                              View.AccountedAmounts.FindRef(Amount.Key));
    if (ImGui::CollapsingHeader("Fragments", ImGuiTreeNodeFlags_DefaultOpen))
        for (int32 FragmentEntryIndex = 0; FragmentEntryIndex < View.Fragments.Num(); ++FragmentEntryIndex)
        {
            const auto &FragmentEntry = View.Fragments[FragmentEntryIndex];
            if (!FragmentEntry.Data.IsValid())
                continue;
            FString Text;
            FragmentEntry.Data.GetScriptStruct()->ExportText(Text, FragmentEntry.Data.GetMemory(), nullptr, nullptr,
                                                             PPF_None, nullptr);
            ImGui::PushID(FragmentEntryIndex);
            if (ImGui::TreeNode(TCHAR_TO_UTF8(*FragmentEntry.Id.ToString())))
            {
                ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Text));
                if (ImGui::Button("Edit copy"))
                {
                    FragmentIndex = FragmentEntryIndex;
                    FragmentEditDraft.Reset(NewObject<UGASC_AoEDefinition>());
                    FragmentEditDraft->Fragments = {FragmentEntry};
                    FragmentEditBuffers.Reset();
                    FragmentEditLoads.Reset();
                    FragmentEditSoftLoads.Reset();
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    if (FragmentEditDraft.IsValid() && !FragmentEditDraft->Fragments.IsEmpty())
    {
        auto EditSpawnSettings = View.Spawn;
        EditSpawnSettings.Owner = View.Context.Owner;
        EditSpawnSettings.Instigator = View.Context.Instigator;
        DrawFragmentEditor(EditSpawnSettings);
        const auto &EditedFragment = FragmentEditDraft->Fragments[0];
        if (ImGui::Button("Use edited fragment as next spawn override"))
        {
            SpawnOverrides.RemoveAll([&](const auto &Existing) { return Existing.Id == EditedFragment.Id; });
            SpawnOverrides.Add(EditedFragment);
        }
        if (Instance && ImGui::Button("Validate and apply edited fragment"))
            Instance->ApplyEdits({EditedFragment}, Error);
    }
    if (ImGui::Button("Clear spawn overrides")) SpawnOverrides.Reset();
    if (ImGui::CollapsingHeader("Selected targets / outcomes"))
        for (const auto &TargetRecord : View.Context.Targets)
            ImGui::BulletText("%s | damage submitted %d | healing submitted %d | hit %s",
                              TCHAR_TO_UTF8(*GetNameSafe(TargetRecord.Target)), TargetRecord.bDamageSubmitted,
                              TargetRecord.bHealingSubmitted,
                              TCHAR_TO_UTF8(*UEnum::GetValueAsString(TargetRecord.HitSource)));
    if (ImGui::CollapsingHeader("Payload diagnostics"))
        for (const auto &TargetRecord : View.Context.Targets)
            if (!TargetRecord.PayloadNotes.IsEmpty())
                ImGui::BulletText("%s: %s", TCHAR_TO_UTF8(*GetNameSafe(TargetRecord.Target)),
                                  TCHAR_TO_UTF8(*TargetRecord.PayloadNotes));
    if (ImGui::CollapsingHeader("Rejection diagnostics"))
        for (const auto &TargetRecord : View.Diagnostics)
            ImGui::BulletText("%s : %s", TCHAR_TO_UTF8(*GetNameSafe(TargetRecord.Target)),
                              TCHAR_TO_UTF8(*TargetRecord.Reason));
    if (!Error.IsEmpty())
        ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Error));
    ImGui::End();
}
void FGASC_AoEDebugPanel::DrawAuxiliaryPanels()
{
    UWorld *CurrentWorld = ResolveCurrentWorld();
    if (!bDraftBuilderOpen || !IsValid(CurrentWorld) || CurrentWorld->bIsTearingDown ||
        CurrentWorld->IsBeingCleanedUp() || !ImGui::GetCurrentContext())
        return;
    auto *Subsystem = CurrentWorld->GetSubsystem<UGASC_AoESubsystem>();
    if (!IsValid(Subsystem) || !Subsystem->IsInitialized())
        return;
    ImGui::SetNextWindowSize(ImVec2(760, 700), ImGuiCond_FirstUseEver);
    if (bFocusDraftBuilder)
    {
        ImGui::SetNextWindowFocus();
        bFocusDraftBuilder = false;
    }
    if (ImGui::Begin("Construct AoE / Draft Builder", &bDraftBuilderOpen))
    {
        TArray<FAssetData> Assets;
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry")
            .Get()
            .GetAssetsByClass(UGASC_AoEDefinition::StaticClass()->GetClassPathName(), Assets, true);
        Assets.Sort([](const auto &LeftAsset, const auto &RightAsset) {
            return LeftAsset.AssetName.LexicalLess(RightAsset.AssetName);
        });
        DefinitionIndex = FMath::Clamp(DefinitionIndex, 0, FMath::Max(0, Assets.Num() - 1));
        if (ImGui::BeginCombo("Definition", Assets.IsValidIndex(DefinitionIndex)
                                                ? TCHAR_TO_UTF8(*Assets[DefinitionIndex].AssetName.ToString())
                                                : "No AoE definitions"))
        {
            for (int32 AssetIndex = 0; AssetIndex < Assets.Num(); ++AssetIndex)
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Assets[AssetIndex].AssetName.ToString()),
                                      AssetIndex == DefinitionIndex))
                    DefinitionIndex = AssetIndex;
            ImGui::EndCombo();
        }
        GASC_AoEAssetWidgets::DrawBrowseButton(Assets.IsValidIndex(DefinitionIndex) ? Assets[DefinitionIndex].GetSoftObjectPath() : FSoftObjectPath());
        TArray<APawn *> Pawns;
        for (TActorIterator<APawn> It(CurrentWorld); It; ++It)
            Pawns.Add(*It);
        OwnerIndex = FMath::Clamp(OwnerIndex, 0, FMath::Max(0, Pawns.Num() - 1));
        APawn *Owner = Pawns.IsValidIndex(OwnerIndex) ? Pawns[OwnerIndex] : nullptr;
        if (ImGui::BeginCombo("Owner / instigator", Owner ? TCHAR_TO_UTF8(*Owner->GetName()) : "None"))
        {
            for (int32 PawnIndex = 0; PawnIndex < Pawns.Num(); ++PawnIndex)
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Pawns[PawnIndex]->GetName()), PawnIndex == OwnerIndex))
                    OwnerIndex = PawnIndex;
            ImGui::EndCombo();
        }
        Owner = Pawns.IsValidIndex(OwnerIndex) ? Pawns[OwnerIndex] : nullptr;
        SyncOwnerPosition(Owner);
        if (ImGui::BeginCombo("Movement target", Pawns.IsValidIndex(TargetIndex)
                                                     ? TCHAR_TO_UTF8(*Pawns[TargetIndex]->GetName())
                                                     : "Use target preset"))
        {
            if (ImGui::Selectable("Use target preset", TargetIndex < 0))
                TargetIndex = -1;
            for (int32 PawnIndex = 0; PawnIndex < Pawns.Num(); ++PawnIndex)
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Pawns[PawnIndex]->GetName()), TargetIndex == PawnIndex))
                    TargetIndex = PawnIndex;
            ImGui::EndCombo();
        }
        ImGui::Checkbox("Use owner position", &bUseOwnerPosition);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Use the selected instigator location at validation/spawn time. Disable to enter a fixed world position.");
        ImGui::BeginDisabled(bUseOwnerPosition);
        ImGui::InputFloat3("World position", Position);
        ImGui::EndDisabled();
        ImGui::InputFloat("Evaluation level", &Level);

        auto Request = [&]() {
            FAoESpawnRequest SpawnRequest;
            SpawnRequest.Definition = Assets.IsValidIndex(DefinitionIndex)
                                          ? Cast<UGASC_AoEDefinition>(Assets[DefinitionIndex].GetAsset())
                                          : nullptr;
            SpawnRequest.Owner = SpawnRequest.Instigator = Owner;
            SpawnRequest.Transform.SetLocation(FVector(Position[0], Position[1], Position[2]));
            SpawnRequest.EvaluationLevel = Level;
            SpawnRequest.bSustained = true;
            SpawnRequest.Overrides = SpawnOverrides;
            SpawnRequest.ExplicitTarget = Pawns.IsValidIndex(TargetIndex) ? Pawns[TargetIndex] : nullptr;
            return SpawnRequest;
        };

        ImGui::Separator();
        DrawDraftBuilder(nullptr, Request());
        if (!Error.IsEmpty())
            ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Error));
    }
    ImGui::End();
    // The editor save dialog can run a nested Slate loop, so open it after closing this ImGui window.
    if (bSaveDraftRequested)
    {
        bSaveDraftRequested = false;
        GASC_AoEDebugAuthoring::PromptSave(Draft.Get(), Error);
    }
}

#else
void FGASC_AoEDebugPanel::DrawDebugPanel(bool &)
{
}
void FGASC_AoEDebugPanel::DrawAuxiliaryPanels()
{
}
#endif
