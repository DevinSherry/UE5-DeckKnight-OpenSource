// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Character/Components/GASCourseMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Game/Character/Player/GASCoursePlayerState.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "GASCourse/GASCourseCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Game/Character/NPC/GASCourseNPC_Base.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

static TAutoConsoleVariable<int32> CVarNPCStationaryFloorCache(
	TEXT("gasc.NPC.StationaryFloorCache"), 1,
	TEXT("Reuse valid static-floor results for stationary NPCs. 0 restores forced queries."));
TRACE_DECLARE_INT_COUNTER(GASCNPCFloorQueries, TEXT("GASC/NPC/FloorDistanceQueries"));
TRACE_DECLARE_INT_COUNTER(GASCNPCFloorReuses, TEXT("GASC/NPC/StationaryFloorReuses"));

bool UGASCourseMovementComponent::CanReuseStationaryFloor(const FVector& CapsuleLocation) const
{
	const AGASCourseNPC_Base* NPC = Cast<AGASCourseNPC_Base>(CharacterOwner);
	const UPrimitiveComponent* Base = NPC ? NPC->GetMovementBase() : nullptr;
	return NPC && !NPC->IsPlayerControlled() && NPC->bAllowStationaryFloorCaching &&
		CVarNPCStationaryFloorCache.GetValueOnGameThread() != 0 && HasValidData() &&
		MovementMode == MOVE_Walking && CurrentFloor.IsWalkableFloor() &&
		!bForceNextFloorCheck && !bJustTeleported &&
		Velocity.IsNearlyZero() && Acceleration.IsNearlyZero() &&
		PendingImpulseToApply.IsNearlyZero() && PendingForceToApply.IsNearlyZero() && PendingLaunchVelocity.IsNearlyZero() &&
		!HasAnimRootMotion() && !CurrentRootMotion.HasActiveRootMotionSources() &&
		IsValid(Base) && Base == CachedStaticFloor.Get() && Base->Mobility == EComponentMobility::Static &&
		Base->IsQueryCollisionEnabled() && Base->GetCollisionResponseToChannel(UpdatedComponent->GetCollisionObjectType()) == ECR_Block &&
		CachedFloorQueryLocation.Equals(CapsuleLocation, UE_KINDA_SMALL_NUMBER) &&
		CachedFloorTransform.Equals(Base->GetComponentTransform(), UE_KINDA_SMALL_NUMBER);
}

void UGASCourseMovementComponent::FindFloor(const FVector& CapsuleLocation, FFindFloorResult& OutFloorResult,
	bool bCanUseCachedLocation, const FHitResult* DownwardSweepResult) const
{
	const bool bReuse = bCanUseCachedLocation && !DownwardSweepResult && CanReuseStationaryFloor(CapsuleLocation);
	auto* MutableThis = const_cast<UGASCourseMovementComponent*>(this);
	const bool bSavedAlwaysCheckFloor = bAlwaysCheckFloor;
	ON_SCOPE_EXIT { MutableThis->bAlwaysCheckFloor = bSavedAlwaysCheckFloor; };
	if (bReuse)
	{
		MutableThis->bAlwaysCheckFloor = false;
		++StationaryFloorReuseCount;
		TRACE_COUNTER_INCREMENT(GASCNPCFloorReuses);
	}
	// Retain the engine's floor/base/collision validation and forced-check behavior.
	Super::FindFloor(CapsuleLocation, OutFloorResult, bCanUseCachedLocation, DownwardSweepResult);
	UPrimitiveComponent* Floor = OutFloorResult.HitResult.GetComponent();
	if (OutFloorResult.IsWalkableFloor() && IsValid(Floor) && Floor->Mobility == EComponentMobility::Static)
	{
		CachedStaticFloor = Floor;
		CachedFloorQueryLocation = CapsuleLocation;
		CachedFloorTransform = Floor->GetComponentTransform();
	}
	else
	{
		CachedStaticFloor.Reset();
	}
}

