// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Components/GASC_CardCombatComponent.h"
#include "Game/Character/Player/GASCoursePlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Game/GameplayAbilitySystem/AttributeSets/GASC_CardResourcesAttributeSet.h"
#include "Game/Systems/CardSystem/CardSystemGlobalSettings.h"
#include "Game/Systems/CardSystem/Fragments/CardPointCostFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardAbilitySetFragment.h"
#include "Game/Systems/CardSystem/Definitions/CardDefinition.h"
#include "Game/Systems/CardSystem/WorldSubsystem/GASC_EncounterWorldSubsystem.h"
#include "Game/DeveloperSettings/UGASC_AbilitySystemSettings.h"
#include "Game/GameplayAbilitySystem/AttributeSets/GASC_CardField_AttributeSet.h"
#include "Game/Systems/CardEnergy/GASCourseCardEnergyCostExecution.h"
#include "Game/Systems/CardSystem/Fragments/CardLevelFragment.h"
#include "Game/Systems/CardSystem/Tags/CardSystemGameplayTags.h"

namespace GASCourse_CardCombatComponentCVars
{
	static bool bIgnoreCardCosts = false;
	FAutoConsoleVariableRef CvarIgnoreCardCost(
		TEXT("GASCourseDebug.CardCombatComponent.IgnoreCardCosts"),
		bIgnoreCardCosts,
		TEXT("Ignore costs of cards. Card resource is not spent, and you can activate any card, regardless of cost (Enabled: true, Disabled: false)"));
	
}

// Sets default values for this component's properties
UGASC_CardCombatComponent::UGASC_CardCombatComponent()
{
	// ...
}


// Called when the game starts
void UGASC_CardCombatComponent::BeginPlay()
{
	Super::BeginPlay();
	
	PlayerState = Cast<AGASCoursePlayerState>(GetOwner());
	if (PlayerState)
	{
		PlayerController = Cast<AGASCoursePlayerController>(PlayerState->GetPlayerController());
		AbilitySystemComponent = PlayerState->GetAbilitySystemComponent();
	}
	
	CardSystemGlobalSettings = GetDefault<UCardSystemGlobalSettings>();
	AbilitySystemSettings = GetDefault<UGASC_AbilitySystemSettings>();
}

void UGASC_CardCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Uses the same cleanup path as ordinary encounter termination.
	RequestEncounterTeardown();
	
	Super::EndPlay(EndPlayReason);
}

bool UGASC_CardCombatComponent::InitializeEncounter(const TArray<FCardStartingDeckEntry>& StartingDeck, bool bOverrideStartingCardPoints, float StartingCardPointsOverride)
{
	if (bReadyForCardActions ||
        bCardOperationInProgress ||
        bProcessingPendingCardWork ||
        bEncounterTeardownRequested ||
        bTearingDownEncounter)
    {
        return false;
    }

    if (!IsValid(AbilitySystemComponent) ||
        !AbilitySystemComponent->IsOwnerActorAuthoritative())
    {
        return false;
    }

    if (!ValidateStartingDeckEntries(StartingDeck))
    {
        return false;
    }

    if (HasLeftoverEncounterState())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("%s: Previous card encounter state remains."),
            *GetPathName());

        return false;
    }

    int32 ActiveSlots = 0;
    int32 PassiveSlots = 0;
    int32 HandCapacity = 0;
    float StartingCardPoints = 0.0f;
	
	if (!TryReadEncounterSlotCapacities(ActiveSlots, PassiveSlots))
	{
		UE_LOGFMT(LogTemp, Warning, "TryReadEncounterSlotCapacities failed.");
		return false;
	}
	if (!TryReadHandCapacity(HandCapacity))
	{
		UE_LOGFMT(LogTemp, Warning, "TryReadHandCapacity failed.");
		return false;
	}
	
	if (!TryCalculateStartingCardPoints(bOverrideStartingCardPoints, StartingCardPointsOverride,StartingCardPoints))
	{
		UE_LOGFMT(LogTemp, Warning, "TryCalculateStartingCardPoints failed.");
		return false;
	}

    {
        TGuardValue<bool> OperationGuard(
            bCardOperationInProgress,
            true);

        bool bInitializationSucceeded = false;

        ON_SCOPE_EXIT
        {
            if (!bInitializationSucceeded)
            {
                PendingDrawnCardIds.Reset();
                PendingResolutionCardIds.Reset();
                bHandChangedPending = false;

                CurrentPlayerHandInstancedIDs.Reset();
                PlayerCombatDeckInstanceIDs.Reset();
                CardInstances.Reset();

                EncounterMaximumActiveSlots = 0;
                EncounterMaximumPassiveSlots = 0;
            }
        };

        EncounterMaximumActiveSlots = ActiveSlots;
        EncounterMaximumPassiveSlots = PassiveSlots;

        CardInstances.Reserve(StartingDeck.Num());
        PlayerCombatDeckInstanceIDs.Reserve(StartingDeck.Num());

        for (const FCardStartingDeckEntry& Entry : StartingDeck)
        {
            FCardInstanceId CreatedCardId;

            if (!CreateCombatCardInDeck(
                    Entry.CardDefinition.Get(),
                    Entry.CardLevel,
                    CreatedCardId))
            {
                return false;
            }
        }

        // Shuffle the runtime deck.
        for (int32 Index = PlayerCombatDeckInstanceIDs.Num() - 1;
             Index > 0;
             --Index)
        {
            const int32 SwapIndex = FMath::RandRange(0, Index);
            PlayerCombatDeckInstanceIDs.Swap(Index, SwapIndex);
        }

        const int32 OpeningDrawCount = FMath::Min(
            HandCapacity,
            PlayerCombatDeckInstanceIDs.Num());

        CurrentPlayerHandInstancedIDs.Reserve(OpeningDrawCount);
        PendingDrawnCardIds.Reserve(OpeningDrawCount);

        for (int32 Index = 0; Index < OpeningDrawCount; ++Index)
        {
            FCardInstanceId DrawnCardId;

            if (!DrawTopCardToHand(DrawnCardId))
            {
                return false;
            }

            PendingDrawnCardIds.Add(DrawnCardId);
            bHandChangedPending = true;
        }

        // All fallible card setup has succeeded.
        AbilitySystemComponent->SetNumericAttributeBase(
            UGASC_CardResourcesAttributeSet::
                GetCurrentCardEnergyAttribute(),
            StartingCardPoints);

        bInitializationSucceeded = true;
    }

    // Resource callbacks may have requested teardown during setup.
    if (bEncounterTeardownRequested)
    {
        TryFinalizeRequestedTeardown();
        return false;
    }

    bReadyForCardActions = true;
	
	//Add input mapping context
	PushInputMappingContext(PlayerInputMappingContext);

    // Keep teardown deferred until initialization listeners finish.
    {
        TGuardValue<bool> NotificationGuard(
            bProcessingPendingCardWork,
            true);

        OnCardCombatInitialized.Broadcast();
    }

    // Publish opening draws, or service teardown before further work.
	TArray<FCardInstanceId> OpeningDrawnCards = PendingDrawnCardIds;
    ProcessPendingCardWork();
	OnCardOpeningDrawCompletedEvent.Broadcast(OpeningDrawnCards);

    // A listener may have requested and completed teardown.
    return bReadyForCardActions;
}

void UGASC_CardCombatComponent::PushInputMappingContext(const FCardSystemInputMappingContext& InputMappingContext) const
{
	if (!PlayerController)
	{
		//Add logging
		return;
	}
	
	if (!InputMappingContext.MappingContext)
	{
		//Add logging
		return;
	}
	
	if (const ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* EnhancedInput = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			FModifyContextOptions ContextOptions;
			ContextOptions.bForceImmediately = true;
			EnhancedInput->AddMappingContext(InputMappingContext.MappingContext, InputMappingContext.MappingPriority, ContextOptions);
		}
	}
}

