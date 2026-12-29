// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Abilities/Tasks/AbilityTask.h"
#include "UObject/ObjectMacros.h"
#include "GASCourse_WaitOverlapTask.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGASCourseWaitOverlapDelegate, const FGameplayAbilityTargetDataHandle&, TargetData);

class AActor;
class USphereComponent;

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASCourse_WaitOverlapTask : public UAbilityTask
{
	GENERATED_UCLASS_BODY()

	UPROPERTY(BlueprintAssignable)
	FGASCourseWaitOverlapDelegate	OnOverlap;

	UFUNCTION()
	void OnComponentOverlapCallback(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult & SweepResult);
	
	UFUNCTION()
	void OnComponentEndOverlapCallback(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	virtual void Activate() override;

	/**
	 * Wait for overlap entries. MinimumTargetCooldown is measured from the last accepted hit in undilated,
	 * pause-aware seconds. Early re-entry is ignored; cooldown expiry alone does not emit another overlap.
	 * bTriggerOnce allows each target only once for this task's lifetime and ignores the cooldown.
	 * A cooldown of zero preserves immediate re-entry behavior. Cooldowns are independent per task/target.
	 */
	UFUNCTION(BlueprintCallable, Category="Ability|Tasks", meta = (HidePin = "OwningAbility", DefaultToSelf = "OwningAbility", BlueprintInternalUseOnly = "TRUE", AutoCreateRefTerm = "ActorsToIgnore"))
	static UGASCourse_WaitOverlapTask* WaitForOverlap(UGameplayAbility* OwningAbility, TArray<AActor*> ActorsToIgnore, FGameplayTagQuery OptionalTagQueryFilter, float InSphereRadius = 100.0f,  bool bTriggerOnce = false, bool bInDebugDraw = false,
		UPARAM(meta = (ClampMin = "0.0", UIMin = "0.0")) float MinimumTargetCooldown = 0.5f);

private:

	friend class FGASCWaitOverlapCooldownTest;
	bool TryAcceptOverlap(AActor* OtherActor, double CurrentTime);

	virtual void OnDestroy(bool AbilityEnded) override;

	bool InitializeOverlapComponent(); 

	UPROPERTY()
	USphereComponent* OverlapComponent = nullptr;
	
	UPROPERTY()
	TObjectPtr<AActor> OwningActor = nullptr;
	
	float SphereRadius = 0.0f;
	bool bTriggerOnce = false;
	bool bDebugDraw = false;
	FGameplayTagQuery OptionalTagQueryFilter;
	UPROPERTY()
	TArray<AActor*> ActorsToIgnore;

	float MinimumTargetCooldown = 0.5f;

	// Membership lasts until exit, or until task destruction when bTriggerOnce is enabled.
	TSet<TWeakObjectPtr<AActor>> OverlappedActors;

	// Exiting the sphere must not clear these deadlines. Never shared with another task.
	TMap<TWeakObjectPtr<AActor>, double> TargetCooldownEndTimes;
};
