// GASC_DamagePipelineSubsystem.cpp

#include "Game/Systems/Damage/Pipeline/GASC_ResourcePipelineSubsystem.h"
#include "GASC_ResourceHitContext.h"
#include "Game/Character/Player/GASCoursePlayerState.h"
#include "GASCourse/GASCourseCharacter.h"
#include "Game/Systems/Damage/Debug/ResourcePipelineDebugSubsystem.h"
#include "Game/GameplayAbilitySystem/GASCourseGameplayEffect.h"
#include "AbilitySystemGlobals.h"
#include "Game/GameplayAbilitySystem/GASCourseAbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/GASC_GameplayEffectContextTypes.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/Damage/GASC_DamageGameplayEffect.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/Damage/GASC_DamageOverTimeGameplayEffect.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/Healing/GASC_HealingGameplayEffect.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/Healing/GASC_HealingOverTimeGameplayEffect.h"

void UGASC_ResourcePipelineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UGASC_ResourcePipelineSubsystem::Deinitialize()
{
	// Clear all dynamic listener arrays
	OnHitAppliedListeners.Empty();
	OnHitReceivedListeners.Empty();
	OnDamageAppliedListeners.Empty();
	OnDamageReceivedListeners.Empty();
	OnHealingAppliedListeners.Empty();
	OnHealingReceivedListeners.Empty();

	// Clear native listeners
	NativeHitListeners.Empty();

	// Old Damage Pipeline Implementation
	//NativeDamageListeners.Empty();
	//NativeHealingListeners.Empty();

	// Unified attribute-keyed listeners
	ResourceModificationListeners.Empty();

	// Clear global BP delegates
	OnHitApplied_BP.Clear();
	OnHitReceived_BP.Clear();
	OnDamageApplied_BP.Clear();
	OnDamageReceived_BP.Clear();
	OnHealingApplied_BP.Clear();
	OnHealingReceived_BP.Clear();

	Super::Deinitialize();
}

void UGASC_ResourcePipelineSubsystem::PostInitialize()
{
	Super::PostInitialize();
}

/* ===========================================================================================================
 *                                      NATIVE HIT LISTENERS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::RegisterNativeHitAppliedListener(
	UObject* Listener,
	FOnHitAppliedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
	{
		return;
	}

	for (FNativeHitListener& Entry : NativeHitListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnApplied = MoveTemp(Callback);
			return;
		}
	}

	FNativeHitListener& NewEntry = NativeHitListeners.AddDefaulted_GetRef();
	NewEntry.Listener  = Listener;
	NewEntry.OnApplied = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::RegisterNativeHitReceivedListener(
	UObject* Listener,
	FOnHitReceivedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
	{
		return;
	}

	for (FNativeHitListener& Entry : NativeHitListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnReceived = MoveTemp(Callback);
			return;
		}
	}

	FNativeHitListener& NewEntry = NativeHitListeners.AddDefaulted_GetRef();
	NewEntry.Listener   = Listener;
	NewEntry.OnReceived = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::UnregisterNativeHitListener(UObject* Listener)
{
	if (!IsValid(Listener))
	{
		return;
	}

	NativeHitListeners.RemoveAll(
		[Listener](const FNativeHitListener& L)
		{
			return L.Listener.Get() == Listener;
		});
}

// Old Damage Pipeline Implementation
#if 0
/* ===========================================================================================================
 *                                      NATIVE DAMAGE LISTENERS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::RegisterNativeDamageAppliedListener(
	UObject* Listener,
	FOnDamageAppliedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
	{
		return;
	}

	for (FNativeDamageListener& Entry : NativeDamageListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnApplied = MoveTemp(Callback);
			return;
		}
	}

	FNativeDamageListener& NewEntry = NativeDamageListeners.AddDefaulted_GetRef();
	NewEntry.Listener  = Listener;
	NewEntry.OnApplied = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::RegisterNativeDamageReceivedListener(
	UObject* Listener,
	FOnDamageReceivedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
	{
		return;
	}

	for (FNativeDamageListener& Entry : NativeDamageListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnReceived = MoveTemp(Callback);
			return;
		}
	}

	FNativeDamageListener& NewEntry = NativeDamageListeners.AddDefaulted_GetRef();
	NewEntry.Listener   = Listener;
	NewEntry.OnReceived = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::UnregisterNativeDamageListener(UObject* Listener)
{
	if (!IsValid(Listener))
	{
		return;
	}

	NativeDamageListeners.RemoveAll(
		[Listener](const FNativeDamageListener& L)
		{
			return L.Listener.Get() == Listener;
		});
}

/* ===========================================================================================================
 *                                      NATIVE HEALING LISTENERS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::RegisterNativeHealingAppliedListener(
	UObject* Listener,
	FOnHealingAppliedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
		return;

	for (FNativeHealingListener& Entry : NativeHealingListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnApplied = MoveTemp(Callback);
			return;
		}
	}

	FNativeHealingListener& NewEntry = NativeHealingListeners.AddDefaulted_GetRef();
	NewEntry.Listener  = Listener;
	NewEntry.OnApplied = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::RegisterNativeHealingReceivedListener(
	UObject* Listener,
	FOnHealingReceivedNative&& Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
		return;

	for (FNativeHealingListener& Entry : NativeHealingListeners)
	{
		if (Entry.Listener.Get() == Listener)
		{
			Entry.OnReceived = MoveTemp(Callback);
			return;
		}
	}

	FNativeHealingListener& NewEntry = NativeHealingListeners.AddDefaulted_GetRef();
	NewEntry.Listener   = Listener;
	NewEntry.OnReceived = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::UnregisterNativeHealingListener(UObject* Listener)
{
	if (!IsValid(Listener))
		return;

	NativeHealingListeners.RemoveAll(
		[Listener](const FNativeHealingListener& L)
		{
			return L.Listener.Get() == Listener;
		});
}

/* ------- Backward compatibility wrappers (old Add/RemoveHealEventListener) ------- */

