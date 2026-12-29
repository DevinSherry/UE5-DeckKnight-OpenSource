#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Animation/AnimNotifyQueue.h"
#include "GASC_WeaponTrailSubsystem.generated.h"

class UGASC_WeaponTrails_DataAsset;
class UGASC_WeaponTrail_AnimNotifyState;
class UNiagaraComponent;
class USkeletalMeshComponent;
class UMeshComponent;

/** Persistent runtime selection, scoped to one actor across all weapon indices and montage notify windows. */
USTRUCT()
struct FGASC_WeaponTrailOverride
{
    GENERATED_BODY()
    TWeakObjectPtr<AActor> Actor;
    UPROPERTY(Transient)
    TObjectPtr<UGASC_WeaponTrails_DataAsset> Data = nullptr;
};

/** One notify execution. Runtime state never lives on the shared notify asset. */
USTRUCT()
struct FGASC_WeaponTrailInstance
{
    GENERATED_BODY()
    TWeakObjectPtr<USkeletalMeshComponent> Mesh;
    TWeakObjectPtr<UGASC_WeaponTrail_AnimNotifyState> Notify;
    int32 MontageInstanceID = INDEX_NONE;
    int32 WeaponIndex = 0;
    FName SocketName;
    FVector LocationOffset = FVector::ZeroVector;
    FRotator RotationOffset = FRotator::ZeroRotator;
    bool bTransformByWeaponSocket = false;
    bool bDestroyAtEnd = false;
    float TimeRatio = 0.0f;
    bool bAppliedOverride = false;
    UPROPERTY(Transient)
    FAnimNotifyEvent NotifyEvent;
    bool bHasNotifyEvent = false;
    UPROPERTY(Transient)
    TObjectPtr<const UObject> NotifySource = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UGASC_WeaponTrails_DataAsset> FallbackData = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UGASC_WeaponTrails_DataAsset> AppliedData = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> Component = nullptr;
};

/** Owns notify-driven trails and runtime overrides for this world, including animation preview worlds. */
UCLASS()
class GASCOURSE_API UGASC_WeaponTrailSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    /** Replaces this actor's override for every weapon-trail notify, across all montages and weapon indices.
     * Changes active trails immediately and persists across notify windows until cleared.
     * Override data supplies width as well as Niagara/material/color/lifetime; notify placement is preserved.
     * Does not start a trail outside a notify window. Null/invalid data is rejected; use Clear to restore defaults.
     */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Weapon Trails")
    bool SetWeaponTrailOverride(AActor* TargetActor, UGASC_WeaponTrails_DataAsset* TrailData);

    /** Removes the actor override and restores each active notify's own default data asset. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Weapon Trails")
    bool ClearWeaponTrailOverride(AActor* TargetActor);

    /** Actor override, or null when each notify's fallback will be used. */
    UFUNCTION(BlueprintPure, Category="GASCourse|Weapon Trails")
    UGASC_WeaponTrails_DataAsset* GetWeaponTrailOverride(AActor* TargetActor) const;

    void BeginNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify, const FAnimNotifyEventReference& Reference);
    void TickNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify, const FAnimNotifyEventReference& Reference);
    void EndNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify, const FAnimNotifyEventReference& Reference);
    UNiagaraComponent* GetActiveEffect(UMeshComponent* Mesh, const UGASC_WeaponTrail_AnimNotifyState* Notify) const;

    virtual void Tick(float DeltaTime) override;
    virtual void Deinitialize() override;
    virtual TStatId GetStatId() const override;
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
    friend class FGASCWeaponTrailOverrideTest;
    UPROPERTY(Transient)
    TArray<FGASC_WeaponTrailOverride> Overrides;
    UPROPERTY(Transient)
    TArray<FGASC_WeaponTrailInstance> ActiveTrails;
    TArray<TWeakObjectPtr<UNiagaraComponent>> FadingTrails;
    bool bShuttingDown = false;

    bool IsValidTarget(const AActor* Actor) const;
    int32 FindNotify(USkeletalMeshComponent* Mesh, const UGASC_WeaponTrail_AnimNotifyState* Notify, const FAnimNotifyEventReference& Reference) const;
    void RefreshActor(AActor* Actor);
    void RefreshTrail(FGASC_WeaponTrailInstance& Trail, bool bForce = false);
    UNiagaraComponent* SpawnTrail(const FGASC_WeaponTrailInstance& Trail, UGASC_WeaponTrails_DataAsset* Data, bool bOverridden);
    void UpdateColor(FGASC_WeaponTrailInstance& Trail);
    void StopTrail(FGASC_WeaponTrailInstance& Trail, bool bImmediate);
};
