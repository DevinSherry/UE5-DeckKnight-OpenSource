#pragma once
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "Tasks/TargetingFilterTask_BasicFilterTemplate.h"
#include "GASC_TargetFilter_GameplayRules.generated.h"

/** Native filter processor with a reason recorded by the AoE and targeting debuggers. */
UCLASS(Abstract)
class GASCOURSE_API UGASC_TargetFilter_GameplayRule : public UTargetingFilterTask_BasicFilterTemplate
{
    GENERATED_BODY()
  public:
    virtual FString RejectionReason(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const
        PURE_VIRTUAL(UGASC_TargetFilter_GameplayRule::RejectionReason, return FString(););
    virtual FString GetEvaluationDebugTargetInfo_Implementation(const FTargetingRequestHandle &Handle,
                                                                const FTargetingDefaultResultData &Target,
                                                                bool bFiltered) const override;

  protected:
    virtual bool ShouldFilterTarget(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const override;
};

/** Filters by Team ID relative to the request instigator, including player-spawned friendly AI. */
UCLASS(EditInlineNew, meta = (DisplayName = "Filter: Team ID"))
class GASCOURSE_API UGASC_TargetFilter_Team : public UGASC_TargetFilter_GameplayRule
{
    GENERATED_BODY()
  public:
    /** Any accepts all; Friendly requires equal known IDs; Hostile requires different known IDs; Explicit uses Team
     * IDs. */
    UPROPERTY(EditAnywhere, Category = "Team") EAoETeamRule Rule = EAoETeamRule::Hostile;
    /** Team IDs accepted by Explicit mode. Unknown/no team is 255. */
    UPROPERTY(EditAnywhere, Category = "Team",
              meta = (EditCondition = "Rule == EAoETeamRule::Explicit", EditConditionHides))
    TArray<int32> TeamIds;
    /** Read the candidate projectile's instigator Team ID instead of the projectile itself. Enable for defensive-field
     * presets. */
    UPROPERTY(EditAnywhere, Category = "Team") bool bUseTargetInstigator = false;
    virtual FString RejectionReason(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const override;
};

/** Excludes actors with the configured death tag; omit this processor when dead actors should remain eligible. */
UCLASS(EditInlineNew, meta = (DisplayName = "Filter: Alive Targets"))
class GASCOURSE_API UGASC_TargetFilter_Alive : public UGASC_TargetFilter_GameplayRule
{
    GENERATED_BODY()
  public:
    UGASC_TargetFilter_Alive();
    /** Owned tag denoting death. Defaults to Status.Death. Actors without an ability system or tag interface have no
     * owned tags. */
    UPROPERTY(EditAnywhere, Category = "Alive") FGameplayTag DeathTag;
    virtual FString RejectionReason(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const override;
};

/** Keeps candidates whose owned gameplay tags match this designer-authored query. */
UCLASS(EditInlineNew, meta = (DisplayName = "Filter: Gameplay Tag Query"))
class GASCOURSE_API UGASC_TargetFilter_TagQuery : public UGASC_TargetFilter_GameplayRule
{
    GENERATED_BODY()
  public:
    /** Empty accepts every candidate. Otherwise the candidate must satisfy the complete tag query. */
    UPROPERTY(EditAnywhere, Category = "Tags") FGameplayTagQuery Query;
    /** Evaluate tags on a projectile's instigator rather than on the projectile. */
    UPROPERTY(EditAnywhere, Category = "Tags") bool bUseTargetInstigator = false;
    virtual FString RejectionReason(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const override;
};

/** Optional environment-only center-to-epicenter visibility filter. Characters never occlude this trace. */
UCLASS(EditInlineNew, meta = (DisplayName = "Filter: Environment Visibility"))
class GASCOURSE_API UGASC_TargetFilter_EnvironmentVisibility : public UGASC_TargetFilter_GameplayRule
{
    GENERATED_BODY()
  public:
    /** World Z offset applied only to the request epicenter trace endpoint; does not move the query shape. */
    UPROPERTY(EditAnywhere, Category = "Visibility", meta = (Units = "cm")) float EpicenterOffsetZ = 50.f;
    /** Environment collision channel used by the simple trace. Pawns and both endpoint actors are ignored. */
    UPROPERTY(EditAnywhere, Category = "Visibility") TEnumAsByte<ECollisionChannel> EnvironmentChannel = ECC_Visibility;
    virtual FString RejectionReason(const FTargetingRequestHandle &Handle,
                                    const FTargetingDefaultResultData &Target) const override;
};

namespace GASC_AoETargeting
{
/** Executes filters/sorts on existing shape candidates. Additional preset selection cannot admit actors outside the
 * shape. */
GASCOURSE_API void FilterCandidates(UWorld *World, UObject *Source, AActor *Owner, AActor *Instigator,
                                    const FVector &Epicenter, const FAoESelectionFragment &Selection,
                                    TArray<FAoETargetRecord> &Candidates, TArray<FAoETargetRecord> &Rejected,
                                    bool bProjectile = false);
} // namespace GASC_AoETargeting
