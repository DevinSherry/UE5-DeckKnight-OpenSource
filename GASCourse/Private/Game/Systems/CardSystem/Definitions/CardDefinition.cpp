// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Definitions/CardDefinition.h"
#include "Game/Systems/CardSystem/Fragments/CardAbilitySetFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardDescriptionFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardDiscardFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardLevelFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardPointCostFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardPresentationFragment.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

void UCardDefinition::PostInitProperties()
{
	Super::PostInitProperties();
	
#if WITH_EDITOR
	if (!HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject | RF_NeedLoad) && !CardId.IsValid())
	{
		CardId = FGuid::NewGuid();
	}
#endif
}

void UCardDefinition::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	
#if WITH_EDITOR
	
	if (DuplicateMode == EDuplicateMode::Normal && !IsTemplate())
	{
		CardId = FGuid::NewGuid();
	}
	
#endif
}

UCardFragment* UCardDefinition::GetCardFragmentClass(TSubclassOf<UCardFragment> FragmentClass, bool& bFound) const
{
	bFound = false;
	
	if (!FragmentClass)
	{
		return nullptr;
	}
	
	UCardFragment* CardFragment = nullptr;
	for (const TObjectPtr<UCardFragment>& Fragment : Fragments)
	{
		if (!Fragment || !Fragment->IsA(FragmentClass.Get()))
		{
			continue;
		}
		if (CardFragment)
		{
			return nullptr;
		}
		
		CardFragment = Fragment;
	}
	
	bFound = CardFragment != nullptr;
	return CardFragment;
}

#if WITH_EDITOR
EDataValidationResult UCardDefinition::IsDataValid(class FDataValidationContext& Context) const
{
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	bool bInvalidResult = ParentResult == EDataValidationResult::Invalid;
	
	auto ReportError = [&](const FString& Message)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message)));
			bInvalidResult = true;
		};
	
	for (int32 Index = 0; Index < Fragments.Num(); Index++)
	{
		const UCardFragment* Fragment = Fragments[Index].Get();
		if (!Fragment)
		{
			ReportError(FString::Printf(TEXT("Fragments[%d] is empty"), Index));
			continue;
		}
		
		if (Fragment->IsDataValid(Context) == EDataValidationResult::Invalid)
		{
			ReportError(FString::Printf(TEXT("Fragments[%d] (%s) failed validation"), Index, *Fragment->GetClass()->GetName()));
		}
	}
	
	struct FFragmentRule
	{
		UClass* FragmentClass;
		bool bRequired;
	};
	
	const FFragmentRule FragmentRules[] =
	{
		{UCardPresentationFragment::StaticClass(), true},
		{UCardDescriptionFragment::StaticClass(), true},
		{UCardLevelFragment::StaticClass(), true},
		{UCardPointCostFragment::StaticClass(), true},
		{UCardAbilitySetFragment::StaticClass(), false},
		{UCardDiscardFragment::StaticClass(), false}
	};
	
	for (const FFragmentRule& Rule : FragmentRules)
	{
		int32 Count = 0;
		for (const TObjectPtr<UCardFragment>& Fragment : Fragments)
		{
			if (Fragment && Fragment->IsA(Rule.FragmentClass))
			{
				++Count;
			}
		}
		if (Count == 0 && Rule.bRequired)
		{
			ReportError(FString::Printf(TEXT("Missing Required Fragment: %s"), *Rule.FragmentClass->GetName()));
		}
		else if (Count > 1)
		{
			ReportError(FString::Printf(TEXT("Expected at most one of %s; found %d"), *Rule.FragmentClass->GetName(), Count));
		}
	}
	
	return bInvalidResult ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
