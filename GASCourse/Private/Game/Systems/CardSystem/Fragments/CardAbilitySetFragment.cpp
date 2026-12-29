// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardAbilitySetFragment.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#if WITH_EDITOR
EDataValidationResult UCardAbilitySetFragment::IsDataValid(class FDataValidationContext& Context) const
{
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	bool bInvalidResult = ParentResult == EDataValidationResult::Invalid;
	
	auto ReportError = [&](const FString& Message)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message)));
			bInvalidResult = true;
		};
	
	if (CardAbilities.Num() == 0 && CardEffects.Num() == 0)
	{
		ReportError(FString::Printf(TEXT("Card Abilities OR Card Effects should have at least one entry between them.")));
		bInvalidResult = true;
	}
	
	return bInvalidResult ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
