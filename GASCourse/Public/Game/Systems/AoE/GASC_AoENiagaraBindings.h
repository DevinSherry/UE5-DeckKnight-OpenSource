#pragma once
#include "Game/Systems/AoE/GASC_AoETypes.h"
class UNiagaraComponent;
namespace GASC_AoENiagara
{
GASCOURSE_API EAoEParameterType BindingType(EAoEFragmentBinding Binding);
GASCOURSE_API bool Compatible(EAoEParameterType Type, EAoEFragmentBinding Binding);
GASCOURSE_API TArray<int32> ActiveSectors(const FAoEShapeData &Shape);
GASCOURSE_API FTransform PlacementTransform(const FAoEMediaEntry &Entry, const FAoESnapshot &Snapshot);
GASCOURSE_API bool Validate(const FAoEMediaEntry &Entry, const TArray<FAoEFragmentEntry> &Fragments, FString &Error);
GASCOURSE_API void Bind(UNiagaraComponent *Component, const FAoEMediaEntry &Entry, const FAoESnapshot &Snapshot);
}