void UGASC_CardCombatComponent::PopInputMappingContext(const FCardSystemInputMappingContext& InputMappingContext) const
{
	if (!PlayerController)
	{
		return;
	}
	
	if (!InputMappingContext.MappingContext)
	{
		return;
	}
	
	const ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* EnhancedInput = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
	{
		FModifyContextOptions ContextOptions;
		ContextOptions.bForceImmediately = true;
		EnhancedInput->RemoveMappingContext(InputMappingContext.MappingContext, ContextOptions);
	}
}

bool UGASC_CardCombatComponent::DebugIgnoreCardCostEnabled()
{
	return GASCourse_CardCombatComponentCVars::bIgnoreCardCosts;
}

void UGASC_CardCombatComponent::SetDebugIgnoreCardCost(bool bIgnoreCardCost)
{
	GASCourse_CardCombatComponentCVars::bIgnoreCardCosts = bIgnoreCardCost;
}

bool UGASC_CardCombatComponent::CanAffordCardCost(FCardInstanceId CardId) const
{
	const FCombatCardRecord* Card = CardInstances.Find(CardId);

	if (!Card || !IsValid(Card->CardDefinition.Get()))
	{
		return false;
	}

	float EffectiveCost = 0.0f;

	if (!TryCalculateEffectiveCardCost(*Card, EffectiveCost))
	{
		return false;
	}

	return HasSufficientCardPoints(EffectiveCost);
}

FGameplayTag UGASC_CardCombatComponent::GetActiveSlotInputTag(int32 ActiveSlotIndex) const
{
	if (!AbilitySystemSettings || !CardSystemGlobalSettings)
	{
		return FGameplayTag();
	}

	if (ActiveSlotIndex < 0 ||
		ActiveSlotIndex >= CardSystemGlobalSettings->MaximumActiveAbilitySlots)
	{
		return FGameplayTag();
	}

	TArray<FGameplayTag> InputSlotTags;
	AbilitySystemSettings->ActiveAbilitySlotTagContainer
		.GetGameplayTagArray(InputSlotTags);

	if (!InputSlotTags.IsValidIndex(ActiveSlotIndex))
	{
		return FGameplayTag();
	}

	return InputSlotTags[ActiveSlotIndex];
	
}

bool UGASC_CardCombatComponent::DrawTopCardToHand(FCardInstanceId& OutCardId)
{
	OutCardId = FCardInstanceId();
	
	if (PlayerCombatDeckInstanceIDs.IsEmpty())
	{
		return false;
	}
	
	const FCardInstanceId CardId = PlayerCombatDeckInstanceIDs.Last();
	FCombatCardRecord* Record = CardInstances.Find(CardId);
	
	if (!Record || Record->CardZone != ECardZone::Deck || CurrentPlayerHandInstancedIDs.Contains(CardId))
	{
		return false;
	}
	
	PlayerCombatDeckInstanceIDs.RemoveAt(PlayerCombatDeckInstanceIDs.Num() - 1);
	CurrentPlayerHandInstancedIDs.Add(CardId);
	Record->CardZone = ECardZone::Hand;
	OutCardId = CardId;
	
	return true;
}

FCombatCardRecord UGASC_CardCombatComponent::FindCard(FCardInstanceId CardID, bool& bFound)
{
	bFound = false;
	
	if (!CardID.IsValid())
	{
		return {};
	}
	
	const FCombatCardRecord* Record = CardInstances.Find(CardID);
	if (!Record)
	{
		return {};
	}
	
	bFound = true;
	return *Record;
}

TArray<FCardInstanceId> UGASC_CardCombatComponent::GetCardsInHand() const
{
	return CurrentPlayerHandInstancedIDs;
}

bool UGASC_CardCombatComponent::TryPlayCard(FCardInstanceId CardId)
{
	if (!bReadyForCardActions || bCardOperationInProgress)
	{
		return false;
	}

	bool bPlayed = false;

	{
		TGuardValue<bool> OperationGuard(
			bCardOperationInProgress,
			true);

		bPlayed = TryPlayActiveCardInternal(CardId);
	}

	// The operation guard has been released.
	ProcessPendingCardWork();

	return bPlayed;
}

void UGASC_CardCombatComponent::RequestEncounterTeardown()
{
	if (bTearingDownEncounter || bEncounterTeardownRequested)
	{
		return;
	}

	if (IsValid(AbilitySystemComponent) &&
		!AbilitySystemComponent->IsOwnerActorAuthoritative())
	{
		return;
	}

	// Already fully idle: avoid duplicate teardown notifications.
	if (!bReadyForCardActions &&
		!bCardOperationInProgress &&
		!bProcessingPendingCardWork &&
		!HasLeftoverEncounterState())
	{
		return;
	}

	bEncounterTeardownRequested = true;
	bReadyForCardActions = false;
	
	PopInputMappingContext(PlayerInputMappingContext);

	TryFinalizeRequestedTeardown();
}

void UGASC_CardCombatComponent::TryFinalizeRequestedTeardown()
{
	if (!bEncounterTeardownRequested ||
	bCardOperationInProgress ||
	bProcessingPendingCardWork ||
	bTearingDownEncounter)
	{
		return;
	}

	// Clear before cleanup can invoke external callbacks.
	bEncounterTeardownRequested = false;

	if (!TeardownEncounterInternal())
	{
		bEncounterTeardownRequested = true;

		UE_LOG(
			LogTemp,
			Error,
			TEXT("%s: Could not finalize encounter teardown."),
			*GetPathName());
	}
}

void UGASC_CardCombatComponent::HandleAbilityCommitted(UGameplayAbility* Ability)
{
	if (!IsValid(Ability))
	{
		return;
	}
	
	const FGameplayAbilitySpecHandle SpecHandle = Ability->GetCurrentAbilitySpecHandle();
	const FFieldGroupID* GroupID = ActiveAbilityGroups.Find(SpecHandle);
	if (!GroupID)
	{
		return;
	}
	
	const FFieldGroupID CommittedGroupId = *GroupID;
	ActiveCardAbilityComitted.Broadcast(Cast<UGASCourseGameplayAbility>(Ability), CommittedGroupId);
	
}

void UGASC_CardCombatComponent::HandleAbilityCleared(UGameplayAbility* Ability)
{
	if (!IsValid(Ability))
	{
		return;
	}
	
	const FGameplayAbilitySpecHandle SpecHandle = Ability->GetCurrentAbilitySpecHandle();
	const FFieldGroupID* GroupID = ActiveAbilityGroups.Find(SpecHandle);
	if (!GroupID)
	{
		return;
	}
	
	const FFieldGroupID CommittedGroupId = *GroupID;
	ActiveCardAbilityCleared.Broadcast(Cast<UGASCourseGameplayAbility>(Ability), CommittedGroupId);
	
	RemoveActiveAbilityAssociation(CommittedGroupId, SpecHandle);
	RemovePendingActiveFieldGroup(CommittedGroupId);
}

FCardInstanceId UGASC_CardCombatComponent::AllocateCardInstanceId()
{
	FCardInstanceId ID;
	
	if (NextCardInstanceID < 0 || NextCardInstanceID == MAX_int32)
	{
		return ID;
	}
	
	ID.InstanceIDValue = NextCardInstanceID++;
	return ID;
}

