// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardFragment.h"

const UCardDefinition* UCardFragment::GetOwningCardDefinition() const
{
	const UCardDefinition* OwningCardDefinition = GetTypedOuter<UCardDefinition>();
	return OwningCardDefinition ? OwningCardDefinition : nullptr;
}
