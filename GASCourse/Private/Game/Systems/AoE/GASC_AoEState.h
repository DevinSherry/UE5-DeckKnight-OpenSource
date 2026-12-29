#pragma once
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "Engine/StreamableManager.h"
#include "AbilitySystemComponent.h"
#include "UObject/StrongObjectPtr.h"
struct FAoETransferState
{
    FGuid Token;
    TWeakObjectPtr<AActor> Owner, Instigator;
    double Expires = 0, Issued = 0;
};
// Entries are copied at trigger time; held baselines prevent pulse restarts from compounding transforms.
struct FAoEMotionTrackState
{
    FAoEMotionEntry Entry;
    FTransform Baseline = FTransform::Identity;
    TMap<EAoEMotionTrigger, FTransform> Captured;
    float Elapsed = 0, Duration = 0;
    bool bStarted = false, bRunning = false;
};
struct FAoEInstanceState
{
    FTransform Transform = FTransform::Identity;
    TWeakObjectPtr<AActor> BaseOwner, BaseInstigator, Owner, Instigator, Target, PreviousOwner;
    TWeakObjectPtr<USceneComponent> Anchor;
    TArray<FAoETransferState> Transfers;
    TArray<FGuid> ChildGroups;
    TArray<TSharedPtr<FStreamableHandle>> Loads;
    TArray<FAoEFragmentEntry> PendingEdits;
    TSharedPtr<FStreamableHandle> EditLoad;
    struct FMedia
    {
        TWeakObjectPtr<USceneComponent> Component;
        TWeakObjectPtr<AActor> Actor;
        FTransform Local;
        FName EntryId;
        FAoEMediaEntry Data;
        bool bFinishNaturally = false;
        bool bLingering = false;
        double SpawnedAt = 0;
    };
    TArray<FMedia> Media;
    // All live phase media, including one-shots, retain their captured group cleanup policy.
    TArray<FMedia> OwnedMedia;
    struct FOwnedFeedback
    {
        FGuid Source;
        FName EntryId;
        bool bFinishNaturally = false;
        double ExpiresAt = 0;
    };
    TArray<FOwnedFeedback> OwnedFeedback;
    TArray<FMedia> EndingMedia;
    FAoEMotionTrackState TranslationMotion, ScalingMotion, EndingTranslationMotion, EndingScalingMotion;
    FTransform AttachmentFrame = FTransform::Identity;
    bool bAttachmentFrameCaptured = false;
    FTransform EndingTransform = FTransform::Identity;
    bool bEndingMotion = false;
    // Per-array precedence; distinct presentation fragments retain independent event purposes.
    TMap<FString, uint64> PreferredPresentationFrames;
    TMap<FString, float> Amounts, ManualAmounts, Accounted;
    struct FGrant
    {
        TWeakObjectPtr<AActor> Target;
        TWeakObjectPtr<UAbilitySystemComponent> ASC;
        FActiveGameplayEffectHandle Handle;
        FName EntryId;
    };
    TArray<FGrant> Grants;
    struct FAbilityGrant
    {
        TWeakObjectPtr<AActor> Target;
        TWeakObjectPtr<UAbilitySystemComponent> ASC;
        FGameplayAbilitySpecHandle Handle;
        FName EntryId;
    };
    TArray<FAbilityGrant> AbilityGrants;
    TArray<TWeakObjectPtr<AActor>> Members;
    TSet<TWeakObjectPtr<AActor>> WaveHits;
    TMap<TWeakObjectPtr<AActor>, FGuid> ProjectileHits;
    TArray<FAoETargetRecord> Diagnostics;
    FAoEContext Context;
    double Created = 0, EndedAt = 0, LastSearch = 0, LostSince = -1;
    float Age = 0, Wait = 0, NextPulse = 0, NextMembership = 0, Speed = 0, CPUTimeMs = 0;
    int32 EndPresentationRevision = 0;
    int32 MediaRevision = 1, Revision = 1, SearchAttempts = 0, Interactions = 0, RateCount = 0;
    double RateStart = 0;
    bool bTrackMembership = false;
    bool bStartRequested = false, bStarted = false, bPaused = false, bEndingPayload = false, bSilent = false,
         bPreview = false, bInEvent = false, bPendingEdit = false, bSeekDisabled = false, bFrozen = false,
         bDirectionAcquired = false;
    bool bRewarning = false, bHadOwner = false, bPendingForceEnd = false, bSustained = false;
    EAoEEndReason EndReason = EAoEEndReason::Expired;
    FVector Heading = FVector::ForwardVector;
};
struct FAoEGroupState
{
    FAoEGroupRequest Request;
    TMap<int32, TStrongObjectPtr<UGASC_AoEDefinition>> PendingDefinitions;
    FVector MovementCenter = FVector::ZeroVector;
    FAoEBeforeSpawn Callback;
    TArray<FTransform> Transforms;
    TArray<double> Due;
    TArray<FAoEHandle> Members;
    TArray<FString> Outcomes;
    TArray<FAoETransferState> Transfers;
    double Created = 0, EndedAt = -1;
    bool bCancelled = false, bNotifiedSpawning = false, bNotifiedEnded = false;
    int32 Next = 0;
    TWeakObjectPtr<UGASC_AoEInstance> ParentClock;
    bool bCancelWithParent = false;
};
