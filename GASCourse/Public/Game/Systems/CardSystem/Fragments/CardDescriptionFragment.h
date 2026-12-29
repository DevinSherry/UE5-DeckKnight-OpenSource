// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CardFragment.h"
#include "CardDescriptionFragment.generated.h"

class AGASCourseCharacter;
class UCardDescriptionProvider;

USTRUCT(BlueprintType)
struct FCardDescriptionRow : public FTableRowBase
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = CardDescription)
	TArray<FText> CardDescriptionsByLevel;
};

USTRUCT(BlueprintType)
struct FCardDescriptionContext
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = CardDescription, meta=(ClampMin="1", UIMin="1", ClampMax="3", UIMax="3"))
	int32 CardLevel = 1;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = CardDescription)
	TObjectPtr<AGASCourseCharacter> OwningCharacter;
};

/**
 * References level-specific card descriptions and a provider for resolving description text.
 */
UCLASS()
class GASCOURSE_API UCardDescriptionFragment : public UCardFragment
{
	GENERATED_BODY()
	
	UPROPERTY(EditDefaultsOnly, meta=(RowType="/Script/GASCourse.CardDescriptionRow"))
	FDataTableRowHandle CardDescriptionsRowHandle;
	
	UPROPERTY(EditDefaultsOnly, Category="Card|Providers")
	TSoftClassPtr<UCardDescriptionProvider> DescriptionProviderClass;
	
public:
	
	UFUNCTION(BlueprintPure, Category = "Card|Providers")
	TSoftClassPtr<UCardDescriptionProvider> GetCardDescriptionProviderClass() const
	{
		return DescriptionProviderClass;
	}
	
	UFUNCTION(BlueprintPure, Category = "Card|Description")
	FCardDescriptionRow GetCardDescriptionsRow(bool& bRowFound) const;
	
	UFUNCTION(BlueprintPure, Category = "Card|Description")
	FText GetCardDescriptionText(UCardDescriptionProvider* PreparedProvider, const FCardDescriptionContext DescriptionContext, bool& bSuccess) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