void UGASCourseMovementComponent::ComputeFloorDist(const FVector& CapsuleLocation, float LineDistance, float SweepDistance,
	FFindFloorResult& OutFloorResult, float SweepRadius, const FHitResult* DownwardSweepResult) const
{
	++FloorDistanceQueryCount;
	if (Cast<AGASCourseNPC_Base>(CharacterOwner))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(GASC_NPC_FloorDistanceQuery);
		TRACE_COUNTER_INCREMENT(GASCNPCFloorQueries);
		Super::ComputeFloorDist(CapsuleLocation, LineDistance, SweepDistance, OutFloorResult, SweepRadius, DownwardSweepResult);
		return;
	}
	Super::ComputeFloorDist(CapsuleLocation, LineDistance, SweepDistance, OutFloorResult, SweepRadius, DownwardSweepResult);
}

DEFINE_LOG_CATEGORY_STATIC(LogGASCourseMovementCapture, Log, All);

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarCaptureRollCollision(
	TEXT("GASCourseDebug.Movement.CaptureRollCollision"), 0,
	TEXT("Log character movement, impacts, penetration corrections and jump-offs for roll collision diagnosis. 0=off, 1=on."),
	ECVF_Cheat);
#endif

namespace GASCharacter
{
	static float GroundTraceDistance = 100000.0f;
	FAutoConsoleVariableRef CVar_GroundTraceDistance(TEXT("LyraCharacter.GroundTraceDistance"), GroundTraceDistance, TEXT("Distance to trace down when generating ground information."), ECVF_Cheat);
}

void UGASCourseMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
#if !UE_BUILD_SHIPPING
	const bool bCapture = CVarCaptureRollCollision.GetValueOnGameThread() != 0 && HasValidData();
	const FVector Before = bCapture ? UpdatedComponent->GetComponentLocation() : FVector::ZeroVector;
	if (bCapture)
	{
		const UAnimInstance* Anim = CharacterOwner->GetMesh() ? CharacterOwner->GetMesh()->GetAnimInstance() : nullptr;
		UE_LOG(LogGASCourseMovementCapture, Log,
			TEXT("Frame=%llu PRE actor=%s dt=%.6f pos=%s velocity=%s mode=%d base=%s impulse=%s force=%s launch=%s animRoot=%d sourceRoot=%d montage=%s pawnResponse=%d"),
			GFrameCounter, *GetNameSafe(CharacterOwner), DeltaTime, *Before.ToCompactString(), *Velocity.ToCompactString(),
			int32(MovementMode), *GetPathNameSafe(CharacterOwner->GetMovementBase()), *PendingImpulseToApply.ToCompactString(),
			*PendingForceToApply.ToCompactString(), *PendingLaunchVelocity.ToCompactString(), HasAnimRootMotion(),
			CurrentRootMotion.HasActiveRootMotionSources(), *GetNameSafe(Anim ? Anim->GetCurrentActiveMontage() : nullptr),
			int32(CharacterOwner->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn)));
	}
#endif
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
#if !UE_BUILD_SHIPPING
	if (bCapture && HasValidData())
	{
		UE_LOG(LogGASCourseMovementCapture, Log, TEXT("Frame=%llu POST actor=%s delta=%s velocity=%s mode=%d base=%s"),
			GFrameCounter, *GetNameSafe(CharacterOwner), *(UpdatedComponent->GetComponentLocation() - Before).ToCompactString(),
			*Velocity.ToCompactString(), int32(MovementMode), *GetPathNameSafe(CharacterOwner->GetMovementBase()));
	}
#endif
}

void UGASCourseMovementComponent::HandleImpact(const FHitResult& Impact, float TimeSlice, const FVector& MoveDelta)
{
#if !UE_BUILD_SHIPPING
	if (CVarCaptureRollCollision.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogGASCourseMovementCapture, Log, TEXT("Frame=%llu IMPACT actor=%s other=%s component=%s penetration=%.3f normal=%s velocity=%s move=%s"),
			GFrameCounter, *GetNameSafe(CharacterOwner), *GetNameSafe(Impact.GetActor()), *GetPathNameSafe(Impact.GetComponent()),
			Impact.PenetrationDepth, *Impact.Normal.ToCompactString(), *Velocity.ToCompactString(), *MoveDelta.ToCompactString());
	}
