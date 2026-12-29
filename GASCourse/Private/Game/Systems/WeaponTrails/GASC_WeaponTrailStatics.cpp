#include "Game/Systems/WeaponTrails/GASC_WeaponTrailStatics.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    UGASC_WeaponTrailSubsystem* ResolveTrailSubsystem(const AActor* Actor)
    {
        UWorld* World = IsValid(Actor) ? Actor->GetWorld() : nullptr;
        return World && !World->bIsTearingDown ? World->GetSubsystem<UGASC_WeaponTrailSubsystem>() : nullptr;
    }
}

bool UGASC_WeaponTrailStatics::SetWeaponTrailOverride(AActor* TargetActor, UGASC_WeaponTrails_DataAsset* TrailData)
{
    auto* Subsystem = ResolveTrailSubsystem(TargetActor);
    return Subsystem && Subsystem->SetWeaponTrailOverride(TargetActor, TrailData);
}

bool UGASC_WeaponTrailStatics::ClearWeaponTrailOverride(AActor* TargetActor)
{
    auto* Subsystem = ResolveTrailSubsystem(TargetActor);
    return Subsystem && Subsystem->ClearWeaponTrailOverride(TargetActor);
}

UGASC_WeaponTrails_DataAsset* UGASC_WeaponTrailStatics::GetWeaponTrailOverride(AActor* TargetActor)
{
    auto* Subsystem = ResolveTrailSubsystem(TargetActor);
    return Subsystem ? Subsystem->GetWeaponTrailOverride(TargetActor) : nullptr;
}
