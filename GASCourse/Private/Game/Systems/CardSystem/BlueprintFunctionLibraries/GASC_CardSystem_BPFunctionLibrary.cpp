// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/BlueprintFunctionLibraries/GASC_CardSystem_BPFunctionLibrary.h"
#include "Game/Systems/CardSystem/DataTypes/GASC_CardSystem_DataTypes.h"

bool UGASC_CardSystem_BPFunctionLibrary::EqualCardInstanceID(const FCardInstanceId& A, const FCardInstanceId& B)
{
	return A == B;
}
