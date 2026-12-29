#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "Game/Systems/Debugging/Panels/FGASC_AoEDebugPanel.h"
#if !UE_BUILD_SHIPPING
#include "GASC_AoEAssetWidgets.h"
#include "Game/Systems/AoE/GASC_AoEDebugAuthoring.h"
#include "Game/Systems/AoE/GASC_AoEDraftPreparation.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "Misc/StringOutputDevice.h"
#include "Misc/PackageName.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/CameraShakeBase.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayEffect.h"
#include "GameplayTagsManager.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "imgui.h"
#include "HAL/IConsoleManager.h"
#include "Components/SplineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CurveTable.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"
#include "DataRegistrySubsystem.h"
#include "DataRegistry.h"
#include "ScalableFloat.h"
namespace
{
// Scoped by the panel draw below: pickers share residency without global ownership or callbacks into field memory.
TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> *ActiveDraftSoftLoads = nullptr;
UWorld *ActiveDraftWorld = nullptr;
const FAoESpawnRequest *ActiveDraftSpawn = nullptr;
FString DraftSignature(const UGASC_AoEDefinition *Definition, const FAoESpawnRequest &Settings)
{
    FString Signature;
    // Revalidate when common rendering configuration changes after shaders/PSOs were prepared.
    for (const TCHAR *Setting : {TEXT("r.MaterialQualityLevel"), TEXT("r.PSOPrecaching"),
                                 TEXT("r.Shadow.Virtual.Enable"), TEXT("r.ForwardShading"), TEXT("r.Nanite")})
        if (const IConsoleVariable *Variable = IConsoleManager::Get().FindConsoleVariable(Setting))
            Signature += FString(Setting) + TEXT("=") + Variable->GetString() + TEXT(";");
    for (const FAoEFragmentEntry &Entry : Definition->Fragments)
        FAoEFragmentEntry::StaticStruct()->ExportText(Signature, &Entry, nullptr, nullptr, PPF_None, nullptr);
    FAoESpawnRequest::StaticStruct()->ExportText(Signature, &Settings, nullptr, nullptr, PPF_None, nullptr);
    return Signature;
}
void RequestDraftSoftLoad(const FSoftObjectPath &Path)
{
    if (ActiveDraftSoftLoads && !Path.IsNull())
        ActiveDraftSoftLoads->Add(Path, UAssetManager::GetStreamableManager().RequestAsyncLoad(Path));
}
void DrawDraftAssetProgress(const FSoftObjectPath &Path)
{
    if (Path.IsNull()) return;
    const auto *Handle = ActiveDraftSoftLoads ? ActiveDraftSoftLoads->Find(Path) : nullptr;
    if (Handle && Handle->IsValid() && !(*Handle)->HasLoadCompleted())
        ImGui::ProgressBar((*Handle)->GetProgress(), ImVec2(-1, 0), "Loading asset...");
    else if (Path.ResolveObject())
        ImGui::ProgressBar(1.f, ImVec2(-1, 0), "Asset loaded");
    else if (Handle)
        ImGui::TextColored(ImVec4(1, .3f, .2f, 1), "Asset load failed. Select again or Validate draft to retry.");
    else
        ImGui::TextDisabled("Not loaded; Validate draft loads this asset.");
}
// Struct display metadata is stripped from packaged builds; retain readable runtime labels.
FString DraftStructLabel(const UStruct *Struct)
{
#if WITH_EDITOR
    return Struct->GetDisplayNameText().ToString();
#else
    return FName::NameToDisplayString(Struct->GetName(), false);
#endif
}

struct FDraftAssetOption
{
    FString Label;
    FSoftObjectPath Path;
};

// Registry metadata discovers compatible unloaded Blueprint classes without loading their assets.
TArray<FDraftAssetOption> FindDraftAssets(EAoEMediaKind Kind, UClass *RequiredClass, bool bClassReference)
{
    auto &Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
    const bool bClass =
        RequiredClass ? bClassReference : (Kind == EAoEMediaKind::Actor || Kind == EAoEMediaKind::CameraShake);
    FARFilter Filter;
    Filter.bRecursiveClasses = true;
    const TCHAR *ClassPath = TEXT("/Script/Niagara.NiagaraSystem");
    switch (Kind)
    {
    case EAoEMediaKind::StaticMesh:
        ClassPath = TEXT("/Script/Engine.StaticMesh");
        break;
    case EAoEMediaKind::SkeletalMesh:
        ClassPath = TEXT("/Script/Engine.SkeletalMesh");
        break;
    case EAoEMediaKind::Audio:
        ClassPath = TEXT("/Script/Engine.SoundBase");
        break;
    case EAoEMediaKind::Decal:
        ClassPath = TEXT("/Script/Engine.MaterialInterface");
        break;
    case EAoEMediaKind::ForceFeedback:
        ClassPath = TEXT("/Script/Engine.ForceFeedbackEffect");
        break;
    case EAoEMediaKind::Actor:
    case EAoEMediaKind::CameraShake:
        ClassPath = TEXT("/Script/Engine.Blueprint");
        break;
    default:
        break;
    }
    Filter.ClassPaths.Add(RequiredClass && !bClass
                              ? RequiredClass->GetClassPathName()
                              : FTopLevelAssetPath(RequiredClass ? TEXT("/Script/Engine.Blueprint") : ClassPath));
    TSet<FTopLevelAssetPath> Derived;
    UClass *Base = RequiredClass
                       ? RequiredClass
                       : (Kind == EAoEMediaKind::CameraShake ? UCameraShakeBase::StaticClass() : AActor::StaticClass());
    if (bClass)
    {
        Registry.GetDerivedClassNames({Base->GetClassPathName()}, {}, Derived);
        Derived.Add(Base->GetClassPathName());
        Filter.ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine.BlueprintGeneratedClass")));
    }
    TArray<FAssetData> Assets;
    Registry.GetAssets(Filter, Assets);
    TArray<FDraftAssetOption> Result;
    TSet<FSoftObjectPath> Seen;
    auto Add = [&](const FSoftObjectPath &Path) {
        if (!Path.IsNull() && !Seen.Contains(Path))
        {
            Seen.Add(Path);
            Result.Add({Path.GetAssetName() + TEXT("  -  ") + Path.GetLongPackageName(), Path});
        }
    };
    for (const FAssetData &Asset : Assets)
    {
        FSoftObjectPath Path = Asset.GetSoftObjectPath();
        if (bClass)
        {
            FString Generated;
            if (Asset.GetTagValue(FName(TEXT("GeneratedClass")), Generated))
                Path = FSoftObjectPath(FPackageName::ExportTextPathToObjectPath(Generated));
            if (!Derived.Contains(Path.GetAssetPath()))
                continue;
        }
        Add(Path);
    }
    if (bClass)
        for (TObjectIterator<UClass> It; It; ++It)
            if (It->IsChildOf(Base) && It->HasAnyClassFlags(CLASS_Native) &&
                !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
                Add(FSoftObjectPath(*It));
    Result.Sort([](const auto &LeftOption, const auto &RightOption) { return LeftOption.Label < RightOption.Label; });
    return Result;
}

// Each search token matches a case-insensitive subsequence, so "gafrz" can find GA_Freeze.
// All tokens must match; folders remain searchable to distinguish assets with the same short name.
bool MatchesAssetSearch(const FString &Label, const TArray<FString> &SearchTokens)
{
    for (const FString &Token : SearchTokens)
    {
        int32 MatchedCharacters = 0;
        for (const TCHAR Character : Label)
            if (MatchedCharacters < Token.Len() &&
                FChar::ToLower(Character) == FChar::ToLower(Token[MatchedCharacters]))
                ++MatchedCharacters;
        if (MatchedCharacters != Token.Len())
            return false;
    }
    return true;
}

bool DrawSoftAssetPicker(EAoEMediaKind Kind, UClass *RequiredClass, FSoftObjectPath &Current, const FString &Path,
                         const FString &Label, TMap<FString, TArray<ANSICHAR>> &Buffers, bool bClassReference = true)
{
    // Refresh on opening so new assets appear, while avoiding registry scans every frame.
    static TMap<FString, TArray<FDraftAssetOption>> Options;
    const FString CatalogKey = RequiredClass
                                   ? (bClassReference ? TEXT("Class:") : TEXT("Asset:")) + RequiredClass->GetPathName()
                                   : FString::FromInt(static_cast<int32>(Kind));
    bool bChanged = false;
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    if (ImGui::BeginCombo(TCHAR_TO_UTF8(*Label), Current.IsNull() ? "None" : TCHAR_TO_UTF8(*Current.GetAssetName())))
    {
        if (ImGui::IsWindowAppearing() || !Options.Contains(CatalogKey))
            Options.Add(CatalogKey, FindDraftAssets(Kind, RequiredClass, bClassReference));
        auto &Search = Buffers.FindOrAdd(Path + TEXT(".AssetSearch"));
        if (Search.IsEmpty())
            Search.SetNumZeroed(256);
        ImGui::InputTextWithHint("##Search", "Fuzzy search name or path...", Search.GetData(), Search.Num());
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
            Options.Add(CatalogKey, FindDraftAssets(Kind, RequiredClass, bClassReference));
        if (ImGui::Selectable("None", Current.IsNull()))
        {
            Current.Reset();
            bChanged = true;
            ImGui::CloseCurrentPopup();
        }
        TArray<FString> SearchTokens;
        FString(UTF8_TO_TCHAR(Search.GetData())).ParseIntoArrayWS(SearchTokens);
        int32 MatchCount = 0;
        if (ImGui::BeginChild("AssetChoices", ImVec2(0, 260)))
        {
            for (const auto &Option : Options.FindChecked(CatalogKey))
            {
                if (!MatchesAssetSearch(Option.Label, SearchTokens))
                    continue;
                ++MatchCount;
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Option.Label), Option.Path == Current))
                {
                    Current = Option.Path;
                    bChanged = true;
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Option.Path.ToString()));
            }
            if (MatchCount == 0)
                ImGui::TextDisabled("No matching assets. Try Refresh after importing or compiling assets.");
        }
        ImGui::EndChild();
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered() && !Current.IsNull())
        ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Current.ToString()));
    if (bChanged && !Current.IsNull())
        RequestDraftSoftLoad(Current);
    GASC_AoEAssetWidgets::DrawBrowseButton(Current);
    DrawDraftAssetProgress(Current);
    ImGui::PopID();
    return bChanged;
}

void DrawMediaAssetPicker(FAoEMediaEntry &Entry, const FString &Path, const FString &Label,
                          TMap<FString, TArray<ANSICHAR>> &Buffers)
{
    FSoftObjectPath Current = Entry.Kind == EAoEMediaKind::Actor         ? Entry.ActorClass.ToSoftObjectPath()
                              : Entry.Kind == EAoEMediaKind::CameraShake ? Entry.ShakeClass.ToSoftObjectPath()
                                                                         : Entry.Asset.ToSoftObjectPath();
    if (!DrawSoftAssetPicker(Entry.Kind, nullptr, Current, Path, Label, Buffers))
        return;
    if (Entry.Kind == EAoEMediaKind::Actor)
        Entry.ActorClass = TSoftClassPtr<AActor>(Current);
    else if (Entry.Kind == EAoEMediaKind::CameraShake)
        Entry.ShakeClass = TSoftClassPtr<UCameraShakeBase>(Current);
    else
        Entry.Asset = TSoftObjectPtr<UObject>(Current);
}

TArray<TSharedPtr<FGameplayTagNode>> FindTagRoots(const FString &RootFilter)
{
    auto &TagManager = UGameplayTagsManager::Get();
    TArray<TSharedPtr<FGameplayTagNode>> Roots;
    if (!RootFilter.IsEmpty())
    {
        const FGameplayTag RootTag = TagManager.RequestGameplayTag(FName(*RootFilter), false);
        if (auto RootNode = TagManager.FindTagNode(RootTag))
            Roots.Add(RootNode);
        return Roots;
    }
    // Runtime enumeration includes implicit parents as well as tags from native code and project
    // dictionaries. This avoids relying on the editor-only Gameplay Tags settings widget.
    FGameplayTagContainer RegisteredTags;
    TagManager.RequestAllGameplayTags(RegisteredTags, false);
    for (const FGameplayTag &Tag : RegisteredTags)
        if (!Tag.ToString().Contains(TEXT(".")))
            if (auto RootNode = TagManager.FindTagNode(Tag))
                Roots.Add(RootNode);
    Roots.Sort([](const auto &LeftNode, const auto &RightNode) {
        return LeftNode->GetCompleteTagString() < RightNode->GetCompleteTagString();
    });
    return Roots;
}

