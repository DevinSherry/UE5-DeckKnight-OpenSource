// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CardFragment.h"
#include "ScalableFloat.h"
#include "CardPointCostFragment.generated.h"

/**
 * Handles referencing the base cost of the card. When cost is displayed, it will take into account relevant, external factors such as gameplay tags and attributes that can modify 
 * the total cost. Cost is then run through an execution class for final calculations.
 */
UCLASS()
class GASCOURSE_API UCardPointCostFragment : public UCardFragment
{
	GENERATED_BODY()
	
	/** 
	 * It is advised to reference a relevant curve table for card costs. Not doing so will result in inconsistent card points across different levels.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Card|Cost", meta=(AllowPrivateAccess=true))
	FScalableFloat CardCost;
	
public:
	UFUNCTION(BlueprintPure, Category="Card|Cost")
	float GetCardCostAtLevel(int32 CardLevel) const;
	
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
