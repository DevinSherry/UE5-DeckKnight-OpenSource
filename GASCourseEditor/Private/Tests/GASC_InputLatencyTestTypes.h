#pragma once

#include "AbilitySystemInterface.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/Pawn.h"
#include "GASC_InputLatencyTestTypes.generated.h"

// Editor-only fixtures: no gameplay assets or player-state initialization are needed.
UCLASS()
class AGASCInputLatencyTestPawn : public APawn, public IAbilitySystemInterface
{
    GENERATED_BODY()
public:
    AGASCInputLatencyTestPawn();
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override { return ASC; }
    UPROPERTY() TObjectPtr<UAbilitySystemComponent> ASC;
};

UCLASS()
class UGASCInputLatencyTestAbility : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UGASCInputLatencyTestAbility();
    static uint64 ActivationFrame;
    static int32 ActivationCount;
    bool bEndImmediately = false;
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

UCLASS()
class UGASCInputLatencyInstantTestAbility : public UGASCInputLatencyTestAbility
{
    GENERATED_BODY()
public:
    UGASCInputLatencyInstantTestAbility() { bEndImmediately = true; }
};
