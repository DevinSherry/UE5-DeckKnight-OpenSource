// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Components/ActorComponent.h"
#include "Game/Systems/CardSystem/DataTypes/GASC_CardSystem_DataTypes.h"
#include "GASC_CardCombatComponent.generated.h"

class UCardAbilitySetFragment;
class UGASCourseGameplayAbility;
class UGASC_AbilitySystemSettings;
class UGASC_EncounterWorldSubsystem;
class AGASCoursePlayerController;
class AGASCoursePlayerState;
class UAbilitySystemComponent;
class UCardDefinition;
class UCardSystemGlobalSettings;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCardDrawn, FCardInstanceId, Card);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCardRemovedFromPlayerHand, UCardDefinition*, Card, ECardRemovedReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCardTryActivation, FCardInstanceId, Card, FFieldGroupID, FieldGroupID, ECardActivationResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatCardPlayed, const FCardPlayedNotification&, Notification);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCardCombatInitialized);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCombatHandChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCardCombatEnded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCardResolutionFinished, FCardInstanceId, CardId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOpeningDrawCompleted, const TArray<FCardInstanceId>&, DrawnCards);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnActiveCardAbilityComitted, UGASCourseGameplayAbility*, CommittedAbility, const FFieldGroupID, GroupID);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnActiveCardAbilityCleared, UGASCourseGameplayAbility*, ClearedAbility, const FFieldGroupID, GroupID);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent), Blueprintable )
class GASCOURSE_API UGASC_CardCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	UGASC_CardCombatComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;
	
	virtual void EndPlay(
	  const EEndPlayReason::Type EndPlayReason) override;
	
	UPROPERTY(BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess = true))
	UAbilitySystemComponent* AbilitySystemComponent = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Card System|EncounterManager|Input", meta=(AllowPrivateAccess = true))
	FCardSystemInputMappingContext PlayerInputMappingContext;
	
public:
	//Delegates
	UPROPERTY(BlueprintAssignable)
	FOnCardDrawn OnCardDrawnEvent;
	
	UPROPERTY(BlueprintAssignable)
	FOnCardRemovedFromPlayerHand OnCardRemovedFromPlayerHandEvent;
	
	UPROPERTY(BlueprintAssignable, BlueprintCallable, Category="CardSystem")
	FOnCardTryActivation OnCardTryActivationEvent;
	
	UPROPERTY(BlueprintAssignable, BlueprintCallable, Category="CardSystem")
	FOnCombatCardPlayed OnCombatCardPlayedEvent;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnCardCombatInitialized OnCardCombatInitialized;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnCombatHandChanged OnCombatHandChangedEvent;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnCardResolutionFinished OnCardResolutionFinishedEvent;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnCardCombatEnded OnCardCombatEnded;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnOpeningDrawCompleted OnCardOpeningDrawCompletedEvent;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnActiveCardAbilityComitted ActiveCardAbilityComitted;
	
	UPROPERTY(BlueprintAssignable, Category = "Card|Events")
	FOnActiveCardAbilityComitted ActiveCardAbilityCleared;
	
private:
	
	UPROPERTY()
	AGASCoursePlayerState* PlayerState;
	
	UPROPERTY()
	AGASCoursePlayerController* PlayerController;
	
	UPROPERTY()
	UGASC_EncounterWorldSubsystem* EncounterWorldSubsystem;
	
