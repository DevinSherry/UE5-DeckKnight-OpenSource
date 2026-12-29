// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Character/Player/GASCoursePlayerState.h"
#include "Game/Systems/CardSystem/Components/GASC_CardSystem_CardManager.h"
#include "Game/Systems/CardSystem/Components/GASC_CardCombatComponent.h"
#include "Game/Character/Player/GASCoursePlayerCharacter.h"

AGASCoursePlayerState::AGASCoursePlayerState()
{
	AbilitySystemComponent = CreateDefaultSubobject<UGASCourseAbilitySystemComponent>(TEXT("AbilitySystemComponent"));

	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	PlayerCardManagerComponent = CreateDefaultSubobject<UGASC_CardSystem_CardManager>(TEXT("PlayerCardManagerComponent"));
	CardCombatComponent = CreateDefaultSubobject<UGASC_CardCombatComponent>(TEXT("CardCombatComponent"));

	SetNetUpdateFrequency(100.0f);
}

UGASCourseAbilitySystemComponent* AGASCoursePlayerState::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}


void AGASCoursePlayerState::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	check(AbilitySystemComponent);
}
