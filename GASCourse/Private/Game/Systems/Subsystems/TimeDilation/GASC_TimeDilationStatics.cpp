#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilationStatics.h"

#include "Engine/Engine.h"
#include "Engine/World.h"

UGASC_TimeDilation_Subsystem* UGASC_TimeDilationStatics::GetTimeDilationSubsystem(const UObject* WorldContextObject)
{
    if (!GEngine || !IsValid(WorldContextObject)) { return nullptr; }
    UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
    if (!IsValid(World) || World->bIsTearingDown || World->IsBeingCleanedUp()) { return nullptr; }
    auto* Subsystem = World->GetSubsystem<UGASC_TimeDilation_Subsystem>();
    return IsValid(Subsystem) && Subsystem->IsInitialized() ? Subsystem : nullptr;
}

FGuid UGASC_TimeDilationStatics::RequestConstantDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type,
    const TArray<AActor*>& Actors, float Scale, float Duration, EGASC_TimeDilation_Priority Priority, FName SourceLabel)
{
    auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject);
    return Subsystem ? Subsystem->RequestConstantDilation(Type, Actors, Scale, Duration, Priority,
        SourceLabel) : FGuid();
}

FGuid UGASC_TimeDilationStatics::RequestBlendDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type,
    const TArray<AActor*>& Actors, float Duration, float MinValue, float MaxValue, EAlphaBlendOption BlendOption,
    bool bReverse, EGASC_TimeDilation_Priority Priority, FName SourceLabel)
{
    auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject);
    return Subsystem ? Subsystem->RequestBlendDilation(Type, Actors, Duration, MinValue, MaxValue, BlendOption, bReverse, Priority,
        SourceLabel) : FGuid();
}

FGuid UGASC_TimeDilationStatics::RequestCurveDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type,
    const TArray<AActor*>& Actors, UCurveFloat* Curve, float OverrideDuration, EGASC_TimeDilation_Priority Priority,
    FName SourceLabel)
{
    auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject);
    return Subsystem ? Subsystem->RequestCurveDilation(Type, Actors, Curve, OverrideDuration, Priority,
        SourceLabel) : FGuid();
}

bool UGASC_TimeDilationStatics::CancelDilation(const UObject* WorldContextObject, FGuid Handle)
{
    auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject);
    return Subsystem && Subsystem->CancelDilation(Handle);
}

void UGASC_TimeDilationStatics::CancelAllDilations(const UObject* WorldContextObject)
{
    if (auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject)) { Subsystem->CancelAllDilations(); }
}

void UGASC_TimeDilationStatics::CancelDilationsOfType(const UObject* WorldContextObject, EGASC_TimeDilation_Type Type)
{
    if (auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject)) { Subsystem->CancelDilationsOfType(Type); }
}

bool UGASC_TimeDilationStatics::IsDilationActive(const UObject* WorldContextObject, FGuid Handle)
{
    auto* Subsystem = GetTimeDilationSubsystem(WorldContextObject);
    return Subsystem && Subsystem->IsDilationActive(Handle);
}
