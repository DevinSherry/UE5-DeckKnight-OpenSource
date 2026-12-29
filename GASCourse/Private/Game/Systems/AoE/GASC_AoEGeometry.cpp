#include "GASC_AoEGeometry.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/BodyInstance.h"
#include "DrawDebugHelpers.h"

namespace GASC_AoE
{
void ResolveRandomizedSubdivisions(FAoEShapeData &Shape, FRandomStream &Random)
{
    Shape.ResolvedActiveSectors.Reset();
    if (!Shape.bRandomizeActiveSectors || (Shape.Kind != EAoEShape::Sector && Shape.Kind != EAoEShape::Ring))
        return;
    TArray<int32, TInlineAllocator<64>> AvailableSectors;
    for (int32 SubdivisionIndex = 0; SubdivisionIndex < Shape.Subdivisions; ++SubdivisionIndex)
        AvailableSectors.Add(SubdivisionIndex);
    const int32 ActiveCount = FMath::Clamp(Shape.RandomActiveSectorCount, 0, AvailableSectors.Num());
    // Partial shuffle samples without replacement: exactly ActiveCount distinct sectors, no retry loop.
    for (int32 SelectionIndex = 0; SelectionIndex < ActiveCount; ++SelectionIndex)
    {
        const int32 PickedIndex = Random.RandRange(SelectionIndex, AvailableSectors.Num() - 1);
        AvailableSectors.Swap(SelectionIndex, PickedIndex);
        Shape.ResolvedActiveSectors.Add(AvailableSectors[SelectionIndex]);
    }
    Shape.ResolvedActiveSectors.Sort();
}
static constexpr double AoEGeometryTolerance = 0.001; // distance tolerance, not curve tessellation
static TArray<FVector2D> AngularRanges(const FAoEShapeData &Shape)
{
    TArray<FVector2D> AngularIntervals;
    const double Total = Shape.Kind == EAoEShape::Ring ? 360. : Shape.AngleDegrees;
    for (int32 SubdivisionIndex = 0; SubdivisionIndex < Shape.Subdivisions; ++SubdivisionIndex)
    {
        // Unlike authored empty lists (all active), an empty resolved random set means no coverage.
        if (Shape.bRandomizeActiveSectors
                ? !Shape.ResolvedActiveSectors.Contains(SubdivisionIndex)
                : (!Shape.ActiveSectors.IsEmpty() && !Shape.ActiveSectors.Contains(SubdivisionIndex)))
            continue;
        const double StartAngleDegrees = -Total * .5 + SubdivisionIndex * Total / Shape.Subdivisions,
                     EndAngleDegrees = StartAngleDegrees + Total / Shape.Subdivisions;
        // Divide into convex angular wedges, preserving analytic circular boundaries.
        const int32 WedgeCount = FMath::CeilToInt((EndAngleDegrees - StartAngleDegrees) / 180.);
        for (int32 WedgeIndex = 0; WedgeIndex < WedgeCount; ++WedgeIndex)
            AngularIntervals.Add(
                FVector2D(FMath::DegreesToRadians(StartAngleDegrees +
                                                  (EndAngleDegrees - StartAngleDegrees) * WedgeIndex / WedgeCount),
                          FMath::DegreesToRadians(StartAngleDegrees + (EndAngleDegrees - StartAngleDegrees) *
                                                                          (WedgeIndex + 1) / WedgeCount)));
    }
    return AngularIntervals;
}
static double WedgeDistance(const FAoEShapeData &Shape, const FVector &Point, const FVector2D &AngularInterval)
{
    const FVector2D PlanarPoint(Point.X, Point.Y);
    double Angle = FMath::Atan2(PlanarPoint.Y, PlanarPoint.X);
    const double MidpointAngle = (AngularInterval.X + AngularInterval.Y) * .5;
    Angle = MidpointAngle + FMath::UnwindRadians(Angle - MidpointAngle);
    const double RadialDistance = PlanarPoint.Size();
    double PlanarDistance;
    if (Angle >= AngularInterval.X && Angle <= AngularInterval.Y)
        PlanarDistance = FMath::Max3(Shape.InnerRadius - RadialDistance, RadialDistance - Shape.Radius, 0.);
    else
    {
        PlanarDistance = DBL_MAX;
        for (double BoundaryAngle : {AngularInterval.X, AngularInterval.Y})
        {
            FVector2D BoundaryDirection(FMath::Cos(BoundaryAngle), FMath::Sin(BoundaryAngle));
            const double ClosestRadius = FMath::Clamp(FVector2D::DotProduct(PlanarPoint, BoundaryDirection),
                                                      double(Shape.InnerRadius), double(Shape.Radius));
            PlanarDistance = FMath::Min(PlanarDistance, (PlanarPoint - BoundaryDirection * ClosestRadius).Size());
        }
    }
    return FMath::Sqrt(PlanarDistance * PlanarDistance +
                       FMath::Square(FMath::Max(FMath::Abs(Point.Z) - Shape.Height * .5, 0.)));
}
double PointDistance(const FAoEShapeData &Shape, const FVector &Point)
{
    if (Shape.Kind == EAoEShape::Sphere)
        return FMath::Max(Point.Size() - Shape.Radius, 0.);
    if (Shape.Kind == EAoEShape::Box)
        return (Point.GetAbs() - Shape.HalfExtents).ComponentMax(FVector::ZeroVector).Size();
    double MinimumDistance = DBL_MAX;
    for (const auto &AngularInterval : AngularRanges(Shape))
        MinimumDistance = FMath::Min(MinimumDistance, WedgeDistance(Shape, Point, AngularInterval));
    return MinimumDistance;
}
static bool SegmentDistanceHit(const FAoEShapeData &Shape, const FVector &SegmentStart, const FVector &SegmentEnd,
                               double Radius, double &Fraction)
{
    struct FInterval
    {
        double StartFraction, EndFraction, StartDistance, EndDistance;
    };
    // Search intervals in shape-local space. Endpoint distances bound the entire segment interval,
    // so pruning remains conservative without approximating circular boundaries with polygons.
    TArray<FInterval> Stack;
    Stack.Add({0., 1., PointDistance(Shape, SegmentStart), PointDistance(Shape, SegmentEnd)});
    const double Length = (SegmentEnd - SegmentStart).Size();
    Fraction = 1.;
    bool Hit = false;
    while (!Stack.IsEmpty())
    {
        auto Interval = Stack.Pop(EAllowShrinking::No);
        if (Interval.StartFraction > Fraction)
            continue;
        if (Interval.StartDistance <= Radius + AoEGeometryTolerance)
        {
            Fraction = Interval.StartFraction;
            Hit = true;
            continue;
        }
        // Distance to a closed set is 1-Lipschitz: safely prune intervals with no contact.
        if (FMath::Max(Interval.StartDistance, Interval.EndDistance) -
                Length * (Interval.EndFraction - Interval.StartFraction) >
            Radius + AoEGeometryTolerance)
            continue;
        const double MidpointFraction = (Interval.StartFraction + Interval.EndFraction) * .5,
                     MidpointDistance = PointDistance(Shape, FMath::Lerp(SegmentStart, SegmentEnd, MidpointFraction));
        if (MidpointDistance <= Radius + AoEGeometryTolerance)
        {
            Fraction = MidpointFraction;
            Hit = true;
        }
        if (Length * (Interval.EndFraction - Interval.StartFraction) <= AoEGeometryTolerance)
        {
            if (FMath::Min3(Interval.StartDistance, Interval.EndDistance, MidpointDistance) <=
                Radius + AoEGeometryTolerance)
            {
                Fraction = FMath::Min(Fraction, Interval.StartFraction);
                Hit = true;
            }
            continue;
        }
        Stack.Add({MidpointFraction, Interval.EndFraction, MidpointDistance, Interval.EndDistance});
        Stack.Add({Interval.StartFraction, MidpointFraction, Interval.StartDistance, MidpointDistance});
    }
    return Hit;
}
bool SegmentIntersects(const FAoEShapeData &Shape, const FTransform &AoETransform, const FVector &SegmentStart,
                       const FVector &SegmentEnd, float Radius, double &Fraction)
{
    const FTransform ShapeTransform = Shape.LocalTransform * AoETransform;
    const double Scale = ShapeTransform.GetScale3D().X;
    return SegmentDistanceHit(Shape, ShapeTransform.InverseTransformPosition(SegmentStart),
                              ShapeTransform.InverseTransformPosition(SegmentEnd), Radius / Scale, Fraction);
}
bool SweptCapsuleIntersects(const FAoEShapeData &Shape, const FTransform &AoETransform, const FVector &SegmentStart,
                            const FVector &SegmentEnd, const FVector &HalfAxis, float Radius, double &Fraction)
{
    if (HalfAxis.IsNearlyZero())
        return SegmentIntersects(Shape, AoETransform, SegmentStart, SegmentEnd, Radius, Fraction);
    const FTransform ShapeTransform = Shape.LocalTransform * AoETransform;
    const FVector Start = ShapeTransform.InverseTransformPosition(SegmentStart),
                  Delta = ShapeTransform.InverseTransformVector(SegmentEnd - SegmentStart),
                  Axis = ShapeTransform.InverseTransformVector(HalfAxis);
    const double LocalRadius = Radius / ShapeTransform.GetScale3D().X, Travel = Delta.Size(), AxisLength = Axis.Size();
    // A moving capsule is a segment swept over time: search both time and position along its axis.
    // Their distance bounds let us discard cells that cannot touch the shape, refining only near contact.
    struct FCell
    {
        double StartTime, EndTime, StartAxisFraction, EndAxisFraction;
    };
    TArray<FCell> Cells;
    Cells.Add({0, 1, -1, 1});
    Fraction = 1;
    bool Hit = false;
    while (!Cells.IsEmpty())
    {
        const auto Cell = Cells.Pop(EAllowShrinking::No);
        if (Cell.StartTime > Fraction)
            continue;
        const double Time = (Cell.StartTime + Cell.EndTime) * .5,
                     AxisFraction = (Cell.StartAxisFraction + Cell.EndAxisFraction) * .5,
                     TimeDistanceBound = Travel * (Cell.EndTime - Cell.StartTime) * .5,
                     AxisDistanceBound = AxisLength * (Cell.EndAxisFraction - Cell.StartAxisFraction) * .5;
        const double DistanceToShape = PointDistance(Shape, Start + Delta * Time + Axis * AxisFraction);
        if (DistanceToShape - TimeDistanceBound - AxisDistanceBound > LocalRadius + AoEGeometryTolerance)
            continue;
        if (DistanceToShape <= LocalRadius + AoEGeometryTolerance)
        {
            Hit = true;
            Fraction = FMath::Min(Fraction, Time);
        }
        if (TimeDistanceBound + AxisDistanceBound <= AoEGeometryTolerance)
            continue;
        if (TimeDistanceBound >= AxisDistanceBound)
        {
            Cells.Add({Time, Cell.EndTime, Cell.StartAxisFraction, Cell.EndAxisFraction});
            Cells.Add({Cell.StartTime, Time, Cell.StartAxisFraction, Cell.EndAxisFraction});
        }
        else
        {
            Cells.Add({Cell.StartTime, Cell.EndTime, AxisFraction, Cell.EndAxisFraction});
            Cells.Add({Cell.StartTime, Cell.EndTime, Cell.StartAxisFraction, AxisFraction});
        }
    }
    return Hit;
}
static bool TaperedHit(const FAoEShapeData &Shape, const FVector &SegmentStart, const FVector &SegmentEnd, double R0,
                       double R1)
{
    struct FRange
    {
        double StartFraction, EndFraction;
    };
    TArray<FRange> Stack;
    Stack.Add({0, 1});
    // Along a tapered capsule, both center position and radius vary. Include both rates of change
    // in the bound so a rapidly widening end cannot be incorrectly rejected.
    const double Lipschitz = (SegmentEnd - SegmentStart).Size() + FMath::Abs(R1 - R0);
    while (!Stack.IsEmpty())
    {
        const auto Interval = Stack.Pop(EAllowShrinking::No);
        const double MidpointFraction = (Interval.StartFraction + Interval.EndFraction) * .5;
        const double DistanceToSurface = PointDistance(Shape, FMath::Lerp(SegmentStart, SegmentEnd, MidpointFraction)) -
                                         FMath::Lerp(R0, R1, MidpointFraction);
        if (DistanceToSurface <= AoEGeometryTolerance)
            return true;
        if (DistanceToSurface - Lipschitz * (Interval.EndFraction - Interval.StartFraction) * .5 > AoEGeometryTolerance)
            continue;
        if (Lipschitz * (Interval.EndFraction - Interval.StartFraction) <= AoEGeometryTolerance)
            continue;
        Stack.Add({Interval.StartFraction, MidpointFraction});
        Stack.Add({MidpointFraction, Interval.EndFraction});
    }
    return false;
}
static bool PolyhedronHit(const FAoEShapeData &Shape, const TArray<FVector> &Vertices, const TArray<int32> &Indices)
{
    if (Vertices.IsEmpty() || Indices.Num() < 3)
        return false;
    FVector Center = FVector::ZeroVector;
    for (const auto &Vertex : Vertices)
        Center += Vertex;
    Center /= Vertices.Num();
    TArray<FPlane> Base;
    for (int32 TriangleIndex = 0; TriangleIndex + 2 < Indices.Num(); TriangleIndex += 3)
    {
        const FVector FirstVertex = Vertices[Indices[TriangleIndex]],
                      SecondVertex = Vertices[Indices[TriangleIndex + 1]],
                      ThirdVertex = Vertices[Indices[TriangleIndex + 2]];
        FVector FaceNormal =
            FVector::CrossProduct(SecondVertex - FirstVertex, ThirdVertex - FirstVertex).GetSafeNormal();
        if (FaceNormal.IsNearlyZero())
            continue;
        FPlane FacePlane(FirstVertex, FaceNormal);
        if (FacePlane.PlaneDot(Center) > 0)
            FacePlane = FacePlane.Flip();
        if (!Base.ContainsByPredicate([&](const FPlane &ExistingPlane) {
                return FVector(FacePlane).Equals(FVector(ExistingPlane), 1.e-5) &&
                       FMath::IsNearlyEqual(FacePlane.W, ExistingPlane.W, 1.e-4);
            }))
            Base.Add(FacePlane);
    }
    for (const auto &AngularInterval : AngularRanges(Shape))
    {
        TArray<FPlane, TInlineAllocator<4>> Planes;
        Planes.Add(FPlane(0, 0, 1, Shape.Height * .5));
        Planes.Add(FPlane(0, 0, -1, Shape.Height * .5));
        Planes.Add(FPlane(FMath::Sin(AngularInterval.X), -FMath::Cos(AngularInterval.X), 0, 0));
        Planes.Add(FPlane(-FMath::Sin(AngularInterval.Y), FMath::Cos(AngularInterval.Y), 0, 0));
        TArray<FVector2D> Projected;
        // Clip actual collision faces against the four planar constraints. Circular boundaries
        // remain analytic; this avoids enumerating every triple of hull planes per query.
        for (int32 Triangle = 0; Triangle + 2 < Indices.Num(); Triangle += 3)
        {
            TArray<FVector, TInlineAllocator<12>> Polygon;
            for (int32 Corner = 0; Corner < 3; ++Corner)
                Polygon.Add(Vertices[Indices[Triangle + Corner]]);
            for (const FPlane &Plane : Planes)
            {
                if (Polygon.IsEmpty())
                    break;
                TArray<FVector, TInlineAllocator<12>> Clipped;
                FVector Previous = Polygon.Last();
                double PreviousDistance = Plane.PlaneDot(Previous);
                for (const FVector &Current : Polygon)
                {
                    const double Distance = Plane.PlaneDot(Current);
                    const bool Inside = Distance <= AoEGeometryTolerance,
                               PreviousInside = PreviousDistance <= AoEGeometryTolerance;
                    if (Inside != PreviousInside)
                    {
                        const double Denominator = PreviousDistance - Distance;
                        if (FMath::Abs(Denominator) > SMALL_NUMBER)
                            Clipped.Add(
                                FMath::Lerp(Previous, Current, FMath::Clamp(PreviousDistance / Denominator, 0., 1.)));
                    }
                    if (Inside)
                        Clipped.Add(Current);
                    Previous = Current;
                    PreviousDistance = Distance;
                }
                Polygon = MoveTemp(Clipped);
            }
            for (const FVector &Vertex : Polygon)
                Projected.AddUnique(FVector2D(Vertex.X, Vertex.Y));
        }
        // Vertices formed solely by clipping planes are the two ends of the wedge axis.
        for (double PlaneHeight : {-Shape.Height * .5, Shape.Height * .5})
        {
            const FVector Axis(0, 0, PlaneHeight);
            if (!Base.ContainsByPredicate(
                    [&](const FPlane &Plane) { return Plane.PlaneDot(Axis) > AoEGeometryTolerance; }))
                Projected.AddUnique(FVector2D::ZeroVector);
        }
        if (Projected.IsEmpty())
            continue;
        Projected.Sort([](const FVector2D &LeftPoint, const FVector2D &RightPoint) {
            return LeftPoint.X == RightPoint.X ? LeftPoint.Y < RightPoint.Y : LeftPoint.X < RightPoint.X;
        });
        auto Cross = [](const FVector2D &FirstPoint, const FVector2D &SecondPoint, const FVector2D &ThirdPoint) {
            return (SecondPoint.X - FirstPoint.X) * (ThirdPoint.Y - FirstPoint.Y) -
                   (SecondPoint.Y - FirstPoint.Y) * (ThirdPoint.X - FirstPoint.X);
        };
        TArray<FVector2D> Hull;
        for (const auto &ProjectedPoint : Projected)
        {
            while (Hull.Num() > 1 && Cross(Hull[Hull.Num() - 2], Hull.Last(), ProjectedPoint) <= 0)
                Hull.Pop(EAllowShrinking::No);
            Hull.Add(ProjectedPoint);
        }
        int32 Lower = Hull.Num();
        for (int32 PointIndex = Projected.Num() - 2; PointIndex >= 0; --PointIndex)
        {
            while (Hull.Num() > Lower && Cross(Hull[Hull.Num() - 2], Hull.Last(), Projected[PointIndex]) <= 0)
                Hull.Pop(EAllowShrinking::No);
            Hull.Add(Projected[PointIndex]);
        }
        if (Hull.Num() > 1)
            Hull.Pop(EAllowShrinking::No);
        double Min = DBL_MAX, Max = 0;
        bool Inside = Hull.Num() >= 3;
        for (int32 EdgeIndex = 0; EdgeIndex < Hull.Num(); ++EdgeIndex)
        {
            const auto EdgeStart = Hull[EdgeIndex], EdgeEnd = Hull[(EdgeIndex + 1) % Hull.Num()],
                       EdgeVector = EdgeEnd - EdgeStart;
            const double ClosestFraction =
                EdgeVector.SizeSquared() > SMALL_NUMBER
                    ? FMath::Clamp(-FVector2D::DotProduct(EdgeStart, EdgeVector) / EdgeVector.SizeSquared(), 0., 1.)
                    : 0.;
            Min = FMath::Min(Min, (EdgeStart + ClosestFraction * EdgeVector).Size());
            Max = FMath::Max(Max, EdgeStart.Size());
            if (Cross(EdgeStart, EdgeEnd, FVector2D::ZeroVector) < -AoEGeometryTolerance)
                Inside = false;
        }
        if (Inside)
            Min = 0;
        // Radial distance is continuous on this convex clipped body. Its range intersects the annulus.
        if (Min <= Shape.Radius + AoEGeometryTolerance && Max >= Shape.InnerRadius - AoEGeometryTolerance)
            return true;
    }
    return false;
}
bool IntersectsComponent(const FAoEShapeData &Shape, const FTransform &AoETransform,
                         UPrimitiveComponent *CollisionComponent, FString &Error)
{
    const FTransform ShapeTransform = Shape.LocalTransform * AoETransform;
    const float Scale = ShapeTransform.GetScale3D().X;
    if (Shape.Kind == EAoEShape::Sphere || Shape.Kind == EAoEShape::Box)
    {
        FCollisionShape QueryShape = Shape.Kind == EAoEShape::Sphere
                                         ? FCollisionShape::MakeSphere(Shape.Radius * Scale)
                                         : FCollisionShape::MakeBox(Shape.HalfExtents * Scale);
        return CollisionComponent->OverlapComponent(ShapeTransform.GetLocation(), ShapeTransform.GetRotation(),
                                                    QueryShape);
    }
    // Test each query-enabled physics body at its current bone transform. Component bounds are only
    // a broad phase and would include empty space between limbs or inside a ring's safe center.
    auto *Mesh = Cast<USkeletalMeshComponent>(CollisionComponent);
    TArray<TPair<const UBodySetup *, FBodyInstance *>> Bodies;
    if (Mesh && Mesh->GetPhysicsAsset())
    {
        for (const auto &Setup : Mesh->GetPhysicsAsset()->SkeletalBodySetups)
            if (Setup)
                Bodies.Emplace(Setup.Get(), Mesh->GetBodyInstance(Setup->BoneName));
    }
    else if (CollisionComponent->GetBodySetup())
        Bodies.Emplace(CollisionComponent->GetBodySetup(), CollisionComponent->GetBodyInstance());
    if (Bodies.IsEmpty())
    {
        Error = TEXT("No queryable collision body geometry.");
        return false;
    }
    for (const auto &Pair : Bodies)
    {
        const auto *Setup = Pair.Key;
        auto *Body = Pair.Value;
        if (!Body || !Body->IsValidBodyInstance() || !CollisionEnabledHasQuery(Body->GetCollisionEnabled()))
            continue;
        const FTransform BodyTransform = Body->GetUnrealWorldTransform();
        const FVector BodyScale = Body->Scale3D;
        for (const auto &SphereElement : Setup->AggGeom.SphereElems)
        {
            const auto Scaled = SphereElement.GetFinalScaled(BodyScale, FTransform::Identity);
            if (PointDistance(Shape, ShapeTransform.InverseTransformPosition(BodyTransform.TransformPosition(
                                         Scaled.Center))) <= Scaled.Radius / Scale + AoEGeometryTolerance)
                return true;
        }
        for (const auto &CapsuleElement : Setup->AggGeom.SphylElems)
        {
            const auto Scaled = CapsuleElement.GetFinalScaled(BodyScale, FTransform::Identity);
            const FTransform ElementTransform = Scaled.GetTransform() * BodyTransform;
            const FVector CapsuleStart = ShapeTransform.InverseTransformPosition(
                              ElementTransform.TransformPosition(FVector(0, 0, -Scaled.Length * .5))),
                          CapsuleEnd = ShapeTransform.InverseTransformPosition(
                              ElementTransform.TransformPosition(FVector(0, 0, Scaled.Length * .5)));
            double Fraction;
            if (SegmentDistanceHit(Shape, CapsuleStart, CapsuleEnd, Scaled.Radius / Scale, Fraction))
                return true;
        }
        for (const auto &BoxElement : Setup->AggGeom.BoxElems)
        {
            const auto Scaled = BoxElement.GetFinalScaled(BodyScale, FTransform::Identity);
            const FTransform ElementTransform = Scaled.GetTransform() * BodyTransform;
            TArray<FVector> LocalVertices;
            for (int32 CornerIndex = 0; CornerIndex < 8; ++CornerIndex)
                LocalVertices.Add(ShapeTransform.InverseTransformPosition(ElementTransform.TransformPosition(
                    FVector((CornerIndex & 1 ? 1 : -1) * Scaled.X * .5, (CornerIndex & 2 ? 1 : -1) * Scaled.Y * .5,
                            (CornerIndex & 4 ? 1 : -1) * Scaled.Z * .5))));
            const TArray<int32> TriangleIndices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                                   2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5};
            if (PolyhedronHit(Shape, LocalVertices, TriangleIndices))
                return true;
        }
        for (const auto &ConvexElement : Setup->AggGeom.ConvexElems)
        {
            if (ConvexElement.IndexData.Num() < 3)
            {
                Error = TEXT("Convex collision body has no queryable face topology.");
                continue;
            }
            TArray<FVector> LocalVertices;
            for (const auto &Vertex : ConvexElement.VertexData)
                LocalVertices.Add(ShapeTransform.InverseTransformPosition(BodyTransform.TransformPosition(
                    ConvexElement.GetTransform().TransformPosition(Vertex) * BodyScale)));
            if (PolyhedronHit(Shape, LocalVertices, ConvexElement.IndexData))
                return true;
        }
        for (const auto &TaperedCapsuleElement : Setup->AggGeom.TaperedCapsuleElems)
        {
            const auto Scaled = TaperedCapsuleElement.GetFinalScaled(BodyScale, FTransform::Identity);
            const FTransform ElementTransform = Scaled.GetTransform() * BodyTransform;
            const FVector CapsuleStart = ShapeTransform.InverseTransformPosition(
                              ElementTransform.TransformPosition(FVector(0, 0, -Scaled.Length * .5))),
                          CapsuleEnd = ShapeTransform.InverseTransformPosition(
                              ElementTransform.TransformPosition(FVector(0, 0, Scaled.Length * .5)));
            if (TaperedHit(Shape, CapsuleStart, CapsuleEnd, Scaled.Radius0 / Scale, Scaled.Radius1 / Scale))
                return true;
        }
    }
    return false;
}
void DrawShape(UWorld *CurrentWorld, const FAoEShapeData &Shape, const FTransform &AoETransform, FColor Color)
{
#if !UE_BUILD_SHIPPING
    const FTransform ShapeTransform = Shape.LocalTransform * AoETransform;
    const float ShapeScale = ShapeTransform.GetScale3D().X;
    if (Shape.Kind == EAoEShape::Sphere)
    {
        DrawDebugSphere(CurrentWorld, ShapeTransform.GetLocation(), Shape.Radius * ShapeScale, 32, Color);
        return;
    }
    if (Shape.Kind == EAoEShape::Box)
    {
        DrawDebugBox(CurrentWorld, ShapeTransform.GetLocation(), Shape.HalfExtents * ShapeScale,
                     ShapeTransform.GetRotation(), Color);
        return;
    }
    const TArray<double> Planes =
        Shape.bPlanarVisualization ? TArray<double>{0} : TArray<double>{-Shape.Height * .5, Shape.Height * .5};
    for (const auto &AngularInterval : AngularRanges(Shape))
        for (double PlaneHeight : Planes)
        {
            for (float BoundaryRadius : {Shape.InnerRadius, Shape.Radius})
                for (int32 SegmentIndex = 0; SegmentIndex < 32; ++SegmentIndex)
                {
                    double StartAngle = FMath::Lerp(AngularInterval.X, AngularInterval.Y, double(SegmentIndex) / 32),
                           EndAngle = FMath::Lerp(AngularInterval.X, AngularInterval.Y, double(SegmentIndex + 1) / 32);
                    DrawDebugLine(
                        CurrentWorld,
                        ShapeTransform.TransformPosition(FVector(BoundaryRadius * FMath::Cos(StartAngle),
                                                                 BoundaryRadius * FMath::Sin(StartAngle), PlaneHeight)),
                        ShapeTransform.TransformPosition(FVector(BoundaryRadius * FMath::Cos(EndAngle),
                                                                 BoundaryRadius * FMath::Sin(EndAngle), PlaneHeight)),
                        Color);
                }
            for (double BoundaryAngle : {AngularInterval.X, AngularInterval.Y})
                DrawDebugLine(
                    CurrentWorld,
                    ShapeTransform.TransformPosition(FVector(Shape.InnerRadius * FMath::Cos(BoundaryAngle),
                                                             Shape.InnerRadius * FMath::Sin(BoundaryAngle),
                                                             PlaneHeight)),
                    ShapeTransform.TransformPosition(FVector(Shape.Radius * FMath::Cos(BoundaryAngle),
                                                             Shape.Radius * FMath::Sin(BoundaryAngle), PlaneHeight)),
                    Color);
        }
#endif
}
} // namespace GASC_AoE
