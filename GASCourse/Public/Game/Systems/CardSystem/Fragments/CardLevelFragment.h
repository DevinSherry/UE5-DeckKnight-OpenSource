// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CardFragment.h"
#include "CardLevelFragment.generated.h"

/**
 * Defines the maximum supported card level and checks whether a level is supported.
 */
UCLASS()
class GASCOURSE_API UCardLevelFragment : public UCardFragment
{
	GENERATED_BODY()
	
public:
	UFUNCTION(BlueprintPure, Category="Card|Level")
	int32 GetMaximumCardLevel() const
	{
		return MaximumCardLevel;
	}
	
	UFUNCTION(BlueprintPure, Category="Card|Level")
	bool SupportsCardLevel(int32 InCardLevel) const
	{
		return InCardLevel >= 1 && InCardLevel <= MaximumCardLevel;
	}
	
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
	
private:
	UPROPERTY(EditDefaultsOnly, Category = "Card|Level", meta=(AllowPrivateAccess=true, ClampMin=1, ClampMax=3))
	int32 MaximumCardLevel = 1;
	
};
