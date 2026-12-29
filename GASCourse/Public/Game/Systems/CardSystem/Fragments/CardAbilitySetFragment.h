// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CardFragment.h"
#include "CardAbilitySetFragment.generated.h"

class UGASCourseGameplayEffect;
class UGASCourseGameplayAbility;

/**
 * 
 */
UCLASS()
class GASCOURSE_API UCardAbilitySetFragment : public UCardFragment
{
	GENERATED_BODY()
	
public:
	
	UFUNCTION(BlueprintPure, Category="Card|AbilitySystem")
	TArray<TSoftClassPtr<UGASCourseGameplayAbility>> GetCardAbilities() const
	{
		return CardAbilities;
	}
	
	UFUNCTION(BlueprintPure, Category="Card|AbilitySystem")
	TArray<TSoftClassPtr<UGASCourseGameplayEffect>> GetCardEffects() const
	{
		return CardEffects;
	}
	
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
	
private:
	
	UPROPERTY(EditDefaultsOnly, Category="Card|AbilitySystem")
	TArray<TSoftClassPtr<UGASCourseGameplayAbility>> CardAbilities;
	
	UPROPERTY(EditDefaultsOnly, Category="Card|AbilitySystem")
	TArray<TSoftClassPtr<UGASCourseGameplayEffect>> CardEffects;
};
