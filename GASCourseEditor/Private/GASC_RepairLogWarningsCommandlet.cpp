#include "GASC_RepairLogWarningsCommandlet.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Components/ActorComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "K2Node_CallFunction.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "NiagaraSystem.h"
#include "StateTreeReference.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"
#include "UObject/LinkerLoad.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"

namespace
{
bool SyncReferences(FProperty* Property, void* Value)
{
    bool bChanged = false;
    if (auto* ArrayProperty = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper Array(ArrayProperty, Value);
        for (int32 ElementIndex = 0; ElementIndex < Array.Num(); ++ElementIndex)
            bChanged |= SyncReferences(ArrayProperty->Inner, Array.GetRawPtr(ElementIndex));
    }
    else if (auto* StructProperty = CastField<FStructProperty>(Property))
    {
        if (StructProperty->Struct == FStateTreeReference::StaticStruct())
        {
            auto& Reference = *static_cast<FStateTreeReference*>(Value);
            if (Reference.RequiresParametersSync())
            {
                Reference.SyncParameters();
                bChanged = true;
            }
        }
        else
            for (TFieldIterator<FProperty> Field(StructProperty->Struct); Field; ++Field)
                bChanged |= SyncReferences(*Field, Field->ContainerPtrToValuePtr<void>(Value));
    }
    return bChanged;
}
}
UGASC_RepairLogWarningsCommandlet::UGASC_RepairLogWarningsCommandlet()
{
    IsEditor = true;
    IsClient = false;
    IsServer = false;
    LogToConsole = true;
}
int32 UGASC_RepairLogWarningsCommandlet::Main(const FString& Params)
{
    TSet<UPackage*> ModifiedPackages;
    TSet<UBlueprint*> Blueprints;
    const TCHAR* Packages[] = {
        TEXT("/Game/GASCourse/Game/Maps/GASCourse_Default"),
        TEXT("/Game/SoStylized/Environment/Sky/PRESETS/BP_StylizedSky_Dreamy"),
        TEXT("/Game/GASCourse/Game/Character/Shared/Weapons/Daggers/BP_Weapon_Daggers_Base")};
    for (const TCHAR* PackageName : Packages)
    {
        UPackage* Package = nullptr;
        if (FString(PackageName).EndsWith(TEXT("GASCourse_Default")))
        {
            // Open maps through the editor world lifecycle, not as raw asset packages. This keeps
            // the level-script actor and linker state coherent when Blueprint compilation reinstantiates it.
            UWorld* MapWorld = UEditorLoadingAndSavingUtils::LoadMap(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetMapPackageExtension()));
            Package = MapWorld ? MapWorld->GetOutermost() : nullptr;
        }
        else Package = LoadPackage(nullptr, PackageName, LOAD_None);
        if (!Package) return 1;
        // Level-script compilation can reinstance actors. Load every existing export first so a
        // deferred linker cannot materialize a second old actor when the map is later saved.
        Package->FullyLoad();
        FlushAsyncLoading();
        ForEachObjectWithPackage(Package, [&](UObject* Object) {
            if (auto* Blueprint = Cast<UBlueprint>(Object)) Blueprints.Add(Blueprint);
            bool bChanged = false;
            for (TFieldIterator<FProperty> Field(Object->GetClass()); Field; ++Field)
                bChanged |= SyncReferences(*Field, Field->ContainerPtrToValuePtr<void>(Object));
            if (bChanged) { Object->MarkPackageDirty(); ModifiedPackages.Add(Package); }
            return true;
        }, true);
    }
    // The sky preset inherits its behavior; inspect the authored parent graph too.
    auto* Sky = LoadObject<UBlueprint>(nullptr, TEXT("/Game/SoStylized/Environment/Sky/PRESETS/BP_StylizedSky_Dreamy.BP_StylizedSky_Dreamy"));
    for (UClass* Parent = Sky ? Sky->ParentClass.Get() : nullptr; Parent; Parent = Parent->GetSuperClass())
        if (auto* Blueprint = Cast<UBlueprint>(Parent->ClassGeneratedBy)) Blueprints.Add(Blueprint);
    for (auto* Blueprint : Blueprints)
        Blueprint->GetOutermost()->FullyLoad();
    FlushAsyncLoading();
    // Compilation replaces generated exports. Detach their fully loaded linkers before that
    // replacement so SavePackage cannot reload an obsolete level-script actor export.
    for (auto* Blueprint : Blueprints)
        ResetLoaders(Blueprint->GetOutermost());
    for (auto* Blueprint : Blueprints)
    {
        TArray<UEdGraph*> Graphs;
        Blueprint->GetAllGraphs(Graphs);
        bool bChanged = false;
        for (auto* Graph : Graphs)
            for (auto Node : Graph->Nodes)
            {
                for (auto* Pin : Node->Pins)
                    if (Pin && Pin->DefaultValue.StartsWith(TEXT("Trace.Start")))
                    {
                        Pin->DefaultValue = TEXT("Trace.File") + Pin->DefaultValue.Mid(11);
                        bChanged = true;
                        UE_LOG(LogTemp, Display, TEXT("Updated tracing command in %s"), *Blueprint->GetPathName());
                    }
                if (auto* Call = Cast<UK2Node_CallFunction>(Node); Call &&
                    Blueprint->GetPathName().StartsWith(TEXT("/Game/SoStylized/")) &&
                    Call->FunctionReference.GetMemberName() == TEXT("SetAutoActivate"))
                {
                    for (auto* Pin : Call->Pins)
                        if (Pin->PinName == TEXT("bNewAutoActivate")) Pin->PinName = TEXT("bNewActive");
                    Call->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UActorComponent, SetActive), UActorComponent::StaticClass());
                    Call->ReconstructNode();
                    bChanged = true;
                    UE_LOG(LogTemp, Display, TEXT("Use runtime SetActive in %s"), *Blueprint->GetPathName());
                }
            }
        if (bChanged)
        {
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            if (Blueprint->Status == BS_Error) return 2;
            ModifiedPackages.Add(Blueprint->GetOutermost());
        }
    }
    auto* System = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/GASCourse/Game/VFX/Distortion/NS_Ranged_Bow_ShotDistortion.NS_Ranged_Bow_ShotDistortion"));
    if (!System) return 3;
    System->RequestCompile(true);
    System->WaitForCompilationComplete();
    System->MarkPackageDirty();
    ModifiedPackages.Add(System->GetOutermost());
    for (auto* Package : ModifiedPackages)
    {
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), Package->HasAnyPackageFlags(PKG_ContainsMap) ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
        // Keep a recovery copy before changing an authored asset on disk.
        const FString Backup = FPaths::ProjectSavedDir() / TEXT("LogWarningRepairBackup") / FPaths::GetCleanFilename(Filename);
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(Backup), true);
        if (!IFileManager::Get().FileExists(*Backup) && IFileManager::Get().Copy(*Backup, *Filename) != COPY_OK) return 5;
        FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Filename, false);
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        SaveArgs.SaveFlags = SAVE_NoError;
        if (!UPackage::SavePackage(Package, nullptr, *Filename, SaveArgs)) return 4;
        UE_LOG(LogTemp, Display, TEXT("Repaired and saved %s"), *Filename);
    }
    return 0;
}
