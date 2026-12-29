// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "AbilitySystemInterface.h"
#include "Game/GameplayAbilitySystem/GASCourseAbilitySystemComponent.h"
#include "GameFramework/PlayerState.h"
#include "GASCoursePlayerState.generated.h"

class UGASC_CardCombatComponent;
class UGASC_CardSystem_EncounterManager;
class UGASC_CardSystem_CardManager;
class UDeckManagerComponent;
/**
 * @class AGASCoursePlayerState
 * @brief Represents the player state in the GAS (Gameplay Ability System) course. It derives from APlayerState and implements the IAbilitySystemInterface.
 *
 * This class is responsible for managing the Gameplay Ability System component at the player state level.
 */
UCLASS()
class GASCOURSE_API AGASCoursePlayerState : public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:

	AGASCoursePlayerState();
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = DeckManagement, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UGASC_CardSystem_CardManager> PlayerCardManagerComponent;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = DeckManagement, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UGASC_CardCombatComponent> CardCombatComponent;

public:

	UFUNCTION(BlueprintCallable, Category="GASCourse|PlayerState")
	UGASCourseAbilitySystemComponent* GetGASCourseAbilitySystemComponent() const {return AbilitySystemComponent;}
	
	UFUNCTION(BlueprintCallable, Category="GASCourse|PlayerState|CardSystem")
	UGASC_CardSystem_CardManager* GetCardSystemCardManager() const {return PlayerCardManagerComponent;}
	
	UFUNCTION(BlueprintCallable, Category="GASCourse|PlayerState|CardSystem")
	UGASC_CardCombatComponent* GetCardCombatComponent() const {return CardCombatComponent;}
	
	virtual UGASCourseAbilitySystemComponent* GetAbilitySystemComponent() const override;
	
	virtual void PostInitializeComponents() override;

private:

	UPROPERTY(VisibleAnywhere, Category="GASCourse|PlayerState")
	TObjectPtr<UGASCourseAbilitySystemComponent> AbilitySystemComponent;
	
};
