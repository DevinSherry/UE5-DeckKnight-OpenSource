#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "GASC_TimeWarp_NotifyState.generated.h"

/** Temporarily overrides a montage instance's absolute play rate. The newest overlapping warp wins;
 * ending the last warp restores the rate captured before the first warp, including during blend-out. */
UCLASS()
class GASCOURSE_API UGASC_TimeWarp_NotifyState : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UGASC_TimeWarp_NotifyState();
    virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
    virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyTick(FBranchingPointNotifyPayload& Payload, float FrameDeltaTime) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;
    virtual void BeginDestroy() override;

    /** Absolute montage play rate over this notify's duration, mapped across the curve's full key range.
     * External curves are supported. Nonfinite or nonpositive values release this warp and restore the
     * preceding rate, because a zero rate cannot advance to NotifyEnd. This is not a pause mechanism. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Curve")
    FRuntimeFloatCurve TimeWarpCurve;

    /** Cleanup callback: only retired playback instances are restored, never another actor's active montage. */
    UFUNCTION()
    void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted);
};