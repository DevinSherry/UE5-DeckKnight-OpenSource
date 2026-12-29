#include "Game/StateTree/PropertyFunctions/GASC_StateTreeActorGameplayTags.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/Actor.h"
#include "StateTreeExecutionContext.h"

void FGASC_StateTreeActorGameplayTags::Execute(FStateTreeExecutionContext& Context) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);

	// Instance data is reused; never retain a previous actor's tags after a failed lookup.
	Data.Tags.Reset();
	if (!IsValid(Data.Actor.Get()))
	{
		return;
	}

	const UAbilitySystemComponent* ASC =
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Data.Actor.Get(), true);
	if (IsValid(ASC))
	{
		ASC->GetOwnedGameplayTags(Data.Tags);
	}
}
