#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"

namespace GASC_AoENiagara
{
EAoEParameterType BindingType(EAoEFragmentBinding Binding)
{
    if (Binding == EAoEFragmentBinding::ShapeActiveSectors) return EAoEParameterType::IntegerArray;
    if (Binding == EAoEFragmentBinding::ShapeSubdivisionCount) return EAoEParameterType::Integer;
    if (Binding == EAoEFragmentBinding::ShapeHalfExtents || Binding == EAoEFragmentBinding::ShapeWorldCenter) return EAoEParameterType::Vector;
    return EAoEParameterType::Float;
}
bool Compatible(EAoEParameterType Type, EAoEFragmentBinding Binding)
{
    return Type == BindingType(Binding) || (Type == EAoEParameterType::Position && Binding == EAoEFragmentBinding::ShapeWorldCenter);
}
TArray<int32> ActiveSectors(const FAoEShapeData &Shape)
{
    TArray<int32> Result;
    // An authored empty list means all active; a resolved random empty list means none.
    for (int32 SectorIndex = 0; SectorIndex < Shape.Subdivisions; ++SectorIndex)
        if (Shape.bRandomizeActiveSectors ? Shape.ResolvedActiveSectors.Contains(SectorIndex) :
            (Shape.ActiveSectors.IsEmpty() || Shape.ActiveSectors.Contains(SectorIndex))) Result.Add(SectorIndex);
    return Result;
}
static const FAoEShapeData *SelectedShape(const FAoEMediaEntry &Entry, const FAoESnapshot &Snapshot)
{
    const auto *Fragment = GASC_AoE::Find<FAoEShapeFragment>(Snapshot.Fragments);
    return Fragment && Fragment->Shapes.IsValidIndex(Entry.ShapeIndex) ? &Fragment->Shapes[Entry.ShapeIndex] : nullptr;
}
FTransform PlacementTransform(const FAoEMediaEntry &Entry, const FAoESnapshot &Snapshot)
{
    FTransform Local = Entry.LocalTransform;
    if (Entry.NiagaraPlacement != EAoENiagaraPlacement::AoEOrigin)
        if (const auto *Shape = SelectedShape(Entry, Snapshot))
        {
            if (Entry.RuntimeSectorIndex != INDEX_NONE)
            {
                const float Coverage = Shape->Kind == EAoEShape::Ring ? 360.f : Shape->AngleDegrees;
                const float Heading = -.5f * Coverage + (Entry.RuntimeSectorIndex + .5f) * Coverage / Shape->Subdivisions;
                Local = Local * FTransform(FRotator(0, Heading, 0));
            }
            Local = Local * Shape->LocalTransform;
        }
    FTransform Result = Local * Snapshot.Transform;
    // Keep the transformed origin/heading, but route gameplay scale through the user parameters.
    // Presentation-only entry scale remains available as a deliberate artistic adjustment.
    if (Entry.bScaleNiagaraShapeParameters) Result.SetScale3D(Entry.LocalTransform.GetScale3D());
    return Result;
}
bool Validate(const FAoEMediaEntry &Entry, const TArray<FAoEFragmentEntry> &Fragments, FString &Error)
{
    if (Entry.Kind != EAoEMediaKind::Niagara) return true;
    const auto *Shapes = GASC_AoE::Find<FAoEShapeFragment>(Fragments);
    if (!Shapes || !Shapes->Shapes.IsValidIndex(Entry.ShapeIndex))
    { Error = TEXT("Niagara Shape Index does not identify a shape entry."); return false; }
    if (Entry.NiagaraPlacement == EAoENiagaraPlacement::ActiveSectors &&
        Shapes->Shapes[Entry.ShapeIndex].Kind != EAoEShape::Sector && Shapes->Shapes[Entry.ShapeIndex].Kind != EAoEShape::Ring)
    { Error = TEXT("Once Per Active Sector requires a sector or ring shape."); return false; }
    for (const auto &Parameter : Entry.UserParameters)
    {
        if (Parameter.Source != EAoEParameterSource::FragmentBinding) continue;
        if (!Compatible(Parameter.Type, Parameter.FragmentBinding))
        { Error = TEXT("Niagara parameter type does not match its fragment binding: ") + Parameter.Name.ToString(); return false; }
        const auto Binding = Parameter.FragmentBinding;
        if ((Binding == EAoEFragmentBinding::PulseInterval && !GASC_AoE::Find<FAoEPulseFragment>(Fragments)) ||
            (Binding == EAoEFragmentBinding::TelegraphDuration && !GASC_AoE::Find<FAoETelegraphFragment>(Fragments)) ||
            ((Binding == EAoEFragmentBinding::FalloffInnerDistance || Binding == EAoEFragmentBinding::FalloffOuterDistance) && !GASC_AoE::Find<FAoEProximityFragment>(Fragments)))
        { Error = TEXT("Missing source fragment for Niagara parameter: ") + Parameter.Name.ToString(); return false; }
    }
    return true;
}
void Bind(UNiagaraComponent *Component, const FAoEMediaEntry &Entry, const FAoESnapshot &Snapshot)
{
    if (!Component) return;
    const auto *Shape = SelectedShape(Entry, Snapshot);
    const FVector DimensionScale = Entry.bScaleNiagaraShapeParameters
        ? (Shape ? Shape->LocalTransform.GetScale3D() : FVector::OneVector) * Snapshot.Transform.GetScale3D().GetAbs()
        : FVector::OneVector;
    for (const auto &Parameter : Entry.UserParameters)
    {
        if (Parameter.Type == EAoEParameterType::IntegerArray && Parameter.Source == EAoEParameterSource::Override)
            UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayInt32(Component, Parameter.Name, Parameter.IntegerArrayValue);
        if (Parameter.Source != EAoEParameterSource::FragmentBinding || !Compatible(Parameter.Type, Parameter.FragmentBinding)) continue;
        float Scalar = 0;
        FVector Vector = FVector::ZeroVector;
        int32 Integer = 0;
        TArray<int32> Indices;
        const bool bSingleSector = Entry.RuntimeSectorIndex != INDEX_NONE;
        switch (Parameter.FragmentBinding)
        {
        case EAoEFragmentBinding::ShapeOuterRadius:
        case EAoEFragmentBinding::ShapeDiameter:
            Scalar = Shape ? Shape->Radius : 0;
            if (const auto *Wave = GASC_AoE::Find<FAoEWaveFragment>(Snapshot.Fragments))
                Scalar = FMath::Lerp(Wave->StartRadius, Wave->EndRadius, Wave->EvaluateProgress(FMath::Clamp(Snapshot.Age / Wave->TravelDuration, 0.f, 1.f)));
            Scalar *= FMath::Max(DimensionScale.X, DimensionScale.Y);
            if (Parameter.FragmentBinding == EAoEFragmentBinding::ShapeDiameter) Scalar *= 2.f;
            break;
        case EAoEFragmentBinding::ShapeInnerRadius: Scalar = Shape ? Shape->InnerRadius * FMath::Max(DimensionScale.X, DimensionScale.Y) : 0; break;
        case EAoEFragmentBinding::ShapeAngleDegrees:
            Scalar = Shape ? (Shape->Kind == EAoEShape::Ring ? 360.f : Shape->AngleDegrees) : 0;
            if (Shape && bSingleSector) Scalar /= Shape->Subdivisions;
            break;
        case EAoEFragmentBinding::ShapeHeight: Scalar = Shape ? Shape->Height * DimensionScale.Z : 0; break;
        case EAoEFragmentBinding::ShapeSubdivisionCount: Integer = bSingleSector ? 1 : (Shape ? Shape->Subdivisions : 0); break;
        case EAoEFragmentBinding::ShapeActiveSectors:
            if (Shape) Indices = ActiveSectors(*Shape);
            // Repeated systems receive a local one-wedge shape. Global identity remains in RuntimeSectorIndex.
            if (bSingleSector) Indices = Indices.Contains(Entry.RuntimeSectorIndex) ? TArray<int32>{0} : TArray<int32>{};
            break;
        case EAoEFragmentBinding::ShapeHalfExtents: Vector = Shape ? Shape->HalfExtents * DimensionScale : FVector::ZeroVector; break;
        case EAoEFragmentBinding::ShapeWorldCenter: Vector = Shape ? (Shape->LocalTransform * Snapshot.Transform).GetLocation() : Snapshot.Transform.GetLocation(); break;
        case EAoEFragmentBinding::LifetimeDuration: if (const auto *Life = GASC_AoE::Find<FAoELifetimeFragment>(Snapshot.Fragments)) Scalar = Life->Duration; break;
        case EAoEFragmentBinding::PulseInterval: if (const auto *Pulse = GASC_AoE::Find<FAoEPulseFragment>(Snapshot.Fragments)) Scalar = Pulse->Interval; break;
        case EAoEFragmentBinding::TelegraphDuration: if (const auto *Warning = GASC_AoE::Find<FAoETelegraphFragment>(Snapshot.Fragments)) Scalar = Warning->Duration; break;
        case EAoEFragmentBinding::GameplayAge: Scalar = Snapshot.Age; break;
        case EAoEFragmentBinding::FalloffInnerDistance: if (const auto *Falloff = GASC_AoE::Find<FAoEProximityFragment>(Snapshot.Fragments)) Scalar = Falloff->InnerDistance; break;
        case EAoEFragmentBinding::FalloffOuterDistance: if (const auto *Falloff = GASC_AoE::Find<FAoEProximityFragment>(Snapshot.Fragments)) Scalar = Falloff->OuterDistance; break;
        }
        switch (Parameter.Type)
        {
        case EAoEParameterType::Float: Component->SetVariableFloat(Parameter.Name, Scalar); break;
        case EAoEParameterType::Integer: Component->SetVariableInt(Parameter.Name, Integer); break;
        case EAoEParameterType::Vector: Component->SetVariableVec3(Parameter.Name, Vector); break;
        case EAoEParameterType::Position: Component->SetVariablePosition(Parameter.Name, Vector); break;
        case EAoEParameterType::IntegerArray:
            // Array data interfaces upload only when the resolved choices actually change.
            if (UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayInt32(Component, Parameter.Name) != Indices)
                UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayInt32(Component, Parameter.Name, Indices);
            break;
        default: break;
        }
    }
}
}
