// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "GASC_CardSystem_BPFunctionLibrary.generated.h"

struct FCardInstanceId;
/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASC_CardSystem_BPFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
	public:
	
	UFUNCTION(BlueprintPure, Category="CardSystem|", meta=(DisplayName="Equal (Card Instance ID)", CompactNodeTitle= "==", Keywords="equal equality equals"))
	static bool EqualCardInstanceID(const FCardInstanceId& A, const FCardInstanceId& B);
	
	
};