FFieldGroupID UGASC_CardCombatComponent::AllocateFieldGroupId()
{
	FFieldGroupID ID;
	
	if (NextFieldGroupID < 0 || NextFieldGroupID == MAX_int32)
	{
		return ID;
	}
	
	ID.GroupIDValue = NextFieldGroupID++;
	return ID;
}

bool UGASC_CardCombatComponent::InitializeActiveSlotCapacity(int32 UnlockedSlotCount)
{
	int32 MaxActiveSlotCapacity = 0;
	if (CardSystemGlobalSettings)
	{
		MaxActiveSlotCapacity = CardSystemGlobalSettings->MaximumActiveAbilitySlots;
	}
	
	if (UnlockedSlotCount < 1 || UnlockedSlotCount > MaxActiveSlotCapacity)
	{
		return false;
	}
	
	if (!FieldGroups.IsEmpty() || !ActiveSlotGroups.IsEmpty() || !PassiveSlotGroups.IsEmpty())
	{
		return false;
	}
	
	EncounterMaximumActiveSlots = UnlockedSlotCount;
	return true;
}

bool UGASC_CardCombatComponent::InitializePassiveSlotCapacity(int32 UnlockedSlotCount)
{
	int32 MaxPassiveSlotCapacity = 0;
	if (CardSystemGlobalSettings)
	{
		MaxPassiveSlotCapacity = CardSystemGlobalSettings->MaximumPassiveAbilitySlots;
	}
	
	if (UnlockedSlotCount < 1 || UnlockedSlotCount > MaxPassiveSlotCapacity)
	{
		return false;
	}
	
	if (!FieldGroups.IsEmpty() || !ActiveSlotGroups.IsEmpty() || !PassiveSlotGroups.IsEmpty())
	{
		return false;
	}
	
	EncounterMaximumPassiveSlots = UnlockedSlotCount;
	return true;
}

bool UGASC_CardCombatComponent::FindFirstAvailableActiveSlot(FFieldSlotAddress& OutSlot, FGameplayTag& OutInputTag)
{
	OutSlot = FFieldSlotAddress();
	OutInputTag = FGameplayTag();
	
	int32 MaxActiveSlots = 0;
	if (CardSystemGlobalSettings)
	{
		MaxActiveSlots = CardSystemGlobalSettings->MaximumActiveAbilitySlots;
	}
	
	if (EncounterMaximumActiveSlots < 1 || EncounterMaximumActiveSlots > MaxActiveSlots)
	{
		return false;
	}
	
	for (int32 ActiveSlotIndex = 0; ActiveSlotIndex < EncounterMaximumActiveSlots; ++ActiveSlotIndex)
	{
		if (ActiveSlotGroups.Contains(ActiveSlotIndex))
		{
			continue;
		}
		
		const FGameplayTag InputTag = GetActiveSlotInputTag(ActiveSlotIndex);
		if (!InputTag.IsValid())
		{
			return false;
		}
		
		OutSlot.SlotCategory = EFieldSlotCategory::Active;
		OutSlot.AddressValue = ActiveSlotIndex;
		OutInputTag = InputTag;
		
		return true;
	}
	return false;
}

bool UGASC_CardCombatComponent::CreatePendingActiveFieldGroup(const FFieldSlotAddress& SlotAddress, FCardInstanceId CardInstanceId,
	FFieldGroupID& OutGroupID)
{
	OutGroupID = FFieldGroupID();
	
	if (!CardInstanceId.IsValid() || !SlotAddress.IsValid() || SlotAddress.SlotCategory != EFieldSlotCategory::Active)
	{
		return false;
	}
	
	int32 MaxActiveSlots = 0;
	if (CardSystemGlobalSettings)
	{
		MaxActiveSlots = CardSystemGlobalSettings->MaximumActiveAbilitySlots;
	}
	
	if (EncounterMaximumActiveSlots < 1 || EncounterMaximumActiveSlots > MaxActiveSlots || SlotAddress.AddressValue >= EncounterMaximumActiveSlots)
	{
		return false;
	}
	
	if (ActiveSlotGroups.Contains(SlotAddress.AddressValue))
	{
		return false;
	}
	
	const FFieldGroupID GroupID = AllocateFieldGroupId();
	if (!GroupID.IsValid())
	{
		return false;
	}
	
	FCardFieldInGroupRecord GroupRecord;
	GroupRecord.SlotAddress = SlotAddress;
	GroupRecord.ContributingCards.Add(CardInstanceId);
	FieldGroups.Add(GroupID, MoveTemp(GroupRecord));
	ActiveSlotGroups.Add(SlotAddress.AddressValue, GroupID);
	
	OutGroupID = GroupID;
	return true;
}

bool UGASC_CardCombatComponent::RemovePendingActiveFieldGroup(FFieldGroupID GroupID)
{
	const FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(GroupID);
	if (!GroupRecord || GroupRecord->SlotAddress.SlotCategory != EFieldSlotCategory::Active)
	{
		return false;
	}
	
	if (!GroupRecord->ActiveAbilities.IsEmpty() || !GroupRecord->PassiveEffects.IsEmpty())
	{
		return false;
	}
	
	const int32 SlotIndex = GroupRecord->SlotAddress.AddressValue;
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(SlotIndex);
	
	if (!Occupant || !(*Occupant == GroupID))
	{
		return false;
	}
	
	ActiveSlotGroups.Remove(SlotIndex);
	FieldGroups.Remove(GroupID);
	
	return true;
}

bool UGASC_CardCombatComponent::AssociateActiveAbility(FFieldGroupID GroupID, FGameplayAbilitySpecHandle SpecHandle)
{
	if (!GroupID.IsValid() || !SpecHandle.IsValid())
	{
		return false;
	}
	
	FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(GroupID);
	if (!GroupRecord || GroupRecord->SlotAddress.SlotCategory != EFieldSlotCategory::Active)
	{
		return false;
	}
	
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(GroupRecord->SlotAddress.AddressValue);
	if (!Occupant || !(*Occupant == GroupID))
	{
		return false;
	}
	
	if (ActiveAbilityGroups.Contains(SpecHandle) || GroupRecord->ActiveAbilities.Contains(SpecHandle))
	{
		return false;
	}
	
	ActiveAbilityGroups.Add(SpecHandle, GroupID);
	GroupRecord->ActiveAbilities.Add(SpecHandle);
	
	return true;
}

bool UGASC_CardCombatComponent::RemoveActiveAbilityAssociation(FFieldGroupID ExpectedGroupID, FGameplayAbilitySpecHandle ExpectedSpecHandle)
{
	if (!ExpectedGroupID.IsValid() || !ExpectedSpecHandle.IsValid())
	{
		return false;
	}
	
	const FFieldGroupID* AssociatedGroupID = ActiveAbilityGroups.Find(ExpectedSpecHandle);
	if (!AssociatedGroupID || !(*AssociatedGroupID == ExpectedGroupID))
	{
		return false;
	}
	
	if (FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(*AssociatedGroupID))
	{
		GroupRecord->ActiveAbilities.RemoveSingle(ExpectedSpecHandle);
	}
	
	ActiveAbilityGroups.Remove(ExpectedSpecHandle);
	return true;
	
}

