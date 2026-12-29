// Fill out your copyright notice in the Description page of Project Settings.

#pragma once
 
#include "CardFragment.h"
#include "CardPresentationFragment.generated.h"

USTRUCT(BlueprintType)
struct FCardPresentationRow : public FTableRowBase
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Card|Presentation")
	FText CardDisplayName;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Card|Presentation")
	TSoftObjectPtr<UTexture2D> CardIconTexture;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Card|Presentation")
	TSoftObjectPtr<UTexture2D> CardArtworkTexture;
};

/**
 * References presentation data containing the card display name, icon, and artwork.
 */
UCLASS()
class GASCOURSE_API UCardPresentationFragment : public UCardFragment
{
	GENERATED_BODY()
	
	UPROPERTY(EditDefaultsOnly, meta=(RowType="/Script/GASCourse.CardPresentationRow"))
	FDataTableRowHandle CardPresentationRowHandle;
	
public:
	
	UFUNCTION(BlueprintPure, Category = "Card|Presentation")
	FCardPresentationRow GetCardPresentationRow(bool& bRowFound) const;
	
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
