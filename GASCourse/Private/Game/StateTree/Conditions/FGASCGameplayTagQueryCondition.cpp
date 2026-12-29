// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/StateTree/Conditions/FGASCGameplayTagQueryCondition.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "StateTreeNodeDescriptionHelpers.h"
#include "StateTreeExecutionContext.h"

#define LOCTEXT_NAMESPACE "StateTreeEditor"

namespace UE::StateTree::Conditions
{


}

bool FGASCGameplayTagQueryCondition::Link(FStateTreeLinker& Linker)
{
	return FStateTreeConditionCommonBase::Link(Linker);
}

FGameplayTagContainer FGASCGameplayTagQueryCondition::GetTagContainer(const FInstanceDataType& InstanceData) const
{
	if (InstanceData.bUseAlternateTagContainer)
	{
		return InstanceData.AlternativeTagContainer;
	}
	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InstanceData.ActorToCheck);
	if (!ASC)
	{
		UE_LOG(LogTemp, Warning, TEXT("FGASCGameplayTagQueryCondition: No AbilitySystemComponent found on ActorToCheck."));
		return FGameplayTagContainer();
	}
	return ASC->GetOwnedGameplayTags();
}

bool FGASCGameplayTagQueryCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	
	const FGameplayTagContainer TagContainer = GetTagContainer(InstanceData);
	const bool bEmptyActorTags=TagContainer.IsEmpty() && !InstanceData.bUseAlternateTagContainer;
	const bool bResult=!bEmptyActorTags && (InstanceData.TagQuery.Matches(TagContainer) ^ bInvert);
#if WITH_STATETREE_TRACE
	if (UE_TRACE_CHANNELEXPR_IS_ENABLED(StateTreeDebugChannel))
	{
		TArray<FString> QueryTags;
		for (const FGameplayTag& Tag:InstanceData.TagQuery.GetGameplayTagArray()) QueryTags.Add(Tag.ToString());
		SET_NODE_CUSTOM_TRACE_TEXT(Context, Append, TEXT("Tag source: %s\nActor: %s\nInput tags: %s\nQuery: %s\nQuery tags: %s\nInverted: %s\nResult: %s%s")
			, InstanceData.bUseAlternateTagContainer?TEXT("AlternativeTagContainer"):TEXT("Actor ability-system owned tags")
			, *GetPathNameSafe(InstanceData.ActorToCheck)
			, *UE::StateTree::DescHelpers::GetGameplayTagContainerAsText(TagContainer).ToString()
			, *UE::StateTree::DescHelpers::GetGameplayTagQueryAsText(InstanceData.TagQuery).ToString()
			, *FString::Join(QueryTags,TEXT(", "))
			, bInvert?TEXT("true"):TEXT("false"), bResult?TEXT("Passed"):TEXT("Failed")
			, bEmptyActorTags?TEXT(" (no actor tags available)"):TEXT(""));
	}
#endif

	return bResult;
}

#if WITH_EDITOR

FText FGASCGameplayTagQueryCondition::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
	const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	const FInstanceDataType* InstanceData = InstanceDataView.GetPtr<FInstanceDataType>();
	check(InstanceData);

	FText ContainerValue = BindingLookup.GetBindingSourceDisplayName(FPropertyBindingPath(ID, GET_MEMBER_NAME_CHECKED(FInstanceDataType, AlternativeTagContainer)), Formatting);
	if (ContainerValue.IsEmpty())
	{
		ContainerValue = UE::StateTree::DescHelpers::GetGameplayTagContainerAsText(InstanceData->AlternativeTagContainer);
	}

	const FText QueryValue = UE::StateTree::DescHelpers::GetGameplayTagQueryAsText(InstanceData->TagQuery);

	const FText InvertText = UE::StateTree::DescHelpers::GetInvertText(bInvert, Formatting);

	FText Format;
	if (InstanceData->bUseAlternateTagContainer)
	{
		Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("GameplayTagQueryRich", "{EmptyOrNot}{TagContainer} <s>matches</> {TagQuery}")
		: LOCTEXT("GameplayTagQuery", "{EmptyOrNot}{TagContainer} matches {TagQuery}");
	}
	else
	{
		Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("GameplayTagQueryRich", "{EmptyOrNot}Actor Owning Gameplay Tags <s>matches</> {TagQuery}")
		: LOCTEXT("GameplayTagQuery", "{EmptyOrNot}Actor Owning Gameplay Tags matches {TagQuery}");
	}


	return FText::FormatNamed(Format,
		TEXT("EmptyOrNot"), InvertText,
		TEXT("TagContainer"), ContainerValue,
		TEXT("TagQuery"), QueryValue);
}

EDataValidationResult FGASCGameplayTagQueryCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	const FInstanceDataType* InstanceData = CompileContext.GetInstanceDataView().GetPtr<FInstanceDataType>();
	check(InstanceData);
	
	if (InstanceData->bUseAlternateTagContainer && InstanceData->AlternativeTagContainer.IsEmpty())
	{
		CompileContext.AddValidationError(LOCTEXT("AlternativeTagContainerEmpty", "Alternative Tag Container is empty but bUseAlternateTagContainer is enabled."));
		return EDataValidationResult::Invalid;
	}
	const bool bIsActorBound = CompileContext.HasBindingForProperty(GET_MEMBER_NAME_CHECKED(FGASCGameplayTagQueryConditionInstanceData, ActorToCheck));
	if (!InstanceData->bUseAlternateTagContainer && !bIsActorBound)
	{
		CompileContext.AddValidationError(LOCTEXT("ActorToCheckNull", "ActorToCheck is null but bUseAlternateTagContainer is disabled."));
		return EDataValidationResult::Invalid;
	}

	return EDataValidationResult::Valid;
}
#endif

#undef LOCTEXT_NAMESPACE