bool UGASC_CardCombatComponent::GrantSingleActiveAbility(FFieldGroupID GroupID, TSubclassOf<UGASCourseGameplayAbility> AbilityClass,
	int32 EncounterLevel, FGameplayAbilitySpecHandle& OutSpecHandle)
{
	OutSpecHandle = FGameplayAbilitySpecHandle();
	
	if (!IsValid(AbilitySystemComponent) || !AbilitySystemComponent->IsOwnerActorAuthoritative() || !AbilityClass || 
		AbilityClass->HasAnyClassFlags(CLASS_Abstract) || EncounterLevel < 1)
	{
		return false;
	}
	
	const UGASCourseGameplayAbility* AbilityCDO = AbilityClass->GetDefaultObject<UGASCourseGameplayAbility>();
	if (AbilityCDO->GetActivationPolicy() == EGASCourseAbilityActivationPolicy::OnSpawn)
	{
		return false;
	}
	
	const FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(GroupID);
	if (!GroupRecord || GroupRecord->SlotAddress.SlotCategory != EFieldSlotCategory::Active)
	{
		return false;
	}
	
	const FFieldSlotAddress SlotAddress = GroupRecord->SlotAddress;
	const FGameplayTag InputTag = GetActiveSlotInputTag(SlotAddress.AddressValue);
	
	if (!InputTag.IsValid())
	{
		return false;
	}
	
	FGameplayAbilitySpec Spec(AbilityClass, EncounterLevel);
	Spec.SourceObject = this;
	Spec.GetDynamicSpecSourceTags().AddTag(InputTag);
	
	const FGameplayAbilitySpecHandle ExpectedHandle = Spec.Handle;
	if (!AssociateActiveAbility(GroupID, ExpectedHandle))
	{
		return false;
	}
	
	const FGameplayAbilitySpecHandle GrantedHandle = AbilitySystemComponent->GiveAbility(Spec);
	
	const FGameplayAbilitySpec* GrantedSpec = AbilitySystemComponent->FindAbilitySpecFromHandle(GrantedHandle);
	const FCardFieldInGroupRecord* CurrentGroupRecord = FieldGroups.Find(GroupID);
	const FFieldGroupID* Association = ActiveAbilityGroups.Find(ExpectedHandle);
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(SlotAddress.AddressValue);
	
	const bool bSucceeded = 
		GrantedHandle == ExpectedHandle && GrantedSpec && !GrantedSpec->PendingRemove && CurrentGroupRecord && CurrentGroupRecord->SlotAddress == SlotAddress &&
			CurrentGroupRecord->ActiveAbilities.Contains(ExpectedHandle) && Association && *Association == GroupID && Occupant && *Occupant == GroupID;
	
	if (!bSucceeded)
	{
		RemoveActiveAbilityAssociation(GroupID, ExpectedHandle);
		AbilitySystemComponent->ClearAbility(ExpectedHandle);
		return false;
	}
	
	AbilityCommittedDelegateHandle = AbilitySystemComponent->AbilityCommittedCallbacks.AddUObject(this, &UGASC_CardCombatComponent::HandleAbilityCommitted);

	if (GrantedSpec)
	{
		UGASCourseGameplayAbility* AbilityInstance =
			Cast<UGASCourseGameplayAbility>(
				GrantedSpec->GetPrimaryInstance());

		if (AbilityInstance)
		{
			AbilityInstance->OnAbilityClearedDelegate.AddUniqueDynamic(
				this,
				&UGASC_CardCombatComponent::HandleAbilityCleared);
		}
	}
	
	OutSpecHandle = ExpectedHandle;
	return true;
				
}

bool UGASC_CardCombatComponent::GrantActiveCardAbilities(FFieldGroupID GroupID, const UCardAbilitySetFragment* AbilitySetFragment,
	int32 EncounterLevel)
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent;
	
	if (!IsValid(ASC) || !ASC->IsOwnerActorAuthoritative() || !AbilitySetFragment || EncounterLevel < 1)
	{
		return false;
	}
	
	const FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(GroupID);
	if (!GroupRecord || GroupRecord->SlotAddress.SlotCategory != EFieldSlotCategory::Active || GroupRecord->ContributingCards.Num() != 1 ||
		!GroupRecord->ActiveAbilities.IsEmpty() || !GroupRecord->PassiveEffects.IsEmpty())
	{
		return false;
	}
	
	const FFieldSlotAddress OriginalSlot = GroupRecord->SlotAddress;
	const auto SoftAbilityClasses = AbilitySetFragment->GetCardAbilities();
	
	if (SoftAbilityClasses.IsEmpty())
	{
		return false;
	}
	
	TArray<TSubclassOf<UGASCourseGameplayAbility>> AbilityClasses;
	AbilityClasses.Reserve(SoftAbilityClasses.Num());
	
	for (const auto& AbilityClass : SoftAbilityClasses)
	{
		UClass* LoadedAbilityClass = AbilityClass.Get();
		if (!LoadedAbilityClass || LoadedAbilityClass->HasAnyClassFlags(CLASS_Abstract))
		{
			return false;
		}
		
		const UGASCourseGameplayAbility* AbilityCDO = LoadedAbilityClass->GetDefaultObject<UGASCourseGameplayAbility>();
		if (AbilityCDO->GetActivationPolicy() == EGASCourseAbilityActivationPolicy::OnSpawn)
		{
			return false;
		}
		
		AbilityClasses.Add(LoadedAbilityClass);
	}
	
	TArray<FGameplayAbilitySpecHandle> GrantedHandles;
	GrantedHandles.Reserve(AbilityClasses.Num());
	
	auto Rollback = [&]()
		{
			for (const FGameplayAbilitySpecHandle& Handle : GrantedHandles)
			{
				RemoveActiveAbilityAssociation(GroupID, Handle);
			}
			
			if (IsValid(ASC))
			{
				for (int32 Index = GrantedHandles.Num() - 1; Index >= 0; --Index)
				{
					ASC->ClearAbility(GrantedHandles[Index]);
				}
			}
		};
	
	for (const auto& AbilityClass : AbilityClasses)
	{
		if (AbilitySystemComponent != ASC)
		{
			Rollback();
			return false;
		}
		
		FGameplayAbilitySpecHandle Handle;
		if (!GrantSingleActiveAbility(GroupID, AbilityClass, EncounterLevel, Handle))
		{
			Rollback();
			return false;
		}
		
		GrantedHandles.Add(Handle);
	}
	
	const FCardFieldInGroupRecord* FinalGroupRecord = FieldGroups.Find(GroupID);
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(OriginalSlot.AddressValue);
	
	if (AbilitySystemComponent != ASC || !FinalGroupRecord || !(FinalGroupRecord->SlotAddress == OriginalSlot) || FinalGroupRecord->ActiveAbilities != GrantedHandles
		|| !Occupant || !(*Occupant == GroupID))
	{
		Rollback();
		return false;
	}
	
	for (const FGameplayAbilitySpecHandle& Handle : GrantedHandles)
	{
		const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle);
		const FFieldGroupID* Association = ActiveAbilityGroups.Find(Handle);
		
		if (!Spec || Spec->PendingRemove || !Association || !(*Association == GroupID))
		{
			Rollback();
			return false;
		}
	}
	
	return true;
}

bool UGASC_CardCombatComponent::CreateCombatCardInDeck(UCardDefinition* CardDefinition, int32 EncounterLevel, FCardInstanceId& OutCardID)
{
	OutCardID = FCardInstanceId();
	
	if (!IsValid(CardDefinition))
	{
		return false;
	}
	
	bool bFoundCardLevelFragment = false;
	const UCardLevelFragment* CardLevelFragment = Cast<UCardLevelFragment>(CardDefinition->GetCardFragmentClass(UCardLevelFragment::StaticClass(), bFoundCardLevelFragment));
	
	if (!bFoundCardLevelFragment || !CardLevelFragment || !CardLevelFragment->SupportsCardLevel(EncounterLevel))
	{
		return false;
	}
	
	const FCardInstanceId CardId = AllocateCardInstanceId();
	if (!CardId.IsValid())
	{
		return false;
	}
	
	FCombatCardRecord CombatCardRecord;
	CombatCardRecord.CardDefinition = CardDefinition;
	CombatCardRecord.EncounterLevel = EncounterLevel;
	CombatCardRecord.CardZone = ECardZone::Deck;
	
	CardInstances.Add(CardId, MoveTemp(CombatCardRecord));
	PlayerCombatDeckInstanceIDs.Add(CardId);
	
	OutCardID = CardId;
	return true;
}

