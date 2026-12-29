#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StateTreePropertyFunctionBase.h"
#include "GASC_StateTreeActorGameplayTags.generated.h"

class AActor;

USTRUCT()
struct GASCOURSE_API FGASC_StateTreeActorGameplayTagsInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = Output)
	FGameplayTagContainer Tags;
};

/** Copies the bound actor's ASC owned tags immediately before the owner's bindings are evaluated. */
USTRUCT(meta = (DisplayName = "GASC Get Actor ASC Gameplay Tags", Category = "Gameplay Ability System"))
struct GASCOURSE_API FGASC_StateTreeActorGameplayTags : public FStateTreePropertyFunctionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FGASC_StateTreeActorGameplayTagsInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual void Execute(FStateTreeExecutionContext& Context) const override;
};
