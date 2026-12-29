// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Components/ActorComponent.h"
#include "Game/Systems/CardSystem/DataTypes/GASC_CardSystem_DataTypes.h"
#include "GASC_CardSystem_CardManager.generated.h"


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent),Blueprintable )
class UGASC_CardSystem_CardManager : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	UGASC_CardSystem_CardManager();
	
	UFUNCTION(BlueprintPure, Category = "CardSystem|CardManager")
	const TArray<FCardStartingDeckEntry>& GetPlayerDeck() const
	{
		return PlayerDeck;
	}

protected:
	// Called when the game starts
	virtual void BeginPlay() override;
	
private:
	UPROPERTY(EditDefaultsOnly, Category = "CardSystem|CardManager")
	TArray<FCardStartingDeckEntry> PlayerDeck;
};
