// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Systems/CardSystem/Tags/CardSystemGameplayTags.h"
#include "NativeGameplayTags.h"

namespace CardSystemGameplayTags
{
	// Card Rarity
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardRarity_Common, "Card.Rarity.Common", 
		"Defines the common rarity type for cards. Lowest rarity.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardRarity_Uncommon, "Card.Rarity.Uncommon", 
	"Defines the common rarity type for cards.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardRarity_Rare, "Card.Rarity.Rare", 
	"Defines the common rarity type for cards.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardRarity_SpecialRare, "Card.Rarity.SpecialRare", 
	"Defines the common rarity type for cards.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardRarity_Unique, "Card.Rarity.Unique", 
	"Defines the common rarity type for cards. Highest rarity.")
	
	//Card Behavior
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardBehavior_ActiveSlot, "Card.Behavior.Active", 
	"Abilities that have active behavior are slotted into the active ability bar, activated via input.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardBehavior_PassiveSlot, "Card.Behavior.Passive", 
	"Abilities that have passive behavior are slotted into the passive ability bar. Don't need explicit input for activation.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardBehavior_PassiveSlot_Trap, "Card.Behavior.Passive.Trap", 
	"Abilities that have passive behavior are slotted into the passive ability bar. Don't need explicit input for activation. Traps listen for in-game events or conditions to activate.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardBehavior_Instant, "Card.Behavior.Instant", 
	"Abilities that have instant behavior are not slotted anywhere, they just activate.")
	
	//Card Collection Policy
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardCollectionPolicy_Collectible, "Card.CollectionPolicy.Collectible", 
	"Cards that are collectible are cards that the player can intentionally have in their deck, or collection.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardCollectionPolicy_CombatOnly, "Card.CollectionPolicy.CombatOnly", 
	"Combat Only cards are temporary cards injected by enemy AI into the deck during combat. Are removed when combat ends.")
	
	//Card Colors
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardColor_Red, "Card.Color.Red", 
	"Red cards can gain benefits if activated while burning.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardColor_Blue, "Card.Color.Blue", 
	"Blue cards can gain benefits if activated while frozen/chilled.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardColor_Neutral, "Card.Color.Neutral", 
	"Neutral cards can never gain benefits when afflicted with a status effect.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CardColor_Prismatic, "Card.Color.Prismatic", 
	"Prismatic cards can gain benefits from any status effect.")
	
}