public:
	
	bool InitializeEncounter(const TArray<FCardStartingDeckEntry>& StartingDeck, bool bOverrideStartingCardPoints, float StartingCardPointsOverride);
	
	UFUNCTION(Category="Card System|Card Combat Component|Input")
	void PushInputMappingContext(const FCardSystemInputMappingContext& InputMappingContext) const;
	
	UFUNCTION(Category="Card System|Card Combat Component|Input")
	void PopInputMappingContext(const FCardSystemInputMappingContext& InputMappingContext) const;
	
	UFUNCTION(BlueprintPure, Category="Card System|Card Combat Component|Debug")
	static bool DebugIgnoreCardCostEnabled();
	
	UFUNCTION(BlueprintCallable, Category="Card System|Card Combat Component|Debug")
	static void SetDebugIgnoreCardCost(bool bIgnoreCardCost);
	
	UFUNCTION(BlueprintPure, Category="ard System|Card Combat Component|Card|Cost")
	bool CanAffordCardCost(FCardInstanceId CardId) const;
	
	UFUNCTION(BlueprintPure, Category = "Card|Field")
	FGameplayTag GetActiveSlotInputTag(int32 ActiveSlotIndex) const;
	
	UFUNCTION()
	bool DrawTopCardToHand(FCardInstanceId& OutCardId);
	
	UFUNCTION(BlueprintPure, Category = "Card|Queries")
	FCombatCardRecord FindCard(FCardInstanceId CardID, bool& bFound);
	
	UFUNCTION(BlueprintPure, Category = "Card|Queries")
	TArray<FCardInstanceId> GetCardsInHand() const;
	
	UFUNCTION(BlueprintPure, Category = "Card|Queries")
	bool IsCardOperationInProgress() const
	{
		return bCardOperationInProgress;
	}
	
	UFUNCTION(BlueprintCallable, Category="Card|Combat")
	bool TryPlayCard(FCardInstanceId CardId);
	
	UFUNCTION(BlueprintPure, Category = "Card|Queries")
	bool IsTearingDownEncounter() const
	{
		return bTearingDownEncounter;
	}
	
	UFUNCTION(BlueprintCallable, Category = "Card|Encounter")
	void RequestEncounterTeardown();
	
	UFUNCTION(BlueprintCallable, Category = "Card|Encounter")
	bool DrawOpeningHand(int32 InHandCapacity);
	
	UFUNCTION(BlueprintCallable, Category = "Card|Encounter")
	bool TryCalculateEffectiveCardCost(const FCombatCardRecord& Card, float& OutCost) const;
	
	UFUNCTION(BlueprintPure, Category="Card|Field")
	bool TryGetFieldSlotAddress(FFieldGroupID GroupID, FFieldSlotAddress& OutSlotAddress) const;
	
