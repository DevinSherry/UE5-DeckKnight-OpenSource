#pragma once
#include "Abilities/GameplayAbility.h"
#include "GASC_AoETestAbility.generated.h"

/** Native automation fixture: stays active until its grant is removed. */
UCLASS(NotBlueprintable, Transient)
class UGASC_AoETestAbility : public UGameplayAbility
{
    GENERATED_BODY()
  public:
    UGASC_AoETestAbility()
    {
        InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    }
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo *ActorInfo,
                                 const FGameplayAbilityActivationInfo ActivationInfo,
                                 const FGameplayEventData *TriggerEventData) override
    {
        ++Activations;
    }
    int32 Activations = 0;
};
