#pragma once
#include "Game/Systems/AoE/GASC_AoETypes.h"
class UPrimitiveComponent;
namespace GASC_AoE
{
void ResolveRandomizedSubdivisions(FAoEShapeData& Shape, FRandomStream& Random);
double PointDistance(const FAoEShapeData &Shape, const FVector &LocalPoint);
bool IntersectsComponent(const FAoEShapeData &Shape, const FTransform &Transform, UPrimitiveComponent *Component,
                         FString &Error);
bool SegmentIntersects(const FAoEShapeData &Shape, const FTransform &Transform, const FVector &Start,
                       const FVector &End, float Radius, double &Fraction);
bool SweptCapsuleIntersects(const FAoEShapeData &Shape, const FTransform &Transform, const FVector &Start,
                            const FVector &End, const FVector &HalfAxis, float Radius, double &Fraction);
void DrawShape(UWorld *World, const FAoEShapeData &Shape, const FTransform &Transform, FColor Color);
} // namespace GASC_AoE
