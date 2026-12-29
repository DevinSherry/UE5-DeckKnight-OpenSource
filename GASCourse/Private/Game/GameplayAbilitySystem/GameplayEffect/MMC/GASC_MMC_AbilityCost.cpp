// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/GameplayAbilitySystem/GameplayEffect/MMC/GASC_MMC_AbilityCost.h"

#include "AbilitySystemComponent.h"
#include "Game/GameplayAbilitySystem/GASCourseGameplayAbility.h"

float UGASC_MMC_AbilityCost::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	if (const UGASCourseGameplayAbility* Ability = Cast<UGASCourseGameplayAbility>(Spec.GetEffectContext().GetAbility()))
	{
		return Ability->GetAbilityCost().GetValueAtLevel(Ability->GetAbilityLevel());
	}
	return 0.0f;
}
