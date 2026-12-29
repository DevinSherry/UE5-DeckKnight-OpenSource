#pragma once
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "GameFramework/Actor.h"

namespace GASC_AoEMotion
{
inline FVector ResolveDirection(const FAoEMotionFragment& Motion, const FAoESpawnRequest& Request,
    const FTransform& CurrentTransform, int32 InstanceSeed)
{
    FVector Fallback = CurrentTransform.TransformVectorNoScale(Motion.Direction).GetSafeNormal();
    if (Fallback.IsNearlyZero()) Fallback = CurrentTransform.GetRotation().GetForwardVector();
    if (Motion.DirectionPreset == EAoEDirectionPreset::Random)
    {
        // Reconstruct a private stream so pulses reuse the same sample and never perturb global RNG.
        FRandomStream DirectionRandom(InstanceSeed);
        const float Angle = DirectionRandom.FRand() * UE_TWO_PI;
        FVector Heading = Motion.bRandomDirection3D ? DirectionRandom.VRand() : FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0);
        if (Motion.RandomDirectionSpace == EAoEDirectionSpace::InstigatorLocal)
            Heading = (IsValid(Request.Instigator) ? Request.Instigator->GetActorQuat() : Request.Transform.GetRotation()).RotateVector(Heading);
        return Heading.GetSafeNormal();
    }
    if ((Motion.DirectionPreset == EAoEDirectionPreset::GroupOutward || Motion.DirectionPreset == EAoEDirectionPreset::GroupInward) && Request.bHasGroupMovementCenter)
    {
        // Use the callback-adjusted spawn position, not the moving position, to avoid reversing after crossing the center.
        const FVector Outward = (Request.Transform.GetLocation() - Request.GroupMovementCenter).GetSafeNormal();
        if (!Outward.IsNearlyZero()) return Motion.DirectionPreset == EAoEDirectionPreset::GroupInward ? -Outward : Outward;
    }
    return Fallback;
}
}