bool UGASC_CardCombatComponent::TryGetHandCardForPlay(FCardInstanceId CardId, FCombatCardRecord& OutCard)
{
	OutCard = FCombatCardRecord();
	
	if (!CardId.IsValid())
	{
		return false;
	}
	
	const FCombatCardRecord* Record = CardInstances.Find(CardId);
	if (!Record || !IsValid(Record->CardDefinition.Get()) || Record->CardZone != ECardZone::Hand || !CurrentPlayerHandInstancedIDs.Contains(CardId))
	{
		return false;
	}
	
	OutCard = *Record;
	return true;
}

bool UGASC_CardCombatComponent::TryCalculateEffectiveCardCost(const FCombatCardRecord& Card, float& OutCost) const
{
	OutCost = -1.0f;
	if (!IsValid(AbilitySystemComponent) || !IsValid(Card.CardDefinition.Get()) || Card.EncounterLevel < 1)
	{
		return false;
	}
	
	bool bFoundCostFragment = false;
	
	const UCardPointCostFragment* CostFragment = Cast<UCardPointCostFragment>(Card.CardDefinition->GetCardFragmentClass(UCardPointCostFragment::StaticClass(), bFoundCostFragment));
	if (!bFoundCostFragment || !CostFragment)
	{
		return false;
	}
	
	const float BaseCost = CostFragment->GetCardCostAtLevel(Card.EncounterLevel);
	
	if (!FMath::IsFinite(BaseCost) || BaseCost < 0.0f)
	{
		return false;
	}
	
	const UGASC_CardResourcesAttributeSet* ResourcesAttributeSet = AbilitySystemComponent->GetSet<UGASC_CardResourcesAttributeSet>();
	if (!ResourcesAttributeSet)
	{
		return false;
	}
	
	if (DebugIgnoreCardCostEnabled())
	{
		OutCost = 0.0f;
		return true;
	}
	
	if (AbilitySystemComponent->HasMatchingGameplayTag(Status_CardEnergyCostOverride))
	{
		const float OverrideCost = ResourcesAttributeSet->GetCardEnergyCostOverride();
		if (!FMath::IsFinite(OverrideCost))
		{
			return false;
		}
		OutCost = FMath::Max(0.0f, OverrideCost);
		return true;
	}
	
	const float FlatAdjustment = ResourcesAttributeSet->GetCardEnergyCostAdditive();
	const float Multiplier = ResourcesAttributeSet->GetCardEnergyCostMultiplier();
	
	if (!FMath::IsFinite(Multiplier) || !FMath::IsFinite(FlatAdjustment))
	{
		return false;
	}
	
	const float EffectiveCost = UGASCourseCardEnergyCostExecution::CalculatedModifiedCardCost(BaseCost, FlatAdjustment, Multiplier);
	if (!FMath::IsFinite(EffectiveCost))
	{
		return false;
	}
	
	OutCost = EffectiveCost;
	return true;
}

bool UGASC_CardCombatComponent::TryGetFieldSlotAddress(FFieldGroupID GroupID, FFieldSlotAddress& OutSlotAddress) const
{
	OutSlotAddress = FFieldSlotAddress();
	
	if (!GroupID.IsValid())
	{
		return false;
	}
	
	const FCardFieldInGroupRecord* Group = FieldGroups.Find(GroupID);
	if (!Group)
	{
		return false;
	}
	
	OutSlotAddress = Group->SlotAddress;
	return true;
}

bool UGASC_CardCombatComponent::HasSufficientCardPoints(float EffectiveCost) const
{
	if (!AbilitySystemComponent || !FMath::IsFinite(EffectiveCost) || EffectiveCost < 0.0f)
	{
		return false;
	}
	
	const UGASC_CardResourcesAttributeSet* ResourcesAttributeSet = AbilitySystemComponent->GetSet<UGASC_CardResourcesAttributeSet>();
	if (!ResourcesAttributeSet)
	{
		return false;
	}
	
	const float CurrentPoints = ResourcesAttributeSet->GetCurrentCardEnergy();
	if (!FMath::IsFinite(CurrentPoints) || CurrentPoints < 0.0f)
	{
		return false;
	}
	
	return CurrentPoints >= EffectiveCost;
}

bool UGASC_CardCombatComponent::TryPrepareCardPaymentSpec(const FCombatCardRecord& Card, FGameplayEffectSpecHandle& OutSpec) const
{
	OutSpec = FGameplayEffectSpecHandle();
	
	if (!IsValid(AbilitySystemComponent) || !AbilitySystemComponent->IsOwnerActorAuthoritative() || !CardSystemGlobalSettings || !IsValid(Card.CardDefinition.Get()) 
		|| Card.EncounterLevel < 1)
	{
		return false;
	}
	
	UClass* EffectClass = CardSystemGlobalSettings->CardPlayCostGameplayEffect.Get();
	if (!EffectClass || EffectClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return false;
	}
	
	const UGameplayEffect* EffectCDO = EffectClass->GetDefaultObject<UGameplayEffect>();
	if (EffectCDO->DurationPolicy != EGameplayEffectDurationType::Instant)
	{
		return false;
	}
	
	bool bFoundCostFragment = false;
	const UCardPointCostFragment* CardPointCostFragment = Cast<UCardPointCostFragment>(Card.CardDefinition.Get()->GetCardFragmentClass(UCardPointCostFragment::StaticClass(), bFoundCostFragment));
	if (!bFoundCostFragment || !CardPointCostFragment)
	{
		return false;
	}
	
	const float BaseCost = CardPointCostFragment->GetCardCostAtLevel(Card.EncounterLevel);
	if (!FMath::IsFinite(BaseCost) || BaseCost < 0.0f)
	{
		return false;
	}
	
	FGameplayEffectContextHandle EffectContext = AbilitySystemComponent->MakeEffectContext();
	EffectContext.AddSourceObject(this);
	EffectContext.AddInstigator(AbilitySystemComponent->GetOwnerActor(), AbilitySystemComponent->GetOwnerActor());
	
	FGameplayEffectSpecHandle Spec = AbilitySystemComponent->MakeOutgoingSpec(EffectClass, Card.EncounterLevel, EffectContext);
	if (!Spec.IsValid())
	{
		return false;
	}
	
	Spec.Data->SetSetByCallerMagnitude(Data_CardCost, BaseCost);
	OutSpec = Spec;
	return true;
}

bool UGASC_CardCombatComponent::TryApplyCardPayment(const FCombatCardRecord& Card)
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent;
	if (!IsValid(ASC) || !ASC->IsOwnerActorAuthoritative() || !IsValid(ASC->GetAvatarActor()))
	{
		return false;
	}
	
	float EffectiveCost = 0.0f;
	if (!TryCalculateEffectiveCardCost(Card, EffectiveCost) || !HasSufficientCardPoints(EffectiveCost))
	{
		return false;
	}
	
	FGameplayEffectSpecHandle PaymentSpec;
	if (!TryPrepareCardPaymentSpec(Card, PaymentSpec))
	{
		return false;
	}
	
	const FActiveGameplayEffectHandle Result = ASC->ApplyGameplayEffectSpecToSelf(*PaymentSpec.Data.Get());	
	return Result.WasSuccessfullyApplied();
}

