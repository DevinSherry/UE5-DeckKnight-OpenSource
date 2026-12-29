// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Game/GameplayAbilitySystem/AttributeSets/GASCourseAttributeSet.h"
#include "GASC_CardField_AttributeSet.generated.h"

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASC_CardField_AttributeSet : public UGASCourseAttributeSet
{
	GENERATED_BODY()
	
public:
	
	UGASC_CardField_AttributeSet();
	
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;
	virtual void PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
	
public:

	/*
	UPROPERTY(BlueprintReadOnly, Category = "CardFieldAttributeSet")
	FGameplayAttributeData MaximumActiveAbilitySlots;
	ATTRIBUTE_ACCESSORS(UGASC_CardField_AttributeSet, MaximumActiveAbilitySlots)
	*/
	
	UPROPERTY(BlueprintReadOnly, Category = "CardFieldAttributeSet")
	FGameplayAttributeData UnlockedActiveAbilitySlots;
	ATTRIBUTE_ACCESSORS(UGASC_CardField_AttributeSet, UnlockedActiveAbilitySlots)

	UPROPERTY(BlueprintReadOnly, Category = "CardFieldAttributeSet")
	FGameplayAttributeData UnlockedPassiveAbilitySlots;
	ATTRIBUTE_ACCESSORS(UGASC_CardField_AttributeSet, UnlockedPassiveAbilitySlots)
	
	UPROPERTY(BlueprintReadOnly, Category = "Character Deck Attributes")
	FGameplayAttributeData MaxHandCount;
	ATTRIBUTE_ACCESSORS(UGASC_CardField_AttributeSet, MaxHandCount)

	UPROPERTY(BlueprintReadOnly, Category = "Character Deck Attributes")
	FGameplayAttributeData MaxDeckCount;
	ATTRIBUTE_ACCESSORS(UGASC_CardField_AttributeSet, MaxDeckCount)
};