void UGASC_ResourcePipelineSubsystem::AddHealEventListener(
	AActor* ListenerActor,
	FOnHealingReceivedNative&& Delegate)
{
	RegisterNativeHealingReceivedListener(ListenerActor, MoveTemp(Delegate));
}

void UGASC_ResourcePipelineSubsystem::RemoveHealingListener(AActor* ListenerActor)
{
	UnregisterNativeHealingListener(ListenerActor);
}
#endif // Old Damage Pipeline Implementation

/* ===========================================================================================================
 *                              UNIFIED ATTRIBUTE-KEYED LISTENERS (any attribute)
 * =========================================================================================================== */

namespace
{
	// Fires every live entry in a bucket and prunes stale weak listeners in-place.
	void FireResourceBucket(TArray<FResourceListenerEntry>& Bucket, const FResourceModificationContext& Context)
	{
		for (int32 i = Bucket.Num() - 1; i >= 0; --i)
		{
			FResourceListenerEntry& Entry = Bucket[i];
			if (!Entry.Listener.IsValid())
			{
				Bucket.RemoveAtSwap(i);
				continue;
			}

			if (Entry.NativeCallback.IsBound())
			{
				Entry.NativeCallback.Execute(Context);
			}
			else
			{
				Entry.DynamicCallback.ExecuteIfBound(Context);
			}
		}
	}
}

void UGASC_ResourcePipelineSubsystem::RegisterResourceListener(
	UObject* Listener,
	const FGameplayAttribute& Attribute,
	EResourceModificationEventDirection Direction,
	FOnResourceModifiedNative Callback)
{
	if (!IsValid(Listener) || !Attribute.IsValid() || !Callback.IsBound())
	{
		return;
	}

	FAttributeListenerBucket& Bucket = ResourceModificationListeners.FindOrAdd(Attribute);
	TArray<FResourceListenerEntry>& List =
		(Direction == EResourceModificationEventDirection::Applied) ? Bucket.Applied : Bucket.Received;

	// Replace any existing registration for this listener in this direction (avoids duplicates on re-register).
	List.RemoveAll([Listener](const FResourceListenerEntry& E) { return E.Listener.Get() == Listener; });

	FResourceListenerEntry& NewEntry = List.AddDefaulted_GetRef();
	NewEntry.Listener = Listener;
	NewEntry.NativeCallback = MoveTemp(Callback);
}

void UGASC_ResourcePipelineSubsystem::RegisterResourceListener_BP(
	UObject* Listener,
	FGameplayAttribute Attribute,
	EResourceModificationEventDirection Direction,
	FOnResourceModified_Event Callback)
{
	if (!IsValid(Listener) || !Attribute.IsValid() || !Callback.IsBound())
	{
		return;
	}

	FAttributeListenerBucket& Bucket = ResourceModificationListeners.FindOrAdd(Attribute);
	TArray<FResourceListenerEntry>& List =
		(Direction == EResourceModificationEventDirection::Applied) ? Bucket.Applied : Bucket.Received;

	List.RemoveAll([&](const FResourceListenerEntry& E)
	{
		return E.Listener.Get() == Listener &&
			   E.DynamicCallback.GetFunctionName() == Callback.GetFunctionName();
	});

	FResourceListenerEntry& NewEntry = List.AddDefaulted_GetRef();
	NewEntry.Listener = Listener;
	NewEntry.DynamicCallback = Callback;
}

void UGASC_ResourcePipelineSubsystem::UnregisterAllForListener(UObject* Listener)
{
	if (!Listener)
	{
		return;
	}

	for (TPair<FGameplayAttribute, FAttributeListenerBucket>& Pair : ResourceModificationListeners)
	{
		Pair.Value.Applied.RemoveAll([Listener](const FResourceListenerEntry& E) { return E.Listener.Get() == Listener; });
		Pair.Value.Received.RemoveAll([Listener](const FResourceListenerEntry& E) { return E.Listener.Get() == Listener; });
	}
}

