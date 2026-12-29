// Fill out your copyright notice in the Description page of Project Settings.

#pragma once


#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CardDefinition.generated.h"

class UCardFragment;

/**
 * Defines a card asset with a unique identity, classification tags, and configurable fragments.
 */
UCLASS(BlueprintType)
class GASCOURSE_API UCardDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
	UPROPERTY()
	FGuid CardId;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Card|Classification", meta=(AllowPrivateAccess="true", Categories="Card.Rarity"))
	FGameplayTag CardRarity;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Card|Classification", meta=(AllowPrivateAccess="true",Categories="Card.Behavior"))
	FGameplayTag CardBehavior;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Card|Classification", meta=(AllowPrivateAccess="true", Categories="Card.CollectionPolicy"))
	FGameplayTag CardCollectionPolicy;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Card|Classification", meta=(AllowPrivateAccess="true", Categories="Card.Color"))
	FGameplayTagContainer CardColors;
	
	UPROPERTY(EditDefaultsOnly, Instanced, Category = "Card|Fragments", meta=(AllowEditInlineCustomization))
	TArray<TObjectPtr<UCardFragment>> Fragments;
	
public:
	
	virtual void PostInitProperties() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
	
	UFUNCTION(BlueprintPure, Category = "Card|Identity")
	FGuid GetCardId() const { return CardId; };
	
	UFUNCTION(BlueprintPure, Category = "Card|Fragments", meta = (DeterminesOutputType = "FragmentClass"))
	UCardFragment* GetCardFragmentClass(TSubclassOf<UCardFragment> FragmentClass, bool& bFound) const;
	
	UFUNCTION(BlueprintPure, Category="Card|Classification")
	FGameplayTag GetCardBehavior() const
	{
		return CardBehavior;
	}
	
	
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
