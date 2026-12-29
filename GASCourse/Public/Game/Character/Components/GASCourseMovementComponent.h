// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "GASCourseMovementComponent.generated.h"

/**
 * FLyraCharacterGroundInfo
 *
 *	Information about the ground under the character.  It only gets updated as needed.
 */
USTRUCT(BlueprintType)
struct FGASCharacterGroundInfo
{
	GENERATED_BODY()

	FGASCharacterGroundInfo()
		: LastUpdateFrame(0)
		, GroundDistance(0.0f)
	{}

	uint64 LastUpdateFrame;

	UPROPERTY(BlueprintReadOnly)
	FHitResult GroundHitResult;

	UPROPERTY(BlueprintReadOnly)
	float GroundDistance;
};

/**
 * 
 */
UCLASS()
class GASCOURSE_API UGASCourseMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode = 0) override;

	/*Can this character perform a jump action while in crouch state?*/
	UPROPERTY(Category="Character Movement (General Settings)", EditAnywhere, BlueprintReadWrite)
	bool bAllowJumpFromCrouch;

	// Returns the current ground info.  Calling this will update the ground info if it's out of date.
	UFUNCTION(BlueprintCallable, Category = "Lyra|CharacterMovement")
	const FGASCharacterGroundInfo& GetGroundInfo();

	virtual void FindFloor(const FVector& CapsuleLocation, FFindFloorResult& OutFloorResult,
		bool bCanUseCachedLocation, const FHitResult* DownwardSweepResult = nullptr) const override;
	virtual void ComputeFloorDist(const FVector& CapsuleLocation, float LineDistance, float SweepDistance,
		FFindFloorResult& OutFloorResult, float SweepRadius, const FHitResult* DownwardSweepResult = nullptr) const override;

	uint64 GetFloorDistanceQueryCount() const { return FloorDistanceQueryCount; }
	uint64 GetStationaryFloorReuseCount() const { return StationaryFloorReuseCount; }

protected:
	
	virtual void HandleImpact(const FHitResult& Impact, float TimeSlice = 0.f, const FVector& MoveDelta = FVector::ZeroVector) override;
	virtual bool ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit, const FQuat& NewRotation) override;
	virtual void JumpOff(AActor* MovementBaseActor) override;

	virtual float GetMaxSpeed() const override;

	//TODO: Consider removing in favor of only DoJump()
	virtual float GetMaxJumpHeight() const override;
	//TODO: Consider removing in favor of only DoJump()
	virtual float GetMaxJumpHeightWithJumpTime() const override;
	
	virtual bool DoJump(bool bReplayingMoves, float DeltaTime) override;

	virtual FVector GetAirControl(float DeltaTime, float TickAirControl, const FVector& FallAcceleration) override;

protected:
	
	// Cached ground info for the character.  Do not access this directly!  It's only updated when accessed via GetGroundInfo().
	FGASCharacterGroundInfo CachedGroundInfo;

private:
	bool CanReuseStationaryFloor(const FVector& CapsuleLocation) const;
	mutable TWeakObjectPtr<UPrimitiveComponent> CachedStaticFloor;
	mutable FVector CachedFloorQueryLocation = FVector::ZeroVector;
	mutable FTransform CachedFloorTransform;
	mutable uint64 FloorDistanceQueryCount = 0;
	mutable uint64 StationaryFloorReuseCount = 0;
	
};