void UGASC_ResourcePipelineSubsystem::BroadcastResourceModification(const FResourceModificationContext& Context)
{
	// 1) Unified attribute-keyed listeners (native + BP dynamic).
	//    A single modification is both "applied" (by the instigator) and "received" (by the target),
	//    so both streams fire for the affected attribute.
	if (FAttributeListenerBucket* Bucket = ResourceModificationListeners.Find(Context.AffectedAttribute))
	{
		FireResourceBucket(Bucket->Applied, Context);
		FireResourceBucket(Bucket->Received, Context);
	}

	// 2) Global "any resource" convenience multicast.
	OnAnyResourceModified_BP.Broadcast(Context);

	// 3) Backward-compatibility: keep the legacy per-family Blueprint delegates + dynamic
	//    listener arrays firing until all consumers are migrated to the unified API above.
	
	if (Context.DamageType != DamageType_Healing)
	{
		Internal_BroadcastHealingApplied(Context);
		Internal_BroadcastHealingReceived(Context);
	}
	else
	{
		Internal_BroadcastDamageApplied(Context);
		Internal_BroadcastDamageReceived(Context);
	}
}

/* ===========================================================================================================
 *                                         INTERNAL BROADCAST ENTRY POINTS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastHitApplied(const FHitContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnHitAppliedListeners.Num() - 1; i >= 0; --i)
	{
		FOnHitEventListener& L = OnHitAppliedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnHitAppliedListeners.RemoveAtSwap(i);
		}
	}

	// 2) Native listeners
	for (int32 i = NativeHitListeners.Num() - 1; i >= 0; --i)
	{
		FNativeHitListener& Entry = NativeHitListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeHitListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnApplied.IsBound())
		{
			Entry.OnApplied.Execute(Context);
		}
	}

	// 3) Global BP convenience event
	OnHitApplied_BP.Broadcast(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastHitReceived(const FHitContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnHitReceivedListeners.Num() - 1; i >= 0; --i)
	{
		FOnHitEventListener& L = OnHitReceivedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnHitReceivedListeners.RemoveAtSwap(i);
		}
	}

	// 2) Native listeners
	for (int32 i = NativeHitListeners.Num() - 1; i >= 0; --i)
	{
		FNativeHitListener& Entry = NativeHitListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeHitListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnReceived.IsBound())
		{
			Entry.OnReceived.Execute(Context);
		}
	}

	// 3) Global BP convenience event
	OnHitReceived_BP.Broadcast(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastDamageApplied(
	const FResourceModificationContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnDamageAppliedListeners.Num() - 1; i >= 0; --i)
	{
		FOnDamageEventListener& L = OnDamageAppliedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnDamageAppliedListeners.RemoveAtSwap(i);
		}
	}

	// Old Damage Pipeline Implementation
#if 0
	// 2) Native listeners
	for (int32 i = NativeDamageListeners.Num() - 1; i >= 0; --i)
	{
		FNativeDamageListener& Entry = NativeDamageListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeDamageListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnApplied.IsBound())
		{
			Entry.OnApplied.Execute(Context);
		}
	}
#endif // Old Damage Pipeline Implementation

	// 3) Global BP convenience event
	OnDamageApplied_BP.Broadcast(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastDamageReceived(
	const FResourceModificationContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnDamageReceivedListeners.Num() - 1; i >= 0; --i)
	{
		FOnDamageEventListener& L = OnDamageReceivedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnDamageReceivedListeners.RemoveAtSwap(i);
		}
	}

	// Old Damage Pipeline Implementation
#if 0
	// 2) Native listeners
	for (int32 i = NativeDamageListeners.Num() - 1; i >= 0; --i)
	{
		FNativeDamageListener& Entry = NativeDamageListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeDamageListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnReceived.IsBound())
		{
			Entry.OnReceived.Execute(Context);
		}
	}
#endif // Old Damage Pipeline Implementation

	// 3) Global BP convenience event
	OnDamageReceived_BP.Broadcast(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastHealingApplied(
	const FResourceModificationContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnHealingAppliedListeners.Num() - 1; i >= 0; --i)
	{
		FOnHealingEventListener& L = OnHealingAppliedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnHealingAppliedListeners.RemoveAtSwap(i);
		}
	}

	// Old Damage Pipeline Implementation
#if 0
	// 2) Native listeners
	for (int32 i = NativeHealingListeners.Num() - 1; i >= 0; --i)
	{
		FNativeHealingListener& Entry = NativeHealingListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeHealingListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnApplied.IsBound())
		{
			Entry.OnApplied.Execute(Context);
		}
	}
#endif // Old Damage Pipeline Implementation

	// 3) Global BP convenience event
	OnHealingApplied_BP.Broadcast(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_BroadcastHealingReceived(
	const FResourceModificationContext& Context)
{
	// 1) Dynamic per-object listeners
	for (int32 i = OnHealingReceivedListeners.Num() - 1; i >= 0; --i)
	{
		FOnHealingEventListener& L = OnHealingReceivedListeners[i];

		if (UObject* Obj = L.ListenerActor.Get())
		{
			L.Callback.ExecuteIfBound(Context);
		}
		else
		{
			OnHealingReceivedListeners.RemoveAtSwap(i);
		}
	}

	// Old Damage Pipeline Implementation
#if 0
	// 2) Native listeners
	for (int32 i = NativeHealingListeners.Num() - 1; i >= 0; --i)
	{
		FNativeHealingListener& Entry = NativeHealingListeners[i];

		if (!Entry.Listener.IsValid())
		{
			NativeHealingListeners.RemoveAtSwap(i);
			continue;
		}

		if (Entry.OnReceived.IsBound())
		{
			Entry.OnReceived.Execute(Context);
		}
	}
#endif // Old Damage Pipeline Implementation

	// 3) Global BP convenience event
	OnHealingReceived_BP.Broadcast(Context);
}

/* ===========================================================================================================
 *                              LEGACY FORWARDER NAMES (NOW WRAPPERS)
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnHitApplied(const FHitContext& Context)
{
	Internal_BroadcastHitApplied(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnHitReceived(const FHitContext& Context)
{
	Internal_BroadcastHitReceived(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnDamageApplied(
	const FResourceModificationContext& Context)
{
	Internal_BroadcastDamageApplied(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnDamageReceived(
	const FResourceModificationContext& Context)
{
	Internal_BroadcastDamageReceived(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnHealingApplied(
	const FResourceModificationContext& Context)
{
	Internal_BroadcastHealingApplied(Context);
}

void UGASC_ResourcePipelineSubsystem::Internal_ForwardOnHealingReceived(
	const FResourceModificationContext& Context)
{
	Internal_BroadcastHealingReceived(Context);
}

/* ===========================================================================================================
 *                                              HIT EVENTS
 * =========================================================================================================== */