#endif
	Super::HandleImpact(Impact, TimeSlice, MoveDelta);
}

bool UGASCourseMovementComponent::ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit, const FQuat& NewRotation)
{
#if !UE_BUILD_SHIPPING
	if (CVarCaptureRollCollision.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogGASCourseMovementCapture, Log, TEXT("Frame=%llu PENETRATION actor=%s component=%s adjustment=%s velocity=%s"),
			GFrameCounter, *GetNameSafe(CharacterOwner), *GetPathNameSafe(Hit.GetComponent()), *Adjustment.ToCompactString(), *Velocity.ToCompactString());
	}
#endif
	return Super::ResolvePenetrationImpl(Adjustment, Hit, NewRotation);
}

void UGASCourseMovementComponent::JumpOff(AActor* MovementBaseActor)
{
#if !UE_BUILD_SHIPPING
	if (CVarCaptureRollCollision.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogGASCourseMovementCapture, Log, TEXT("Frame=%llu JUMPOFF actor=%s base=%s velocity=%s"),
			GFrameCounter, *GetNameSafe(CharacterOwner), *GetNameSafe(MovementBaseActor), *Velocity.ToCompactString());
	}
#endif
	Super::JumpOff(MovementBaseActor);
}

void UGASCourseMovementComponent::SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode)
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if(!Owner)
	{
		return;
	}

	UGASCourseAbilitySystemComponent* GASCourseASC = Owner->GetAbilitySystemComponent();
	if(!GASCourseASC)
	{
		return;
	}
	if(NewMovementMode == EMovementMode::MOVE_Falling)
	{
		GASCourseASC->SetLooseGameplayTagCount(Status_Falling, 1);	
	}
	else
	{
		GASCourseASC->SetLooseGameplayTagCount(Status_Falling, 0);
	}

	Super::SetMovementMode(NewMovementMode, NewCustomMode);
}

const FGASCharacterGroundInfo& UGASCourseMovementComponent::GetGroundInfo()
{
	if (!CharacterOwner || (GFrameCounter == CachedGroundInfo.LastUpdateFrame))
	{
		return CachedGroundInfo;
	}

	if (MovementMode == MOVE_Walking)
	{
		CachedGroundInfo.GroundHitResult = CurrentFloor.HitResult;
		CachedGroundInfo.GroundDistance = 0.0f;
	}
	else
	{
		const UCapsuleComponent* CapsuleComp = CharacterOwner->GetCapsuleComponent();
		check(CapsuleComp);

		const float CapsuleHalfHeight = CapsuleComp->GetUnscaledCapsuleHalfHeight();
		const ECollisionChannel CollisionChannel = (UpdatedComponent ? UpdatedComponent->GetCollisionObjectType() : ECC_Pawn);
		const FVector TraceStart(GetActorLocation());
		const FVector TraceEnd(TraceStart.X, TraceStart.Y, (TraceStart.Z - GASCharacter::GroundTraceDistance - CapsuleHalfHeight));

		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(GASCourseMovementComponent_GetGroundInfo), false, CharacterOwner);
		FCollisionResponseParams ResponseParam;
		InitCollisionParams(QueryParams, ResponseParam);

		FHitResult HitResult;
		GetWorld()->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, CollisionChannel, QueryParams, ResponseParam);

		CachedGroundInfo.GroundHitResult = HitResult;
		CachedGroundInfo.GroundDistance = GASCharacter::GroundTraceDistance;

		if (MovementMode == MOVE_NavWalking)
		{
			CachedGroundInfo.GroundDistance = 0.0f;
		}
		else if (HitResult.bBlockingHit)
		{
			CachedGroundInfo.GroundDistance = FMath::Max((HitResult.Distance - CapsuleHalfHeight), 0.0f);
		}
	}

	CachedGroundInfo.LastUpdateFrame = GFrameCounter;

	return CachedGroundInfo;
}

