// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardDescriptionFragment.h"
#include "Game/Systems/CardSystem/Providers/CardDescriptionProvider.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FCardDescriptionRow UCardDescriptionFragment::GetCardDescriptionsRow(bool& bRowFound) const
{
	bRowFound = false;
	
	const UDataTable* CardDescriptionsDataTable = CardDescriptionsRowHandle.DataTable;
	if (CardDescriptionsDataTable == nullptr || CardDescriptionsRowHandle.RowName.IsNone())
	{
		return {};
	}
	
	if (CardDescriptionsDataTable->GetRowStruct() != FCardDescriptionRow::StaticStruct())
	{
		return {};
	}
	
	const FCardDescriptionRow* CardDescriptionRow = CardDescriptionsDataTable->FindRow<FCardDescriptionRow>(CardDescriptionsRowHandle.RowName, TEXT("CardPresentationRow"),
		false);
	
	if (CardDescriptionRow == nullptr)
	{
		return {};
	}
	
	bRowFound = true;
	return *CardDescriptionRow;
}

FText UCardDescriptionFragment::GetCardDescriptionText(UCardDescriptionProvider* PreparedProvider, const FCardDescriptionContext DescriptionContext, bool& bSuccess) const
{
	bSuccess = false;
	bool bRowFound = false;
	FCardDescriptionRow FoundCardDescriptionRow = GetCardDescriptionsRow(bRowFound);
	if (!bRowFound)
	{
		return FText::GetEmpty();
	}
	
	if (DescriptionProviderClass.IsNull())
	{
		bSuccess = true;
		return FoundCardDescriptionRow.CardDescriptionsByLevel[DescriptionContext.CardLevel];
	}
	
	// Resolve only; never load during description evaluation.
	UClass* ExpectedProviderClass = DescriptionProviderClass.Get();

	if (!ExpectedProviderClass)
	{
		return FText::GetEmpty();
	}

	// The caller must supply a valid instance of the configured class.
	if (!IsValid(PreparedProvider)
		|| !PreparedProvider->IsA(ExpectedProviderClass))
	{
		return FText::GetEmpty();
	}

	const FText Description =
		PreparedProvider->BuidDescription(
			FoundCardDescriptionRow,
			DescriptionContext);

	bSuccess = true;
	return Description;
}

#if WITH_EDITOR
EDataValidationResult UCardDescriptionFragment::IsDataValid(class FDataValidationContext& Context) const
{
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	bool bInvalidResult = ParentResult == EDataValidationResult::Invalid;
	
	auto ReportError = [&](const FString& Message)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message)));
			bInvalidResult = true;
		};
	
	const UDataTable* Table = CardDescriptionsRowHandle.DataTable.Get();
	if (!Table)
	{
		ReportError(FString::Printf(TEXT("Card Description DataTable Is Empty/None")));
	}
	else if (Table->GetRowStruct() != FCardDescriptionRow::StaticStruct())
	{
		ReportError(TEXT("Card Presentation DataTable must use FCardPresentationRow."));
	}
	else if (CardDescriptionsRowHandle.RowName.IsNone())
	{
		ReportError(FString::Printf(TEXT("Card Description Row Is Empty/None")));
	}
	
	else
	{
		const FCardDescriptionRow* Row =
			Table->FindRow<FCardDescriptionRow>(
				CardDescriptionsRowHandle.RowName,
				TEXT("CardDescriptionValidation"),
				false);

		if (!Row)
		{
			ReportError(TEXT(
				"The selected Card Description row does not exist."));
		}
		else if (Row->CardDescriptionsByLevel.IsEmpty()
			|| Row->CardDescriptionsByLevel[0].IsEmptyOrWhitespace())
		{
			ReportError(TEXT(
				"A nonempty level-one description template is required."));
		}
	}
	
	return bInvalidResult ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