bool UGASC_ResourcePipelineSubsystem::OnHitEvent(FHitContext& HitContext)
{
	if (!HitContext.HitTarget.IsValid())
	{
		UE_LOGFMT(LogTemp, Error, "Hit Target is invalid. OnHitEvent will not be broadcasted.");
		return false;
	}
	if (!HitContext.HitInstigator.IsValid())
	{
		UE_LOGFMT(LogTemp, Error, "Hit Instigator is invalid. OnHitEvent will not be broadcasted.");
		return false;
	}
	
	//Check if either target or instigator is not a character, attempt to get owner instead.
	if (!HitContext.HitTarget->IsA<AGASCourseCharacter>())
	{
		if (HitContext.HitTarget->GetOwner())
		{
			HitContext.HitTarget = HitContext.HitTarget->GetOwner();
		}
	}
	
	if (!HitContext.HitInstigator->IsA<AGASCourseCharacter>())
	{
		if (HitContext.HitInstigator->GetOwner())
		{
			HitContext.HitInstigator = HitContext.HitInstigator->GetOwner();
		}
	}

	// Fire both sides through the unified pipeline
	Internal_BroadcastHitApplied(HitContext);
	Internal_BroadcastHitReceived(HitContext);

	return true;
}

bool UGASC_ResourcePipelineSubsystem::SendHitRequest(FHitContext& HitContext)
{
	return OnHitEvent(HitContext);
}

void UGASC_ResourcePipelineSubsystem::RegisterActorOnHit(
	UObject* Listener,
	EHitEventType HitEvent,
	FOnHitApplied_Event Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
		return;

	FOnHitEventListener Entry;
	Entry.ListenerActor = Listener;
	Entry.Callback      = Callback;

	if (HitEvent == OnHitApplied)
	{
		OnHitAppliedListeners.Add(Entry);
	}
	else
	{
		OnHitReceivedListeners.Add(Entry);
	}
}

void UGASC_ResourcePipelineSubsystem::UnRegisterActorOnHit(
	UObject* Listener,
	EHitEventType HitEvent,
	FOnHitApplied_Event Callback)
{
	if (!IsValid(Listener))
		return;

	auto Match = [&](const FOnHitEventListener& L)
	{
		return L.ListenerActor == Listener &&
			   L.Callback.GetFunctionName() == Callback.GetFunctionName();
	};

	if (HitEvent == EHitEventType::OnHitApplied)
	{
		OnHitAppliedListeners.RemoveAll(Match);
	}
	else
	{
		OnHitReceivedListeners.RemoveAll(Match);
	}
}

