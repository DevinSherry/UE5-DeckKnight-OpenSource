#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"
#include "imgui.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#endif

namespace GASC_AoEAssetWidgets
{
/** Uses the caller's ImGui ID scope. Browsing never changes the selected value or loads its assets. */
inline void DrawBrowseButton(const FSoftObjectPath &AssetPath)
{
    bool bCanBrowse = false;
#if WITH_EDITOR
    bCanBrowse = !AssetPath.IsNull() && !AssetPath.GetLongPackageName().StartsWith(TEXT("/Script/"));
#endif
    ImGui::SameLine();
    ImGui::BeginDisabled(!bCanBrowse);
    const float ButtonSize = ImGui::GetFrameHeight();
    [[maybe_unused]] const bool bPressed = ImGui::Button("##BrowseAsset", ImVec2(ButtonSize, ButtonSize));
    // Draw the icon ourselves so it also works with ImGui fonts that have no icon glyphs.
    const ImVec2 ButtonOrigin = ImGui::GetItemRectMin();
    const ImU32 IconColor = ImGui::GetColorU32(ImGuiCol_Text);
    auto *DrawList = ImGui::GetWindowDrawList();
    DrawList->AddCircle(ImVec2(ButtonOrigin.x + ButtonSize * .42f, ButtonOrigin.y + ButtonSize * .42f),
                        ButtonSize * .21f, IconColor, 16, 1.5f);
    DrawList->AddLine(ImVec2(ButtonOrigin.x + ButtonSize * .57f, ButtonOrigin.y + ButtonSize * .57f),
                      ImVec2(ButtonOrigin.x + ButtonSize * .78f, ButtonOrigin.y + ButtonSize * .78f), IconColor, 2.f);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(bCanBrowse ? "Find selected asset in the Content Browser" :
#if WITH_EDITOR
                          "Select a content asset to browse. Native C++ classes have no content asset."
#else
                          "Content Browser is available in Unreal Editor only."
#endif
        );
#if WITH_EDITOR
    if (bPressed)
    {
        auto &Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
        FAssetData Asset = Registry.GetAssetByObjectPath(AssetPath);
        // Soft class selectors store the generated class (BP_Name_C), but the browser lists BP_Name.
        // Resolve only on click; no registry scans or synchronous asset loads are needed each frame.
        if (!Asset.IsValid() && AssetPath.GetAssetName().EndsWith(TEXT("_C")))
        {
            const FString BlueprintName = AssetPath.GetAssetName().LeftChop(2);
            Asset = Registry.GetAssetByObjectPath(FSoftObjectPath(AssetPath.GetLongPackageName() + TEXT(".") + BlueprintName));
        }
        if (Asset.IsValid())
            FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get()
                .SyncBrowserToAssets(TArray<FAssetData>{Asset});
        else
            ImGui::OpenPopup("BrowseAssetUnavailable");
    }
    if (ImGui::BeginPopup("BrowseAssetUnavailable"))
    {
        ImGui::TextUnformatted("This asset is no longer available in the Asset Registry. Refresh the selector.");
        ImGui::EndPopup();
    }
#endif
}
}
