#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "imgui.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCViewportDockingTest, "DeckKnight.Debugging.ImGui.ViewportDocking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCViewportDockingTest::RunTest(const FString&)
{
    ImGuiContext* PreviousContext = ImGui::GetCurrentContext();
    ImGuiContext* TestContext = ImGui::CreateContext();
    ON_SCOPE_EXIT { ImGui::DestroyContext(TestContext); ImGui::SetCurrentContext(PreviousContext); };
    ImGui::SetCurrentContext(TestContext);
    ImGuiIO& InputOutput = ImGui::GetIO();
    InputOutput.IniFilename = nullptr;
    InputOutput.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    InputOutput.DisplaySize = ImVec2(1280, 720);
    InputOutput.DeltaTime = 1.f / 60.f;
    unsigned char* FontPixels = nullptr;
    int FontWidth = 0, FontHeight = 0;
    InputOutput.Fonts->GetTexDataAsRGBA32(&FontPixels, &FontWidth, &FontHeight);
    for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
    {
        if (FrameIndex == 2) InputOutput.DisplaySize = ImVec2(1920, 1080);
        ImGui::NewFrame();
        ImGui::DockSpaceOverViewport(0x444B444B, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
        ImGui::SetNextWindowDockID(0x444B444B, ImGuiCond_Always);
        ImGui::Begin("Docking regression window");
        TestTrue(TEXT("Ordinary panel docks in viewport"), ImGui::IsWindowDocked());
        ImGui::TextUnformatted("Docked content");
        ImGui::End();
        ImGui::Render();
    }
    const FString Settings = UTF8_TO_TCHAR(ImGui::SaveIniSettingsToMemory());
    TestTrue(TEXT("Dock layout included in existing ini persistence"), Settings.Contains(TEXT("[Docking][Data]")));
    TestFalse(TEXT("External platform windows remain disabled"), (InputOutput.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0);
    return true;
}
#endif