private:
	
	UPROPERTY(Transient)
	TMap<FFieldGroupID, FCardFieldInGroupRecord> FieldGroups;
	
	UPROPERTY(Transient)
	TMap<int32, FFieldGroupID> ActiveSlotGroups;
	
	UPROPERTY(Transient)
	TMap<int32, FFieldGroupID> PassiveSlotGroups;
	
	UPROPERTY(Transient)
	TMap<FGameplayAbilitySpecHandle, FFieldGroupID> ActiveAbilityGroups;
	
	UPROPERTY(Transient)
	TMap<FActiveGameplayEffectHandle, FFieldGroupID> PassiveEffectGroups;
	
	UPROPERTY(Transient)
	int32 NextFieldGroupID = 0;
	
	UPROPERTY(Transient)
	int32 NextCardInstanceID = 0;
	
	UPROPERTY(Transient)
	int32 EncounterMaximumActiveSlots = 0;
	
	UPROPERTY(Transient)
	int32 EncounterMaximumPassiveSlots = 0;
	
	FCardInstanceId AllocateCardInstanceId();
	FFieldGroupID AllocateFieldGroupId();
	
	bool InitializeActiveSlotCapacity(int32 UnlockedSlotCount);
	bool InitializePassiveSlotCapacity(int32 UnlockedSlotCount);
	
	UPROPERTY()
	const UCardSystemGlobalSettings* CardSystemGlobalSettings = nullptr;
	
	UPROPERTY()
	const UGASC_AbilitySystemSettings* AbilitySystemSettings = nullptr;
	
	UFUNCTION(BlueprintPure, Category = "Card|Field")
	bool FindFirstAvailableActiveSlot(FFieldSlotAddress& OutSlot, FGameplayTag& OutInputTag);
	
	UFUNCTION()
	bool CreatePendingActiveFieldGroup(const FFieldSlotAddress& SlotAddress, FCardInstanceId CardInstanceId, FFieldGroupID& OutGroupID);
	
	UFUNCTION()
	bool RemovePendingActiveFieldGroup(FFieldGroupID GroupID);
	
	UFUNCTION()
	bool AssociateActiveAbility(FFieldGroupID GroupID, FGameplayAbilitySpecHandle SpecHandle);
	
	UFUNCTION()
	bool RemoveActiveAbilityAssociation(FFieldGroupID ExpectedGroupID, FGameplayAbilitySpecHandle ExpectedSpecHandle);
	
	UFUNCTION()
	bool GrantSingleActiveAbility(FFieldGroupID GroupID, TSubclassOf<UGASCourseGameplayAbility> AbilityClass, int32 EncounterLevel, FGameplayAbilitySpecHandle& OutSpecHandle);
	
	UFUNCTION()
	bool GrantActiveCardAbilities(FFieldGroupID GroupID, const UCardAbilitySetFragment* AbilitySetFragment, int32 EncounterLevel);
	
	UPROPERTY(Transient)
	TArray<FCardInstanceId> CurrentPlayerHandInstancedIDs;
	
	UPROPERTY(Transient)
	TMap<FCardInstanceId, FCombatCardRecord> CardInstances;
	
	UPROPERTY(Transient)
	TArray<FCardInstanceId> PlayerCombatDeckInstanceIDs;
	
	UFUNCTION()
	bool CreateCombatCardInDeck(UCardDefinition* CardDefinition, int32 EncounterLevel, FCardInstanceId& OutCardID);
	
	UFUNCTION()
	bool TryGetHandCardForPlay(FCardInstanceId CardId, FCombatCardRecord& OutCard);
	
	UFUNCTION()
	bool HasSufficientCardPoints(float EffectiveCost) const;
	
	UFUNCTION()
	bool TryPrepareCardPaymentSpec(const FCombatCardRecord& Card, FGameplayEffectSpecHandle& OutSpec) const;
	
	UFUNCTION()
	bool TryApplyCardPayment(const FCombatCardRecord& Card);
	
	UFUNCTION()
	bool ValidatePendingActivePlacement(FCardInstanceId CardId, FFieldGroupID GroupId, int32& OutHandIndex) const;
	
	UFUNCTION()
	void CommitActiveCardToField(FCardInstanceId CardId, int32 HandIndex);
	
	UFUNCTION()
	bool RollbackPendingActiveFieldGroup(FFieldGroupID GroupId, UAbilitySystemComponent* GrantASC);
	
	UPROPERTY(Transient)
	bool bCardOperationInProgress = false;
	
	UPROPERTY(Transient)
	bool bReadyForCardActions = false;
	
	UPROPERTY(Transient)
	TArray<FCardPlayedNotification> PendingCardPlayedNotifications;
	
	UPROPERTY(Transient)
	bool bHandChangedPending = false;
	
	UPROPERTY(Transient)
	bool bAutomaticRefillRequested = false;
	
	void QueueSuccessfulActivePlay(FCardInstanceId CardId, FFieldGroupID GroupId, const FCombatCardRecord& Card);
	void ProcessPendingCardWork();
	
	bool TryPlayActiveCardInternal(FCardInstanceId CardId);
	
	UPROPERTY(Transient)
	bool bProcessingPendingCardWork = false;
	
	UPROPERTY(Transient)
	TArray<FCardInstanceId> PendingDrawnCardIds;
	
	bool ValidateStartingDeckEntries(const TArray<FCardStartingDeckEntry>& StartingDeck) const;
	bool HasLeftoverEncounterState() const;
	bool TryReadEncounterSlotCapacities(int32& OutActiveSlots, int32& OutPassiveSlots) const;
	bool TryCalculateStartingCardPoints(bool bOverrideStartingCardPoints,float StartingCardPointsOverride,float& OutStartingCardPoints) const;
	bool TryReadHandCapacity(int32& OutHandCapacity) const;
	bool TryProcessAutomaticRefillRequest();
	
	UPROPERTY(Transient)
	TArray<FCardInstanceId> PendingResolutionCardIds;
	
	bool TeardownEncounterInternal();
	bool bTearingDownEncounter = false;
	
	void TryFinalizeRequestedTeardown();

	UPROPERTY(Transient)
	bool bEncounterTeardownRequested = false;
	
private:
	
	void HandleAbilityCommitted(UGameplayAbility* Ability);
	FDelegateHandle AbilityCommittedDelegateHandle;
	
	UFUNCTION()
	void HandleAbilityCleared(UGameplayAbility* Ability);
};
