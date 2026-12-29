#include "AoE/GASC_GenerateAoEExamplesCommandlet.h"
#include "Game/Systems/AoE/GASC_AoEExamples.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Game/Projectile/GASC_ProjectileData.h"
using namespace GASC_AoE;
UGASC_GenerateAoEExamplesCommandlet::UGASC_GenerateAoEExamplesCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
}
int32 UGASC_GenerateAoEExamplesCommandlet::Main(const FString &Params)
{
    const FString Root = TEXT("/Game/GASCourse/Game/Systems/AoE/Examples/");
    if (IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(
            Root + TEXT("DA_AoE_BasePersistent"), FPackageName::GetAssetPackageExtension())) &&
        !FParse::Param(*Params, TEXT("OverwriteGenerated")))
    {
        UE_LOG(
            LogTemp, Display,
            TEXT("Examples already exist. Use -OverwriteGenerated only to replace generated examples intentionally."));
        return 0;
    }
    auto GetPackage = [&](const FString &Name) {
        auto *Package = CreatePackage(*Name);
        Package->FullyLoad();
        return Package;
    };
    TArray<UGASC_AoEDefinition *> Definitions;
    auto New = [&](const TCHAR *Name) {
        auto *Package = GetPackage(Root + Name);
        auto *Definition = FindObject<UGASC_AoEDefinition>(Package, Name);
        if (!Definition)
            Definition = NewObject<UGASC_AoEDefinition>(Package, FName(Name), RF_Public | RF_Standalone);
        Definition->Parent = nullptr;
        Definition->Fragments.Reset();
        return Definition;
    };
    auto Save = [&](UObject *Object) {
        auto *Package = Object->GetOutermost();
        const FString Path =
            FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_None;
        return UPackage::SavePackage(Package, Object, *Path, Args);
    };
    auto *Base = New(TEXT("DA_AoE_BasePersistent"));
    FAoEShapeFragment Shape;
    Shape.Shapes.Add(FAoEShapeData());
    FAoELifetimeFragment Life;
    Life.Duration = 5;
    FAoEDamageFragment Damage;
    Damage.Amount = FScalableFloat(10);
    Damage.ManualAmount = FScalableFloat(10);
    Damage.DamageType = FGameplayTag::RequestGameplayTag(TEXT("Damage.Type.Physical"));
    FAoESelectionFragment Select;
    Base->Fragments = {Make(TEXT("Shape"), Shape),
                       Make(TEXT("Lifetime"), Life),
                       Make(TEXT("Selection"), Select),
                       Make(TEXT("Pulses"), FAoEPulseFragment()),
                       Make(TEXT("Damage"), Damage),
                       Make(TEXT("Protection"), FAoEProtectionFragment()),
                       Make(TEXT("Events"), FAoEEventsFragment()),
                       Make(TEXT("Presentation"), FAoEPresentationFragment())};
    Definitions.Add(Base);
    auto Child = [&](const TCHAR *Name) {
        auto *Definition = New(Name);
        Definition->Parent = Base;
        Definitions.Add(Definition);
        return Definition;
    };
    auto Remove = [](UGASC_AoEDefinition *Definition, FName Id) {
        FAoEFragmentEntry FragmentEntry;
        FragmentEntry.Id = Id;
        FragmentEntry.Operation = EAoEEditOperation::Remove;
        Definition->Fragments.Add(FragmentEntry);
    };
    auto *Burst = Child(TEXT("DA_AoE_InstantBurst"));
    Life.bInstant = true;
    Burst->Fragments.Add(Make(TEXT("Lifetime"), Life));
    Damage.Events = {EAoETrigger::Activation};
    Burst->Fragments.Add(Make(TEXT("Damage"), Damage));
    Remove(Burst, TEXT("Pulses"));
    auto *Telegraph = Child(TEXT("DA_AoE_01_Telegraphed"));
    Telegraph->Fragments.Add(Make(TEXT("Telegraph"), FAoETelegraphFragment()));
    auto *Armed = Child(TEXT("DA_AoE_02_Armed"));
    FAoEArmedFragment Trap;
    Trap.bOverrideShape = true;
    Trap.TriggerShape.Radius = 75;
    Armed->Fragments.Add(Make(TEXT("Armed"), Trap));
    Armed->Fragments.Add(Make(TEXT("Telegraph"), FAoETelegraphFragment()));
    auto *Occupancy = Child(TEXT("DA_AoE_03_Occupancy"));
    FAoEEffectsFragment Effects;
    FAoEEffectEntry Effect;
    Effect.Effect = UGASC_AoEExampleStatus::StaticClass();
    Effect.Events = {EAoETrigger::Enter};
    Effect.bRemoveOnExit = true;
    Effects.Effects.Add(Effect);
    Occupancy->Fragments.Add(Make(TEXT("Occupancy"), FAoEOccupancyFragment()));
    Occupancy->Fragments.Add(Make(TEXT("Effects"), Effects));
    auto *Channel = Child(TEXT("DA_AoE_04_Sustained"));
    Channel->Fragments.Add(Make(TEXT("Sustain"), FAoESustainFragment()));
    auto *Wave = Child(TEXT("DA_AoE_05_Wavefront"));
    Wave->Fragments.Add(Make(TEXT("Wave"), FAoEWaveFragment()));
    auto *Seek = Child(TEXT("DA_AoE_06_Seeking"));
    FAoEMotionFragment Motion;
    Motion.Mode = EAoEMotion::Seek;
    Seek->Fragments.Add(Make(TEXT("Motion"), Motion));
    auto *Utility = Child(TEXT("DA_AoE_07_Utility"));
    Remove(Utility, TEXT("Damage"));
    Utility->Fragments.Add(Make(TEXT("Occupancy"), FAoEOccupancyFragment()));
    Utility->Fragments.Add(Make(TEXT("Effects"), Effects));
    auto *Defensive = Child(TEXT("DA_AoE_08_Defensive"));
    Remove(Defensive, TEXT("Damage"));
    Defensive->Fragments.Add(Make(TEXT("ProjectileInteraction"), FAoEProjectileInteractionFragment()));
    auto *Compound = Child(TEXT("DA_AoE_09_Compound"));
    FAoEShapeData Box;
    Box.Kind = EAoEShape::Box;
    Box.LocalTransform.SetLocation(FVector(150, 0, 0));
    Shape.Shapes.Add(Box);
    Compound->Fragments.Add(Make(TEXT("Shape"), Shape));
    auto *Sector = Child(TEXT("DA_AoE_SegmentedRing"));
    Shape.Shapes.SetNum(1);
    Shape.Shapes[0].Kind = EAoEShape::Ring;
    Shape.Shapes[0].InnerRadius = 100;
    Shape.Shapes[0].Subdivisions = 8;
    Shape.Shapes[0].ActiveSectors = {0, 2, 4, 6};
    Sector->Fragments.Add(Make(TEXT("Shape"), Shape));
    auto *Heal = Child(TEXT("DA_AoE_Healing"));
    Remove(Heal, TEXT("Damage"));
    FAoEHealingFragment Healing;
    Healing.DamageType = FGameplayTag::RequestGameplayTag(TEXT("Damage.Type.Healing"));
    Heal->Fragments.Add(Make(TEXT("Healing"), Healing));
    auto *Scaling = Child(TEXT("DA_AoE_InPlaceScaling"));
    FAoEMotionFragment ScaleMotion;
    ScaleMotion.bScaleCurve = true;
    ScaleMotion.ScaleCurve.GetRichCurve()->AddKey(0, .25f);
    ScaleMotion.ScaleCurve.GetRichCurve()->AddKey(1, 2);
    Scaling->Fragments.Add(Make(TEXT("Motion"), ScaleMotion));
    auto *Directional = Child(TEXT("DA_AoE_AcquireDirection"));
    Motion.Mode = EAoEMotion::AcquireDirection;
    Directional->Fragments.Add(Make(TEXT("Motion"), Motion));
    auto *Attached = Child(TEXT("DA_AoE_Attached"));
    Motion.Mode = EAoEMotion::Attach;
    Attached->Fragments.Add(Make(TEXT("Motion"), Motion));
    FAoEChildSpawnFragment Children;
    Children.Definition = Burst;
    Children.Events = {EAoETrigger::Activation};
    Children.Delay = .2f;
    Compound->Fragments.Add(Make(TEXT("Children"), Children));
    auto *ProjectilePackage = GetPackage(Root + TEXT("DA_Projectile_AoETrail"));
    auto *Projectile =
        NewObject<UGASC_ProjectileData>(ProjectilePackage, TEXT("DA_Projectile_AoETrail"), RF_Public | RF_Standalone);
    UGASC_AoEExampleStatus::ConfigureProjectile(Projectile, Base);
    auto *Emitter = Child(TEXT("DA_AoE_ProjectileEmitter"));
    FAoEProjectileEmissionFragment Emission;
    Emission.Definition = Projectile;
    Emission.Count = 3;
    Emitter->Fragments.Add(Make(TEXT("ProjectileEmission"), Emission));
    int32 Failures = Save(Projectile) ? 0 : 1;
    for (auto *Definition : Definitions)
    {
        TArray<FAoEFragmentEntry> Resolved;
        FString Error;
        if (!Definition->Resolve(Resolved, Error))
        {
            UE_LOG(LogTemp, Error, TEXT("%s: %s"), *Definition->GetName(), *Error);
            Failures++;
            continue;
        }
        if (!Save(Definition))
            Failures++;
    }
    for (auto *Definition : Definitions)
    {
        const FString Name = TEXT("BP_") + Definition->GetName().RightChop(3);
        auto *Package = GetPackage(Root + Name);
        auto *Blueprint = FindObject<UBlueprint>(Package, *Name);
        if (!Blueprint)
            Blueprint = FKismetEditorUtilities::CreateBlueprint(AGASC_AoEExampleActor::StaticClass(), Package,
                                                                FName(Name), BPTYPE_Normal, UBlueprint::StaticClass(),
                                                                UBlueprintGeneratedClass::StaticClass());
        if (!Blueprint)
        {
            Failures++;
            continue;
        }
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (auto *Defaults = Cast<AGASC_AoEExampleActor>(Blueprint->GeneratedClass->GetDefaultObject()))
        {
            Defaults->Definition = Definition;
            Defaults->bSpawnOnBeginPlay = true;
        }
        if (!Save(Blueprint))
            Failures++;
    }
    for (int32 DefinitionIndex = 0; DefinitionIndex < 7; ++DefinitionIndex)
    {
        const FString Name =
            TEXT("DA_AoE_Group_") + UEnum::GetValueAsString(static_cast<EAoEPattern>(DefinitionIndex)).RightChop(13);
        auto *Package = GetPackage(Root + Name);
        auto *Group = NewObject<UGASC_AoEGroupDefinition>(Package, FName(Name), RF_Public | RF_Standalone);
        Group->Request.Spawn.Definition = Base;
        Group->Request.Pattern = static_cast<EAoEPattern>(DefinitionIndex);
        Group->Request.Delay = .2f;
        Group->Request.Count = 5;
        if (DefinitionIndex == 0)
            Group->Request.Transforms = {FTransform(FVector(0, 0, 0)), FTransform(FVector(200, 0, 0)),
                                         FTransform(FVector(400, 0, 0))};
        if (!Save(Group))
            Failures++;
    }
    UE_LOG(LogTemp, Display, TEXT("AoE example generation: %d definitions, 7 group templates; %d failures."),
           Definitions.Num(), Failures);
    return Failures ? 1 : 0;
}
