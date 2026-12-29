// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardEnergy/GASCourseCardEnergyCostExecution.h"
#include "Game/GameplayAbilitySystem/GASCourseAbilitySystemComponent.h"
#include "Game/GameplayAbilitySystem/AttributeSets/GASC_CardResourcesAttributeSet.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Game/Systems/CardSystem/Components/GASC_CardCombatComponent.h"

struct GASCourseCardEnergyCostStatics
{
	DECLARE_ATTRIBUTE_CAPTUREDEF(IncomingCardEnergyCost);
	DECLARE_ATTRIBUTE_CAPTUREDEF(CardEnergyCostMultiplier);
	DECLARE_ATTRIBUTE_CAPTUREDEF(CardEnergyCostOverride);
	DECLARE_ATTRIBUTE_CAPTUREDEF(CardEnergyCostAdditive);
	
	GASCourseCardEnergyCostStatics()
	{
		DEFINE_ATTRIBUTE_CAPTUREDEF(UGASC_CardResourcesAttributeSet, IncomingCardEnergyCost, Source, false);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UGASC_CardResourcesAttributeSet, CardEnergyCostMultiplier, Target, false);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UGASC_CardResourcesAttributeSet, CardEnergyCostOverride, Target, false);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UGASC_CardResourcesAttributeSet, CardEnergyCostAdditive, Target, false);
	}
};

static const GASCourseCardEnergyCostStatics& CardEnergyCostStatics()
{
	static GASCourseCardEnergyCostStatics DStatics;
	return DStatics;
}

UGASCourseCardEnergyCostExecution::UGASCourseCardEnergyCostExecution()
{
	RelevantAttributesToCapture.Add(CardEnergyCostStatics().IncomingCardEnergyCostDef);
	RelevantAttributesToCapture.Add(CardEnergyCostStatics().CardEnergyCostMultiplierDef);
	RelevantAttributesToCapture.Add(CardEnergyCostStatics().CardEnergyCostOverrideDef);
	RelevantAttributesToCapture.Add(CardEnergyCostStatics().CardEnergyCostAdditiveDef);
}

void UGASCourseCardEnergyCostExecution::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	UGASCourseAbilitySystemComponent* TargetAbilitySystemComponent =
	Cast<UGASCourseAbilitySystemComponent>(ExecutionParams.GetTargetAbilitySystemComponent());
	UGASCourseAbilitySystemComponent* SourceAbilitySystemComponent =
		Cast<UGASCourseAbilitySystemComponent>(ExecutionParams.GetSourceAbilitySystemComponent());

	AActor* SourceActor = SourceAbilitySystemComponent ? SourceAbilitySystemComponent->GetAvatarActor() : nullptr;
	AActor* TargetActor = TargetAbilitySystemComponent ? TargetAbilitySystemComponent->GetAvatarActor() : nullptr;

	FGameplayEffectSpec* Spec = ExecutionParams.GetOwningSpecForPreExecuteMod();

	if (!SourceActor || !TargetActor || !Spec)
	{
		return;
	}
	
	// Gather tags
	const FGameplayTagContainer* SourceTags = Spec->CapturedSourceTags.GetAggregatedTags();
	const FGameplayTagContainer* TargetTags = Spec->CapturedTargetTags.GetAggregatedTags();

	FAggregatorEvaluateParameters EvaluationParameters;
	EvaluationParameters.SourceTags = SourceTags;
	EvaluationParameters.TargetTags = TargetTags;
	
	
	const float BaseCardCost = Spec->GetSetByCallerMagnitude(Data_CardCost, false, -1.0f);
	if (!FMath::IsFinite(BaseCardCost) || BaseCardCost < 0.0f
		|| !TargetAbilitySystemComponent->GetSet<UGASC_CardResourcesAttributeSet>())
	{
		return;
	}

	// Match TryCalculateEffectiveCardCost: debug ignore, then override, then modifiers.
	float ModifiedCardCost = 0.0f;
	if (UGASC_CardCombatComponent::DebugIgnoreCardCostEnabled())
	{
		ModifiedCardCost = 0.0f;
	}
	else if (TargetAbilitySystemComponent->HasMatchingGameplayTag(Status_CardEnergyCostOverride))
	{
		float OverrideCost = 0.0f;
		if (!ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(
			CardEnergyCostStatics().CardEnergyCostOverrideDef, EvaluationParameters, OverrideCost)
			|| !FMath::IsFinite(OverrideCost))
		{
			return;
		}

		ModifiedCardCost = FMath::Max(0.0f, OverrideCost);
	}
	else
	{
		float CardCostMultiplier = 0.0f;
		float CardCostAdditive = 0.0f;
		if (!ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(
			CardEnergyCostStatics().CardEnergyCostMultiplierDef, EvaluationParameters, CardCostMultiplier)
			|| !ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(
				CardEnergyCostStatics().CardEnergyCostAdditiveDef, EvaluationParameters, CardCostAdditive)
			|| !FMath::IsFinite(CardCostMultiplier) || !FMath::IsFinite(CardCostAdditive))
		{
			return;
		}

		ModifiedCardCost = CalculatedModifiedCardCost(BaseCardCost, CardCostAdditive, CardCostMultiplier);
	}

	if (!FMath::IsFinite(ModifiedCardCost))
	{
		return;
	}

	// Emit one payment magnitude; the normal path must never overwrite an override.
	OutExecutionOutput.AddOutputModifier(
	FGameplayModifierEvaluatedData(
		CardEnergyCostStatics().IncomingCardEnergyCostProperty,
		EGameplayModOp::Override,
		ModifiedCardCost));
}

float UGASCourseCardEnergyCostExecution::CalculatedModifiedCardCost(float BaseCost, float FlatAdjustment, float CostMultiplier)
{
	const float NonNegativeMultiplier = FMath::Max(0.0f, CostMultiplier);
	return FMath::Max(0.0f, (BaseCost + FlatAdjustment) * NonNegativeMultiplier);
}