/* ===========================================================================================================
 *                                             DAMAGE EVENTS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::RegisterActorOnDamageEvent(
	UObject* Listener,
	EOnDamageEventType DamageEvent,
	FOnDamageApplied_Event Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
		return;

	FOnDamageEventListener Entry;
	Entry.ListenerActor = Listener;
	Entry.Callback      = Callback;

	if (DamageEvent == OnDamageApplied)
	{
		OnDamageAppliedListeners.Add(Entry);
	}
	else
	{
		OnDamageReceivedListeners.Add(Entry);
	}
}

void UGASC_ResourcePipelineSubsystem::UnRegisterActorOnDamageEvent(
	UObject* Listener,
	EOnDamageEventType DamageEvent,
	FOnDamageApplied_Event Callback)
{
	if (!IsValid(Listener))
		return;

	auto Match = [&](const FOnDamageEventListener& L)
	{
		return L.ListenerActor == Listener &&
			   L.Callback.GetFunctionName() == Callback.GetFunctionName();
	};

	if (DamageEvent == OnDamageApplied)
	{
		OnDamageAppliedListeners.RemoveAll(Match);
	}
	else
	{
		OnDamageReceivedListeners.RemoveAll(Match);
	}
}

/* ===========================================================================================================
 *                                        HEALING EVENTS (DYNAMIC + NATIVE)
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::RegisterActorOnHealingEvent(
	UObject* Listener,
	EOnHealingEventType HealingEvent,
	FOnHealingApplied_Event Callback)
{
	if (!IsValid(Listener) || !Callback.IsBound())
		return;

	FOnHealingEventListener Entry;
	Entry.ListenerActor = Listener;
	Entry.Callback      = Callback;

	if (HealingEvent == OnHealingApplied)
	{
		OnHealingAppliedListeners.Add(Entry);
	}
	else  // OnHealingReceived
	{
		OnHealingReceivedListeners.Add(Entry);
	}
}

void UGASC_ResourcePipelineSubsystem::UnRegisterActorOnHealingEvent(
	UObject* Listener,
	EOnHealingEventType HealingEvent,
	FOnHealingApplied_Event Callback)
{
	if (!IsValid(Listener))
		return;

	auto MatchDynamic = [&](const FOnHealingEventListener& L)
	{
		return L.ListenerActor.Get() == Listener &&
			   L.Callback.GetFunctionName() == Callback.GetFunctionName();
	};

	if (HealingEvent == EOnHealingEventType::OnHealingApplied)
	{
		OnHealingAppliedListeners.RemoveAll(MatchDynamic);
	}
	else // OnHealingReceived
	{
		OnHealingReceivedListeners.RemoveAll(MatchDynamic);
		// Old Damage Pipeline Implementation
		//UnregisterNativeHealingListener(Listener);
		UnregisterAllForListener(Listener);
	}
}

/* ===========================================================================================================
 *                                              UNREGISTER HELPERS
 * =========================================================================================================== */