bool UGASC_CardCombatComponent::ValidatePendingActivePlacement(FCardInstanceId CardId, FFieldGroupID GroupId, int32& OutHandIndex) const
{
	OutHandIndex = INDEX_NONE;
	
	const FCombatCardRecord* CardRecord = CardInstances.Find(CardId);
	const FCardFieldInGroupRecord* GroupRecord = FieldGroups.Find(GroupId);
	
	if (!CardRecord || 
		!IsValid(CardRecord->CardDefinition.Get()) ||
		CardRecord->CardZone != ECardZone::Hand ||
		!GroupRecord ||
		GroupRecord->SlotAddress.SlotCategory != EFieldSlotCategory::Active ||
		GroupRecord->ContributingCards.Num() != 1 ||
		!(GroupRecord->ContributingCards[0] == CardId) ||
		GroupRecord->ActiveAbilities.IsEmpty() ||
		!GroupRecord->PassiveEffects.IsEmpty())
	{
		return false;
	}
	
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(GroupRecord->SlotAddress.AddressValue);
	if (!Occupant || !(*Occupant == GroupId))
	{
		return false;
	}
	
	const int32 HandIndex = CurrentPlayerHandInstancedIDs.IndexOfByKey(CardId);
	if (HandIndex == INDEX_NONE)
	{
		return false;
	}
	
	OutHandIndex = HandIndex;
	return true;
}

void UGASC_CardCombatComponent::CommitActiveCardToField(FCardInstanceId CardId, int32 HandIndex)
{
	check(bCardOperationInProgress);
	FCombatCardRecord& Card = CardInstances.FindChecked(CardId);
	check(Card.CardZone == ECardZone::Hand);
	check(CurrentPlayerHandInstancedIDs.IsValidIndex(HandIndex));
	check(CurrentPlayerHandInstancedIDs[HandIndex] == CardId);
	
	CurrentPlayerHandInstancedIDs.RemoveAt(HandIndex);
	Card.CardZone = ECardZone::Field;
}

bool UGASC_CardCombatComponent::RollbackPendingActiveFieldGroup(FFieldGroupID GroupId, UAbilitySystemComponent* GrantASC)
{
	if (!bCardOperationInProgress || !IsValid(GrantASC) || !GrantASC->IsOwnerActorAuthoritative())
	{
		return false;
	}
	
	const FCardFieldInGroupRecord* Group = FieldGroups.Find(GroupId);
	if (!Group || Group->SlotAddress.SlotCategory != EFieldSlotCategory::Active ||
		Group->ContributingCards.Num() != 1 ||
		!Group->PassiveEffects.IsEmpty())
	{
		return false;
	}
	
	const FCardInstanceId CardId = Group->ContributingCards[0];
	const FCombatCardRecord* Card = CardInstances.Find(CardId);
	
	if (!Card || Card->CardZone != ECardZone::Hand || !CurrentPlayerHandInstancedIDs.Contains(CardId))
	{
		return false;
	}
	
	const FFieldGroupID* Occupant = ActiveSlotGroups.Find(Group->SlotAddress.AddressValue);
	if (!Occupant || !(*Occupant == GroupId))
	{
		return false;
	}
	
	const TArray<FGameplayAbilitySpecHandle> Handles = Group->ActiveAbilities;
	for (const FGameplayAbilitySpecHandle& Handle : Handles)
	{
		const FFieldGroupID* Association = ActiveAbilityGroups.Find(Handle);
		if (!Association || !(*Association == GroupId))
		{
			return false;
		}
	}
	
	for (const FGameplayAbilitySpecHandle& Handle : Handles)
	{
		RemoveActiveAbilityAssociation(GroupId, Handle);
	}
	
	for (int32 Index = Handles.Num() - 1; Index >= 0; --Index)
	{
		GrantASC->ClearAbility(Handles[Index]);
	}
	
	return RemovePendingActiveFieldGroup(GroupId);
}

void UGASC_CardCombatComponent::QueueSuccessfulActivePlay(FCardInstanceId CardId, FFieldGroupID GroupId, const FCombatCardRecord& Card)
{
	check(bCardOperationInProgress);
	
	FCardPlayedNotification Notification;
	Notification.CardId = CardId;
	Notification.GroupId = GroupId;
	Notification.CardDefinition =  Card.CardDefinition;
	Notification.EncounterLevel = Card.EncounterLevel;
	
	PendingCardPlayedNotifications.Add(MoveTemp(Notification));
	
	bHandChangedPending = true;
	bAutomaticRefillRequested = true;
	PendingResolutionCardIds.Add(CardId);
	OnCardTryActivationEvent.Broadcast(CardId, GroupId, ECardActivationResult::Success);
}

void UGASC_CardCombatComponent::ProcessPendingCardWork()
{
	if (bCardOperationInProgress || bProcessingPendingCardWork)
    {
        return;
    }

    // Teardown takes priority, including when readiness is false.
    if (bEncounterTeardownRequested)
    {
        TryFinalizeRequestedTeardown();
        return;
    }

    if (!bReadyForCardActions)
    {
        return;
    }

    // Declared first so it runs after ProcessingGuard releases.
    ON_SCOPE_EXIT
    {
        TryFinalizeRequestedTeardown();
    };

    TGuardValue<bool> ProcessingGuard(
        bProcessingPendingCardWork,
        true);

    while (bReadyForCardActions)
    {
        // 1. Publish successful-play notifications.
        if (!PendingCardPlayedNotifications.IsEmpty())
        {
            TArray<FCardPlayedNotification> Notifications =
                MoveTemp(PendingCardPlayedNotifications);

            PendingCardPlayedNotifications.Reset();

            for (const FCardPlayedNotification& Notification : Notifications)
            {
                if (!bReadyForCardActions)
                {
                    return;
                }

                OnCombatCardPlayedEvent.Broadcast(Notification);
            }

            continue;
        }

        // 2. Refill after successful-play callbacks settle.
        if (bAutomaticRefillRequested)
        {
            bool bSucceeded = false;

            {
                TGuardValue<bool> OperationGuard(
                    bCardOperationInProgress,
                    true);

                bSucceeded = TryProcessAutomaticRefillRequest();
            }

            if (!bSucceeded)
            {
                return;
            }

            continue;
        }

        // 3. Publish individual draw notifications.
        if (!PendingDrawnCardIds.IsEmpty())
        {
            TArray<FCardInstanceId> DrawnCardIds =
                MoveTemp(PendingDrawnCardIds);

            PendingDrawnCardIds.Reset();

            for (const FCardInstanceId CardId : DrawnCardIds)
            {
                if (!bReadyForCardActions)
                {
                    return;
                }

                OnCardDrawnEvent.Broadcast(CardId);
            }

            continue;
        }

        // 4. Publish the batched hand update.
        if (bHandChangedPending)
        {
            bHandChangedPending = false;

            OnCombatHandChangedEvent.Broadcast();

            continue;
        }

        // 5. Publish resolution completion after other work settles.
        if (!PendingResolutionCardIds.IsEmpty())
        {
            const FCardInstanceId CardId =
                PendingResolutionCardIds[0];

            PendingResolutionCardIds.RemoveAt(0);

            OnCardResolutionFinishedEvent.Broadcast(CardId);

            continue;
        }

        break;
    }
}