float UGASCourseMovementComponent::GetMaxSpeed() const
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if(Owner->IsPlayerControlled())
	{
		const AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(Owner->GetPlayerState());
		if (!Owner || !PS)
		{
			UE_LOG(LogTemp, Error, TEXT("%s() No Owner"), *FString(__FUNCTION__));
			return Super::GetMaxSpeed();
		}
	}
	
	switch(MovementMode)
	{
	case MOVE_Walking:
	case MOVE_NavWalking:
	return MaxWalkSpeed;
	case MOVE_Falling:
	return MaxWalkSpeed;
	case MOVE_Swimming:
	return MaxSwimSpeed;
	case MOVE_Flying:
	return MaxFlySpeed;
	case MOVE_Custom:
	return MaxCustomMovementSpeed;
	case MOVE_None:
	default:
	return 0.f;
	}

}

float UGASCourseMovementComponent::GetMaxJumpHeight() const
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if(Owner->IsPlayerControlled())
	{
		const AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(Owner->GetPlayerState());
		if (!Owner || !PS)
		{
			UE_LOG(LogTemp, Error, TEXT("%s() No Owner"), *FString(__FUNCTION__));
			return Super::GetMaxJumpHeight();
		}
	}
	
	const float Gravity = GetGravityZ();
	if (FMath::Abs(Gravity) > UE_KINDA_SMALL_NUMBER)
	{
		return FMath::Square(Owner->GetJumpZVelocityOverride()) / (-2.f * Gravity);
	}

	
	return 0.f;
}

float UGASCourseMovementComponent::GetMaxJumpHeightWithJumpTime() const
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if (!Owner)
	{
		UE_LOG(LogTemp, Error, TEXT("%s() No Owner"), *FString(__FUNCTION__));
		return Super::GetMaxJumpHeightWithJumpTime();
	}
	
	const float MaxJumpHeight = GetMaxJumpHeight();
	if (CharacterOwner)
	{
		// When bApplyGravityWhileJumping is true, the actual max height will be lower than this.
		// However, it will also be dependent on framerate (and substep iterations) so just return this
		// to avoid expensive calculations.

		// This can be imagined as the character being displaced to some height, then jumping from that height.
		return (CharacterOwner->JumpMaxHoldTime * Owner->GetJumpZVelocityOverride()) + MaxJumpHeight;
	}

	return MaxJumpHeight;
}

bool UGASCourseMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if(Owner->IsPlayerControlled())
	{
		const AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(Owner->GetPlayerState());
		if (!Owner || !PS)
		{
			UE_LOG(LogTemp, Error, TEXT("%s() No Owner"), *FString(__FUNCTION__));
			return Super::DoJump(bReplayingMoves, DeltaTime);
		}
	}
	if ( CharacterOwner && CharacterOwner->CanJump() )
	{
		// Don't jump if we can't move up/down.
		if (!bConstrainToPlane || FMath::Abs(PlaneConstraintNormal.Z) != 1.f)
		{
			Velocity.Z = FMath::Max<FVector::FReal>(Velocity.Z, Owner->GetJumpZVelocityOverride());
			SetMovementMode(MOVE_Falling);
			return true;
		}
	}
	return false;
}

FVector UGASCourseMovementComponent::GetAirControl(float DeltaTime, float TickAirControl,
	const FVector& FallAcceleration)
{
	const AGASCourseCharacter* Owner = Cast<AGASCourseCharacter>(GetOwner());
	if(Owner->IsPlayerControlled())
	{
		const AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(Owner->GetPlayerState());
		if (!Owner || !PS)
		{
			UE_LOG(LogTemp, Error, TEXT("%s() No Owner"), *FString(__FUNCTION__));
			return Super::GetAirControl(DeltaTime, TickAirControl, FallAcceleration);
		}
	}
	float NewAirControlValue = Owner->GetAirControlOverride();
	return Super::GetAirControl(DeltaTime, NewAirControlValue, FallAcceleration);
}