void UGASC_ResourcePipelineSubsystem::UnregisterOnDamageEventListener(UObject* Listener)
{
	if (!IsValid(Listener))
		return;

	OnDamageAppliedListeners.RemoveAll(
		[&](const FOnDamageEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	OnDamageReceivedListeners.RemoveAll(
		[&](const FOnDamageEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	// Old Damage Pipeline Implementation
	//NativeDamageListeners.RemoveAll(
	//	[Listener](const FNativeDamageListener& L)
	//	{
	//		return L.Listener.Get() == Listener;
	//	});

	// Unified: clear any attribute-keyed registrations for this listener.
	UnregisterAllForListener(Listener);
}

void UGASC_ResourcePipelineSubsystem::UnregisterOnHealingEventListener(UObject* Listener)
{
	if (!IsValid(Listener))
		return;

	OnHealingAppliedListeners.RemoveAll(
		[&](const FOnHealingEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	OnHealingReceivedListeners.RemoveAll(
		[&](const FOnHealingEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	// Old Damage Pipeline Implementation
	//NativeHealingListeners.RemoveAll(
	//	[Listener](const FNativeHealingListener& L)
	//	{
	//		return L.Listener.Get() == Listener;
	//	});

	// Unified: clear any attribute-keyed registrations for this listener.
	UnregisterAllForListener(Listener);
}

void UGASC_ResourcePipelineSubsystem::UnregisterOnHitEventListener(UObject* Listener)
{
	if (!IsValid(Listener))
		return;

	OnHitAppliedListeners.RemoveAll(
		[&](const FOnHitEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	OnHitReceivedListeners.RemoveAll(
		[&](const FOnHitEventListener& L)
		{
			return L.ListenerActor == Listener;
		});

	NativeHitListeners.RemoveAll(
		[Listener](const FNativeHitListener& L)
		{
			return L.Listener.Get() == Listener;
		});
}

/* ===========================================================================================================
 *                               DAMAGE / HEAL APPLICATION (UNCHANGED LOGIC)
 * =========================================================================================================== */

FGameplayEffectSpecHandle UGASC_ResourcePipelineSubsystem::ConstructDamageEffectSpecHandle(
	TWeakObjectPtr<AActor> Instigator,
	EGameplayEffectDurationType DurationType,
	const FDamagePipelineEffectOverTimeContext& EffectOverTimeContext)
{
	AActor* InstigatorActor = Instigator.Get();

	if (AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(InstigatorActor))
	{
		InstigatorActor = PS->GetPawn();
	}

	AGASCourseCharacter* InstigatorChar = Cast<AGASCourseCharacter>(InstigatorActor);
	if (!InstigatorChar)
		return FGameplayEffectSpecHandle();

	UGASCourseAbilitySystemComponent* InstigatorASC =
		InstigatorChar->GetAbilitySystemComponent();

	if (!InstigatorASC)
		return FGameplayEffectSpecHandle();

	// Create context
	FGameplayEffectContextHandle ContextHandle = InstigatorASC->MakeEffectContext();
	ContextHandle.AddInstigator(InstigatorChar, InstigatorChar);

	FGameplayEffectSpecHandle SpecHandle;

	if (DurationType == EGameplayEffectDurationType::Instant)
	{
		SpecHandle = InstigatorASC->MakeOutgoingSpec(
			UGASC_DamageGameplayEffect::StaticClass(),
			1.f,
			ContextHandle
		);
	}
	else
	{
		SpecHandle = InstigatorASC->MakeOutgoingSpec(
			UGASC_DamageOverTimeGameplayEffect::StaticClass(),
			1.f,
			ContextHandle
		);

		if (FGameplayEffectSpec* Spec = SpecHandle.Data.Get())
		{
			Spec->SetDuration(EffectOverTimeContext.EffectDuration, true);
			Spec->Period = EffectOverTimeContext.EffectPeriod;
			Spec->AddDynamicAssetTag(Data_DamageOverTime);
		}
	}

	return SpecHandle;
}

FGameplayEffectSpecHandle UGASC_ResourcePipelineSubsystem::ConstructHealingEffectSpecHandle(
	TWeakObjectPtr<AActor> Instigator,
	EGameplayEffectDurationType DurationType,
	const FDamagePipelineEffectOverTimeContext& EffectOverTimeContext)
{
	AActor* InstigatorActor = Instigator.Get();

	if (AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(InstigatorActor))
	{
		InstigatorActor = PS->GetPawn();
	}

	AGASCourseCharacter* InstigatorChar = Cast<AGASCourseCharacter>(InstigatorActor);
	if (!InstigatorChar)
		return FGameplayEffectSpecHandle();

	UGASCourseAbilitySystemComponent* InstigatorASC =
		InstigatorChar->GetAbilitySystemComponent();

	if (!InstigatorASC)
		return FGameplayEffectSpecHandle();

	FGameplayEffectContextHandle ContextHandle = InstigatorASC->MakeEffectContext();
	ContextHandle.AddInstigator(InstigatorChar, InstigatorChar);

	FGameplayEffectSpecHandle SpecHandle;

	if (DurationType == EGameplayEffectDurationType::Instant)
	{
		SpecHandle = InstigatorASC->MakeOutgoingSpec(
			UGASC_HealingGameplayEffect::StaticClass(),
			1.f,
			ContextHandle
		);
	}
	else
	{
		SpecHandle = InstigatorASC->MakeOutgoingSpec(
			UGASC_HealingOverTimeGameplayEffect::StaticClass(),
			1.f,
			ContextHandle
		);

		if (FGameplayEffectSpec* Spec = SpecHandle.Data.Get())
		{
			Spec->SetDuration(EffectOverTimeContext.EffectDuration, true);
			Spec->Period = EffectOverTimeContext.EffectPeriod;
		}
	}

	return SpecHandle;
}

bool UGASC_ResourcePipelineSubsystem::ApplyDamageToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	const FDamagePipelineContext& DamageContext)
{
	// Initialize DoTContext to default values to make damage instant.
	constexpr FDamagePipelineEffectOverTimeContext EffectOverTimeContext;
	FGameplayEffectSpecHandle DamageSpecHandle = ConstructDamageEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::Instant, EffectOverTimeContext);

	if (DamageSpecHandle.IsValid())
	{
		return ApplyDamageToTarget_Internal(Target, Instigator, Damage, DamageContext, DamageSpecHandle);
	}

	return false;
}

bool UGASC_ResourcePipelineSubsystem::ApplyHealToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Heal,
	const FDamagePipelineContext& HealContext)
{
	constexpr FDamagePipelineEffectOverTimeContext EffectOverTimeContext;
	FGameplayEffectSpecHandle HealingSpecHandle = ConstructHealingEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::Instant, EffectOverTimeContext);

	if (HealingSpecHandle.IsValid())
	{
		return ApplyHealToTarget_Internal(Target, Instigator, Heal, HealContext, HealingSpecHandle);
	}

	return false;
}

bool UGASC_ResourcePipelineSubsystem::ApplyDamageToTarget_Internal(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	const FDamagePipelineContext& DamageContext,
	FGameplayEffectSpecHandle DamageSpecHandle)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ApplyDamageToTarget_Internal);

	AActor* TargetActor     = Target.Get();
	AActor* InstigatorActor = Instigator.Get();
	if (!TargetActor || !InstigatorActor)
	{
		return false;
	}
	

	FGameplayEffectSpec* DamageSpec = DamageSpecHandle.Data.Get();
	if (!DamageSpec)
		return false;

	// Resolve PlayerState → Pawn → Character once
	if (AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(InstigatorActor))
	{
		InstigatorActor = PS->GetPawn();
	}
	if (AGASCoursePlayerState* PS = Cast<AGASCoursePlayerState>(TargetActor))
	{
		TargetActor = PS->GetPawn();
	}

	AGASCourseCharacter* TargetChar     = Cast<AGASCourseCharacter>(TargetActor);
	AGASCourseCharacter* InstigatorChar = Cast<AGASCourseCharacter>(InstigatorActor);
	if (!TargetChar || !InstigatorChar)
	{
		return false;
	}

	UGASCourseAbilitySystemComponent* TargetASC     = TargetChar->GetAbilitySystemComponent();
	UGASCourseAbilitySystemComponent* InstigatorASC = InstigatorChar->GetAbilitySystemComponent();
	if (!TargetASC || !InstigatorASC)
	{
		return false;
	}

	// Set damage magnitude
	DamageSpec->SetSetByCallerMagnitude(Data_IncomingDamage, Damage);

	// Tagging
	if (!DamageContext.GrantedTags.IsEmpty())
	{
		DamageSpec->DynamicGrantedTags.AppendTags(DamageContext.GrantedTags);
        // Keep AoE provenance visible to asset-tag consumers and resource debug logging as well.
        if (DamageContext.GrantedTags.HasTagExact(DamageInstance_AoE))
            DamageSpec->AddDynamicAssetTag(DamageInstance_AoE);
	}

	if (DamageContext.DamageType.IsValid())
	{
		DamageSpec->AddDynamicAssetTag(DamageContext.DamageType);
	}
	if (DamageContext.GrantedTags.HasTagExact(Data_DebugSimulated))
	{
		DamageSpec->AddDynamicAssetTag(Data_DebugSimulated);
	}
	
	GASC_ResourcePipeline::CopyHitToResourceSpec(*DamageSpec, DamageContext.HitResult);

	// Apply
	TargetASC->ApplyGameplayEffectSpecToSelf(*DamageSpec);

	return true;
}

bool UGASC_ResourcePipelineSubsystem::ApplyHealToTarget_Internal(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Heal,
	const FDamagePipelineContext& HealContext,
	FGameplayEffectSpecHandle HealSpecHandle)
{
	SCOPED_NAMED_EVENT(ApplyHealingToTarget_Internal, FColor::Green);

	AActor* TargetActor     = Target.Get();
	AActor* InstigatorActor = Instigator.Get();
	if (!TargetActor || !InstigatorActor)
	{
		return false;
	}

	FGameplayEffectSpec* HealingSpec = HealSpecHandle.Data.Get();
	if (!HealingSpec)
		return false;

	AGASCourseCharacter* TargetChar     = Cast<AGASCourseCharacter>(Target.Get());
	AGASCourseCharacter* InstigatorChar = Cast<AGASCourseCharacter>(Instigator.Get());
	if (!TargetChar || !InstigatorChar)
	{
		return false;
	}

	UGASCourseAbilitySystemComponent* TargetASC     = TargetChar->GetAbilitySystemComponent();
	UGASCourseAbilitySystemComponent* InstigatorASC = InstigatorChar->GetAbilitySystemComponent();
	if (!TargetASC || !InstigatorASC)
	{
		return false;
	}

	HealingSpec->SetSetByCallerMagnitude(Data_IncomingHealing, Heal);

	if (!HealContext.GrantedTags.IsEmpty())
	{
		HealingSpec->DynamicGrantedTags.AppendTags(HealContext.GrantedTags);
        // Keep AoE provenance visible to asset-tag consumers and resource debug logging as well.
        if (HealContext.GrantedTags.HasTagExact(DamageInstance_AoE))
            HealingSpec->AddDynamicAssetTag(DamageInstance_AoE);
	}

	if (HealContext.DamageType.IsValid())
	{
		HealingSpec->AddDynamicAssetTag(HealContext.DamageType);
	}
	
	if (HealContext.GrantedTags.HasTagExact(Data_DebugSimulated))
	{
		HealingSpec->AddDynamicAssetTag(Data_DebugSimulated);
	}
	if (HealContext.GrantedTags.HasTagExact(Data_HealingLifeSteal))
	{
		HealingSpec->AddDynamicAssetTag(Data_HealingLifeSteal);
	}
	
	GASC_ResourcePipeline::CopyHitToResourceSpec(*HealingSpec, HealContext.HitResult);

	TargetASC->ApplyGameplayEffectSpecToSelf(*HealingSpec);

	return true;
}

bool UGASC_ResourcePipelineSubsystem::ApplyDamageToTargetDataHandle(
	const FGameplayAbilityTargetDataHandle& TargetHandle,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	FDamagePipelineContext DamageContext)
{
	bool bApplied = false;
	TSet<AActor*> Visited;
	for (int32 Index = 0; Index < TargetHandle.Num(); ++Index)
	{
		const auto* Data = TargetHandle.Get(Index);
		if (!Data) continue;
		for (const auto& WeakActor : Data->GetActors())
		{
			AActor* Actor = WeakActor.Get();
			if (!Actor || Visited.Contains(Actor)) continue;
			Visited.Add(Actor);
			FDamagePipelineContext PerTarget = DamageContext;
			if (const FHitResult* Hit = Data->GetHitResult(); Hit && Hit->GetActor() == Actor) PerTarget.HitResult = *Hit;
			else if (PerTarget.HitResult.GetActor() != Actor) PerTarget.HitResult = FHitResult();
			bApplied |= ApplyDamageToTarget(Actor, Instigator, Damage, PerTarget);
		}
	}
	return bApplied;
}

bool UGASC_ResourcePipelineSubsystem::ApplyHealToTargetDataHandle(
 const FGameplayAbilityTargetDataHandle& TargetHandle, TWeakObjectPtr<AActor> Instigator, float Heal, FDamagePipelineContext HealContext)
{
	bool bApplied = false;
	TSet<AActor*> Visited;
	for (int32 Index = 0; Index < TargetHandle.Num(); ++Index)
	{
		const auto* Data = TargetHandle.Get(Index);
		if (!Data) continue;
		for (const auto& WeakActor : Data->GetActors())
		{
			AActor* Actor = WeakActor.Get();
			if (!Actor || Visited.Contains(Actor)) continue;
			Visited.Add(Actor);
			FDamagePipelineContext PerTarget = HealContext;
			if (const FHitResult* Hit = Data->GetHitResult(); Hit && Hit->GetActor() == Actor) PerTarget.HitResult = *Hit;
			else if (PerTarget.HitResult.GetActor() != Actor) PerTarget.HitResult = FHitResult();
			bApplied |= ApplyHealToTarget(Actor, Instigator, Heal, PerTarget);
		}
	}
	return bApplied;
}

bool UGASC_ResourcePipelineSubsystem::ApplyDamageOverTimeToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	const FDamagePipelineContext& DamageContext,
	const FDamagePipelineEffectOverTimeContext& EffectOverTimeContext)
{
	FGameplayEffectSpecHandle DamageSpecHandle = ConstructDamageEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::HasDuration, EffectOverTimeContext);
	
	if (EffectOverTimeContext.bApplyValueOverTotalDuration)
	{
		float CacheDamage = Damage;
		Damage = CacheDamage / (EffectOverTimeContext.EffectDuration/EffectOverTimeContext.EffectPeriod);
	}

	if (DamageSpecHandle.IsValid())
	{
		return ApplyDamageToTarget_Internal(Target, Instigator, Damage, DamageContext, DamageSpecHandle);
	}

	return false;
}

bool UGASC_ResourcePipelineSubsystem::ApplyHealOverTimeToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Heal,
	const FDamagePipelineContext& HealContext,
	const FDamagePipelineEffectOverTimeContext& EffectOverTimeContext)
{
	FGameplayEffectSpecHandle HealOverTimeSpecHandle = ConstructHealingEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::HasDuration, EffectOverTimeContext);

	if (EffectOverTimeContext.bApplyValueOverTotalDuration)
	{
		float CacheHealing = Heal;
		Heal = CacheHealing / (EffectOverTimeContext.EffectDuration/EffectOverTimeContext.EffectPeriod);
	}
	
	if (HealOverTimeSpecHandle.IsValid())
	{
		return ApplyHealToTarget_Internal(Target, Instigator, Heal, HealContext, HealOverTimeSpecHandle);
	}

	return false;
}

