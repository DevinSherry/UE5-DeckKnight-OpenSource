#include "Game/Systems/Debugging/Panels/FGASC_TimeDilationDebugPanel.h"
#if !UE_BUILD_SHIPPING
#include "imgui.h"
#include "Engine/World.h"
#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilation_Subsystem.h"

namespace
{
    void DrawGraph(const FGASC_TimeDilation_DebugEntry& Entry, float Width, float Height)
    {
        const ImVec2 Origin = ImGui::GetCursorScreenPos();
        const ImVec2 Size(FMath::Max(40.0f, Width), Height);
        ImGui::Dummy(Size);
        ImDrawList* Draw = ImGui::GetWindowDrawList();
        const ImVec2 End(Origin.x + Size.x, Origin.y + Size.y);
        Draw->AddRectFilled(Origin, End, IM_COL32(18, 18, 22, 255));
        Draw->AddRect(Origin, End, IM_COL32(80, 80, 90, 255));
        float Peak = FMath::Max(1.0f, Entry.Applied);
        for (float Value : Entry.Samples) { Peak = FMath::Max(Peak, Value); }
        const auto Y = [&](float Value) { return End.y - 5.0f - (Value / Peak) * (Size.y - 20.0f); };
        for (int32 Index = 1; Index < Entry.Samples.Num(); ++Index)
        {
            Draw->AddLine(ImVec2(Origin.x + Size.x * (Index - 1) / (Entry.Samples.Num() - 1), Y(Entry.Samples[Index - 1])),
                ImVec2(Origin.x + Size.x * Index / (Entry.Samples.Num() - 1), Y(Entry.Samples[Index])), IM_COL32(90, 255, 90, 255), 1.5f);
        }
        // Blue is the currently applied winner; green is this request's evaluated profile.
        Draw->AddLine(ImVec2(Origin.x, Y(Entry.Applied)), ImVec2(End.x, Y(Entry.Applied)), IM_COL32(100, 140, 255, 180));
        const float Alpha = Entry.Duration > 0.0f ? FMath::Clamp(Entry.Elapsed / Entry.Duration, 0.0f, 1.0f) : 0.0f;
        const float X = Origin.x + Size.x * Alpha;
        Draw->AddLine(ImVec2(X, Origin.y), ImVec2(X, End.y), IM_COL32(255, 255, 255, 200));
        Draw->AddCircleFilled(ImVec2(X, Y(Entry.Evaluated)), 3.0f, IM_COL32(90, 255, 90, 255));
        const FString Label = FString::Printf(TEXT("scale 0..%.2f | %.2fs"), Peak, Entry.Duration > 0.0f ? Entry.Duration : Entry.Elapsed);
        Draw->AddText(ImVec2(Origin.x + 6, Origin.y + 3), IM_COL32(150, 150, 160, 255), TCHAR_TO_UTF8(*Label));
    }
}

void FGASC_TimeDilationDebugPanel::DrawDebugPanel(bool& bOpen)
{
    ImGui::SetNextWindowSizeConstraints(ImVec2(MinimumCardWidth + 32.0f, GraphHeight + 340.0f), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::SetNextWindowSize(ImVec2(800.0f, 620.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Time Dilation", &bOpen)) { ImGui::End(); return; }
    ImGui::SliderFloat("Min Card Width", &MinimumCardWidth, 260.0f, 600.0f);
    ImGui::SliderFloat("Graph Height", &GraphHeight, 60.0f, 240.0f);
    ImGui::TextColored(ImVec4(0.35f, 1.0f, 0.35f, 1.0f), "Green: request profile + current sample");
    ImGui::TextColored(ImVec4(0.4f, 0.55f, 1.0f, 1.0f), "Blue: applied scale | White: playhead");
    ImGui::Separator();
    UWorld* World = GameInstance.IsValid() ? GameInstance->GetWorld() : nullptr;
    auto* Subsystem = World ? World->GetSubsystem<UGASC_TimeDilation_Subsystem>() : nullptr;
    if (!Subsystem) { ImGui::TextDisabled("No active game world."); ImGui::End(); return; }
    if (ImGui::BeginTabBar("DilationTypes"))
    {
        const char* Labels[] = {"Global", "Local", "Animation"};
        for (int32 TypeIndex = 0; TypeIndex < 3; ++TypeIndex)
        {
            if (!ImGui::BeginTabItem(Labels[TypeIndex])) { continue; }
            TArray<FGASC_TimeDilation_DebugEntry> Entries;
            Subsystem->GetDebugEntries(static_cast<EGASC_TimeDilation_Type>(TypeIndex), Entries);
            ImGui::Text("Request/target pairs: %d", Entries.Num());
            if (Entries.IsEmpty()) { ImGui::TextDisabled("No active requests of this type."); }
            const float Available = ImGui::GetContentRegionAvail().x;
            const int32 Columns = FMath::Max(1, FMath::FloorToInt(Available / MinimumCardWidth));
            const float Width = FMath::Max(120.0f, Available / Columns - 8.0f);
            for (int32 Index = 0; Index < Entries.Num(); ++Index)
            {
                const auto& Entry = Entries[Index];
                const FString ID = Entry.Handle.ToString() + Entry.TargetPath;
                ImGui::PushID(TCHAR_TO_UTF8(*ID));
                if (ImGui::BeginChild("DilationCard", ImVec2(Width, GraphHeight + 230.0f), ImGuiChildFlags_Borders))
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "Actor: %s", TCHAR_TO_UTF8(*Entry.TargetName));
                    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Entry.TargetPath)); }
                    ImGui::TextWrapped("From: %s", TCHAR_TO_UTF8(*Entry.Source));
                    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Entry.Callstack)); }
                    ImGui::Text("%s | Priority: %s", Entry.bWinning ? "APPLIED" : "SUPPRESSED", TCHAR_TO_UTF8(*Entry.Priority));
                    ImGui::Text("Profile: %s", TCHAR_TO_UTF8(*Entry.Profile));
                    if (Entry.Duration > 0.0f) { ImGui::Text("Time: %.3f / %.3f s", Entry.Elapsed, Entry.Duration); }
                    else { ImGui::Text("Time: %.3f s / indefinite", Entry.Elapsed); }
                    ImGui::Text("Evaluated: %.4f | Applied: %.4f", Entry.Evaluated, Entry.Applied);
                    ImGui::TextDisabled("Handle: %s", TCHAR_TO_UTF8(*Entry.Handle.ToString(EGuidFormats::Digits)));
                    DrawGraph(Entry, ImGui::GetContentRegionAvail().x, GraphHeight);
                }
                ImGui::EndChild();
                ImGui::PopID();
                if ((Index + 1) % Columns != 0 && Index + 1 < Entries.Num()) { ImGui::SameLine(); }
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}
#endif
