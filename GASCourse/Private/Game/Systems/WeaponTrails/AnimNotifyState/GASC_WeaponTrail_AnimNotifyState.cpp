#include "Game/Systems/WeaponTrails/AnimNotifyState/GASC_WeaponTrail_AnimNotifyState.h"
#include "Game/Systems/WeaponTrails/GASC_WeaponTrailSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY(LogGASCourseWeaponTrail);

namespace
{
    UGASC_WeaponTrailSubsystem* TrailSubsystem(const UMeshComponent* Mesh)
    {
        UWorld* World = IsValid(Mesh) ? Mesh->GetWorld() : nullptr;
        return World && !World->bIsTearingDown ? World->GetSubsystem<UGASC_WeaponTrailSubsystem>() : nullptr;
    }
}

UGASC_WeaponTrail_AnimNotifyState::UGASC_WeaponTrail_AnimNotifyState(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    LocationOffset = FVector::ZeroVector;
    RotationOffset = FRotator::ZeroRotator;
    bDestroyAtEnd = false;
}

void UGASC_WeaponTrail_AnimNotifyState::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
    if (auto* Subsystem = TrailSubsystem(MeshComp)) { Subsystem->BeginNotify(MeshComp, this, EventReference); }
}

void UGASC_WeaponTrail_AnimNotifyState::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
    if (auto* Subsystem = TrailSubsystem(MeshComp)) { Subsystem->TickNotify(MeshComp, this, EventReference); }
}

void UGASC_WeaponTrail_AnimNotifyState::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    if (auto* Subsystem = TrailSubsystem(MeshComp)) { Subsystem->EndNotify(MeshComp, this, EventReference); }
    Super::NotifyEnd(MeshComp, Animation, EventReference);
}

UNiagaraComponent* UGASC_WeaponTrail_AnimNotifyState::GetSpawnedEffect(UMeshComponent* MeshComp)
{
    auto* Subsystem = TrailSubsystem(MeshComp);
    return Subsystem ? Subsystem->GetActiveEffect(MeshComp, this) : nullptr;
}
