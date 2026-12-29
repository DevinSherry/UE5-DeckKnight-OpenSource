#pragma once

#include "NiagaraComponent.h"
#include "GASC_ProjectileTrailTestTypes.generated.h"

// Records the lifecycle without requiring a rendered Niagara asset or GPU simulation.
UCLASS()
class UGASCProjectileTrailTestComponent : public UNiagaraComponent
{
    GENERATED_BODY()
public:
    int32 ActivationCount = 0;
    bool bLastActivationReset = false;
    FTransform ActivationTransform;

    virtual void Activate(bool bReset = false) override
    {
        ++ActivationCount;
        bLastActivationReset = bReset;
        ActivationTransform = GetComponentTransform();
        SetActiveFlag(true);
    }
};