bool UGASC_ResourcePipelineSubsystem::ApplyPhysicalDamageToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	const FHitResult& HitResult,
	FDamagePipelineContext& DamageContext)
{
	DamageContext.DamageType = DamageType_Physical;
	DamageContext.HitResult  = HitResult;

	constexpr FDamagePipelineEffectOverTimeContext EffectOverTimeContext;

	FGameplayEffectSpecHandle DamageSpecHandle = ConstructDamageEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::Instant, EffectOverTimeContext);

	if (DamageSpecHandle.IsValid())
	{
		return ApplyDamageToTarget_Internal(Target, Instigator, Damage, DamageContext, DamageSpecHandle);
	}

	return false;
}

bool UGASC_ResourcePipelineSubsystem::ApplyFireDamageToTarget(
	TWeakObjectPtr<AActor> Target,
	TWeakObjectPtr<AActor> Instigator,
	float Damage,
	const FHitResult& HitResult,
	FDamagePipelineContext& DamageContext,
	bool bApplyBurnStack /*= true*/)
{
	DamageContext.DamageType = DamageType_Elemental_Fire;

	if (bApplyBurnStack)
	{
		FGameplayTagContainer GrantedTags;
		GrantedTags.AddTag(FGameplayTag::RequestGameplayTag(
			FName("Effect.Gameplay.Status.Burn.Stack")));
		DamageContext.GrantedTags = GrantedTags;
	}

	DamageContext.HitResult = HitResult;

	constexpr FDamagePipelineEffectOverTimeContext EffectOverTimeContext;

	FGameplayEffectSpecHandle DamageSpecHandle = ConstructDamageEffectSpecHandle(
		Instigator, EGameplayEffectDurationType::Instant, EffectOverTimeContext);

	if (DamageSpecHandle.IsValid())
	{
		return ApplyDamageToTarget_Internal(Target, Instigator, Damage, DamageContext, DamageSpecHandle);
	}

	return false;
}
