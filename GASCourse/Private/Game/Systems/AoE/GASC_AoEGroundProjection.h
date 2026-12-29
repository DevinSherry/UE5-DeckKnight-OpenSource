#pragma once

#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "Engine/World.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace GASC_AoEPresentation
{
inline FTransform ProjectOntoGround(UWorld* World, const FAoEMediaEntry& Entry,
    const FTransform& PresentationTransform, const FCollisionQueryParams& QueryParams)
{
    if (!World || !Entry.bProjectPresentationOntoGround ||
        Entry.Kind == EAoEMediaKind::CameraShake || Entry.Kind == EAoEMediaKind::ForceFeedback)
        return PresentationTransform;

    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_PresentationGroundProjection);
    const FVector Origin = PresentationTransform.GetLocation();
    const FVector TraceStart = Origin + FVector::UpVector * FMath::Max(0.f, Entry.GroundTraceUpDistance);
    const FVector TraceEnd = Origin - FVector::UpVector * FMath::Max(0.f, Entry.GroundTraceDownDistance);
    FHitResult GroundHit;
    FTransform Result = PresentationTransform;
    if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, Entry.GroundTraceChannel, QueryParams))
    {
        // Work on a copy: grounding a warning must never move its damage volume or feedback epicenter.
        // Preserve authored rotation because Niagara decal projection axes can differ from mesh up axes.
        Result.SetLocation(GroundHit.ImpactPoint + GroundHit.ImpactNormal * Entry.GroundSurfaceOffset);
    }
    return Result;
}
}
