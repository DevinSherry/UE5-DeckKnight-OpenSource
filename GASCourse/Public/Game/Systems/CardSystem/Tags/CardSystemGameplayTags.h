// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "NativeGameplayTags.h"

class UGameplayTagsManager;

/**
 * 
 */
namespace CardSystemGameplayTags
{
	//Card Rarity
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardRarity_Common);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardRarity_Uncommon);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardRarity_Rare);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardRarity_SpecialRare);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardRarity_Unique);
	
	//Card Behavior
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardBehavior_ActiveSlot);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardBehavior_PassiveSlot);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardBehavior_PassiveSlot_Trap);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardBehavior_Instant);
	
	//Card Collection Policy
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardCollectionPolicy_Collectible);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardCollectionPolicy_CombatOnly);
	
	//Card Colors
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardColor_Red);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardColor_Blue);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardColor_Neutral);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CardColor_Prismatic);
}