bool UGASC_CardCombatComponent::TryPlayActiveCardInternal(FCardInstanceId CardId)
{
	check(bCardOperationInProgress);

    UAbilitySystemComponent* GrantASC = AbilitySystemComponent;

    if (!bReadyForCardActions
        || !IsValid(GrantASC)
        || !GrantASC->IsOwnerActorAuthoritative())
    {
        return false;
    }

    // 1. Resolve the specific card copy in Hand.
    FCombatCardRecord Card;

    if (!TryGetHandCardForPlay(CardId, Card))
    {
        return false;
    }

    // 2. Confirm this is the Active Card path.
    if (!Card.CardDefinition->GetCardBehavior().MatchesTagExact(
            CardSystemGameplayTags::CardBehavior_ActiveSlot))
    {
        return false;
    }

    // Card Status permission checks belong here.

    // 3. Resolve the card's ability configuration.
    bool bFoundAbilityFragment = false;

    const UCardAbilitySetFragment* AbilityFragment =
        Cast<UCardAbilitySetFragment>(
            Card.CardDefinition->GetCardFragmentClass(
                UCardAbilitySetFragment::StaticClass(),
                bFoundAbilityFragment));

    if (!bFoundAbilityFragment
        || !AbilityFragment
        || !AbilityFragment->GetCardEffects().IsEmpty())
    {
        return false;
    }

    // 4. Select an available unlocked slot.
    FFieldSlotAddress SelectedSlot;
    FGameplayTag SelectedInputTag;

    if (!FindFirstAvailableActiveSlot(
            SelectedSlot, SelectedInputTag))
    {
    	OnCardTryActivationEvent.Broadcast(CardId, FFieldGroupID(), ECardActivationResult::Failure_NoSlotAvailable);
        return false;
    }

    // 5. Preflight affordability and payment configuration.
    float EffectiveCost = 0.0f;
    FGameplayEffectSpecHandle PaymentPreflight;

    if (!TryCalculateEffectiveCardCost(Card, EffectiveCost)
        || !HasSufficientCardPoints(EffectiveCost)
        || !TryPrepareCardPaymentSpec(Card, PaymentPreflight))
    {
    	OnCardTryActivationEvent.Broadcast(CardId, FFieldGroupID(), ECardActivationResult::Failure_Cost);
        return false;
    }

    // 6. Claim the slot through pending group membership.
    FFieldGroupID PendingGroupID;

    if (!CreatePendingActiveFieldGroup(
            SelectedSlot, CardId, PendingGroupID))
    {
    	OnCardTryActivationEvent.Broadcast(CardId, FFieldGroupID(), ECardActivationResult::Failure_NoSlotAvailable);
        return false;
    }

    auto RollbackPlacement = [&]()
    {
        const bool bCleanedUp =
            RollbackPendingActiveFieldGroup(
                PendingGroupID, GrantASC);

        ensureMsgf(
            bCleanedUp,
            TEXT("Failed to roll back pending Active placement."));

        return false;
    };

    // 7. Grant abilities, using the group's slot input tag.
    if (!GrantActiveCardAbilities(
            PendingGroupID, AbilityFragment, Card.EncounterLevel))
    {
        return RollbackPlacement();
    }

    // 8. Revalidate after grant callbacks.
    FCombatCardRecord CurrentCard;
    int32 HandIndex = INDEX_NONE;

    if (!bReadyForCardActions
        || AbilitySystemComponent != GrantASC
        || !TryGetHandCardForPlay(CardId, CurrentCard)
        || CurrentCard.CardDefinition != Card.CardDefinition
        || CurrentCard.EncounterLevel != Card.EncounterLevel
        || !ValidatePendingActivePlacement(
            CardId, PendingGroupID, HandIndex))
    {
        return RollbackPlacement();
    }

    // Recheck Card Status permissions here as well.
    // A rejection must call RollbackPlacement().

    // 9. Recheck affordability and apply payment.
    if (!TryApplyCardPayment(CurrentCard))
    {
    	OnCardTryActivationEvent.Broadcast(CardId, FFieldGroupID(), ECardActivationResult::Failure_Cost);
        return RollbackPlacement();
    }

    // 10. Payment committed: complete the callback-free zone change.
    CommitActiveCardToField(CardId, HandIndex);

    // 11. Queue notifications/refill for the outer wrapper.
    QueueSuccessfulActivePlay(
        CardId, PendingGroupID, CurrentCard);

    return true;
}

bool UGASC_CardCombatComponent::ValidateStartingDeckEntries(const TArray<FCardStartingDeckEntry>& StartingDeck) const
{
	if (StartingDeck.IsEmpty() || !CardSystemGlobalSettings)
	{
		return false;
	}

	for (const FCardStartingDeckEntry& Entry : StartingDeck)
	{
		const UCardDefinition* Definition = Entry.CardDefinition.Get();

		if (!IsValid(Definition))
		{
			return false;
		}

		bool bFoundLevelFragment = false;

		const UCardLevelFragment* LevelFragment =
			Cast<UCardLevelFragment>(
				Definition->GetCardFragmentClass(
					UCardLevelFragment::StaticClass(),
					bFoundLevelFragment));

		if (!bFoundLevelFragment ||
			!LevelFragment ||
			!LevelFragment->SupportsCardLevel(Entry.CardLevel) ||
			Entry.CardLevel > CardSystemGlobalSettings->MaximumCardLevel)
		{
			return false;
		}
	}

	return true;
}

bool UGASC_CardCombatComponent::HasLeftoverEncounterState() const
{
	return !CardInstances.IsEmpty()
	|| !PlayerCombatDeckInstanceIDs.IsEmpty()
	|| !CurrentPlayerHandInstancedIDs.IsEmpty()
	|| !FieldGroups.IsEmpty()
	|| !ActiveSlotGroups.IsEmpty()
	|| !PassiveSlotGroups.IsEmpty()
	|| !ActiveAbilityGroups.IsEmpty()
	|| !PassiveEffectGroups.IsEmpty()
	|| !PendingCardPlayedNotifications.IsEmpty()
	|| bHandChangedPending
	|| bAutomaticRefillRequested
	|| EncounterMaximumActiveSlots != 0
	|| EncounterMaximumPassiveSlots != 0
	|| !PendingDrawnCardIds.IsEmpty()
	|| !PendingResolutionCardIds.IsEmpty();
}

bool UGASC_CardCombatComponent::TryReadEncounterSlotCapacities(int32& OutActiveSlots, int32& OutPassiveSlots) const
{
	OutActiveSlots = 0;
	OutPassiveSlots = 0;

	if (!IsValid(AbilitySystemComponent) || !CardSystemGlobalSettings)
	{
		return false;
	}

	constexpr int32 HardMaximumActiveSlots = 4;

	const int32 MaximumActiveSlots = FMath::Min(
		CardSystemGlobalSettings->MaximumActiveAbilitySlots,
		HardMaximumActiveSlots);

	const int32 MaximumPassiveSlots =
		CardSystemGlobalSettings->MaximumPassiveAbilitySlots;

	if (MaximumActiveSlots < 1 || MaximumPassiveSlots < 1)
	{
		return false;
	}

	bool bFoundActive = false;
	bool bFoundPassive = false;

	const float ActiveValue =
		AbilitySystemComponent->GetGameplayAttributeValue(
			UGASC_CardField_AttributeSet::
				GetUnlockedActiveAbilitySlotsAttribute(),
			bFoundActive);

	const float PassiveValue =
		AbilitySystemComponent->GetGameplayAttributeValue(
			UGASC_CardField_AttributeSet::
				GetUnlockedPassiveAbilitySlotsAttribute(),
			bFoundPassive);

	auto IsValidSlotCount = [](float Value, int32 Maximum)
		{
			return FMath::IsFinite(Value)
				&& Value >= 1.0f
				&& Value <= static_cast<float>(Maximum)
				&& Value == FMath::FloorToFloat(Value);
		};

	if (!bFoundActive ||
		!bFoundPassive ||
		!IsValidSlotCount(ActiveValue, MaximumActiveSlots) ||
		!IsValidSlotCount(PassiveValue, MaximumPassiveSlots))
	{
		return false;
	}

	const int32 ActiveSlots = static_cast<int32>(ActiveValue);
	const int32 PassiveSlots = static_cast<int32>(PassiveValue);

	// Every unlocked Active slot needs an input mapping.
	for (int32 Index = 0; Index < ActiveSlots; ++Index)
	{
		if (!GetActiveSlotInputTag(Index).IsValid())
		{
			return false;
		}
	}

	OutActiveSlots = ActiveSlots;
	OutPassiveSlots = PassiveSlots;
	return true;
}

