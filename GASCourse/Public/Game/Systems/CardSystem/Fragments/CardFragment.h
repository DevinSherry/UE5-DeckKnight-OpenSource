// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/Object.h"
#include "CardFragment.generated.h"

class UCardDefinition;
/**
 * 
 */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class GASCOURSE_API UCardFragment : public UObject
{
	GENERATED_BODY()
	
public:
	
	UFUNCTION(BlueprintPure)
	const UCardDefinition* GetOwningCardDefinition() const;
};
