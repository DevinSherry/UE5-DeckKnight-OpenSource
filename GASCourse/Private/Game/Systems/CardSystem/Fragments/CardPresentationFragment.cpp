// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardPresentationFragment.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FCardPresentationRow UCardPresentationFragment::GetCardPresentationRow(bool& bRowFound) const
{
	bRowFound = false;
	
	const UDataTable* CardPresentationDataTable = CardPresentationRowHandle.DataTable;
	if (CardPresentationDataTable == nullptr || CardPresentationRowHandle.RowName.IsNone())
	{
		return {};
	}
	
	if (CardPresentationDataTable->GetRowStruct() != FCardPresentationRow::StaticStruct())
	{
		return {};
	}
	
	const FCardPresentationRow* CardPresentationRow = CardPresentationDataTable->FindRow<FCardPresentationRow>(CardPresentationRowHandle.RowName, TEXT("CardPresentationRow"),
		false);
	
	if (CardPresentationRow == nullptr)
	{
		return {};
	}
	
	bRowFound = true;
	return *CardPresentationRow;
}

#if WITH_EDITOR
EDataValidationResult UCardPresentationFragment::IsDataValid(class FDataValidationContext& Context) const
{
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	bool bInvalidResult = ParentResult == EDataValidationResult::Invalid;
	
	auto ReportError = [&](const FString& Message)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message)));
			bInvalidResult = true;
		};
	
	if (CardPresentationRowHandle.RowName.IsNone())
	{
		ReportError(FString::Printf(TEXT("Card Presentation Row Is Empty/None")));
	}
	
	if (CardPresentationRowHandle.DataTable == nullptr)
	{
		ReportError(FString::Printf(TEXT("Card Presentation DataTable Is Empty/None")));
	}
	
	return bInvalidResult ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
