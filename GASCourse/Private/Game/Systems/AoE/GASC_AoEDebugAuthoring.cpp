#include "Game/Systems/AoE/GASC_AoEDebugAuthoring.h"
#include "UObject/UnrealType.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif
UGASC_AoEDefinition *GASC_AoEDebugAuthoring::CopyDefinition(const UGASC_AoEDefinition *Source, FString &Error)
{
    TArray<FAoEFragmentEntry> Entries;
    if (!Source || !Source->Resolve(Entries, Error))
        return nullptr;
    auto *Copy = NewObject<UGASC_AoEDefinition>(GetTransientPackage());
    Copy->Fragments = MoveTemp(Entries);
    return Copy;
}
bool GASC_AoEDebugAuthoring::AddFragment(UGASC_AoEDefinition *Draft, UScriptStruct *Type, FString &Error)
{
    if (!Draft || !Type || Type == FAoEFragment::StaticStruct() || Type == FAoEResourceFragment::StaticStruct() ||
        !Type->IsChildOf(FAoEFragment::StaticStruct()))
    {
        Error = TEXT("Choose a concrete AoE fragment type.");
        return false;
    }
    FAoEFragmentEntry Entry;
    Entry.Data.InitializeAs(Type);
    Draft->Fragments.Add(MoveTemp(Entry));
    Draft->EnsureFragmentIds();
    Error.Reset();
    return true;
}
#if WITH_EDITOR
bool GASC_AoEDebugAuthoring::SaveAsset(const UGASC_AoEDefinition *Draft, const FString &PackageName, FString &Error)
{
    TArray<FAoEFragmentEntry> Entries;
    if (!Draft || !Draft->Resolve(Entries, Error))
        return false;
    FText PathError;
    if (!PackageName.StartsWith(TEXT("/Game/")) ||
        !FPackageName::IsValidLongPackageName(PackageName, false, &PathError))
    {
        Error = TEXT("Choose a valid project Content folder and asset name under /Game/.");
        return false;
    }
    if (FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName))
    {
        Error = TEXT("An asset/package already exists at that path. Choose a new name.");
        return false;
    }
    auto *Package = CreatePackage(*PackageName);
    auto *Asset = NewObject<UGASC_AoEDefinition>(Package, FName(*FPackageName::GetLongPackageAssetName(PackageName)),
                                                 RF_Public | RF_Standalone | RF_Transactional);
    Asset->Fragments = MoveTemp(Entries);
    Asset->MarkPackageDirty();
    FAssetRegistryModule::AssetCreated(Asset);
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    Args.SaveFlags = SAVE_NoError;
    const FString Filename =
        FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
    if (!UPackage::SavePackage(Package, Asset, *Filename, Args))
    {
        Error = TEXT("Asset exists in the editor but could not be saved to disk. Check the folder and save it from the "
                     "Content Browser.");
        return false;
    }
    Error = TEXT("Saved ") + PackageName;
    return true;
}
#endif
bool GASC_AoEDebugAuthoring::PromptSave(const UGASC_AoEDefinition *Draft, FString &Error)
{
#if WITH_EDITOR
    TArray<FAoEFragmentEntry> Entries;
    if (!Draft || !Draft->Resolve(Entries, Error))
        return false;
    FSaveAssetDialogConfig Config;
    Config.DialogTitleOverride = FText::FromString(TEXT("Save Constructed AoE As Data Asset"));
    Config.DefaultPath = TEXT("/Game/GASCourse/Game/Systems/AoE");
    Config.DefaultAssetName = TEXT("DA_AoE_Custom");
    Config.AssetClassNames.Add(UGASC_AoEDefinition::StaticClass()->GetClassPathName());
    Config.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::Disallow;
    const FString ObjectPath = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser")
                                   .Get()
                                   .CreateModalSaveAssetDialog(Config);
    if (ObjectPath.IsEmpty())
        return false;
    return SaveAsset(Draft, FPackageName::ObjectPathToPackageName(ObjectPath), Error);
#else
    Error = TEXT("Saving project data assets requires the Unreal Editor. Runtime draft spawning is available in "
                 "Development/Test.");
    return false;
#endif
}

