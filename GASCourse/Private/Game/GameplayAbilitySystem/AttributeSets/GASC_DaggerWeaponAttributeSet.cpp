// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/GameplayAbilitySystem/AttributeSets/GASC_DaggerWeaponAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "GASCourse/GASCourseCharacter.h"

UGASC_DaggerWeaponAttributeSet::UGASC_DaggerWeaponAttributeSet()
{
}

void UGASC_DaggerWeaponAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	
	if (Attribute == GetDaggerHeavyAttack_MaxHitAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 1.0f, 10.0f);
	}
	
	if (Attribute == GetDaggerDebuff_DurationMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.1f, 10.0f);
	}
}

void UGASC_DaggerWeaponAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
}

void UGASC_DaggerWeaponAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);
}

void UGASC_DaggerWeaponAttributeSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);
}

void UGASC_DaggerWeaponAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);
	
	Super::PostGameplayEffectExecute(Data);
	
	const FGameplayEffectSpec& Spec                     = Data.EffectSpec;
	const FGameplayEffectContextHandle& ContextHandle   = Spec.GetContext();
	const FGameplayTagContainer& DynamicTags            = Spec.DynamicGrantedTags;
	const FGameplayTagContainer& AssetTags              = Spec.GetDynamicAssetTags();
	
	// ---------------------------------------------------------------------
	// Resolve target info once
	// ---------------------------------------------------------------------
	AActor* TargetActor = nullptr;
	AController* TargetController = nullptr;
	AGASCourseCharacter* TargetCharacter = nullptr;
	UGASCourseAbilitySystemComponent* TargetASC = nullptr;

	if (Data.Target.AbilityActorInfo.IsValid())
	{
		const FGameplayAbilityActorInfo* TargetInfo = Data.Target.AbilityActorInfo.Get();
		TargetActor      = TargetInfo->AvatarActor.Get();
		TargetController = TargetInfo->PlayerController.Get();
		TargetCharacter  = Cast<AGASCourseCharacter>(TargetActor);

		if (TargetCharacter)
		{
			TargetASC = Cast<UGASCourseAbilitySystemComponent>(TargetCharacter->GetAbilitySystemComponent());
		}
	}
	
	if (Data.EvaluatedData.Attribute == GetDaggerHeavyAttack_MaxHitAttribute())
	{
		SetDaggerHeavyAttack_MaxHit(FMath::Clamp(GetDaggerHeavyAttack_MaxHit(), 1.0f, 10.0f));
	}
	
	if (Data.EvaluatedData.Attribute == GetDaggerDebuff_DurationMultiplierAttribute())
	{
		SetDaggerDebuff_DurationMultiplier(FMath::Clamp(GetDaggerDebuff_DurationMultiplier(), 0.1f, 10.0f));
	}
}
