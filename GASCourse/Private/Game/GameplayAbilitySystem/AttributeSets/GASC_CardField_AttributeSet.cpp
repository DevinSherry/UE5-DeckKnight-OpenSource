// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/GameplayAbilitySystem/AttributeSets/GASC_CardField_AttributeSet.h"
#include "Game/Systems/CardSystem/CardSystemGlobalSettings.h"
#include "GASCourse/GASCourseCharacter.h"
#include "GameplayEffectExtension.h"

UGASC_CardField_AttributeSet::UGASC_CardField_AttributeSet()
{
}

void UGASC_CardField_AttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	
	const UCardSystemGlobalSettings* CardSystemGlobalSettings = GetDefault<UCardSystemGlobalSettings>();
	
	if(Attribute == GetUnlockedActiveAbilitySlotsAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 1.0f, CardSystemGlobalSettings->MaximumActiveAbilitySlots);
	}
	if(Attribute == GetUnlockedPassiveAbilitySlotsAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 1.0f, CardSystemGlobalSettings->MaximumPassiveAbilitySlots);
	}
}

void UGASC_CardField_AttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	
	const UCardSystemGlobalSettings* CardSystemGlobalSettings = GetDefault<UCardSystemGlobalSettings>();
	
	if(Attribute == GetUnlockedActiveAbilitySlotsAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 1.0f, CardSystemGlobalSettings->MaximumActiveAbilitySlots);
	}
	if(Attribute == GetUnlockedPassiveAbilitySlotsAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 1.0f, CardSystemGlobalSettings->MaximumPassiveAbilitySlots);
	}
}

void UGASC_CardField_AttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);
}

void UGASC_CardField_AttributeSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);
}

void UGASC_CardField_AttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);
}