bool MarkVisibleTagBranches(const TSharedPtr<FGameplayTagNode> &Node, const TArray<FString> &SearchTokens,
                            TSet<FName> &VisibleTags)
{
    bool bVisible = MatchesAssetSearch(Node->GetCompleteTagString(), SearchTokens);
    for (const auto &Child : Node->GetChildTagNodes())
        bVisible = MarkVisibleTagBranches(Child, SearchTokens, VisibleTags) || bVisible;
    // Keep ancestors of matches visible so search never flattens away their hierarchy.
    if (bVisible)
        VisibleTags.Add(Node->GetCompleteTagName());
    return bVisible;
}

void DrawTagBranch(const TSharedPtr<FGameplayTagNode> &Node, const TSet<FName> &VisibleTags, bool bSearching,
                   FGameplayTag *SingleTag, FGameplayTagContainer *MultipleTags)
{
    if (!VisibleTags.Contains(Node->GetCompleteTagName()))
        return;
    const FGameplayTag Tag = Node->GetCompleteTag();
    const FString FullName = Tag.ToString();
    ImGui::PushID(TCHAR_TO_UTF8(*FullName));
    const bool bHasChildren = !Node->GetChildTagNodes().IsEmpty();
    if (bSearching && bHasChildren)
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    ImGuiTreeNodeFlags Flags =
        ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap;
    if (!bHasChildren)
        Flags |= ImGuiTreeNodeFlags_Leaf;
    const bool bExpanded = ImGui::TreeNodeEx("##Branch", Flags, "%s", "");
    ImGui::SameLine();
    bool bSelected = MultipleTags ? MultipleTags->HasTagExact(Tag) : *SingleTag == Tag;
    if (ImGui::Checkbox(TCHAR_TO_UTF8(*Node->GetSimpleTagName().ToString()), &bSelected))
    {
        if (MultipleTags)
        {
            // Checkboxes represent explicitly stored tags. Removing a parent must not silently remove
            // independently selected child tags or confuse implicit GAS parent matching with selection.
            if (bSelected)
                MultipleTags->AddTag(Tag);
            else
                MultipleTags->RemoveTag(Tag);
        }
        else
        {
            *SingleTag = bSelected ? Tag : FGameplayTag();
            ImGui::CloseCurrentPopup();
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*FullName));
    if (bExpanded)
    {
        for (const auto &Child : Node->GetChildTagNodes())
            DrawTagBranch(Child, VisibleTags, bSearching, SingleTag, MultipleTags);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void DrawGameplayTagPicker(const FString &Path, const FString &Label, const FString &RootFilter,
                           FGameplayTag *SingleTag, FGameplayTagContainer *MultipleTags,
                           TMap<FString, TArray<ANSICHAR>> &Buffers)
{
    static TMap<FString, TArray<TSharedPtr<FGameplayTagNode>>> RootCatalogs;
    const FString Preview = MultipleTags           ? FString::Printf(TEXT("%d tags selected"), MultipleTags->Num())
                            : SingleTag->IsValid() ? SingleTag->ToString()
                                                   : TEXT("None (pipeline default)");
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    if (ImGui::BeginCombo(TCHAR_TO_UTF8(*Label), TCHAR_TO_UTF8(*Preview)))
    {
        if (ImGui::IsWindowAppearing() || !RootCatalogs.Contains(RootFilter))
            RootCatalogs.Add(RootFilter, FindTagRoots(RootFilter));
        auto &Search = Buffers.FindOrAdd(Path + TEXT(".TagSearch"));
        if (Search.IsEmpty())
            Search.SetNumZeroed(256);
        ImGui::InputTextWithHint("##Search", "Search gameplay tags...", Search.GetData(), Search.Num());
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
            RootCatalogs.Add(RootFilter, FindTagRoots(RootFilter));
        if (ImGui::Button(MultipleTags ? "Clear all" : "Use pipeline default"))
        {
            if (MultipleTags)
                MultipleTags->Reset();
            else
                *SingleTag = FGameplayTag();
        }
        if (MultipleTags)
        {
            ImGui::TextWrapped("Select explicit tags. Parent and child checkboxes are independent.");
            if (!MultipleTags->IsEmpty())
                ImGui::TextWrapped("Selected: %s", TCHAR_TO_UTF8(*MultipleTags->ToStringSimple()));
        }
        TArray<FString> SearchTokens;
        FString(UTF8_TO_TCHAR(Search.GetData())).ParseIntoArrayWS(SearchTokens);
        TSet<FName> VisibleTags;
        for (const auto &Root : RootCatalogs.FindChecked(RootFilter))
            MarkVisibleTagBranches(Root, SearchTokens, VisibleTags);
        if (ImGui::BeginChild("TagTree", ImVec2(0, 320)))
        {
            for (const auto &Root : RootCatalogs.FindChecked(RootFilter))
                DrawTagBranch(Root, VisibleTags, !SearchTokens.IsEmpty(), SingleTag, MultipleTags);
            if (VisibleTags.IsEmpty())
                ImGui::TextDisabled("No matching gameplay tags.");
        }
        ImGui::EndChild();
        ImGui::EndCombo();
    }
    ImGui::PopID();
}

// Kept in compiled code so the runtime builder also hides irrelevant fields in packaged Test/Development.
void DrawCurvePreview(const char *Label, TFunctionRef<float(float)> Evaluate);
const FScalableFloat *ActiveScalableFloat = nullptr;
bool DrawNameChoices(const FString &Path, const FString &Label, TArray<FName> Choices, FName &Selected,
                     TMap<FString, TArray<ANSICHAR>> &Buffers)
{
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    bool bChanged = false;
    Choices.Sort(FNameLexicalLess());
    if (ImGui::BeginCombo(TCHAR_TO_UTF8(*Label), Selected.IsNone() ? "None" : TCHAR_TO_UTF8(*Selected.ToString())))
    {
        auto &Search = Buffers.FindOrAdd(Path + TEXT(".NameSearch"));
        if (Search.IsEmpty()) Search.SetNumZeroed(256);
        ImGui::InputText("Search", Search.GetData(), Search.Num());
        TArray<FString> Tokens;
        FString(UTF8_TO_TCHAR(Search.GetData())).ParseIntoArrayWS(Tokens);
        if (ImGui::Selectable("None", Selected.IsNone())) { Selected = NAME_None; bChanged = true; }
        for (FName Choice : Choices)
            if (MatchesAssetSearch(Choice.ToString(), Tokens))
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Choice.ToString()), Choice == Selected)) { Selected = Choice; bChanged = true; }
        ImGui::EndCombo();
    }
    ImGui::PopID();
    return bChanged;
}

