// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Fragments/CardPointCostFragment.h"

float UCardPointCostFragment::GetCardCostAtLevel(int32 CardLevel) const
{
	return CardCost.GetValueAtLevel(CardLevel);
}

#if WITH_EDITOR
EDataValidationResult UCardPointCostFragment::IsDataValid(class FDataValidationContext& Context) const
{
	return Super::IsDataValid(Context);
}
#endif

