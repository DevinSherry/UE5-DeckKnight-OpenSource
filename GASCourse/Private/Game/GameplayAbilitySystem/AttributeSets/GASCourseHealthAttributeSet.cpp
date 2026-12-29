// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/GameplayAbilitySystem/AttributeSets/GASCourseHealthAttributeSet.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "GameplayEffectExtension.h"
#include "Game/GameplayAbilitySystem/GASCourseGameplayEffect.h"
#include "GASCourse/GASCourseCharacter.h"
#include "Game/Systems/CardEnergy/GASCourseCardEnergyExecution.h"
#include "Game/Systems/Damage/Pipeline/GASC_ResourcePipelineSubsystem.h"
#include "Game/GameplayAbilitySystem/GASCourseAbilitySystemComponent.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/GASC_GameplayEffectContextTypes.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/WeaponMana/GASC_WeaponManaInstantGameplayEffect.h"
#include "Game/Systems/Damage/Debug/ResourcePipelineDebugSubsystem.h"

UGASCourseHealthAttributeSet::UGASCourseHealthAttributeSet()
{

}

void UGASCourseHealthAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	
	if(Attribute == GetMaxHealthAttribute())
	{
		AdjustAttributeForMaxChange(CurrentHealth, MaxHealth, NewValue, GetCurrentHealthAttribute());
	}
	
	if(Attribute == GetAllDamageHealingCoefficientAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
	
	if(Attribute == GetElementalDamageHealingCoefficientAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}

	if(Attribute == GetPhysicalDamageHealingCoefficientAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}

	if(Attribute == GetCriticalChanceAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
	
	if(Attribute == GetCriticalDamageMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 10.0f);
	}
	
	if(Attribute == GetDamageResistanceMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
	
	if(Attribute == GetDamageMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
}

void UGASCourseHealthAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	
	if(Attribute == GetDamageResistanceMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
	
	if(Attribute == GetDamageMultiplierAttribute())
	{
		NewValue = FMath::Clamp<float>(NewValue, 0.0f, 1.0f);
	}
}

void UGASCourseHealthAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue,
                                                       float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);
}

void UGASCourseHealthAttributeSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue,
	float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);
}

void UGASCourseHealthAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	const FGameplayEffectSpec& Spec                     = Data.EffectSpec;
	const FGameplayEffectContextHandle& ContextHandle   = Spec.GetContext();
	const FGameplayTagContainer& DynamicTags		    = Spec.DynamicGrantedTags;
	FGameplayTagContainer AssetTags				     = Spec.GetDynamicAssetTags();
	
	// ---------------------------------------------------------------------
	// Resolve target info once
	// ---------------------------------------------------------------------
	AActor* TargetActor = nullptr;
	AController* TargetController = nullptr;
	AGASCourseCharacter* TargetCharacter = nullptr;
	UGASCourseAbilitySystemComponent* TargetASC = nullptr;

	if (Data.Target.AbilityActorInfo.IsValid())
	{
		const FGameplayAbilityActorInfo* TargetInfo = Data.Target.AbilityActorInfo.Get();
		TargetActor      = TargetInfo->AvatarActor.Get();
		TargetController = TargetInfo->PlayerController.Get();
		TargetCharacter  = Cast<AGASCourseCharacter>(TargetActor);

		if (TargetCharacter)
		{
			TargetASC = Cast<UGASCourseAbilitySystemComponent>(TargetCharacter->GetAbilitySystemComponent());
		}
	}

	// ---------------------------------------------------------------------
	// Resolve source info once
	// ---------------------------------------------------------------------
	AActor* SourceActor = ContextHandle.IsValid() ? ContextHandle.GetInstigator() : nullptr;
	AGASCourseCharacter* SourceCharacter = Cast<AGASCourseCharacter>(SourceActor);
	UGASCourseAbilitySystemComponent* SourceASC =
		ContextHandle.IsValid()
			? Cast<UGASCourseAbilitySystemComponent>(ContextHandle.GetInstigatorAbilitySystemComponent())
			: nullptr;

	// Resolve world once
	UWorld* World = nullptr;
	if (TargetActor)
	{
		World = TargetActor->GetWorld();
	}
	else if (SourceActor)
	{
		World = SourceActor->GetWorld();
	}

	// ---------------------------------------------------------------------
	// Precompute commonly used tag info
	// ---------------------------------------------------------------------
	const bool bIsCritical         = AssetTags.HasTagExact(Data_DamageCritical);
	const bool bIsDamageOverTime   = AssetTags.HasTagExact(Data_DamageOverTime);
	const bool bDamageResisted     = AssetTags.HasTagExact(Data_DamageResisted);
	const bool bLifeSteal          = AssetTags.HasTagExact(Data_HealingLifeSteal);
	const bool bInvulnerable       = AssetTags.HasTagExact(Status_Invulnerable_Damage);

	FGameplayTag DamageTypeTag;
	for (const FGameplayTag& Tag : AssetTags)
	{
		if (Tag.MatchesTag(DamageType_Root))
		{
			DamageTypeTag = Tag;
			break;
		}
	}

	// Convenience pointers to owned tag containers (no copying)
	const FGameplayTagContainer* SourceOwnedTags = SourceASC ? &SourceASC->GetOwnedGameplayTags() : nullptr;
	const FGameplayTagContainer* TargetOwnedTags = TargetASC ? &TargetASC->GetOwnedGameplayTags() : nullptr;

	// =====================================================================
	// DAMAGE BRANCH
	// =====================================================================
	if (Data.EvaluatedData.Attribute == GetIncomingDamageAttribute())
	{
		const float LocalDamage = GetIncomingDamage();
		SetIncomingDamage(0.0f);

		if (!TargetCharacter || !TargetASC || !World)
		{
			goto ClampHealth;
		}
		
		if (LocalDamage <= 0.0f && !bDamageResisted)
		{
			goto ClampHealth;
		}
		
		if (bInvulnerable)
		{
			goto ClampHealth;
		}

		const bool bWasAlive = TargetCharacter->IsCharacterAlive();
		const float OldHealth = CurrentHealth.GetCurrentValue();
		const float NewHealth = OldHealth - LocalDamage;
		
		SetCurrentHealth(FMath::Clamp(NewHealth, 0.0f, GetMaxHealth()));
		
		// Add data tag for if the damage killed the target
		const bool bDamageKilled       = NewHealth <= 0.0f && bWasAlive;
		if (bDamageKilled)
		{
			AssetTags.AddTag(Data_DamageKilled);
		}
		
		// 1. Get original context
		FGameplayEffectContextHandle Original = Spec.GetEffectContext();

		// 2. Duplicate into a writable one
		FGameplayEffectContextHandle NewContext = Original.Duplicate();

		// 3. Modify your custom data
		FGASCourseGameplayEffectContext* MutableContext =
			static_cast<FGASCourseGameplayEffectContext*>(NewContext.Get());
			
		MutableContext->ResourceModLogEntry.FinalResourceValue = NewHealth >= GetMaxHealth() ? GetMaxHealth() - GetCurrentHealth() : LocalDamage;
		MutableContext->ResourceModLogEntry.bIsCriticalHit = bIsCritical;
		MutableContext->ResourceModLogEntry.bIsDamageEffect = true;
		MutableContext->ResourceModLogEntry.bIsOverTimeEffect = bIsDamageOverTime;
		MutableContext->ResourceModLogEntry.bDamageResisted = bDamageResisted;
			MutableContext->ResourceModLogEntry.AffectedAttribute = GetCurrentHealthAttribute();
		MutableContext->ResourceModLogEntry.HitContextTagsContainer.AppendTags(Spec.GetDynamicAssetTags());
			
		if (UResourcePipelineDebugSubsystem* Debug = GetWorld()->GetSubsystem<UResourcePipelineDebugSubsystem>())
		{
			MutableContext->ResourceModLogEntry.ResourceID = Debug->GenerateDebugResourceModUniqueID();
			Debug->LogResourceModEvent(MutableContext->ResourceModLogEntry);
		}

		// ---------------- Damage pipeline event ----------------
		if (UGASC_ResourcePipelineSubsystem* DPS = World->GetSubsystem<UGASC_ResourcePipelineSubsystem>())
		{
			FResourceModificationContext ModContext;
			ModContext.bCriticalModification     = bIsCritical;
			ModContext.bModificationOverTime     = bIsDamageOverTime;
			ModContext.bResourceResisted           = bDamageResisted;
			ModContext.bResourceModificationKilled = bDamageKilled;
			ModContext.DeltaValue                = LocalDamage;
			ModContext.NewValue                  = NewHealth;
			ModContext.DamageType                = DamageTypeTag;
			ModContext.AffectedAttribute         = GetCurrentHealthAttribute();

			FHitContext HitCtx;
			HitCtx.HitTarget      = TargetActor;
			HitCtx.HitInstigator  = SourceActor;
			HitCtx.HitTargetTagsContainer      = TargetOwnedTags;
			HitCtx.HitInstigatorTagsContainer  = SourceOwnedTags;
			if (ContextHandle.GetHitResult())
			{
				HitCtx.HitResult = *ContextHandle.GetHitResult();
			}
			HitCtx.HitTimeStamp            = World->GetTimeSeconds();
			HitCtx.OptionalSourceObject    = Cast<AActor>(ContextHandle.GetSourceObject());
			HitCtx.HitContextTagsContainer = AssetTags;

			ModContext.HitContext = HitCtx;

			// Delegates broadcast synchronously -> pointer to HitCtx is safe
			// Old Damage Pipeline Implementation
			//DPS->Internal_BroadcastDamageApplied(ModContext);
			//DPS->Internal_BroadcastDamageReceived(ModContext);

			// Unified attribute-keyed broadcast (also fires legacy Damage BP delegates for compatibility)
			DPS->BroadcastResourceModification(ModContext);
			
			World->GetTimerManager().SetTimerForNextTick(
	FTimerDelegate::CreateLambda(
		[this, SourceASC, LocalDamage, AssetTags]()
			{
				FGameplayEffectContextHandle ContextHandle = SourceASC->MakeEffectContext();
				ContextHandle.AddInstigator(SourceASC->GetOwnerActor(), SourceASC->GetOwnerActor());
				FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(UGASC_WeaponManaInstantGameplayEffect::StaticClass(), 1.f, ContextHandle);
								
				FGameplayEffectSpec* WeaponManaSpec = SpecHandle.Data.Get();
				WeaponManaSpec->SetSetByCallerMagnitude(Data_IncomingWeaponMana, LocalDamage);
				WeaponManaSpec->AppendDynamicAssetTags(AssetTags);
				
				SourceASC->ApplyGameplayEffectSpecToSelf(*WeaponManaSpec);
			}));
		}

		// ---------------- Death handling ----------------
		if (NewHealth <= 0.0f && bWasAlive && TargetASC && SourceASC)
		{
			TargetCharacter->SetCharacterDead(true);

			FGameplayEventData OnDeathPayload;
			OnDeathPayload.EventTag       = Event_OnDeath;
			OnDeathPayload.Instigator     = ContextHandle.GetOriginalInstigator();
			OnDeathPayload.Target         = GetOwningActor();
			OnDeathPayload.ContextHandle  = ContextHandle;
			OnDeathPayload.EventMagnitude = LocalDamage;

			if (TargetOwnedTags)
			{
				OnDeathPayload.TargetTags = *TargetOwnedTags;
			}
			if (SourceOwnedTags)
			{
				OnDeathPayload.InstigatorTags = *SourceOwnedTags;
			}

			TargetASC->HandleGameplayEvent(Event_OnDeath, &OnDeathPayload);
			SourceASC->HandleGameplayEvent(Event_OnDeathDealt, &OnDeathPayload);

			if (AbilitySystemSettings)
			{
				TSubclassOf<UGameplayEffectExecutionCalculation> CardResourceExec =
					AbilitySystemSettings->CardResourceExecution;
				if (!CardResourceExec)
				{
					UE_LOG(LogTemp, Warning, TEXT("Health Calculation is not valid!"));
				}
			}
		}
	}

	// =====================================================================
	// HEALING BRANCH
	// =====================================================================
	if (Data.EvaluatedData.Attribute == GetIncomingHealingAttribute())
	{
		const float LocalHeal = GetIncomingHealing();
		SetIncomingHealing(0.0f);
		if (CurrentHealth.GetCurrentValue() != MaxHealth.GetCurrentValue())
		{
			if (!TargetCharacter || !TargetASC || !World || LocalHeal <= 0.0f)
			{
				goto ClampHealth;
			}
			
			float NewHealth = GetCurrentHealth() + LocalHeal;
			float TrueHealthDelta = NewHealth >= GetMaxHealth() ? GetMaxHealth() - GetCurrentHealth() : LocalHeal;
			NewHealth = FMath::Clamp(NewHealth, 0.0f, GetMaxHealth());
			SetCurrentHealth(NewHealth);
			
			// 1. Get original context
			FGameplayEffectContextHandle Original = Spec.GetEffectContext();

			// 2. Duplicate into a writable one
			FGameplayEffectContextHandle NewContext = Original.Duplicate();

			// 3. Modify your custom data
			FGASCourseGameplayEffectContext* MutableContext =
				static_cast<FGASCourseGameplayEffectContext*>(NewContext.Get());
			
			MutableContext->ResourceModLogEntry.FinalResourceValue = TrueHealthDelta;
			MutableContext->ResourceModLogEntry.bIsCriticalHit = bIsCritical;
			MutableContext->ResourceModLogEntry.bIsDamageEffect = false;
			MutableContext->ResourceModLogEntry.bIsOverTimeEffect = bIsDamageOverTime;
			MutableContext->ResourceModLogEntry.bLifeSteal = bLifeSteal;
			MutableContext->ResourceModLogEntry.AffectedAttribute = GetCurrentHealthAttribute();
			
			if (UResourcePipelineDebugSubsystem* Debug = GetWorld()->GetSubsystem<UResourcePipelineDebugSubsystem>())
			{
				MutableContext->ResourceModLogEntry.ResourceID = Debug->GenerateDebugResourceModUniqueID();
				Debug->LogResourceModEvent(MutableContext->ResourceModLogEntry);
			}
			
			if (UGASC_ResourcePipelineSubsystem* DPS = World->GetSubsystem<UGASC_ResourcePipelineSubsystem>())
			{
				FResourceModificationContext ModContext;
				ModContext.bCriticalModification			= bIsCritical;
				ModContext.bModificationOverTime			= bIsDamageOverTime;
				ModContext.bResourceModificationKilled		= false;
				ModContext.DeltaValue						= TrueHealthDelta;
				ModContext.NewValue							= NewHealth;
				ModContext.DamageType					 = DamageType_Healing;
				ModContext.bLifeSteal						= bLifeSteal;
				ModContext.AffectedAttribute				= GetCurrentHealthAttribute();

				FHitContext HitCtx;
				HitCtx.HitTarget      = TargetActor;
				HitCtx.HitInstigator  = SourceActor;
				HitCtx.HitTargetTagsContainer      = TargetOwnedTags;
				HitCtx.HitInstigatorTagsContainer  = SourceOwnedTags;
				if (ContextHandle.GetHitResult())
				{
					HitCtx.HitResult = *ContextHandle.GetHitResult();
				}
				HitCtx.HitTimeStamp            = World->GetTimeSeconds();
				HitCtx.OptionalSourceObject    = Cast<AActor>(ContextHandle.GetSourceObject());
				HitCtx.HitContextTagsContainer = AssetTags;

				ModContext.HitContext = HitCtx;

				// Unified attribute-keyed broadcast (also fires legacy Healing BP delegates for compatibility)
				DPS->BroadcastResourceModification(ModContext);

				// ---- Gameplay events for UI / logic ----
				if (SourceASC)
				{
					FGameplayEventData TargetHealedPayload;
					TargetHealedPayload.Instigator     = SourceASC->GetAvatarActor();
					TargetHealedPayload.Target         = TargetASC->GetAvatarActor();
					TargetHealedPayload.EventMagnitude = LocalHeal;
					TargetHealedPayload.ContextHandle  = ContextHandle;
					TargetHealedPayload.InstigatorTags = DynamicTags;
					TargetHealedPayload.InstigatorTags.AddTag(DamageType_Healing);

					// Use HandleGameplayEvent (sync) for better perf; swap to SendGameplayEventAsync if you truly need async BP.
					TargetASC->HandleGameplayEvent(Event_Gameplay_OnTargetHealed, &TargetHealedPayload);
					SourceASC->HandleGameplayEvent(Event_Gameplay_OnHealing, &TargetHealedPayload);
				}
			}
		}
	}

ClampHealth:
	if (Data.EvaluatedData.Attribute == GetCurrentHealthAttribute())
	{
		SetCurrentHealth(FMath::Clamp(GetCurrentHealth(), 0.0f, GetMaxHealth()));
	}
}

