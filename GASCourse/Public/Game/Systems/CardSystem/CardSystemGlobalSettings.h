// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "CardSystemGlobalSettings.generated.h"

class UGameplayEffect;
/**
 * These are the settings involved with the card system of Deck Knight.
 */
UCLASS(Config=Game, defaultconfig, meta = (DisplayName="Deck Knight Card System Global Settings"))
class GASCOURSE_API UCardSystemGlobalSettings : public UDeveloperSettings
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Deck Knight|Card System")
	int32 MaximumCardLevel = 3;
	
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Deck Knight|Card System")
	int32 MaximumActiveAbilitySlots = 5;
	
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Deck Knight|Card System")
	int32 MaximumPassiveAbilitySlots = 8;
	
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Deck Knight|Card System|Costs")
	TSoftClassPtr<UGameplayEffect> CardPlayCostGameplayEffect;
};
