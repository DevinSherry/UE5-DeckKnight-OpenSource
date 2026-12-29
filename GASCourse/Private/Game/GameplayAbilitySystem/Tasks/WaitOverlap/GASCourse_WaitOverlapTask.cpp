// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/GameplayAbilitySystem/Tasks/WaitOverlap/GASCourse_WaitOverlapTask.h"

#include "AbilitySystemGlobals.h"
#include "Game/Character/NPC/GASCourseNPC_Base.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "Abilities/GameplayAbilityTargetTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GASCourse_WaitOverlapTask)

UGASCourse_WaitOverlapTask::UGASCourse_WaitOverlapTask(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	
}

void UGASCourse_WaitOverlapTask::OnComponentOverlapCallback(UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
	const FHitResult& SweepResult)
{
	UWorld* World = GetWorld();
	if (!World || !ShouldBroadcastAbilityTaskDelegates() || !TryAcceptOverlap(OtherActor, World->GetAudioTimeSeconds()))
	{
		return;
	}

	FGameplayAbilityTargetDataHandle Handle;
	Handle.Add(new FGameplayAbilityTargetData_SingleTargetHit(SweepResult));
	// Commit before listeners can shake the target, re-enter this callback, or end the task.
	OnOverlap.Broadcast(Handle);
}

bool UGASCourse_WaitOverlapTask::TryAcceptOverlap(AActor* OtherActor, double CurrentTime)
{
	if (!IsValid(OtherActor) || OtherActor->IsActorBeingDestroyed() || OtherActor == OwningActor)
	{
		return false;
	}

	for (auto It = OverlappedActors.CreateIterator(); It; ++It)
	{
		if (!It->IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = TargetCooldownEndTimes.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= CurrentTime) { It.RemoveCurrent(); }
	}

	if (OverlappedActors.Contains(OtherActor) || (!bTriggerOnce && TargetCooldownEndTimes.Contains(OtherActor)))
	{
		return false;
	}
	
	if (ActorsToIgnore.Contains(OtherActor))
	{
		return false;
	}
	
	if (!OptionalTagQueryFilter.IsEmpty())
	{
		if (UAbilitySystemComponent* TargetAbilitySystemComponent = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OtherActor))
		{
			FGameplayTagContainer TargetOwnedTags;
			TargetAbilitySystemComponent->GetOwnedGameplayTags(TargetOwnedTags);
			if (!OptionalTagQueryFilter.Matches(TargetOwnedTags))
			{
				return false;
			}
		}
	}

	OverlappedActors.Add(OtherActor);
	if (!bTriggerOnce && MinimumTargetCooldown > 0.0f)
	{
		TargetCooldownEndTimes.Add(OtherActor, CurrentTime + MinimumTargetCooldown);
	}
	return true;
}

void UGASCourse_WaitOverlapTask::OnComponentEndOverlapCallback(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!bTriggerOnce && OverlappedActors.Contains(OtherActor))
	{
		OverlappedActors.Remove(OtherActor);
	}
}

void UGASCourse_WaitOverlapTask::Activate()
{
	//Don't initialize overlap component in this way first? Check if its valid, then bind, then initialize?
	if (OwningActor)
	{
		OverlapComponent = NewObject<USphereComponent>(GetAvatarActor(), USphereComponent::StaticClass());
		if(OverlapComponent)
		{
			OverlapComponent->OnComponentBeginOverlap.AddDynamic(this, &UGASCourse_WaitOverlapTask::OnComponentOverlapCallback);
			OverlapComponent->OnComponentEndOverlap.AddDynamic(this, &UGASCourse_WaitOverlapTask::OnComponentEndOverlapCallback);
			InitializeOverlapComponent();
			
#if WITH_EDITOR
			if(bDebugDraw)
			{
				OverlapComponent->SetHiddenInGame(false);
			}
#endif
		}
	}
}

UGASCourse_WaitOverlapTask* UGASCourse_WaitOverlapTask::WaitForOverlap(UGameplayAbility* OwningAbility, TArray<AActor*> ActorsToIgnore, FGameplayTagQuery OptionalTagQueryFilter, 
	float InSphereRadius, bool bTriggerOnce, bool bInDebugDraw, float MinimumTargetCooldown)
{
	UGASCourse_WaitOverlapTask* MyObj = NewAbilityTask<UGASCourse_WaitOverlapTask>(OwningAbility);
	MyObj->SphereRadius = InSphereRadius;
	MyObj->ActorsToIgnore = ActorsToIgnore;
	MyObj->OptionalTagQueryFilter = OptionalTagQueryFilter;
	MyObj->bTriggerOnce = bTriggerOnce;
	MyObj->bDebugDraw = bInDebugDraw;
	MyObj->MinimumTargetCooldown = FMath::IsFinite(MinimumTargetCooldown) ? FMath::Max(0.0f, MinimumTargetCooldown) : 0.5f;
	MyObj->OwningActor = OwningAbility->GetAvatarActorFromActorInfo();
	return MyObj;
}

void UGASCourse_WaitOverlapTask::OnDestroy(bool AbilityEnded)
{
	if (OverlapComponent)
	{
		OverlapComponent->OnComponentBeginOverlap.RemoveDynamic(this, &UGASCourse_WaitOverlapTask::OnComponentOverlapCallback);
		OverlapComponent->OnComponentEndOverlap.RemoveDynamic(this, &UGASCourse_WaitOverlapTask::OnComponentEndOverlapCallback);
		OverlapComponent->DestroyComponent();
	}

	OverlappedActors.Empty();
	TargetCooldownEndTimes.Empty();
	Super::OnDestroy(AbilityEnded);
}

bool UGASCourse_WaitOverlapTask::InitializeOverlapComponent()
{
	if (OverlapComponent)
	{
		OverlapComponent->SetSphereRadius(SphereRadius);
		OverlapComponent->SetupAttachment(OwningActor->GetRootComponent());
		OverlapComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		OverlapComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
		OverlapComponent->SetCollisionProfileName(TEXT("OverlapOnlyPawn_Custom"), true);
		OverlapComponent->ComponentTags.Add(FName("CombatOverlap"));
		OverlapComponent->RegisterComponent();
		OverlapComponent->UpdateOverlaps();
		
		return true;
	}
	return false;
}
