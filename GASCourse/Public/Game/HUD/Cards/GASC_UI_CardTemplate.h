// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Blueprint/UserWidget.h"
#include "Game/Systems/CardSystem/DataTypes/GASC_CardSystem_DataTypes.h"
#include "GASC_UI_CardTemplate.generated.h"

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASC_UI_CardTemplate : public UUserWidget
{
	GENERATED_BODY()
	
public:
	
	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable)
	void ActivateCard();
	
	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable)
	void InstantiateCardData();
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Card|Record")	
	FCombatCardRecord CardRecord;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Card|Instance")
	FCardInstanceId CardInstanceId;
	
	UFUNCTION(BlueprintPure, BlueprintNativeEvent)
	bool CanAffordCardCost() const;
};
