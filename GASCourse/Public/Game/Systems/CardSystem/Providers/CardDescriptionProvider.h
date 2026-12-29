// Fill out your copyright notice in the Description page of Project Settings.

#pragma once


#include "UObject/Object.h"
#include "CardDescriptionProvider.generated.h"

struct FCardDescriptionContext;
struct FCardDescriptionRow;
/**
 * Provides an extensible method for building card description text from description data and context.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class GASCOURSE_API UCardDescriptionProvider : public UObject
{
	GENERATED_BODY()
	
public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Card|Description")
	FText BuidDescription(const FCardDescriptionRow& DescriptionRow, const FCardDescriptionContext DescriptionContext) const;
};