bool UGASC_CardCombatComponent::TryCalculateStartingCardPoints(bool bOverrideStartingCardPoints, float StartingCardPointsOverride,
	float& OutStartingCardPoints) const
{
	OutStartingCardPoints = 0.0f;

	if (!IsValid(AbilitySystemComponent))
	{
		return false;
	}

	bool bFoundMaximum = false;
	bool bFoundCurrent = false;

	const float MaximumPoints =
		AbilitySystemComponent->GetGameplayAttributeValue(
			UGASC_CardResourcesAttributeSet::
				GetMaximumCardEnergyAttribute(),
			bFoundMaximum);

	AbilitySystemComponent->GetGameplayAttributeValue(
		UGASC_CardResourcesAttributeSet::
			GetCurrentCardEnergyAttribute(),
		bFoundCurrent);

	if (!bFoundMaximum ||
		!bFoundCurrent ||
		!FMath::IsFinite(MaximumPoints) ||
		MaximumPoints < 0.0f)
	{
		return false;
	}

	if (bOverrideStartingCardPoints &&
		!FMath::IsFinite(StartingCardPointsOverride))
	{
		return false;
	}

	OutStartingCardPoints = bOverrideStartingCardPoints
		? FMath::Clamp(
			StartingCardPointsOverride,
			0.0f,
			MaximumPoints)
		: MaximumPoints;

	return true;
}

bool UGASC_CardCombatComponent::TryReadHandCapacity(int32& OutHandCapacity) const
{
	OutHandCapacity = 0;

	if (!IsValid(AbilitySystemComponent))
	{
		return false;
	}

	bool bFound = false;

	const float Value =
		AbilitySystemComponent->GetGameplayAttributeValue(
			UGASC_CardField_AttributeSet::GetMaxHandCountAttribute(),
			bFound);

	if (!bFound ||
		!FMath::IsFinite(Value) ||
		Value < 0.0f ||
		static_cast<double>(Value) > static_cast<double>(MAX_int32) ||
		Value != FMath::FloorToFloat(Value))
	{
		return false;
	}

	OutHandCapacity = static_cast<int32>(Value);
	return true;
}

bool UGASC_CardCombatComponent::DrawOpeningHand(int32 InHandCapacity)
{
	const int32 OpeningDrawCount = FMath::Min(InHandCapacity,PlayerCombatDeckInstanceIDs.Num());
	CurrentPlayerHandInstancedIDs.Reserve(OpeningDrawCount);
	
	for (int32 Index = 0; Index < OpeningDrawCount - 1; ++Index)
	{
		FCardInstanceId DrawnCardId;

		if (!DrawTopCardToHand(DrawnCardId))
		{
			// A nonempty, freshly created deck should be internally valid.
			return false;
		}

		// Queue CardDrawn here once its notification payload is implemented.
		// Do not broadcast while initialization is incomplete.
	}
	
	return true;
}

bool UGASC_CardCombatComponent::TryProcessAutomaticRefillRequest()
{
	check(bCardOperationInProgress);

	int32 HandCapacity = 0;

	if (!TryReadHandCapacity(HandCapacity))
	{
		return false;
	}

	// Consume this request before doing the work.
	bAutomaticRefillRequested = false;

	while (CurrentPlayerHandInstancedIDs.Num() < HandCapacity)
	{
		if (PlayerCombatDeckInstanceIDs.IsEmpty())
		{
			break;
		}

		FCardInstanceId DrawnCardId;

		if (!DrawTopCardToHand(DrawnCardId))
		{
			UE_LOG(
				LogTemp,
				Error,
				TEXT("%s: Automatic refill encountered invalid deck state."),
				*GetPathName());

			return false;
		}

		PendingDrawnCardIds.Add(DrawnCardId);
		bHandChangedPending = true;
	}

	return true;
}

bool UGASC_CardCombatComponent::TeardownEncounterInternal()
{
	if (bCardOperationInProgress ||
        bProcessingPendingCardWork ||
        bTearingDownEncounter)
    {
        return false;
    }

    UAbilitySystemComponent* ASC = AbilitySystemComponent;

    if (IsValid(ASC) && !ASC->IsOwnerActorAuthoritative())
    {
        return false;
    }

    bReadyForCardActions = false;

    {
        TGuardValue<bool> OperationGuard(
            bCardOperationInProgress,
            true);

        TGuardValue<bool> TeardownGuard(
            bTearingDownEncounter,
            true);

        // Snapshot owned handles before invoking GAS callbacks.
        TSet<FGameplayAbilitySpecHandle> AbilityHandles;
        TSet<FActiveGameplayEffectHandle> EffectHandles;

        for (const auto& Association : ActiveAbilityGroups)
        {
            AbilityHandles.Add(Association.Key);
        }

        for (const auto& Association : PassiveEffectGroups)
        {
            EffectHandles.Add(Association.Key);
        }

        for (const auto& Entry : FieldGroups)
        {
            const FCardFieldInGroupRecord& Group = Entry.Value;

            for (const FGameplayAbilitySpecHandle& Handle :
                 Group.ActiveAbilities)
            {
                AbilityHandles.Add(Handle);
            }

            for (const FActiveGameplayEffectHandle& Handle :
                 Group.PassiveEffects)
            {
                EffectHandles.Add(Handle);
            }
        }

        if (IsValid(ASC))
        {
            for (const FGameplayAbilitySpecHandle& Handle : AbilityHandles)
            {
                if (!IsValid(ASC))
                {
                    break;
                }

                ASC->CancelAbilityHandle(Handle);

                if (IsValid(ASC))
                {
                    ASC->ClearAbility(Handle);
                }
            }

            for (const FActiveGameplayEffectHandle& Handle : EffectHandles)
            {
                if (!IsValid(ASC))
                {
                    break;
                }

                // Default removal removes the whole active effect.
                ASC->RemoveActiveGameplayEffect(Handle);
            }
        }

        // Retain source associations until GAS cleanup callbacks finish.
        ActiveAbilityGroups.Reset();
        PassiveEffectGroups.Reset();

        FieldGroups.Reset();
        ActiveSlotGroups.Reset();
        PassiveSlotGroups.Reset();

        CurrentPlayerHandInstancedIDs.Reset();
        PlayerCombatDeckInstanceIDs.Reset();
        CardInstances.Reset();

        // Clear after callbacks, which might otherwise enqueue stale work.
        PendingCardPlayedNotifications.Reset();
        PendingDrawnCardIds.Reset();
        PendingResolutionCardIds.Reset();

        bHandChangedPending = false;
        bAutomaticRefillRequested = false;

        EncounterMaximumActiveSlots = 0;
        EncounterMaximumPassiveSlots = 0;
    }

    // Listeners now observe empty runtime state with both guards released.
    OnCardCombatEnded.Broadcast();

    return true;
}