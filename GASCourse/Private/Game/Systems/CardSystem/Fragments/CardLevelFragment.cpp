// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardLevelFragment.h"
#include "Game/Systems/CardSystem/CardSystemGlobalSettings.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#if WITH_EDITOR
EDataValidationResult UCardLevelFragment::IsDataValid(class FDataValidationContext& Context) const
{
	
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	bool bInvalidResult = ParentResult == EDataValidationResult::Invalid;
	
	auto ReportError = [&](const FString& Message)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message)));
			bInvalidResult = true;
		};
	
	const UCardSystemGlobalSettings* Settings =
	GetDefault<UCardSystemGlobalSettings>();

	if (!Settings)
	{
		ReportError(TEXT("Card System Global Settings are unavailable."));
	}
	else
	{
		const int32 GlobalMaximumCardLevel = Settings->MaximumCardLevel;

		if (GlobalMaximumCardLevel < 1)
		{
			ReportError(TEXT("Global maximum card level must be at least 1."));
		}
		else if (MaximumCardLevel > GlobalMaximumCardLevel)
		{
			ReportError(FString::Printf(
				TEXT("Card maximum level %d exceeds global maximum level %d."),
				MaximumCardLevel,
				GlobalMaximumCardLevel));
		}
	}
	
	if (MaximumCardLevel < 1)
	{
		ReportError(TEXT("Card maximum level must be at least 1."));
	}
	
	return bInvalidResult ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
	
}
#endif
