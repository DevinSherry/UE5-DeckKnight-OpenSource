#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Game/Systems/WeaponTrails/GASC_WeaponTrailSubsystem.h"
#include "GASC_WeaponTrailStatics.generated.h"

/** Convenience calls resolve the target actor's world. */
UCLASS()
class GASCOURSE_API UGASC_WeaponTrailStatics : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Set a persistent actor-wide style override for all weapon-trail notifies, across all montages. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Weapon Trails|Statics")
    static bool SetWeaponTrailOverride(AActor* TargetActor, UGASC_WeaponTrails_DataAsset* TrailData);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Weapon Trails|Statics")
    static bool ClearWeaponTrailOverride(AActor* TargetActor);

    UFUNCTION(BlueprintPure, Category="GASCourse|Weapon Trails|Statics")
    static UGASC_WeaponTrails_DataAsset* GetWeaponTrailOverride(AActor* TargetActor);
};
