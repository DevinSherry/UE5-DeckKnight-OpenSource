// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Game/GameplayAbilitySystem/AttributeSets/GASC_WeaponAttributeSet.h"
#include "GASC_DaggerWeaponAttributeSet.generated.h"

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASC_DaggerWeaponAttributeSet : public UGASCourseAttributeSet
{
	GENERATED_BODY()
	
public: 
	UGASC_DaggerWeaponAttributeSet();
	
	// AttributeSet Overrides
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;
	virtual void PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
	
	UPROPERTY(BlueprintReadOnly, Category = "Weapon|Dagger|Attributes")
	FGameplayAttributeData DaggerHeavyAttack_MaxHit;
	ATTRIBUTE_ACCESSORS(UGASC_DaggerWeaponAttributeSet, DaggerHeavyAttack_MaxHit)
	
	UPROPERTY(BlueprintReadOnly, Category = "Weapon|Dagger|Attributes")
	FGameplayAttributeData DaggerDebuff_DurationMultiplier = 1.0f;
	ATTRIBUTE_ACCESSORS(UGASC_DaggerWeaponAttributeSet, DaggerDebuff_DurationMultiplier)
	
};
