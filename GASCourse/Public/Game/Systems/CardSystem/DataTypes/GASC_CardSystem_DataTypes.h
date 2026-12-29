// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "GameplayAbilitySpec.h"
#include "GameplayEffectTypes.h"
#include "GASC_CardSystem_DataTypes.generated.h"

class UInputMappingContext;
class UCardDefinition;

UENUM(BlueprintType)
enum class ECardZone : uint8
{
	Deck UMETA(DisplayName="Deck"),
	Hand UMETA(DisplayName="InHand"),
	Field UMETA(DisplayName="Field"),
	Discard UMETA(DisplayName = "DiscardPile"),
};

UENUM(BlueprintType)
enum class EFieldSlotCategory : uint8
{
	Active UMETA(DisplayName="ActiveFieldSlot"),
	Passive UMETA(DisplayName="PassiveFieldSlot"),
};

UENUM(BlueprintType)
enum class ECardRemovedReason : uint8
{
	Activated UMETA(DisplayName="Card Activated"),
	Discarded UMETA(DisplayName="Card Discarded"),
	ForceRemoved UMETA(DisplayName="Card Force Removed"),
};

UENUM(BlueprintType)
enum class ECardActivationResult : uint8
{
	Success UMETA(DisplayName="Card Activation Success"),
	Failure_Cost UMETA(DisplayName="Card Failed Due to Cost"),
	Failure_NoSlotAvailable UMETA(DisplayName="Card Failure No Slot Available"),
	Failure_InvalidData UMETA(DisplayName="Card Failure Card Invalid"),
};

USTRUCT(BlueprintType)
struct FCardSystemInputMappingContext
{
	GENERATED_BODY()
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UInputMappingContext> MappingContext;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	int32 MappingPriority = 1;
};

USTRUCT(BlueprintType)
struct FFieldGroupID
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Field")
	int32 GroupIDValue = INDEX_NONE;
	
	bool IsValid() const
	{
		return GroupIDValue != INDEX_NONE;
	}
	
	bool operator==(const FFieldGroupID& Other) const
	{
		return GroupIDValue == Other.GroupIDValue;
	}
	
	friend uint32 GetTypeHash(const FFieldGroupID& Other)
	{
		return ::GetTypeHash(Other.GroupIDValue);
	}
};

USTRUCT(BlueprintType)
struct FCardInstanceId
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Field")
	int32 InstanceIDValue = INDEX_NONE;
	
	bool IsValid() const
	{
		return InstanceIDValue != INDEX_NONE;
	}
	
	bool operator==(const FCardInstanceId& Other) const
	{
		return InstanceIDValue == Other.InstanceIDValue;
	}
	
	friend uint32 GetTypeHash(const FCardInstanceId& Other)
	{
		return ::GetTypeHash(Other.InstanceIDValue);
	}
};

USTRUCT(BlueprintType)
struct FFieldSlotAddress
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Field")
	EFieldSlotCategory SlotCategory = EFieldSlotCategory::Active;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Field")
	int32 AddressValue = INDEX_NONE;
	
	bool IsValid() const
	{
		//TODO -> Is it necessary to check if category is active or passive?
		return AddressValue != INDEX_NONE;
	}
	
	bool operator==(const FFieldSlotAddress& Other) const
	{
		return SlotCategory == Other.SlotCategory && AddressValue == Other.AddressValue;
	}
	
	friend uint32 GetTypeHash(const FFieldSlotAddress& Other)
	{
		return HashCombine(
			::GetTypeHash(static_cast<uint8>(Other.SlotCategory)),
			::GetTypeHash(Other.AddressValue));
	}
};

USTRUCT(BlueprintType)
struct FCardFieldInGroupRecord
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Field|GroupRecord")
	FFieldSlotAddress SlotAddress;
	
	UPROPERTY()
	TArray<FCardInstanceId> ContributingCards;
	
	UPROPERTY()
	TArray<FGameplayAbilitySpecHandle> ActiveAbilities;
	
	UPROPERTY()
	TArray<FActiveGameplayEffectHandle> PassiveEffects;
	
};

USTRUCT(BlueprintType)
struct FCombatCardRecord
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|CombatRecord")
	TObjectPtr<UCardDefinition> CardDefinition = nullptr;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|CombatRecord")
	int32 EncounterLevel = 1;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|CombatRecord")
	ECardZone CardZone = ECardZone::Deck;
};

USTRUCT(BlueprintType)
struct FCardPlayedNotification
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Events")
	FCardInstanceId CardId;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Events")
	FFieldGroupID GroupId;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Events")
	TObjectPtr<UCardDefinition> CardDefinition = nullptr;
	
	UPROPERTY(BlueprintReadOnly, Category = "Card|Events")
	int32 EncounterLevel = 1;
};

USTRUCT(BlueprintType)
struct FCardStartingDeckEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UCardDefinition> CardDefinition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	int32 CardLevel = 1;
};