// Query expressions are rebuilt from the current value each draw. No widget retains pointers
// into movable fragment arrays, and changes use native query construction rather than text import.
bool DrawQueryExpression(FGameplayTagQueryExpression &Expression, const FString &Path,
                         TMap<FString, TArray<ANSICHAR>> &Buffers, int32 Depth = 0)
{
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    bool bChanged = false;
    const EGameplayTagQueryExprType Types[] = {EGameplayTagQueryExprType::AllTagsMatch, EGameplayTagQueryExprType::AnyTagsMatch,
        EGameplayTagQueryExprType::NoTagsMatch, EGameplayTagQueryExprType::AllExprMatch, EGameplayTagQueryExprType::AnyExprMatch,
        EGameplayTagQueryExprType::NoExprMatch, EGameplayTagQueryExprType::AllTagsExactMatch, EGameplayTagQueryExprType::AnyTagsExactMatch};
    const char *Labels[] = {"All tags", "Any tags", "No tags", "All conditions", "Any conditions", "No conditions", "All exact tags", "Any exact tags"};
    int32 Current = 0;
    for (int32 TypeIndex = 0; TypeIndex < UE_ARRAY_COUNT(Types); ++TypeIndex)
        if (Expression.ExprType == Types[TypeIndex]) Current = TypeIndex;
    if (ImGui::BeginCombo("Match", Labels[Current]))
    {
        for (int32 TypeIndex = 0; TypeIndex < UE_ARRAY_COUNT(Types); ++TypeIndex)
            if (ImGui::Selectable(Labels[TypeIndex], Current == TypeIndex))
            {
                const auto Previous = Expression;
                const bool bHadTags = Expression.UsesTagSet();
                Expression.ExprType = Types[TypeIndex];
                if (Expression.UsesExprSet() && bHadTags)
                {
                    Expression.ExprSet = {Previous};
                    Expression.TagSet.Reset();
                }
                else if (Expression.UsesTagSet() && !bHadTags)
                {
                    Expression.ExprSet.Reset();
                    Expression.TagSet.Reset();
                }
                bChanged = true;
            }
        ImGui::EndCombo();
    }
    if (Expression.UsesTagSet())
    {
        FGameplayTagContainer Tags;
        for (FGameplayTag Tag : Expression.TagSet) Tags.AddTag(Tag);
        const FGameplayTagContainer Previous = Tags;
        DrawGameplayTagPicker(Path + TEXT(".Tags"), TEXT("Tags"), FString(), nullptr, &Tags, Buffers);
        if (Tags != Previous)
        {
            Expression.TagSet = Tags.GetGameplayTagArray();
            bChanged = true;
        }
    }
    else if (Expression.UsesExprSet())
    {
        ImGui::BeginDisabled(Depth >= 16);
        if (ImGui::Button("Add condition"))
        {
            FGameplayTagQueryExpression Child;
            Child.AllTagsMatch();
            Expression.ExprSet.Add(Child);
            bChanged = true;
        }
        ImGui::EndDisabled();
        for (int32 ChildIndex = 0; ChildIndex < Expression.ExprSet.Num(); ++ChildIndex)
        {
            ImGui::PushID(ChildIndex);
            if (ImGui::SmallButton("Remove"))
            {
                Expression.ExprSet.RemoveAt(ChildIndex);
                bChanged = true;
                ImGui::PopID();
                break;
            }
            ImGui::SameLine();
            if (ImGui::TreeNode("Condition", "Condition %d", ChildIndex + 1))
            {
                if (Depth < 32)
                    bChanged |= DrawQueryExpression(Expression.ExprSet[ChildIndex], Path + TEXT(".") + FString::FromInt(ChildIndex), Buffers, Depth + 1);
                else ImGui::TextDisabled("Deeper imported expressions are preserved; inspect in the Editor.");
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::PopID();
    return bChanged;
}
bool DrawNativeEnum(const char *Label, const UEnum *Enum, int64 &Value)
{
    bool bChanged = false;
    if (ImGui::BeginCombo(Label, TCHAR_TO_UTF8(*Enum->GetDisplayNameTextByValue(Value).ToString())))
    {
        for (int32 EnumIndex = 0; EnumIndex < Enum->NumEnums() - 1; ++EnumIndex)
            if (ImGui::Selectable(TCHAR_TO_UTF8(*Enum->GetDisplayNameTextByIndex(EnumIndex).ToString()), Value == Enum->GetValueByIndex(EnumIndex)))
            { Value = Enum->GetValueByIndex(EnumIndex); bChanged = true; }
        ImGui::EndCombo();
    }
    return bChanged;
}
void DrawRichCurve(FRichCurve &Curve, FString &Error)
{
    auto Keys = Curve.GetCopyOfKeys();
    bool bChanged = false;
    if (ImGui::Button("Add key"))
    {
        Keys.Emplace(Keys.IsEmpty() ? 0.f : Keys.Last().Time + 1.f, Keys.IsEmpty() ? 0.f : Keys.Last().Value);
        bChanged = true;
    }
    for (int32 KeyIndex = 0; KeyIndex < Keys.Num(); ++KeyIndex)
    {
        ImGui::PushID(KeyIndex);
        if (ImGui::SmallButton("Remove key"))
        { Keys.RemoveAt(KeyIndex); bChanged = true; ImGui::PopID(); break; }
        ImGui::SameLine();
        if (ImGui::TreeNode("Key", "Key %d", KeyIndex + 1))
        {
            auto &Key = Keys[KeyIndex];
            bChanged |= ImGui::InputFloat("Time", &Key.Time);
            bChanged |= ImGui::InputFloat("Value", &Key.Value);
            int64 Mode = Key.InterpMode;
            if (DrawNativeEnum("Interpolation", StaticEnum<ERichCurveInterpMode>(), Mode))
            { Key.InterpMode = ERichCurveInterpMode(Mode); bChanged = true; }
            if (Key.InterpMode == RCIM_Cubic)
            {
                Mode = Key.TangentMode;
                if (DrawNativeEnum("Tangent mode", StaticEnum<ERichCurveTangentMode>(), Mode))
                { Key.TangentMode = ERichCurveTangentMode(Mode); bChanged = true; }
                if (Key.TangentMode == RCTM_User || Key.TangentMode == RCTM_Break)
                {
                    bChanged |= ImGui::InputFloat("Arrive tangent", &Key.ArriveTangent);
                    if (Key.TangentMode == RCTM_User) Key.LeaveTangent = Key.ArriveTangent;
                    else bChanged |= ImGui::InputFloat("Leave tangent", &Key.LeaveTangent);
                    Mode = Key.TangentWeightMode;
                    if (DrawNativeEnum("Tangent weighting", StaticEnum<ERichCurveTangentWeightMode>(), Mode))
                    { Key.TangentWeightMode = ERichCurveTangentWeightMode(Mode); bChanged = true; }
                    if (Key.TangentWeightMode == RCTWM_WeightedArrive || Key.TangentWeightMode == RCTWM_WeightedBoth)
                        bChanged |= ImGui::InputFloat("Arrive weight", &Key.ArriveTangentWeight);
                    if (Key.TangentWeightMode == RCTWM_WeightedLeave || Key.TangentWeightMode == RCTWM_WeightedBoth)
                        bChanged |= ImGui::InputFloat("Leave weight", &Key.LeaveTangentWeight);
                }
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (bChanged)
    {
        Keys.Sort([](const auto &Left, const auto &Right) { return Left.Time < Right.Time; });
        bool bValid = true;
        for (int32 KeyIndex = 0; KeyIndex < Keys.Num(); ++KeyIndex)
        {
            const auto &Key = Keys[KeyIndex];
            bValid &= FMath::IsFinite(Key.Time) && FMath::IsFinite(Key.Value) && FMath::IsFinite(Key.ArriveTangent) &&
                FMath::IsFinite(Key.LeaveTangent) && FMath::IsFinite(Key.ArriveTangentWeight) && FMath::IsFinite(Key.LeaveTangentWeight) &&
                Key.ArriveTangentWeight >= 0 && Key.LeaveTangentWeight >= 0 &&
                (KeyIndex == 0 || Key.Time > Keys[KeyIndex - 1].Time);
        }
        if (bValid) { Curve.SetKeys(Keys); Curve.AutoSetTangents(); Error.Reset(); }
        else Error = TEXT("Curve keys need unique finite times, finite values/tangents and nonnegative weights.");
    }
    int64 Extrapolation = Curve.PreInfinityExtrap;
    if (DrawNativeEnum("Before first key", StaticEnum<ERichCurveExtrapolation>(), Extrapolation)) Curve.PreInfinityExtrap = ERichCurveExtrapolation(Extrapolation);
    Extrapolation = Curve.PostInfinityExtrap;
    if (DrawNativeEnum("After last key", StaticEnum<ERichCurveExtrapolation>(), Extrapolation)) Curve.PostInfinityExtrap = ERichCurveExtrapolation(Extrapolation);
    DrawCurvePreview("Inline curve", [&](float Alpha) { return Curve.Eval(Alpha); });
}

bool VisibleDraftField(const UStruct *Type, const void *Data, FName Name)
{
    if (Type == FAoEShapeData::StaticStruct())
    {
        const auto &ShapeData = *static_cast<const FAoEShapeData *>(Data);
        if (Name == TEXT("Radius"))
            return ShapeData.Kind != EAoEShape::Box;
        if (Name == TEXT("HalfExtents"))
            return ShapeData.Kind == EAoEShape::Box;
        if (Name == TEXT("InnerRadius"))
            return ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring;
        if (Name == TEXT("AngleDegrees"))
            return ShapeData.Kind == EAoEShape::Sector;
        if (Name == TEXT("Height"))
            return ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring;
        if (Name == TEXT("Subdivisions"))
            return ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring;
        if (Name == TEXT("bRandomizeActiveSectors"))
            return (ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring) &&
                   ShapeData.Subdivisions > 1;
        if (Name == TEXT("RandomActiveSectorCount"))
            return (ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring) &&
                   ShapeData.bRandomizeActiveSectors;
        if (Name == TEXT("ActiveSectors"))
            return (ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring) &&
                   ShapeData.Subdivisions > 1 && !ShapeData.bRandomizeActiveSectors;
        if (Name == TEXT("bPlanarVisualization"))
            return ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring;
    }
    if (Type == FAoESelectionFragment::StaticStruct())
    {
        const auto &SelectionFragment = *static_cast<const FAoESelectionFragment *>(Data);
        if (Name == TEXT("bSkipIfContactMissing"))
            return SelectionFragment.bRefineContact;
    }
    if (Type == FAoELifetimeFragment::StaticStruct())
    {
        const auto &LifetimeFragment = *static_cast<const FAoELifetimeFragment *>(Data);
        if (Name == TEXT("Duration"))
            return !LifetimeFragment.bInstant;
    }
    if (Type == FAoEArmedFragment::StaticStruct())
    {
        const auto &ArmedFragment = *static_cast<const FAoEArmedFragment *>(Data);
        if (Name == TEXT("TriggerShape"))
            return ArmedFragment.bOverrideShape;
        if (Name == TEXT("RearmCooldown"))
            return ArmedFragment.bReusable;
    }
    if (Type->IsChildOf(FAoEResourceFragment::StaticStruct()))
    {
        const auto &ResourceFragment = *static_cast<const FAoEResourceFragment *>(Data);
        if (Name == TEXT("ActivationWeight"))
            return ResourceFragment.bTotalDuration;
        if (Name == TEXT("PulseWeight"))
            return ResourceFragment.bTotalDuration;
        if (Name == TEXT("EndWeight"))
            return ResourceFragment.bTotalDuration;
    }
    if (Type == FAoEProximityFragment::StaticStruct())
    {
        const auto &ProximityFragment = *static_cast<const FAoEProximityFragment *>(Data);
        if (Name == TEXT("Easing"))
            return !ProximityFragment.bCustomCurve;
        if (Name == TEXT("Exponent"))
            return !ProximityFragment.bCustomCurve && (ProximityFragment.Easing == EEasingFunc::EaseIn ||
                                                       ProximityFragment.Easing == EEasingFunc::EaseOut ||
                                                       ProximityFragment.Easing == EEasingFunc::EaseInOut);
        if (Name == TEXT("Curve"))
            return ProximityFragment.bCustomCurve;
    }
    if (Type == FAoEPresentationPurposeGroup::StaticStruct() && Name == TEXT("bAllowEndEffectsToFinish"))
        return static_cast<const FAoEPresentationPurposeGroup *>(Data)->Matches(EAoETrigger::Ended);
    if (Type == FAoEMotionEntry::StaticStruct())
    {
        const auto &Entry = *static_cast<const FAoEMotionEntry *>(Data);
        if (Name == TEXT("PulseBehavior")) return Entry.Trigger == EAoEMotionTrigger::Pulse;
        if (Name == TEXT("StartFrom")) return Entry.Trigger != EAoEMotionTrigger::Pulse;
        if (Name == TEXT("Duration")) return Entry.DurationSource == EAoEMotionDuration::Explicit;
        if (Name == TEXT("Curve")) return Entry.bCustomCurve;
        if (Name == TEXT("Easing") || Name == TEXT("Exponent") || Name == TEXT("ValueStart") || Name == TEXT("ValueEnd")) return !Entry.bCustomCurve;
    }
    if (Type == FAoEMotionFragment::StaticStruct())
    {
        const auto &MotionFragment = *static_cast<const FAoEMotionFragment *>(Data);
        if (Name == TEXT("TranslationEntries")) return MotionFragment.bUseEventMotion && MotionFragment.Mode != EAoEMotion::Stationary;
        if (Name == TEXT("ScalingEntries")) return MotionFragment.bUseEventMotion;
        if (MotionFragment.bUseEventMotion && (Name.ToString().StartsWith(TEXT("Speed")) || Name.ToString().StartsWith(TEXT("Scale")) ||
            Name == TEXT("bSpeedCurve") || Name == TEXT("bCustomSpeedCurve") || Name == TEXT("bScaleCurve") ||
            Name == TEXT("bCustomScaleCurve") || Name == TEXT("CurveDuration") || Name == TEXT("Acceleration"))) return false;
        const bool bDirectionalMotion = MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection;
        if (Name == TEXT("Direction") || Name == TEXT("DirectionPreset")) return bDirectionalMotion;
        if (Name == TEXT("RandomDirectionSpace") || Name == TEXT("bRandomDirection3D"))
            return bDirectionalMotion && MotionFragment.DirectionPreset == EAoEDirectionPreset::Random;
        if (Name == TEXT("Speed"))
            return (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection);
        if (Name == TEXT("Acceleration"))
            return (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection);
        if (Name == TEXT("TurnDegreesPerSecond"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("bSpeedCurve"))
            return (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection);
        if (Name.ToString().StartsWith(TEXT("Speed")) && (Name == TEXT("SpeedEasing") || Name == TEXT("SpeedStart") ||
                                                          Name == TEXT("SpeedEnd") || Name == TEXT("SpeedExponent")))
            return MotionFragment.bSpeedCurve && !MotionFragment.bCustomSpeedCurve &&
                   (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection);
        if (Name == TEXT("bCustomSpeedCurve"))
            return MotionFragment.bSpeedCurve &&
                   (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection);
        if (Name == TEXT("bCustomScaleCurve"))
            return MotionFragment.bScaleCurve;
        if (Name == TEXT("ScaleEasing") || Name == TEXT("ScaleStart") || Name == TEXT("ScaleEnd") ||
            Name == TEXT("ScaleExponent"))
            return MotionFragment.bScaleCurve && !MotionFragment.bCustomScaleCurve;
        if (Name == TEXT("SpeedCurve"))
            return (MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                    MotionFragment.Mode == EAoEMotion::AcquireDirection) &&
                   MotionFragment.bSpeedCurve && MotionFragment.bCustomSpeedCurve;
        if (Name == TEXT("CurveDuration"))
            return MotionFragment.bScaleCurve ||
                   ((MotionFragment.Mode == EAoEMotion::Direction || MotionFragment.Mode == EAoEMotion::Seek ||
                     MotionFragment.Mode == EAoEMotion::AcquireDirection) &&
                    MotionFragment.bSpeedCurve);
        if (Name == TEXT("SearchInterval"))
            return MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection;
        if (Name == TEXT("TargetPreset"))
            return MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection;
        if (Name == TEXT("ArrivalRadius"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("OnTargetLoss"))
            return MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection;
        if (Name == TEXT("MaxReacquisitionAttempts"))
            return (MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection) &&
                   MotionFragment.OnTargetLoss == EAoELossAction::Reacquire;
        if (Name == TEXT("MaxReacquisitionDuration"))
            return (MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection) &&
                   MotionFragment.OnTargetLoss == EAoELossAction::Reacquire;
        if (Name == TEXT("OnSearchExhausted"))
            return (MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection) &&
                   MotionFragment.OnTargetLoss == EAoELossAction::Reacquire;
        if (Name == TEXT("bReacquireOnOwnershipChange"))
            return MotionFragment.Mode == EAoEMotion::Seek || MotionFragment.Mode == EAoEMotion::AcquireDirection;
        if (Name == TEXT("StopTargetTags"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("StopInstigatorTags"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("StopAngleDegrees"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("bAllStopConditions"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("OnSeekDisabled"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("bAllowResume"))
            return MotionFragment.Mode == EAoEMotion::Seek;
        if (Name == TEXT("bInheritRotation"))
            return MotionFragment.Mode == EAoEMotion::Attach;
        if (Name == TEXT("bInheritScale"))
            return MotionFragment.Mode == EAoEMotion::Attach;
        if (Name == TEXT("ScaleCurve"))
            return MotionFragment.bScaleCurve && MotionFragment.bCustomScaleCurve;
    }
    if (Type == FAoEWaveFragment::StaticStruct())
    {
        const auto &WaveFragment = *static_cast<const FAoEWaveFragment *>(Data);
        if (Name == TEXT("Easing") || Name == TEXT("Exponent"))
            return !WaveFragment.bCustomCurve;
        if (Name == TEXT("BandThickness"))
            return !WaveFragment.bFilled;
        if (Name == TEXT("Curve"))
            return WaveFragment.bCustomCurve;
    }
    if (Type == FAoEProjectileInteractionFragment::StaticStruct())
    {
        const auto &InteractionFragment = *static_cast<const FAoEProjectileInteractionFragment *>(Data);
        if (Name == TEXT("bTakeOwnership"))
            return InteractionFragment.Response != EAoEInteraction::Destroy;
        if (Name == TEXT("bAimAtOriginalShooter"))
            return InteractionFragment.Response == EAoEInteraction::Reflect;
        if (Name == TEXT("bOutwardDeflection"))
            return InteractionFragment.Response == EAoEInteraction::Deflect;
        if (Name == TEXT("DeflectionDirection"))
            return InteractionFragment.Response == EAoEInteraction::Deflect && !InteractionFragment.bOutwardDeflection;
        if (Name == TEXT("MaxRedirections"))
            return InteractionFragment.Response != EAoEInteraction::Destroy;
    }
    if (Type == FAoENiagaraParameter::StaticStruct())
    {
        const auto &Parameter = *static_cast<const FAoENiagaraParameter *>(Data);
        if (Name == TEXT("FragmentBinding")) return Parameter.Source == EAoEParameterSource::FragmentBinding;
        if (Name == TEXT("IntegerArrayValue")) return Parameter.Source == EAoEParameterSource::Override && Parameter.Type == EAoEParameterType::IntegerArray;
        if (Name == TEXT("Binding"))
            return Parameter.Source == EAoEParameterSource::ShapeBinding &&
                   (Parameter.Type == EAoEParameterType::Float || Parameter.Type == EAoEParameterType::Integer ||
                    (Parameter.Type == EAoEParameterType::Vector || Parameter.Type == EAoEParameterType::Position));
        if (Name == TEXT("FloatValue"))
            return Parameter.Source == EAoEParameterSource::Override && Parameter.Type == EAoEParameterType::Float;
        if (Name == TEXT("IntegerValue"))
            return Parameter.Source == EAoEParameterSource::Override && Parameter.Type == EAoEParameterType::Integer;
        if (Name == TEXT("BoolValue"))
            return Parameter.Source == EAoEParameterSource::Override && Parameter.Type == EAoEParameterType::Boolean;
        if (Name == TEXT("VectorValue"))
            return Parameter.Source == EAoEParameterSource::Override && (Parameter.Type == EAoEParameterType::Vector || Parameter.Type == EAoEParameterType::Position);
        if (Name == TEXT("ColorValue"))
            return Parameter.Source == EAoEParameterSource::Override && Parameter.Type == EAoEParameterType::Color;
    }
    if (Type == FAoEMediaEntry::StaticStruct())
    {
        const auto &MediaEntry = *static_cast<const FAoEMediaEntry *>(Data);
        if (Name == TEXT("Asset"))
            return MediaEntry.Kind != EAoEMediaKind::Actor && MediaEntry.Kind != EAoEMediaKind::CameraShake;
        if (Name == TEXT("ActorClass"))
            return MediaEntry.Kind == EAoEMediaKind::Actor;
        if (Name == TEXT("ShakeClass"))
            return MediaEntry.Kind == EAoEMediaKind::CameraShake;
        const bool bSupportsGroundProjection = MediaEntry.Kind != EAoEMediaKind::CameraShake && MediaEntry.Kind != EAoEMediaKind::ForceFeedback;
        if (Name == TEXT("bProjectPresentationOntoGround")) return bSupportsGroundProjection;
        if (Name == TEXT("GroundTraceUpDistance") || Name == TEXT("GroundTraceDownDistance") ||
            Name == TEXT("GroundTraceChannel") || Name == TEXT("GroundSurfaceOffset"))
            return bSupportsGroundProjection && MediaEntry.bProjectPresentationOntoGround;
        if (Name == TEXT("NiagaraPlacement") || Name == TEXT("ShapeIndex") || Name == TEXT("bScaleNiagaraShapeParameters")) return MediaEntry.Kind == EAoEMediaKind::Niagara;
        if (Name == TEXT("UserParameters"))
            return MediaEntry.Kind == EAoEMediaKind::Niagara;
        if (Name == TEXT("bBindBounds"))
            return MediaEntry.Kind == EAoEMediaKind::StaticMesh || MediaEntry.Kind == EAoEMediaKind::SkeletalMesh ||
                   MediaEntry.Kind == EAoEMediaKind::Actor || MediaEntry.Kind == EAoEMediaKind::Audio ||
                   MediaEntry.Kind == EAoEMediaKind::Decal;
        if (Name == TEXT("Lifetime"))
            return MediaEntry.Kind != EAoEMediaKind::Niagara && MediaEntry.Kind != EAoEMediaKind::Audio;
        if (Name == TEXT("Intensity"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) ||
                   MediaEntry.Kind == EAoEMediaKind::Audio;
        if (Name == TEXT("Priority"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback);
        if (Name == TEXT("InnerDistance"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
        if (Name == TEXT("OuterDistance"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
        if (Name == TEXT("bDistance3D"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
        if (Name == TEXT("bDistanceFalloff"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback);
        if (Name == TEXT("FeedbackEasing"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
        if (Name == TEXT("FeedbackExponent"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
        if (Name == TEXT("FeedbackCurve"))
            return (MediaEntry.Kind == EAoEMediaKind::CameraShake || MediaEntry.Kind == EAoEMediaKind::ForceFeedback) &&
                   MediaEntry.bDistanceFalloff;
    }
    if (Type == FAoEGroupRequest::StaticStruct())
    {
        const auto &GroupRequest = *static_cast<const FAoEGroupRequest *>(Data);
        if (Name == TEXT("Transforms"))
            return GroupRequest.Pattern == EAoEPattern::Explicit;
        if (Name == TEXT("Count"))
            return GroupRequest.Pattern != EAoEPattern::Explicit;
        if (Name == TEXT("Radius"))
            return GroupRequest.Pattern == EAoEPattern::Circle || GroupRequest.Pattern == EAoEPattern::Arc ||
                   GroupRequest.Pattern == EAoEPattern::Scatter;
        if (Name == TEXT("Spacing"))
            return GroupRequest.Pattern == EAoEPattern::Line || GroupRequest.Pattern == EAoEPattern::Grid;
        if (Name == TEXT("ArcDegrees"))
            return GroupRequest.Pattern == EAoEPattern::Arc;
        if (Name == TEXT("Seed"))
            return GroupRequest.Pattern == EAoEPattern::Scatter;
        if (Name == TEXT("Spline"))
            return GroupRequest.Pattern == EAoEPattern::Spline;
    }
    if (Type == FAoEChildSpawnFragment::StaticStruct())
    {
        const auto &ChildFragment = *static_cast<const FAoEChildSpawnFragment *>(Data);
        if (Name == TEXT("Count"))
            return ChildFragment.Pattern != EAoEPattern::Explicit;
        if (Name == TEXT("Radius"))
            return ChildFragment.Pattern == EAoEPattern::Circle || ChildFragment.Pattern == EAoEPattern::Arc ||
                   ChildFragment.Pattern == EAoEPattern::Scatter;
        if (Name == TEXT("Spacing"))
            return ChildFragment.Pattern == EAoEPattern::Line || ChildFragment.Pattern == EAoEPattern::Grid;
        if (Name == TEXT("ArcDegrees"))
            return ChildFragment.Pattern == EAoEPattern::Arc;
    }
    return true;
}
void DraftTooltip(FProperty *Property)
{
#if WITH_EDITOR
    if (ImGui::IsItemHovered() && Property->HasMetaData(TEXT("ToolTip")))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(450);
        ImGui::TextUnformatted(TCHAR_TO_UTF8(*Property->GetMetaData(TEXT("ToolTip"))));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
#endif
}
// Resolve pending hard references by walking the current draft each frame. This also processes
// collapsed fields, and never retains raw addresses across array edits or asynchronous loads.
void CommitDraftAssetLoad(FProperty *Property, void *Value, const FString &Path,
                          TMap<FString, TSharedPtr<FStreamableHandle>> &AssetLoads, FString &Error, int32 Depth)
{
    if (AssetLoads.IsEmpty() || Depth > 10)
        return;
    if (auto *ObjectProperty = CastField<FObjectPropertyBase>(Property))
    {
        auto *PendingLoad = AssetLoads.Find(Path);
        if (!PendingLoad || !(*PendingLoad)->HasLoadCompleted())
            return;
        const auto *ClassProperty = CastField<FClassProperty>(Property);
        UClass *ExpectedClass = ClassProperty ? ClassProperty->MetaClass.Get() : ObjectProperty->PropertyClass.Get();
        UObject *LoadedAsset = (*PendingLoad)->GetLoadedAsset();
        const auto *LoadedClass = Cast<UClass>(LoadedAsset);
        const bool bCompatible = ClassProperty ? LoadedClass && LoadedClass->IsChildOf(ExpectedClass)
                                               : LoadedAsset && LoadedAsset->IsA(ExpectedClass);
        if (bCompatible)
            ObjectProperty->SetObjectPropertyValue(Value, LoadedAsset);
        else
            Error = TEXT("Could not load a compatible asset for ") + Path;
        AssetLoads.Remove(Path);
    }
    else if (auto *ArrayProperty = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper Array(ArrayProperty, Value);
        for (int32 ElementIndex = 0; ElementIndex < Array.Num(); ++ElementIndex)
            CommitDraftAssetLoad(ArrayProperty->Inner, Array.GetRawPtr(ElementIndex),
                                 Path + FString::Printf(TEXT("[%d]"), ElementIndex), AssetLoads, Error, Depth + 1);
    }
    else if (auto *StructProperty = CastField<FStructProperty>(Property))
        for (TFieldIterator<FProperty> PropertyIterator(StructProperty->Struct); PropertyIterator; ++PropertyIterator)
            CommitDraftAssetLoad(*PropertyIterator, PropertyIterator->ContainerPtrToValuePtr<void>(Value),
                                 Path + TEXT(".") + PropertyIterator->GetName(), AssetLoads, Error, Depth + 1);
}

// These pointers are rebuilt from the panel-owned immutable baseline before drawing each draft.
TMap<FString, const void *> DraftBaselineValues;
bool bFilterUnmodifiedDraftFields = false;
void IndexDraftBaseline(FProperty *Property, const void *Value, const FString &Path, int32 Depth = 0)
{
    if (Depth > 12)
        return;
    DraftBaselineValues.Add(Path, Value);
    if (const auto *ArrayProperty = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper Array(ArrayProperty, Value);
        for (int32 ElementIndex = 0; ElementIndex < Array.Num(); ++ElementIndex)
            IndexDraftBaseline(ArrayProperty->Inner, Array.GetRawPtr(ElementIndex),
                               Path + FString::Printf(TEXT("[%d]"), ElementIndex), Depth + 1);
    }
    else if (const auto *StructProperty = CastField<FStructProperty>(Property))
        for (TFieldIterator<FProperty> Field(StructProperty->Struct); Field; ++Field)
            IndexDraftBaseline(*Field, Field->ContainerPtrToValuePtr<void>(Value), Path + TEXT(".") + Field->GetName(),
                               Depth + 1);
}
bool HideUnmodifiedDraftField(FProperty *Property, const void *Value, const FString &Path)
{
    const void *const *Baseline = DraftBaselineValues.Find(Path);
    return bFilterUnmodifiedDraftFields && Baseline && Property->Identical(Value, *Baseline);
}
void DrawCurvePreview(const char *Label, TFunctionRef<float(float)> Evaluate)
{
    float Samples[65];
    float Minimum = 0, Maximum = 1;
    for (int32 SampleIndex = 0; SampleIndex < 65; ++SampleIndex)
    {
        Samples[SampleIndex] = Evaluate(float(SampleIndex) / 64.f);
        Minimum = FMath::Min(Minimum, Samples[SampleIndex]);
        Maximum = FMath::Max(Maximum, Samples[SampleIndex]);
    }
    ImGui::PlotLines(Label, Samples, 65, 0, "Normalized input 0..1", Minimum, Maximum, ImVec2(0, 90));
}
void TriggerTooltip(EAoETrigger Trigger)
{
    if (!ImGui::IsItemHovered())
        return;
    const char *Descriptions[] = {
        "Warning begins before gameplay activation.",
        "Gameplay activation; selects targets using the age-zero animated shape.",
        "Scheduled or manual pulse; queries the shape at its current position and size.",
        "Ending payload; execution depends on the end-reason policy. Silent destruction suppresses it.",
        "Owner or instigator changes; does not itself acquire new recipients.",
        "First membership check finding a target inside. Enter/Exit payloads enable polling automatically; Occupancy "
        "controls cadence.",
        "Membership check finds a previously tracked target outside the field."};
    const int32 TriggerIndex = static_cast<int32>(Trigger);
    if (TriggerIndex >= 0 && TriggerIndex < UE_ARRAY_COUNT(Descriptions))
        ImGui::SetTooltip("%s", Descriptions[TriggerIndex]);
}

void DrawDraftField(FProperty *Property, void *Value, const FString &Path, const FString &Label,
                    TMap<FString, TArray<ANSICHAR>> &Buffers, TMap<FString, TSharedPtr<FStreamableHandle>> &AssetLoads,
                    FString &Error, int32 Depth);
void DrawDraftStruct(const UStruct *Type, void *Data, const FString &Path, TMap<FString, TArray<ANSICHAR>> &Buffers,
                     TMap<FString, TSharedPtr<FStreamableHandle>> &AssetLoads, FString &Error, int32 Depth)
{
    TGuardValue<const FScalableFloat *> ScalableScope(ActiveScalableFloat,
        Type == FScalableFloat::StaticStruct() ? static_cast<const FScalableFloat *>(Data) : ActiveScalableFloat);
    TGuardValue<const FAoESpawnRequest *> SpawnScope(ActiveDraftSpawn,
        Type == FAoESpawnRequest::StaticStruct() ? static_cast<const FAoESpawnRequest *>(Data) : ActiveDraftSpawn);
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    if (Type == FAoEMotionEntry::StaticStruct())
    {
        const auto &Entry = *static_cast<FAoEMotionEntry *>(Data);
        DrawCurvePreview("Motion curve", [&](float Alpha) { return Entry.Evaluate(Alpha); });
    }
    if (Type == FAoEMotionFragment::StaticStruct())
    {
        const auto &Motion = *static_cast<FAoEMotionFragment *>(Data);
        if (!Motion.bUseEventMotion && Motion.bScaleCurve)
            DrawCurvePreview("Scale preview", [&](float Alpha) { return Motion.EvaluateScale(Alpha); });
        if (!Motion.bUseEventMotion && Motion.bSpeedCurve)
            DrawCurvePreview("Speed preview", [&](float Alpha) { return Motion.EvaluateSpeed(Alpha); });
    }
    if (Type == FAoEWaveFragment::StaticStruct())
    {
        const auto &Wave = *static_cast<FAoEWaveFragment *>(Data);
        DrawCurvePreview("Wave progress", [&](float Alpha) {
            return Wave.bCustomCurve ? Wave.Curve.GetRichCurveConst()->Eval(Alpha, Alpha)
                                     : float(UKismetMathLibrary::Ease(0, 1, Alpha, Wave.Easing, Wave.Exponent));
        });
    }
    if (Type == FAoEProximityFragment::StaticStruct())
    {
        const auto &Proximity = *static_cast<FAoEProximityFragment *>(Data);
        DrawCurvePreview("Proximity strength", [&](float Alpha) {
            return Proximity.bCustomCurve
                       ? Proximity.Curve.GetRichCurveConst()->Eval(Alpha, 1 - Alpha)
                       : float(1 - UKismetMathLibrary::Ease(0, 1, Alpha, Proximity.Easing, Proximity.Exponent));
        });
    }
    if (Type == FAoEMediaEntry::StaticStruct())
    {
        const auto &Media = *static_cast<FAoEMediaEntry *>(Data);
        if (Media.Kind == EAoEMediaKind::CameraShake || Media.Kind == EAoEMediaKind::ForceFeedback)
            DrawCurvePreview("Feedback falloff", [&](float Alpha) {
                return Media.FeedbackCurve.GetRichCurveConst()->GetNumKeys()
                           ? Media.FeedbackCurve.GetRichCurveConst()->Eval(Alpha, 1 - Alpha)
                           : float(1 -
                                   UKismetMathLibrary::Ease(0, 1, Alpha, Media.FeedbackEasing, Media.FeedbackExponent));
            });
    }
    ImGui::PopID();
    if (Type == FAoESelectionFragment::StaticStruct())
    {
        auto &Selection = *static_cast<FAoESelectionFragment *>(Data);
        if (Selection.HasLegacyRules())
        {
            ImGui::TextWrapped("Legacy selection restrictions are active. Configure equivalent target preset "
                               "processors before removing them.");
            if (ImGui::Button("Use preset rules only"))
                Selection.ClearLegacyRules();
        }
    }
    for (TFieldIterator<FProperty> It(Type); It; ++It)
    {
        auto *Property = *It;
        if (!Property->HasAnyPropertyFlags(CPF_Edit) || !VisibleDraftField(Type, Data, Property->GetFName()))
            continue;
        if (HideUnmodifiedDraftField(Property, Property->ContainerPtrToValuePtr<void>(Data),
                                     Path + TEXT(".") + Property->GetName()))
            continue;
        FString Label = FName::NameToDisplayString(Property->GetName(), Property->IsA<FBoolProperty>());
#if WITH_EDITOR
        Label = Property->GetDisplayNameText().ToString();
#endif
        if (Type == FAoENiagaraParameter::StaticStruct() && Property->GetFName() == TEXT("FragmentBinding"))
        {
            auto &Parameter = *static_cast<FAoENiagaraParameter *>(Data);
            const auto *BindingEnum = StaticEnum<EAoEFragmentBinding>();
            if (ImGui::BeginCombo("Fragment binding", TCHAR_TO_UTF8(*BindingEnum->GetDisplayNameTextByValue(int64(Parameter.FragmentBinding)).ToString())))
            {
                for (int32 BindingIndex = 0; BindingIndex < BindingEnum->NumEnums() - 1; ++BindingIndex)
                {
                    const auto Candidate = EAoEFragmentBinding(BindingEnum->GetValueByIndex(BindingIndex));
                    if (!GASC_AoENiagara::Compatible(Parameter.Type, Candidate)) continue;
                    if (ImGui::Selectable(TCHAR_TO_UTF8(*BindingEnum->GetDisplayNameTextByIndex(BindingIndex).ToString()), Parameter.FragmentBinding == Candidate))
                        Parameter.FragmentBinding = Candidate;
                }
                ImGui::EndCombo();
            }
            continue;
        }
        if (Type == FAoEPresentationPurposeGroup::StaticStruct() && Property->GetFName() == TEXT("bAllowEndEffectsToFinish"))
            Label = TEXT("Play Ending Effects");
        if (Type == FCurveTableRowHandle::StaticStruct() && Property->GetFName() == TEXT("RowName"))
        {
            auto &Handle = *static_cast<FCurveTableRowHandle *>(Data);
            TArray<FName> Rows;
            if (ActiveScalableFloat && !ActiveScalableFloat->RegistryType.GetName().IsNone())
            {
                if (auto *RegistrySubsystem = UDataRegistrySubsystem::Get())
                    if (auto *Registry = RegistrySubsystem->GetRegistryForType(ActiveScalableFloat->RegistryType.GetName())) Registry->GetItemNames(Rows);
            }
            else if (Handle.CurveTable) Handle.CurveTable->GetRowMap().GetKeys(Rows);
            DrawNameChoices(Path + TEXT(".RowName"), Label, Rows, Handle.RowName, Buffers);
            if (!Handle.RowName.IsNone() && !Rows.Contains(Handle.RowName)) ImGui::TextDisabled("Selected row is unavailable in the current table/registry.");
            continue;
        }
        if (Type == FAoEPresentationPurposeGroup::StaticStruct() && Property->GetFName() == TEXT("Purposes"))
        {
            auto &Presentation = *static_cast<FAoEPresentationPurposeGroup *>(Data);
            ImGui::TextUnformatted("Playback Purposes");
            ImGui::PushID(TCHAR_TO_UTF8(*(Path + TEXT(".Events"))));
            const UEnum *TriggerEnum = StaticEnum<EAoETrigger>();
            for (int32 TriggerIndex = 0; TriggerIndex < TriggerEnum->NumEnums() - 1; ++TriggerIndex)
            {
                const auto Trigger = static_cast<EAoETrigger>(TriggerEnum->GetValueByIndex(TriggerIndex));
                const int32 PurposeBit = 1 << uint8(Trigger);
                bool bSelected = (Presentation.Purposes & PurposeBit) != 0;
                const FString PurposeLabel =
                    Trigger == EAoETrigger::Ended
                        ? TEXT("On End / Destruction")
                        : TEXT("On ") + TriggerEnum->GetDisplayNameTextByIndex(TriggerIndex).ToString();
                if (ImGui::Checkbox(TCHAR_TO_UTF8(*PurposeLabel), &bSelected))
                {
                    if (bSelected)
                        Presentation.Purposes |= PurposeBit;
                    else
                        Presentation.Purposes &= ~PurposeBit;
                }
                TriggerTooltip(Trigger);
            }
            ImGui::TextWrapped("Activation and ending suppress this array's pulse playback in the same frame. "
                               "Ending respects the AoE end-reason policy; silent destruction plays nothing.");
            ImGui::PopID();
            continue;
        }
        if (Type->IsChildOf(FAoEResourceFragment::StaticStruct()))
        {
            if (Property->GetFName() == TEXT("DamageType"))
            {
                DrawGameplayTagPicker(Path + TEXT(".DamageType"), Label, TEXT("Damage.Type"),
                                      Property->ContainerPtrToValuePtr<FGameplayTag>(Data), nullptr, Buffers);
                continue;
            }
            if (Property->GetFName() == TEXT("GrantedTags"))
            {
                DrawGameplayTagPicker(Path + TEXT(".GrantedTags"), Label, FString(), nullptr,
                                      Property->ContainerPtrToValuePtr<FGameplayTagContainer>(Data), Buffers);
                continue;
            }
            const bool Healing = Type->IsChildOf(FAoEHealingFragment::StaticStruct());
            if (Property->GetFName() == TEXT("Amount"))
                Label = Healing ? TEXT("Healing Value") : TEXT("Damage Value");
            if (Property->GetFName() == TEXT("ManualAmount"))
                Label = Healing ? TEXT("Manual Pulse Healing Value") : TEXT("Manual Pulse Damage Value");
        }
        if (Type == FAoEMediaEntry::StaticStruct() &&
            (Property->GetFName() == TEXT("Asset") || Property->GetFName() == TEXT("ActorClass") ||
             Property->GetFName() == TEXT("ShakeClass")))
        {
            DrawMediaAssetPicker(*static_cast<FAoEMediaEntry *>(Data), Path + TEXT(".") + Property->GetName(), Label,
                                 Buffers);
            continue;
        }
        if (Type == FAoEEffectEntry::StaticStruct() && Property->GetFName() == TEXT("Effect"))
        {
            auto &EffectEntry = *static_cast<FAoEEffectEntry *>(Data);
            FSoftObjectPath SelectedPath = EffectEntry.Effect.ToSoftObjectPath();
            if (DrawSoftAssetPicker(EAoEMediaKind::Actor, UGameplayEffect::StaticClass(), SelectedPath,
                                    Path + TEXT(".Effect"), Label, Buffers))
                EffectEntry.Effect = TSoftClassPtr<UGameplayEffect>(SelectedPath);
            continue;
        }
        if (Type == FAoEAbilityEntry::StaticStruct() && Property->GetFName() == TEXT("Ability"))
        {
            auto &AbilityEntry = *static_cast<FAoEAbilityEntry *>(Data);
            FSoftObjectPath SelectedPath = AbilityEntry.Ability.ToSoftObjectPath();
            if (DrawSoftAssetPicker(EAoEMediaKind::Actor, UGameplayAbility::StaticClass(), SelectedPath,
                                    Path + TEXT(".Ability"), Label, Buffers))
                AbilityEntry.Ability = TSoftClassPtr<UGameplayAbility>(SelectedPath);
            continue;
        }
        ImGui::BeginDisabled(Property->HasAnyPropertyFlags(CPF_EditConst));
        DrawDraftField(Property, Property->ContainerPtrToValuePtr<void>(Data), Path + TEXT(".") + Property->GetName(),
                       Label, Buffers, AssetLoads, Error, Depth);
        ImGui::EndDisabled();
    }
}
void DrawDraftField(FProperty *Property, void *Value, const FString &Path, const FString &Label,
                    TMap<FString, TArray<ANSICHAR>> &Buffers, TMap<FString, TSharedPtr<FStreamableHandle>> &AssetLoads,
                    FString &Error, int32 Depth)
{
    if (HideUnmodifiedDraftField(Property, Value, Path))
        return;
    ImGui::PushID(TCHAR_TO_UTF8(*Path));
    const auto Name = StringCast<ANSICHAR>(*Label);
    UEnum *Enum = nullptr;
    FNumericProperty *Underlying = nullptr;
    if (auto *EnumProperty = CastField<FEnumProperty>(Property))
    {
        Enum = EnumProperty->GetEnum();
        Underlying = EnumProperty->GetUnderlyingProperty();
    }
    else if (auto *ByteProperty = CastField<FByteProperty>(Property); ByteProperty && ByteProperty->Enum)
    {
        Enum = ByteProperty->Enum;
        Underlying = ByteProperty;
    }
    if (auto *SoftProperty = CastField<FSoftObjectProperty>(Property))
    {
        const auto *ClassProperty = CastField<FSoftClassProperty>(Property);
        UClass *ExpectedClass = ClassProperty ? ClassProperty->MetaClass.Get() : SoftProperty->PropertyClass.Get();
        FSoftObjectPath SelectedPath = SoftProperty->GetPropertyValue(Value).ToSoftObjectPath();
        if (DrawSoftAssetPicker(EAoEMediaKind::Actor, ExpectedClass, SelectedPath, Path, Label, Buffers,
                                ClassProperty != nullptr))
            SoftProperty->SetPropertyValue(Value, FSoftObjectPtr(SelectedPath));
        DraftTooltip(Property);
    }
    else if (auto *ObjectProperty = CastField<FObjectPropertyBase>(Property))
    {
        const auto *ClassProperty = CastField<FClassProperty>(Property);
        UClass *ExpectedClass = ClassProperty ? ClassProperty->MetaClass.Get() : ObjectProperty->PropertyClass.Get();
        const bool bWorldObject = !ClassProperty && (ExpectedClass->IsChildOf(AActor::StaticClass()) || ExpectedClass->IsChildOf(UActorComponent::StaticClass()));
        const bool bAbilityInstance = !ClassProperty && ExpectedClass->IsChildOf(UGameplayAbility::StaticClass());
        if (bWorldObject || bAbilityInstance)
        {
            UObject *SelectedObject = ObjectProperty->GetObjectPropertyValue(Value);
            if (ImGui::BeginCombo(Name.Get(), IsValid(SelectedObject) ? TCHAR_TO_UTF8(*SelectedObject->GetPathName()) : "None"))
            {
                auto &Search = Buffers.FindOrAdd(Path + TEXT(".ObjectSearch"));
                if (Search.IsEmpty()) Search.SetNumZeroed(256);
                ImGui::InputText("Search", Search.GetData(), Search.Num());
                TArray<FString> Tokens;
                FString(UTF8_TO_TCHAR(Search.GetData())).ParseIntoArrayWS(Tokens);
                if (ImGui::Selectable("None", !IsValid(SelectedObject))) ObjectProperty->SetObjectPropertyValue(Value, nullptr);
                TArray<UObject *> Options;
                if (bWorldObject)
                {
                    for (TObjectIterator<UObject> ObjectIterator; ObjectIterator; ++ObjectIterator)
                        if (IsValid(*ObjectIterator) && ObjectIterator->IsA(ExpectedClass) && !ObjectIterator->IsTemplate() &&
                            ActiveDraftWorld && ObjectIterator->GetWorld() == ActiveDraftWorld) Options.Add(*ObjectIterator);
                }
                else if (ActiveDraftSpawn)
                {
                    for (AActor *Actor : {ActiveDraftSpawn->Instigator.Get(), ActiveDraftSpawn->Owner.Get()})
                        if (auto *AbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor))
                            for (const auto &Spec : AbilitySystem->GetActivatableAbilities())
                                for (UGameplayAbility *Ability : Spec.GetAbilityInstances())
                                    if (IsValid(Ability) && Ability->IsActive() && Ability->IsA(ExpectedClass)) Options.AddUnique(Ability);
                }
                Options.Sort([](const UObject &Left, const UObject &Right) { return Left.GetPathName() < Right.GetPathName(); });
                for (UObject *Option : Options)
                    if (MatchesAssetSearch(Option->GetPathName(), Tokens))
                        if (ImGui::Selectable(TCHAR_TO_UTF8(*Option->GetPathName()), Option == SelectedObject)) ObjectProperty->SetObjectPropertyValue(Value, Option);
                ImGui::EndCombo();
            }
            DraftTooltip(Property);
            ImGui::PopID();
            return;
        }
        CommitDraftAssetLoad(Property, Value, Path, AssetLoads, Error, Depth);
        FSoftObjectPath SelectedPath(ObjectProperty->GetObjectPropertyValue(Value));
        if (const auto *PendingLoad = AssetLoads.Find(Path); PendingLoad && PendingLoad->IsValid())
        {
            TArray<FSoftObjectPath> RequestedPaths;
            (*PendingLoad)->GetRequestedAssets(RequestedPaths);
            if (!RequestedPaths.IsEmpty()) SelectedPath = RequestedPaths[0];
        }
        if (DrawSoftAssetPicker(EAoEMediaKind::Actor, ExpectedClass, SelectedPath, Path, Label, Buffers,
                                ClassProperty != nullptr))
        {
            AssetLoads.Remove(Path);
            if (SelectedPath.IsNull())
                ObjectProperty->SetObjectPropertyValue(Value, nullptr);
            else if (UObject *LoadedAsset = SelectedPath.ResolveObject())
                ObjectProperty->SetObjectPropertyValue(Value, LoadedAsset);
            else
            {
                auto LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(SelectedPath);
                if (LoadHandle)
                    AssetLoads.Add(Path, MoveTemp(LoadHandle));
                else
                    Error = TEXT("Could not request asset for ") + Label;
            }
        }
        if (const auto *PendingLoad = AssetLoads.Find(Path); PendingLoad && PendingLoad->IsValid())
            ImGui::ProgressBar((*PendingLoad)->GetProgress(), ImVec2(-1, 0), "Loading selected asset...");
        DraftTooltip(Property);
    }
    else if (Enum)
    {
        const int64 Current = Underlying->GetSignedIntPropertyValue(Value);
        if (ImGui::BeginCombo(Name.Get(), TCHAR_TO_UTF8(*Enum->GetDisplayNameTextByValue(Current).ToString())))
        {
            for (int32 EnumIndex = 0; EnumIndex < Enum->NumEnums() - 1; ++EnumIndex)
            {
#if WITH_EDITOR
                if (Enum->HasMetaData(TEXT("Hidden"), EnumIndex))
                    continue;
#endif
                const FName Field = Property->GetFName();
                const FString EnumValue = Enum->GetNameStringByIndex(EnumIndex);
                if (Field == TEXT("Pattern") && Property->GetOwnerStruct() == FAoEChildSpawnFragment::StaticStruct() &&
                    (EnumValue == TEXT("Explicit") || EnumValue == TEXT("Spline")))
                    continue;
                if ((Field == TEXT("Recipients") && EnumValue == TEXT("Explicit")) ||
                    (Field == TEXT("OnSearchExhausted") && EnumValue == TEXT("Reacquire")))
                    continue;
                if (ImGui::Selectable(TCHAR_TO_UTF8(*Enum->GetDisplayNameTextByIndex(EnumIndex).ToString()),
                                      Enum->GetValueByIndex(EnumIndex) == Current))
                    Underlying->SetIntPropertyValue(Value, Enum->GetValueByIndex(EnumIndex));
                if (Enum == StaticEnum<EAoETrigger>())
                    TriggerTooltip(static_cast<EAoETrigger>(Enum->GetValueByIndex(EnumIndex)));
            }
            ImGui::EndCombo();
        }
        DraftTooltip(Property);
    }
    else if (auto *BoolProperty = CastField<FBoolProperty>(Property))
    {
        bool BoolValue = BoolProperty->GetPropertyValue(Value);
        if (ImGui::Checkbox(Name.Get(), &BoolValue))
            BoolProperty->SetPropertyValue(Value, BoolValue);
        DraftTooltip(Property);
    }
    else if (auto *NumericProperty = CastField<FNumericProperty>(Property))
    {
        if (NumericProperty->IsFloatingPoint())
        {
            double FloatingValue = NumericProperty->GetFloatingPointPropertyValue(Value);
            if (ImGui::InputDouble(Name.Get(), &FloatingValue))
                NumericProperty->SetFloatingPointPropertyValue(Value, FloatingValue);
        }
        else
        {
            int64 IntegerValue = NumericProperty->GetSignedIntPropertyValue(Value);
            if (ImGui::InputScalar(Name.Get(), ImGuiDataType_S64, &IntegerValue))
                NumericProperty->SetIntPropertyValue(Value, IntegerValue);
        }
        DraftTooltip(Property);
    }
    else if (auto *ArrayProperty = CastField<FArrayProperty>(Property); ArrayProperty && Depth < 8)
    {
        FScriptArrayHelper Array(ArrayProperty, Value);
        const bool Open = ImGui::TreeNode(Name.Get(), "%s [%d]", Name.Get(), Array.Num());
        DraftTooltip(Property);
        if (Open)
        {
            if (ImGui::Button("Add entry"))
            {
                Array.AddValue();
                Buffers.Reset();
                AssetLoads.Reset();
            }
            for (int32 ElementIndex = 0; ElementIndex < Array.Num(); ++ElementIndex)
            {
                ImGui::PushID(ElementIndex);
                if (ImGui::SmallButton("Remove"))
                {
                    Array.RemoveValues(ElementIndex);
                    Buffers.Reset();
                    AssetLoads.Reset();
                    ImGui::PopID();
                    break;
                }
                ImGui::SameLine();
                DrawDraftField(ArrayProperty->Inner, Array.GetRawPtr(ElementIndex),
                               Path + FString::Printf(TEXT("[%d]"), ElementIndex),
                               FString::Printf(TEXT("Entry %d"), ElementIndex), Buffers, AssetLoads, Error, Depth + 1);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }
    else if (auto *QueryProperty = CastField<FStructProperty>(Property);
             QueryProperty && QueryProperty->Struct == FGameplayTagQuery::StaticStruct())
    {
        auto &Query = *static_cast<FGameplayTagQuery *>(Value);
        if (ImGui::TreeNode(Name.Get()))
        {
            if (ImGui::Button("Clear query")) Query.Clear();
            if (Query.IsEmpty())
            {
                ImGui::TextDisabled("Empty query: no restriction.");
                if (ImGui::Button("Create query"))
                {
                    FGameplayTagQueryExpression Root;
                    Root.AllTagsMatch();
                    Query.Build(Root);
                }
            }
            else
            {
                FGameplayTagQueryExpression Root;
                Query.GetQueryExpr(Root);
                if (DrawQueryExpression(Root, Path, Buffers)) Query.Build(Root);
                ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Query.GetDescription()));
                ImGui::TextDisabled("Switching a condition group to tag matching replaces its child conditions.");
            }
            ImGui::TreePop();
        }
        DraftTooltip(Property);
    }
    else if (auto *CurveProperty = CastField<FStructProperty>(Property);
             CurveProperty && CurveProperty->Struct == FRichCurve::StaticStruct())
    {
        if (ImGui::TreeNode(Name.Get())) { DrawRichCurve(*static_cast<FRichCurve *>(Value), Error); ImGui::TreePop(); }
        DraftTooltip(Property);
    }
    else if (auto *RegistryProperty = CastField<FStructProperty>(Property);
             RegistryProperty && RegistryProperty->Struct == FDataRegistryType::StaticStruct())
    {
        auto &RegistryType = *static_cast<FDataRegistryType *>(Value);
        TArray<FName> Names;
        if (auto *Subsystem = UDataRegistrySubsystem::Get())
        {
            TArray<UDataRegistry *> Registries;
            Subsystem->GetAllRegistries(Registries);
            for (auto *Registry : Registries)
                if (Registry && (!ActiveScalableFloat || (Registry->GetItemStruct() && Registry->GetItemStruct()->IsChildOf(FRealCurve::StaticStruct()))))
                    Names.AddUnique(Registry->GetRegistryType());
        }
        FName Selected = RegistryType.GetName();
        if (DrawNameChoices(Path, Label, Names, Selected, Buffers)) RegistryType = FDataRegistryType(Selected);
        DraftTooltip(Property);
    }
    else if (auto *SocketNameProperty = CastField<FNameProperty>(Property);
             SocketNameProperty && Property->GetOwnerStruct() == FAoESpawnRequest::StaticStruct() &&
             Property->GetFName() == TEXT("Socket") && ActiveDraftSpawn && IsValid(ActiveDraftSpawn->Anchor))
    {
        TArray<FComponentSocketDescription> SocketDescriptions;
        ActiveDraftSpawn->Anchor->QuerySupportedSockets(SocketDescriptions);
        TArray<FName> Names;
        for (const auto &Socket : SocketDescriptions) Names.AddUnique(Socket.Name);
        FName Selected = SocketNameProperty->GetPropertyValue(Value);
        if (DrawNameChoices(Path, Label, Names, Selected, Buffers)) SocketNameProperty->SetPropertyValue(Value, Selected);
        DraftTooltip(Property);
    }
    else if (auto *TagProperty = CastField<FStructProperty>(Property);
             TagProperty && (TagProperty->Struct == FGameplayTag::StaticStruct() || TagProperty->Struct == FGameplayTagContainer::StaticStruct()))
    {
        FString RootFilter;
        // Metadata is not retained in all packaged configurations; native event fields still use
        // their intended hierarchy in Development builds.
        if (Property->GetOwnerStruct() == FAoEEventsFragment::StaticStruct()) RootFilter = TEXT("Event.Gameplay.AreaOfEffect");
#if WITH_EDITOR
        if (Property->HasMetaData(TEXT("Categories"))) RootFilter = Property->GetMetaData(TEXT("Categories"));
#endif
        DrawGameplayTagPicker(Path, Label, RootFilter,
            TagProperty->Struct == FGameplayTag::StaticStruct() ? static_cast<FGameplayTag *>(Value) : nullptr,
            TagProperty->Struct == FGameplayTagContainer::StaticStruct() ? static_cast<FGameplayTagContainer *>(Value) : nullptr,
            Buffers);
        DraftTooltip(Property);
    }
    else if (auto *StructProperty = CastField<FStructProperty>(Property);
             StructProperty && Depth < 8 && StructProperty->Struct != FGameplayTag::StaticStruct() &&
             StructProperty->Struct != FGameplayTagContainer::StaticStruct() &&
             StructProperty->Struct != FGameplayTagQuery::StaticStruct() &&
             StructProperty->Struct != FRichCurve::StaticStruct())
    {
        const bool Open = ImGui::TreeNode(Name.Get());
        DraftTooltip(Property);
        if (Open)
        {
            if (StructProperty->Struct == TBaseStructure<FTransform>::Get())
            {
                auto &Transform = *static_cast<FTransform *>(Value);
                FVector Location = Transform.GetLocation(), Scale = Transform.GetScale3D();
                FRotator Rotation = Transform.Rotator();
                if (ImGui::InputScalarN("Location", ImGuiDataType_Double, &Location.X, 3))
                    Transform.SetLocation(Location);
                if (ImGui::InputScalarN("Rotation (pitch/yaw/roll)", ImGuiDataType_Double, &Rotation.Pitch, 3))
                    Transform.SetRotation(Rotation.Quaternion());
                if (ImGui::InputScalarN("Scale", ImGuiDataType_Double, &Scale.X, 3))
                    Transform.SetScale3D(Scale);
            }
            else if (StructProperty->Struct == FRuntimeFloatCurve::StaticStruct())
            {
                DrawDraftStruct(StructProperty->Struct, Value, Path, Buffers, AssetLoads, Error, Depth + 1);
                const auto &CurveValue = *static_cast<FRuntimeFloatCurve *>(Value);
                DrawCurvePreview("Curve preview",
                                 [&](float Alpha) { return CurveValue.GetRichCurveConst()->Eval(Alpha); });
                auto *InlineCurveProperty = StructProperty->Struct->FindPropertyByName(TEXT("EditorCurveData"));
                ImGui::TextWrapped("External Curve takes precedence. Clear it to use the inline curve below.");
                DrawDraftField(InlineCurveProperty, InlineCurveProperty->ContainerPtrToValuePtr<void>(Value),
                               Path + TEXT(".EditorCurveData"), TEXT("Inline Curve"), Buffers, AssetLoads, Error,
                               Depth + 1);
            }
            else
                DrawDraftStruct(StructProperty->Struct, Value, Path, Buffers, AssetLoads, Error, Depth + 1);
            ImGui::TreePop();
        }
    }
    else if (Property->IsA<FStrProperty>() || Property->IsA<FNameProperty>() || Property->IsA<FTextProperty>())
    {
        auto &Buffer = Buffers.FindOrAdd(Path);
        if (Buffer.IsEmpty())
        {
            FString Text;
            if (auto *StringProperty = CastField<FStrProperty>(Property)) Text = StringProperty->GetPropertyValue(Value);
            else if (auto *NameProperty = CastField<FNameProperty>(Property)) Text = NameProperty->GetPropertyValue(Value).ToString();
            else Text = CastFieldChecked<FTextProperty>(Property)->GetPropertyValue(Value).ToString();
            const auto Utf8 = StringCast<ANSICHAR>(*Text);
            Buffer.SetNumZeroed(FMath::Max(1024, Utf8.Length() + 256));
            FCStringAnsi::Strncpy(Buffer.GetData(), Utf8.Get(), Buffer.Num());
        }
        if (ImGui::InputText(Name.Get(), Buffer.GetData(), Buffer.Num(), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            const FString Text(UTF8_TO_TCHAR(Buffer.GetData()));
            if (auto *StringProperty = CastField<FStrProperty>(Property)) StringProperty->SetPropertyValue(Value, Text);
            else if (auto *NameProperty = CastField<FNameProperty>(Property)) NameProperty->SetPropertyValue(Value, FName(*Text));
            else CastFieldChecked<FTextProperty>(Property)->SetPropertyValue(Value, FText::FromString(Text));
        }
        DraftTooltip(Property);
    }
    else
    {
        // Do not present unknown structured values as editable serialization. Preserve them intact.
        ImGui::TextDisabled("%s: no typed editor for %s (value preserved)", Name.Get(), TCHAR_TO_UTF8(*Property->GetCPPType()));
        DraftTooltip(Property);
    }
    ImGui::PopID();
}
} // namespace
void FGASC_AoEDebugPanel::DrawFragmentEditor(const FAoESpawnRequest &SpawnSettings)
{
    if (!FragmentEditDraft.IsValid() || FragmentEditDraft->Fragments.IsEmpty()) return;
    TGuardValue<UWorld *> WorldScope(ActiveDraftWorld, World.Get());
    TGuardValue<const FAoESpawnRequest *> SpawnScope(ActiveDraftSpawn, &SpawnSettings);
    TGuardValue<bool> FilterScope(bFilterUnmodifiedDraftFields, false);
    TGuardValue<TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> *> LoadScope(ActiveDraftSoftLoads, &FragmentEditSoftLoads);
    ImGui::PushID("LiveFragmentCopy");
    auto &Fragment = FragmentEditDraft->Fragments[0];
    if (ImGui::TreeNodeEx("Edited fragment parameters", ImGuiTreeNodeFlags_DefaultOpen))
    {
        DrawDraftStruct(Fragment.Data.GetScriptStruct(), Fragment.Data.GetMutableMemory(), TEXT("LiveFragment"),
            FragmentEditBuffers, FragmentEditLoads, Error, 0);
        ImGui::TreePop();
    }
    FragmentEditDraft->RefreshLoadedNiagaraParameters();
    const auto References = GASC_AoEDebugAuthoring::CollectSoftReferences(FragmentEditDraft->Fragments);
    for (auto Iterator = FragmentEditSoftLoads.CreateIterator(); Iterator; ++Iterator)
        if (!References.Contains(Iterator.Key()))
        {
            if (Iterator.Value() && !Iterator.Value()->HasLoadCompleted()) Iterator.Value()->CancelHandle();
            Iterator.RemoveCurrent();
        }
    ImGui::PopID();
}
void FGASC_AoEDebugPanel::DrawDraftBuilder(UGASC_AoEDefinition *, const FAoESpawnRequest &SpawnSettings)
{
    TGuardValue<UWorld *> WorldScope(ActiveDraftWorld, World.Get());
    TGuardValue<const FAoESpawnRequest *> SpawnScope(ActiveDraftSpawn, &SpawnSettings);
    if (!Draft.IsValid())
        Draft.Reset(NewObject<UGASC_AoEDefinition>());
    ImGui::TextWrapped("Draft changes affect future spawns. Asset references use typed fuzzy-search dropdowns. "
                       "Tags, queries, curves and runtime references use typed controls. Text fields commit with Enter.");
    if (ImGui::Button("New empty draft"))
    {
        Draft.Reset(NewObject<UGASC_AoEDefinition>());
        DraftBaseline.Reset();
        DraftTextBuffers.Reset();
        DraftAssetLoads.Reset();
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy selected definition"))
        if (auto *Copy = GASC_AoEDebugAuthoring::CopyDefinition(SpawnSettings.Definition, Error))
        {
            Draft.Reset(Copy);
            DraftBaseline.Reset(DuplicateObject<UGASC_AoEDefinition>(Copy, GetTransientPackage()));
            DraftTextBuffers.Reset();
            DraftAssetLoads.Reset();
        }
    if (DraftLoadingDefinition.Get() != Draft.Get())
    {
        DraftLoadingDefinition = Draft.Get();
        DraftSoftAssetLoads.Reset();
        DraftValidationSignature.Reset();
        bDraftValidationPending = bDraftValidated = false;
        DraftRenderPreparation.Reset();
    }
    TGuardValue<TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> *> AssetLoadScope(ActiveDraftSoftLoads, &DraftSoftAssetLoads);
    ImGui::Checkbox("Show only modified properties", &bOnlyModifiedDraftProperties);
    ImGui::TextDisabled("Compared with the copied definition; new fragments show all properties.");
    TGuardValue<bool> FilterScope(bFilterUnmodifiedDraftFields,
                                  bOnlyModifiedDraftProperties && DraftBaseline.IsValid());
    DraftBaselineValues.Reset();
    if (DraftBaseline.IsValid())
        for (const auto &BaselineEntry : DraftBaseline->Fragments)
            if (BaselineEntry.Data.IsValid() && Draft->Fragments.ContainsByPredicate([&](const auto &CurrentEntry) {
                    return CurrentEntry.Id == BaselineEntry.Id &&
                           CurrentEntry.Data.GetScriptStruct() == BaselineEntry.Data.GetScriptStruct();
                }))
                for (TFieldIterator<FProperty> Field(BaselineEntry.Data.GetScriptStruct()); Field; ++Field)
                    IndexDraftBaseline(*Field, Field->ContainerPtrToValuePtr<void>(BaselineEntry.Data.GetMemory()),
                                       BaselineEntry.Id.ToString() + TEXT(".") + Field->GetName());
    if (!DraftAssetLoads.IsEmpty())
        for (auto &FragmentEntry : Draft->Fragments)
            if (FragmentEntry.Data.IsValid())
                for (TFieldIterator<FProperty> PropertyIterator(FragmentEntry.Data.GetScriptStruct()); PropertyIterator;
                     ++PropertyIterator)
                    CommitDraftAssetLoad(
                        *PropertyIterator,
                        PropertyIterator->ContainerPtrToValuePtr<void>(FragmentEntry.Data.GetMutableMemory()),
                        FragmentEntry.Id.ToString() + TEXT(".") + PropertyIterator->GetName(), DraftAssetLoads, Error,
                        0);
    TArray<UScriptStruct *> Types;
    for (TObjectIterator<UScriptStruct> It; It; ++It)
        if (It->IsChildOf(FAoEFragment::StaticStruct()) && *It != FAoEFragment::StaticStruct() &&
            *It != FAoEResourceFragment::StaticStruct())
            Types.Add(*It);
    Types.Sort([](const UScriptStruct &LeftType, const UScriptStruct &RightType) {
        return LeftType.GetName() < RightType.GetName();
    });
    DraftTypeIndex = FMath::Clamp(DraftTypeIndex, 0, FMath::Max(0, Types.Num() - 1));
    if (ImGui::BeginCombo("Fragment type", Types.IsValidIndex(DraftTypeIndex)
                                               ? TCHAR_TO_UTF8(*DraftStructLabel(Types[DraftTypeIndex]))
                                               : "None"))
    {
        for (int32 TypeIndex = 0; TypeIndex < Types.Num(); ++TypeIndex)
            if (ImGui::Selectable(TCHAR_TO_UTF8(*DraftStructLabel(Types[TypeIndex])),
                                  TypeIndex == DraftTypeIndex))
                DraftTypeIndex = TypeIndex;
        ImGui::EndCombo();
    }
    if (Types.IsValidIndex(DraftTypeIndex) && ImGui::Button("Add fragment"))
        GASC_AoEDebugAuthoring::AddFragment(Draft.Get(), Types[DraftTypeIndex], Error);
    if (bFilterUnmodifiedDraftFields)
        for (const auto &BaselineEntry : DraftBaseline->Fragments)
            if (!Draft->Fragments.ContainsByPredicate(
                    [&](const auto &CurrentEntry) { return CurrentEntry.Id == BaselineEntry.Id; }))
                ImGui::TextDisabled(
                    "Removed fragment: %s",
                    TCHAR_TO_UTF8(*DraftStructLabel(BaselineEntry.Data.GetScriptStruct())));
    TArray<FSoftObjectPath> PreviousNiagara;
    for (const auto &FragmentEntry : Draft->Fragments)
        if (const auto *PresentationFragment = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
            for (const auto *MediaArray : PresentationFragment->GetMediaArrays())
            for (const auto &MediaEntry : *MediaArray)
                if (MediaEntry.Kind == EAoEMediaKind::Niagara)
                    PreviousNiagara.Add(MediaEntry.Asset.ToSoftObjectPath());
    for (int32 FragmentEntryIndex = 0; FragmentEntryIndex < Draft->Fragments.Num(); ++FragmentEntryIndex)
    {
        auto &FragmentEntry = Draft->Fragments[FragmentEntryIndex];
        if (bFilterUnmodifiedDraftFields &&
            DraftBaseline->Fragments.ContainsByPredicate([&](const auto &BaselineEntry) {
                return BaselineEntry.Id == FragmentEntry.Id && BaselineEntry.Data == FragmentEntry.Data;
            }))
            continue;
        ImGui::PushID(FragmentEntryIndex);
        if (ImGui::SmallButton("Remove fragment"))
        {
            Draft->Fragments.RemoveAt(FragmentEntryIndex);
            DraftTextBuffers.Reset();
            DraftAssetLoads.Reset();
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();
        if (FragmentEntry.Data.IsValid() &&
            ImGui::TreeNode(TCHAR_TO_UTF8(*DraftStructLabel(FragmentEntry.Data.GetScriptStruct()))))
        {
            DrawDraftStruct(FragmentEntry.Data.GetScriptStruct(), FragmentEntry.Data.GetMutableMemory(),
                            FragmentEntry.Id.ToString(), DraftTextBuffers, DraftAssetLoads, Error, 0);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    TArray<FSoftObjectPath> CurrentNiagara;
    for (const auto &FragmentEntry : Draft->Fragments)
        if (const auto *PresentationFragment = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
            for (const auto *MediaArray : PresentationFragment->GetMediaArrays())
            for (const auto &MediaEntry : *MediaArray)
                if (MediaEntry.Kind == EAoEMediaKind::Niagara)
                    CurrentNiagara.Add(MediaEntry.Asset.ToSoftObjectPath());
    if (CurrentNiagara != PreviousNiagara)
    {
        Draft->RefreshNiagaraParametersAsync();
        DraftTextBuffers.Reset();
        DraftAssetLoads.Reset();
    }
    if (ImGui::Button("Refresh Niagara user parameters"))
    {
        Draft->RefreshNiagaraParametersAsync();
        DraftTextBuffers.Reset();
        DraftAssetLoads.Reset();
    }
    ImGui::Separator();
    ImGui::Checkbox("Spawn draft as group", &bSpawnDraftAsGroup);
    if (bSpawnDraftAsGroup)
    {
        ImGui::TextWrapped("Each member uses this draft and the selected owner/instigator. Placement is captured when you spawn. Delay is in seconds between members; time offsets override it per member.");
        // Reuse the typed property editor and its pattern visibility rules. Spawn identity and
        // definitions come from the validated draft, not a second unvalidated asset selection.
        for (TFieldIterator<FProperty> PropertyIterator(FAoEGroupRequest::StaticStruct()); PropertyIterator; ++PropertyIterator)
        {
            FProperty *Property = *PropertyIterator;
            const FName PropertyName = Property->GetFName();
            if (PropertyName == TEXT("Spawn") || PropertyName == TEXT("Definitions") || PropertyName == TEXT("Spline") ||
                !VisibleDraftField(FAoEGroupRequest::StaticStruct(), &DraftGroupSettings, PropertyName)) continue;
            DrawDraftField(Property, Property->ContainerPtrToValuePtr<void>(&DraftGroupSettings),
                           TEXT("DraftGroup.") + Property->GetName(), Property->GetName(),
                           DraftTextBuffers, DraftAssetLoads, Error, 0);
        }
        if (DraftGroupSettings.Pattern == EAoEPattern::Spline)
        {
            if (ImGui::BeginCombo("World spline", DraftGroupSpline.IsValid() ? TCHAR_TO_UTF8(*DraftGroupSpline->GetPathName()) : "None"))
            {
                if (ImGui::Selectable("None", !DraftGroupSpline.IsValid())) DraftGroupSpline.Reset();
                for (TObjectIterator<USplineComponent> SplineIterator; SplineIterator; ++SplineIterator)
                    if (IsValid(*SplineIterator) && SplineIterator->GetWorld() == World.Get() && !SplineIterator->IsTemplate())
                        if (ImGui::Selectable(TCHAR_TO_UTF8(*SplineIterator->GetPathName()), DraftGroupSpline.Get() == *SplineIterator))
                            DraftGroupSpline = *SplineIterator;
                ImGui::EndCombo();
            }
        }
        if (LastDraftGroup.IsValid())
        {
            ImGui::Text("Last group: %s", TCHAR_TO_UTF8(*LastDraftGroup.ToString()));
            if (ImGui::Button("Cancel last draft group"))
                if (auto *CurrentWorld = World.Get())
                    if (auto *Subsystem = CurrentWorld->GetSubsystem<UGASC_AoESubsystem>()) Subsystem->CancelGroup(LastDraftGroup);
        }
    }
    auto SignatureSettings = SpawnSettings;
    SignatureSettings.Definition = nullptr; // Spawn uses the draft copy, not the selected source asset.
    SignatureSettings.Overrides.Reset();
    // Following a moving owner changes its sampled location, not the authored draft. Re-sample at
    // validation/spawn rather than invalidating a successful asset load on every movement frame.
    if (bUseOwnerPosition) SignatureSettings.Transform.SetLocation(FVector::ZeroVector);
    const FString CurrentSignature = FString::FromInt(bUseOwnerPosition) + DraftSignature(Draft.Get(), SignatureSettings);
    if (DraftValidationSignature != CurrentSignature || !DraftAssetLoads.IsEmpty())
    {
        DraftValidationSignature = CurrentSignature;
        bDraftValidationPending = bDraftValidated = false;
        DraftRenderPreparation.Reset();
    }
    const TArray<FSoftObjectPath> SoftReferences = GASC_AoEDebugAuthoring::CollectSoftReferences(Draft->Fragments);
    TArray<FSoftObjectPath> RetainedPaths = SoftReferences;
    for (const auto &LoadPair : DraftAssetLoads)
        if (LoadPair.Value)
        {
            TArray<FSoftObjectPath> RequestedPaths;
            LoadPair.Value->GetRequestedAssets(RequestedPaths);
            for (const FSoftObjectPath &RequestedPath : RequestedPaths) RetainedPaths.AddUnique(RequestedPath);
        }
    for (auto LoadIterator = DraftSoftAssetLoads.CreateIterator(); LoadIterator; ++LoadIterator)
        if (!RetainedPaths.Contains(LoadIterator.Key()))
        {
            if (LoadIterator.Value() && !LoadIterator.Value()->HasLoadCompleted())
                LoadIterator.Value()->CancelHandle();
            LoadIterator.RemoveCurrent();
        }
    if (!DraftAssetLoads.IsEmpty())
        ImGui::TextDisabled("Loading selected hard-reference assets...");
    ImGui::BeginDisabled(!DraftAssetLoads.IsEmpty());
    if (ImGui::Button("Validate draft"))
    {
        bDraftValidated = false;
        DraftRenderPreparation.Reset();
        bDraftValidationPending = true;
        Error = TEXT("Loading all draft soft references before validation...");
        for (const FSoftObjectPath &Path : SoftReferences)
            RequestDraftSoftLoad(Path);
    }
    bool bAllLoadsFinished = true;
    float TotalProgress = 0;
    for (const FSoftObjectPath &Path : SoftReferences)
    {
        const auto *Load = DraftSoftAssetLoads.Find(Path);
        const bool bFinished = Load && Load->IsValid() && (*Load)->HasLoadCompleted();
        const bool bWaiting = Load && Load->IsValid() && !bFinished;
        bAllLoadsFinished &= !bWaiting;
        TotalProgress += bWaiting ? (*Load)->GetProgress() : (Path.ResolveObject() ? 1.f : 0.f);
    }
    if (!SoftReferences.IsEmpty())
        ImGui::ProgressBar(TotalProgress / SoftReferences.Num(), ImVec2(-1, 0),
                          TotalProgress >= SoftReferences.Num() ? "Draft assets loaded" : "Draft asset loading");
    if (bDraftValidationPending && bAllLoadsFinished && !DraftRenderPreparation)
    {
        bDraftValidationPending = false;
        auto ValidationRequest = SpawnSettings;
        TArray<FAoEFragmentEntry> Resolved;
        if (GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Draft->Fragments, Error))
        {
            // Niagara discovery can add parameter fields after loading. Validate the final populated draft.
            Draft->RefreshLoadedNiagaraParameters();
            bDraftValidated = ResolveSpawnPosition(ValidationRequest) && Draft->Resolve(Resolved, Error) &&
                GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Resolved, Error);
            if (bDraftValidated)
            {
                bDraftValidated = false;
                bDraftValidationPending = true;
                DraftRenderPreparation = MakeShared<FGASC_AoEDraftPreparation>();
                DraftRenderPreparation->Start(Resolved);
                Error = TEXT("Assets loaded. Preparing shaders, Niagara and PSOs...");
            }
            DraftValidationSignature = FString::FromInt(bUseOwnerPosition) + DraftSignature(Draft.Get(), SignatureSettings);
        }
    }
    if (DraftRenderPreparation)
    {
        DraftRenderPreparation->Tick();
        ImGui::ProgressBar(DraftRenderPreparation->CompilationProgress, ImVec2(-1, 0), "Shader / Niagara compilation");
        ImGui::ProgressBar(DraftRenderPreparation->PSOProgress, ImVec2(-1, 0),
                          DraftRenderPreparation->bPSOSkipped ? "PSO preparation skipped (unavailable)" : "PSO preparation");
        ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*DraftRenderPreparation->Limitations));
        if (!DraftRenderPreparation->Error.IsEmpty())
        {
            Error = DraftRenderPreparation->Error;
            bDraftValidationPending = bDraftValidated = false;
        }
        else if (DraftRenderPreparation->IsReady())
        {
            bDraftValidationPending = false;
            bDraftValidated = true;
            Error = TEXT("Draft validated. See render preparation limitations above.");
        }
    }
    if (!bDraftValidated)
        ImGui::TextDisabled(bDraftValidationPending ? "Preparing assets and shaders; Spawn draft is disabled." :
                           "Validate the current draft successfully to enable spawning.");
    // Status text is conditional and the loading bar occupies the full row. Keep actions on
    // their own rows so successful validation cannot push them outside the window via SameLine.
    ImGui::Separator();
    ImGui::BeginDisabled(!bDraftValidated || bDraftValidationPending || !bAllLoadsFinished);
    if (ImGui::Button(bSpawnDraftAsGroup ? "Spawn draft group" : "Spawn draft"))
    {
        if (auto *Copy = GASC_AoEDebugAuthoring::CopyDefinition(Draft.Get(), Error))
        {
            auto SpawnRequest = SpawnSettings;
            SpawnRequest.Definition = Copy;
            SpawnRequest.Overrides.Reset();
            if (auto *CurrentWorld = World.Get(); CurrentWorld && !CurrentWorld->bIsTearingDown && ResolveSpawnPosition(SpawnRequest))
                if (auto *Subsystem = CurrentWorld->GetSubsystem<UGASC_AoESubsystem>();
                    Subsystem && Subsystem->IsInitialized())
                {
                    if (bSpawnDraftAsGroup)
                    {
                        auto GroupRequest = DraftGroupSettings;
                        GroupRequest.Spawn = SpawnRequest;
                        GroupRequest.Spline = DraftGroupSpline.IsValid() && DraftGroupSpline->GetWorld() == CurrentWorld ? DraftGroupSpline.Get() : nullptr;
                        LastDraftGroup = Subsystem->SpawnGroup(GroupRequest, {});
                        Error = LastDraftGroup.IsValid() ? TEXT("Draft group scheduled.") :
                            TEXT("Invalid group: count must be 1-1024, delay/ordered time offsets nonnegative, explicit transforms nonempty, and spline placement needs a world spline.");
                    }
                    else if (auto *Instance = Subsystem->Spawn(SpawnRequest))
                    {
                        Selected = Instance->Handle.Id;
                        HistoryIndex = -1;
                        Error = Instance->LastError;
                    }
                }
        }
    }
    ImGui::EndDisabled();
#if WITH_EDITOR
    if (ImGui::Button("Save draft as data asset..."))
        bSaveDraftRequested = true;
#else
    ImGui::TextDisabled("Save as data asset is available in the Unreal Editor / PIE.");
#endif
    ImGui::EndDisabled();
}
#else
void FGASC_AoEDebugPanel::DrawFragmentEditor(const FAoESpawnRequest &) {}
void FGASC_AoEDebugPanel::DrawDraftBuilder(UGASC_AoEDefinition *, const FAoESpawnRequest &)
{
}
#endif
