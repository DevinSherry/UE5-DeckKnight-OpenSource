// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "Game/Systems/CardSystem/DataTypes/GASC_CardSystem_DataTypes.h"
#include "GASC_EncounterWorldSubsystem.generated.h"

class AGASCoursePlayerState;
class AGASCoursePlayerController;
class UAbilitySystemComponent;
class UGASC_CardCombatComponent;

struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEncounterStarted);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEncounterEnded);

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASC_EncounterWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
	
public:
	// USubsystem implementation Begin
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	
public:
	
	//Delegates
	UPROPERTY(BlueprintAssignable)
	FOnEncounterStarted OnEncounterStartedEvent;
	
	UPROPERTY(BlueprintAssignable)
	FOnEncounterEnded OnEncounterEndedEvent;
	
public:
	UFUNCTION(BlueprintNativeEvent, Category="Card System|EncounterManager")
	void OnEncounterStarted();
	
	UFUNCTION(BlueprintCallable, Category="Card System|EncounterManager")
	void StartEncounter();
	
	bool CollectEncounterAssetPaths(TArray<FSoftObjectPath>& OutPaths) const;
	bool BeginEncounterAssetLoad();
	
	void FailEncounterPreparation(const TCHAR* Reason);
	
	UFUNCTION(BlueprintCallable, Category = "Card System|EncounterManager")
	void EndEncounter();
	
private:
	bool PreparePlayerDeck();

	UPROPERTY(Transient)
	TArray<FCardStartingDeckEntry> PreparedStartingDeck;

	UPROPERTY(Transient)
	TWeakObjectPtr<UGASC_CardCombatComponent> PendingCardCombatComponent;

	bool bPreparingEncounter = false;
	bool bEncounterActive = false;
	
	TSharedPtr<FStreamableHandle> EncounterAssetLoadHandle;

	UFUNCTION()
	void HandleCardCombatEnded();
	bool bEndingEncounter = false;
	
	void CancelEncounterPreparation();
	void FinishPreparationCancellation();

	// Replace the previous no-argument declaration.
	void OnEncounterAssetsLoaded(uint64 RequestGeneration);

	uint64 PreparationGeneration = 0;

	bool bInitializingCardCombat = false;
	bool bPreparationCancellationRequested = false;
	
	bool bShuttingDown = false;
};
