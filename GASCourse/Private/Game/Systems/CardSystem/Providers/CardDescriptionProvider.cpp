// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Providers/CardDescriptionProvider.h"
#include "Game/Systems/CardSystem/Fragments/CardDescriptionFragment.h"

FText UCardDescriptionProvider::BuidDescription_Implementation(const FCardDescriptionRow& DescriptionRow, const FCardDescriptionContext DescriptionContext) const
{
	return FText::FromString("None");
}