namespace
{
void VisitDraftSoftReferences(const FProperty *Property, const void *Value,
    TFunctionRef<void(const FSoftObjectPath &, const UClass *, bool)> Visitor)
{
    if (const auto *SoftProperty = CastField<FSoftObjectProperty>(Property))
    {
        const auto *ClassProperty = CastField<FSoftClassProperty>(Property);
        Visitor(SoftProperty->GetPropertyValue(Value).ToSoftObjectPath(),
                ClassProperty ? ClassProperty->MetaClass.Get() : SoftProperty->PropertyClass.Get(), ClassProperty != nullptr);
    }
    else if (const auto *StructProperty = CastField<FStructProperty>(Property))
    {
        if (StructProperty->Struct == FSoftObjectPath::StaticStruct())
            Visitor(*static_cast<const FSoftObjectPath *>(Value), UObject::StaticClass(), false);
        else if (StructProperty->Struct == FInstancedStruct::StaticStruct())
        {
            const auto &Instance = *static_cast<const FInstancedStruct *>(Value);
            if (Instance.IsValid())
                for (TFieldIterator<FProperty> Field(Instance.GetScriptStruct()); Field; ++Field)
                    VisitDraftSoftReferences(*Field, Field->ContainerPtrToValuePtr<void>(Instance.GetMemory()), Visitor);
        }
        else
            for (TFieldIterator<FProperty> Field(StructProperty->Struct); Field; ++Field)
                VisitDraftSoftReferences(*Field, Field->ContainerPtrToValuePtr<void>(Value), Visitor);
    }
    else if (const auto *ArrayProperty = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper Array(ArrayProperty, Value);
        for (int32 Index = 0; Index < Array.Num(); ++Index)
            VisitDraftSoftReferences(ArrayProperty->Inner, Array.GetRawPtr(Index), Visitor);
    }
    else if (const auto *SetProperty = CastField<FSetProperty>(Property))
    {
        FScriptSetHelper Set(SetProperty, Value);
        for (int32 Index = 0; Index < Set.GetMaxIndex(); ++Index)
            if (Set.IsValidIndex(Index)) VisitDraftSoftReferences(SetProperty->ElementProp, Set.GetElementPtr(Index), Visitor);
    }
    else if (const auto *MapProperty = CastField<FMapProperty>(Property))
    {
        FScriptMapHelper Map(MapProperty, Value);
        for (int32 Index = 0; Index < Map.GetMaxIndex(); ++Index)
            if (Map.IsValidIndex(Index))
            {
                VisitDraftSoftReferences(MapProperty->KeyProp, Map.GetKeyPtr(Index), Visitor);
                VisitDraftSoftReferences(MapProperty->ValueProp, Map.GetValuePtr(Index), Visitor);
            }
    }
}
void VisitFragmentReferences(const TArray<FAoEFragmentEntry> &Fragments,
    TFunctionRef<void(const FSoftObjectPath &, const UClass *, bool)> Visitor)
{
    for (const FAoEFragmentEntry &Fragment : Fragments)
        if (Fragment.Operation != EAoEEditOperation::Remove && Fragment.Data.IsValid())
            for (TFieldIterator<FProperty> Field(Fragment.Data.GetScriptStruct()); Field; ++Field)
                VisitDraftSoftReferences(*Field, Field->ContainerPtrToValuePtr<void>(Fragment.Data.GetMemory()), Visitor);
}
}
TArray<FSoftObjectPath> GASC_AoEDebugAuthoring::CollectSoftReferences(const TArray<FAoEFragmentEntry> &Fragments)
{
    TArray<FSoftObjectPath> References;
    VisitFragmentReferences(Fragments, [&References](const FSoftObjectPath &Path, const UClass *, bool) {
        if (!Path.IsNull()) References.AddUnique(Path);
    });
    return References;
}
bool GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(const TArray<FAoEFragmentEntry> &Fragments, FString &Error)
{
    bool bValid = true;
    VisitFragmentReferences(Fragments, [&Error, &bValid](const FSoftObjectPath &Path, const UClass *ExpectedClass, bool bClassReference) {
        if (Path.IsNull()) return;
        UObject *Asset = Path.ResolveObject();
        const UClass *AssetClass = Cast<UClass>(Asset);
        if (!Asset || (bClassReference ? !AssetClass || !AssetClass->IsChildOf(ExpectedClass) : !Asset->IsA(ExpectedClass)))
        {
            if (bValid) Error = TEXT("Asset did not load or has the wrong type: ") + Path.ToString();
            bValid = false;
        }
    });
    return bValid;
}
