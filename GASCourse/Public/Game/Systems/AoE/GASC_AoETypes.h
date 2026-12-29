#pragma once

#include "CoreMinimal.h"
#include "ScalableFloat.h"
#include "StructUtils/InstancedStruct.h"
#include "GameplayTagContainer.h"
#include "GameplayEffectTypes.h"
#include "Curves/CurveFloat.h"
#include "Kismet/KismetMathLibrary.h"
#include "GASC_AoETypes.generated.h"

class UGASC_AoEDefinition;
class UGASC_ProjectileData;
class UTargetingPreset;
class UNiagaraSystem;
class USoundBase;
class UGameplayEffect;
class UGameplayAbility;
class UCameraShakeBase;
class UForceFeedbackEffect;
class UAnimationAsset;
class USplineComponent;
class USceneComponent;

UENUM(BlueprintType)
enum class EAoEState : uint8
{
    Preparing,
    Armed,
    Telegraphing,
    Active,
    Ending,
    Ended
};

UENUM(BlueprintType)
enum class EAoETrigger : uint8
{
    Telegraph UMETA(ToolTip = "Warning begins, before gameplay activation."),
    Activation UMETA(ToolTip = "Gameplay begins; selection uses the initial animated shape at age zero."),
    Pulse UMETA(ToolTip = "A scheduled or manually requested pulse selects targets at the current shape."),
    Ended UMETA(ToolTip = "Ending payload, subject to end reason policy; not every cancellation runs it."),
    OwnershipChanged UMETA(ToolTip = "Owner or instigator changes. Does not imply a new target query."),
    Enter UMETA(ToolTip = "A target enters the field at a membership check; enabled payloads automatically enable membership polling."),
    Exit UMETA(ToolTip = "A previously tracked target leaves the field at a membership check.")
};

UENUM(BlueprintType)
enum class EAoEEndReason : uint8
{
    Expired,
    Cancelled,
    OwnerDestroyed,
    SourceEnded,
    TargetLost,
    Completed,
    AttachmentLost,
    PreparationFailed,
    WorldTeardown
};

UENUM(BlueprintType)
enum class EAoETargetStatus : uint8
{
    NotQueried,
    Pending,
    Resolved,
    Failed,
    Cancelled,
    Membership
};

UENUM(BlueprintType)
enum class EAoEShape : uint8
{
    Sphere,
    Box,
    Sector,
    Ring
};

UENUM(BlueprintType)
enum class EAoETeamRule : uint8
{
    Any,
    Friendly,
    Hostile,
    Explicit
};

UENUM(BlueprintType)
enum class EAoERank : uint8
{
    Distance,
    HealthFraction,
    AuthoredPriority
};

UENUM(BlueprintType)
enum class EAoELossAction : uint8
{
    Reacquire,
    Hold,
    End
};

UENUM(BlueprintType)
enum class EAoESeekDisabled : uint8
{
    LastHeading,
    Hold,
    End
};

UENUM(BlueprintType)
enum class EAoEMotion : uint8
{
    Stationary,
    Direction,
    Seek,
    Attach,
    AcquireDirection
};

UENUM(BlueprintType)
enum class EAoEInteraction : uint8
{
    Destroy,
    Deflect,
    Reflect
};

UENUM(BlueprintType)
enum class EAoEPattern : uint8
{
    Explicit,
    Line,
    Circle,
    Arc,
    Grid,
    Scatter,
    Spline
};

UENUM(BlueprintType)
enum class EAoEParameterSource : uint8
{
    AssetDefault,
    Override,
    ShapeBinding,
    FragmentBinding
};

UENUM(BlueprintType)
enum class EAoEParameterType : uint8
{
    Float,
    Integer,
    Boolean,
    Vector,
    Color,
    Unsupported,
    IntegerArray,
    Position
};

UENUM(BlueprintType)
enum class EAoEShapeBinding : uint8
{
    Radius,
    Diameter,
    Height,
    Extents,
    Epicenter
};

/** Stable, typed presentation channels. Values come from the resolved instance, never the shared definition. */
UENUM(BlueprintType)
enum class EAoEFragmentBinding : uint8
{
    ShapeOuterRadius, ShapeInnerRadius, ShapeAngleDegrees, ShapeHeight,
    ShapeSubdivisionCount, ShapeActiveSectors, ShapeHalfExtents, ShapeWorldCenter,
    LifetimeDuration, PulseInterval, TelegraphDuration, GameplayAge,
    FalloffInnerDistance, FalloffOuterDistance,
    ShapeDiameter
};

UENUM(BlueprintType)
enum class EAoENiagaraPlacement : uint8
{
    AoEOrigin,
    SelectedShape UMETA(DisplayName="Once Per Selected Shape"),
    ActiveSectors UMETA(DisplayName="Once Per Active Sector")
};

UENUM(BlueprintType)
enum class EAoEMediaKind : uint8
{
    Niagara,
    StaticMesh,
    SkeletalMesh,
    Audio,
    Decal,
    Actor,
    CameraShake,
    ForceFeedback
};

UENUM(BlueprintType)
enum class EAoEPlayback : uint8
{
    All,
    RandomAlternative
};

UENUM(BlueprintType)
enum class EAoEEditOperation : uint8
{
    Replace,
    Remove
};

UENUM(BlueprintType)
enum class EAoEHitSource : uint8
{
    None,
    Overlap,
    Contact
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEHandle
{
    GENERATED_BODY()
    /** Internal stable key matching inherited and runtime overrides. Generated automatically; designers choose a fragment type rather than editing this key. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGuid Id;
    bool IsValid() const
    {
        return Id.IsValid();
    }
    bool operator==(const FAoEHandle &Other) const
    {
        return Id == Other.Id;
    }
    friend uint32 GetTypeHash(const FAoEHandle &Handle)
    {
        return GetTypeHash(Handle.Id);
    }
};

/** Result of one unique instance requested through a batch ownership transfer. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoETransferResult
{
    GENERATED_BODY()
    /** Instance identity, including when this particular transfer was rejected. */
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FAoEHandle Handle;
    /** Token for releasing this temporary transfer; invalid on failure. This is not an AoE instance ID. */
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FGuid TransferToken;
    /** True when the instance accepted the transfer. Later callbacks can still end or transfer that instance. */
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    bool bSucceeded = false;
    /** Empty on success; explains missing/ended instances or rejected transfer arguments. */
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FString Error;
};


USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEFragment
{
    GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEShapeData
{
    GENERATED_BODY()
    /** Geometry of this local 3D query volume. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Shape"))
    EAoEShape Kind = EAoEShape::Sphere;
    /** Local offset, rotation and scale relative to the AoE transform. Shape dimensions are in centimeters; query shapes require uniform positive scale. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FTransform LocalTransform = FTransform::Identity;
    /** Outer radius in centimeters. For a sphere this applies on all three axes; sectors and rings combine this XY radius with Height. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind != EAoEShape::Box", EditConditionHides))
    float Radius = 200.f;
    /** Box half-size on local X, Y and Z in centimeters. Full dimensions are twice these values. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEShape::Box", EditConditionHides))
    FVector HalfExtents = FVector(200.f, 100.f, 100.f);
    /** Empty center radius in centimeters. Zero produces a filled sector or disk; must be smaller than the outer radius. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEShape::Sector || Kind == EAoEShape::Ring", EditConditionHides))
    float InnerRadius = 0.f;
    /** Total sector opening angle in degrees, centered on local forward (+X). The volume is extruded through Height. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEShape::Sector", EditConditionHides))
    float AngleDegrees = 90.f;
    /** Full vertical thickness of the sector or ring in centimeters, centered on local Z=0. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEShape::Sector || Kind == EAoEShape::Ring", EditConditionHides))
    float Height = 200.f;
    /** Number of equally sized angular sectors within the opening angle (or full ring). Supports 1 to 64. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEShape::Sector || Kind == EAoEShape::Ring", EditConditionHides))
    int32 Subdivisions = 1;
    /** Choose a random set once per runtime instance instead of the authored Active Sectors list. Targeting and debug drawing share that set. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEShape::Sector || Kind == EAoEShape::Ring) && Subdivisions > 1", EditConditionHides))
    bool bRandomizeActiveSectors = false;
    /** Number of distinct active subdivisions when randomized. 0 makes the shape empty; must not exceed Subdivisions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (ClampMin = "0", ClampMax = "64", EditCondition = "(Kind == EAoEShape::Sector || Kind == EAoEShape::Ring) && bRandomizeActiveSectors", EditConditionHides))
    int32 RandomActiveSectorCount = 1;
    /** Chosen runtime subdivision indices. Generated on the instance copy; the definition's authored list is never overwritten. */
    UPROPERTY(Transient, BlueprintReadOnly, Category = "AoE|Runtime")
    TArray<int32> ResolvedActiveSectors;
    /** Zero-based sector indices that participate in targeting in authored mode. Empty enables all sectors; omitted indices are safe gaps. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEShape::Sector || Kind == EAoEShape::Ring) && Subdivisions > 1 && !bRandomizeActiveSectors", EditConditionHides))
    TArray<int32> ActiveSectors;
    /** Draw the sector or ring debug outline in a single plane. This changes visualization only; targeting still uses the full 3D volume. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug", meta = (EditCondition = "Kind == EAoEShape::Sector || Kind == EAoEShape::Ring", EditConditionHides))
    bool bPlanarVisualization = true;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEShapeFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Union of local 3D query volumes. Overlapping volumes do not duplicate a target within the same acquisition. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoEShapeData> Shapes;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoERankRule
{
    GENERATED_BODY()
    /** Priority criterion for ordering candidates before the target cap is applied. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoERank Criterion = EAoERank::Distance;
    /** Prefer larger values. Disabled prefers shorter distance, lower health fraction or lower authored priority. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bDescending = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESelectionFragment : public FAoEFragment
{
    GENERATED_BODY()
    bool Serialize(FArchive& Ar);
    bool HasLegacyRules() const { return bIgnoreDead || !Classes.IsEmpty() || TeamRule != EAoETeamRule::Any || !TagQuery.IsEmpty() || bLineOfSight; }
    void ClearLegacyRules() { Classes.Reset(); TeamRule = EAoETeamRule::Any; TeamIds.Reset(); bIgnoreDead = false; TagQuery = FGameplayTagQuery(); bLineOfSight = false; }

    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    TArray<TSubclassOf<AActor>> Classes;
    /** Filter and sort preset executed on candidates already gathered from the AoE shapes. Add team, alive, tag, class and optional environment visibility processors here; no additional selection query is necessary. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TSoftObjectPtr<UTargetingPreset> TargetPreset;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    EAoETeamRule TeamRule = EAoETeamRule::Any;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    TArray<int32> TeamIds;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    bool bIgnoreDead = false;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    FGameplayTagQuery TagQuery;
    /** Maximum final recipients after preset processing, priority and sibling protection. -1 means unlimited; 0 selects none. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 TargetCap = -1;
    /** Optional AoE ranking overrides in priority order. Leave empty to preserve the target preset sort order. Ties use actor identity for stability. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoERankRule> Ranking;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    bool bLineOfSight = false;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    float LOSOffsetZ = 50.f;
    /** Legacy serialized input; converted to targeting processors for old definitions. */
    UPROPERTY()
    TEnumAsByte<ECollisionChannel> EnvironmentChannel = ECC_Visibility;
    /** Attempt a component trace from the epicenter to the selected collision center to provide a detailed hit result to the damage pipeline. Without this, pass the acquired mesh overlap hit. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bRefineContact = false;
    /** Reject this candidate if contact refinement cannot obtain a hit; otherwise retain its overlap hit result. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bRefineContact", EditConditionHides))
    bool bSkipIfContactMissing = false;
};

template<> struct TStructOpsTypeTraits<FAoESelectionFragment> : TStructOpsTypeTraitsBase2<FAoESelectionFragment>
{
    enum { WithSerializer = true };
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoELifetimeFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Resolve activation and ending immediately, without waiting for lifetime or scheduled pulses. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bInstant = false;
    /** Duration in seconds after gameplay activation. Telegraph and arming time do not consume it. A negative value lasts until explicitly ended. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bInstant", EditConditionHides))
    float Duration = 5.f;
    /** End reasons allowed to execute end damage, healing and presentation. Other reasons still notify listeners unless ending silently. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoEEndReason> PayloadReasons = {EAoEEndReason::Expired};
    /** Suppress the ending event and end payloads when the lifetime owner is destroyed. Otherwise run the normal owner-destruction ending path. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bSilentOnOwnerDestroyed = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEPulseFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Seconds between scheduled evaluations. Missed evaluations during a hitch are skipped rather than replayed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Interval = 1.f;
    /** Run an additional pulse at gameplay activation. The activation payload is independent. Expiration wins over a pulse at the same time. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bPulseOnActivation = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoETelegraphFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Warning duration in seconds before gameplay activation. No gameplay damage is applied during the warning. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Duration = 1.f;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEArmedFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Optional proximity shape used to arm/detonate. Different trigger coverage requires a positive telegraph delay before gameplay activation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bOverrideShape", EditConditionHides))
    FAoEShapeData TriggerShape;
    /** Use Trigger Shape instead of the gameplay shapes for proximity detection. Requires a telegraph fragment with a positive duration. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bOverrideShape = false;
    /** Preset-based target selection for this trigger or interaction, independent of normal payload target selection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoESelectionFragment Eligibility;
    /** Seconds after preparation before the proximity trigger can detonate. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float ArmingDelay = 0.f;
    /** Seconds between proximity checks while armed; smaller values cost more queries. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float QueryInterval = 0.1f;
    /** Maximum armed wait in seconds. A negative value disables the armed timeout. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Timeout = -1.f;
    /** Allow targets already inside when armed to trigger detonation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bDetectAlreadyInside = true;
    /** Return to the armed state after normal completion instead of permanently ending. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bReusable = false;
    /** Seconds to wait before a reusable field arms for another activation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bReusable", EditConditionHides))
    float RearmCooldown = 1.f;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProtectionFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Shared per-target cooldown in seconds for siblings in the same group. Starts when acquisition passes final selection, regardless of damage or healing outcome. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Cooldown = 0.5f;
    /** Higher values win arbitration against overlapping entries of lower priority. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Priority = 0;
    /** Apply sibling protection only to player-controlled pawns. Other targets can be affected by multiple siblings. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bPlayerOnly = false;
    /** Optional Team ID allowlist for sibling protection. Empty does not restrict teams. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<int32> ProtectedTeams;
    /** Optional gameplay tag query that limits which targets receive sibling protection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGameplayTagQuery ProtectedTags;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEResourceFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Lifecycle stages that execute this fragment. Multiple stages may be enabled; each stage uses its own selected targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Pulse};
    /** Scheduled value evaluated once using the spawn evaluation level. Normally applied per selected event. With Total Duration and an AoE pulse fragment, this is the budget divided across scheduled activation, pulses and expiration by their weights. Missed portions are not recovered. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Value"))
    FScalableFloat Amount = FScalableFloat(10.f);
    /** Value for an explicitly requested manual pulse, evaluated at spawn level. Applied independently of the scheduled total-duration budget; a manual pulse call can override it. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Manual Pulse Value"))
    FScalableFloat ManualAmount = FScalableFloat(10.f);
    /** Treat the scheduled value as a total across the finite AoE schedule instead of a value per event. Requires an AoE pulse fragment; ignored without pulses. Late arrivals receive only the remaining scheduled portions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bTotalDuration = false;
    /** Relative share for the activation payload when total-duration mode is enabled and Activation is in Events. A weight of 2 receives twice the share of a weight-1 pulse; zero contributes nothing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bTotalDuration", EditConditionHides))
    float ActivationWeight = 1.f;
    /** Relative share for each scheduled pulse in total-duration mode. The total denominator includes this weight once per scheduled pulse. Manual pulses do not use this weight. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bTotalDuration", EditConditionHides))
    float PulseWeight = 1.f;
    /** Relative share for the expiration payload in total-duration mode. Included only when Ended is in Events and normal expiration permits end payloads. Cancellation does not recover missed portions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bTotalDuration", EditConditionHides))
    float EndWeight = 1.f;
    /** Allow this payload to affect its current instigator. Disabled by default even when the instigator passes target selection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bAffectInstigator = false;
    /** Additional payload recipient rule relative to the current instigator. Use Any, Friendly or Hostile; acquisition team IDs belong in target preset processors. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (ValidEnumValues="Any,Friendly,Hostile"))
    EAoETeamRule Recipients = EAoETeamRule::Any;
    /** Damage pipeline type tag. Empty uses Physical for damage and Damage.Type.Healing for healing. Passed with the acquired hit result. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGameplayTag DamageType;
    /** Additional tags supplied to the existing resource modification pipeline with this payload. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGameplayTagContainer GrantedTags;
    /** Multiply the value by the proximity fragment strength using 2D distance to the target collision center. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bUseProximity = false;
    /** Ascending execution order among damage and healing fragments on the same event. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Order = 0;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEDamageFragment : public FAoEResourceFragment
{
    GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEHealingFragment : public FAoEResourceFragment
{
    GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoECombinedFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Damage payload with its own events, values and recipient rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEDamageFragment Damage;
    /** Healing payload with its own events, values and recipient rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEHealingFragment Healing;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProximityFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Distance in centimeters at or below which strength is 1. Must be less than Outer Distance. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float InnerDistance = 0.f;
    /** Distance in centimeters at or beyond which strength is 0. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float OuterDistance = 500.f;
    /** Built-in interpolation of normalized distance when no custom curve is selected. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bCustomCurve", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> Easing = EEasingFunc::Linear;
    /** Exponent used by Ease In, Ease Out and Ease In Out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bCustomCurve && (Easing == EEasingFunc::EaseIn || Easing == EEasingFunc::EaseOut || Easing == EEasingFunc::EaseInOut)", EditConditionHides))
    float Exponent = 2.f;
    /** Use the authored runtime float curve instead of the built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bCustomCurve = false;
    /** Normalized input 0..1. For proximity, output is strength (1 near, 0 far); for waves, output is travel progress. Supports embedded keys or an external float curve. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bCustomCurve", EditConditionHides))
    FRuntimeFloatCurve Curve;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEEffectEntry
{
    GENERATED_BODY()
    /** Gameplay Effect class loaded asynchronously before required gameplay preparation completes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TSoftClassPtr<UGameplayEffect> Effect;
    /** Lifecycle stages that execute this fragment. Multiple stages may be enabled; each stage uses its own selected targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Pulse};
    /** Allow this payload to affect its current instigator. Disabled by default even when the instigator passes target selection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bAffectInstigator = false;
    /** Additional payload recipient rule relative to the current instigator. Use Any, Friendly or Hostile; acquisition team IDs belong in target preset processors. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (ValidEnumValues="Any,Friendly,Hostile"))
    EAoETeamRule Recipients = EAoETeamRule::Any;
    /** Set Data.Proximity.Strength on each outgoing Gameplay Effect spec using the current target position. Zero strength still applies the effect. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bSetProximity = true;
    /** Remove this application when the target leaves the field or the AoE ends. Requires occupancy tracking for exit detection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bRemoveOnExit = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEEffectsFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Additional Gameplay Effect applications; stacking and refresh rules are authored on each Gameplay Effect. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoEEffectEntry> Effects;
};

/** An ability granted to a final selected target for its occupancy in this AoE. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEAbilityEntry
{
    GENERATED_BODY()
    /** Soft ability class, asynchronously prepared before gameplay activation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TSoftClassPtr<UGameplayAbility> Ability;
    /** Selected lifecycle events that may grant this ability. Existing grants are not duplicated or reactivated. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Activation, EAoETrigger::Enter};
    /** Attempt normal GAS activation after a new grant; costs, cooldowns and tag requirements still apply.
     * Disabled grants remain available for explicit activation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bActivateWhenGranted = true;
    /** Allow granting to the current instigator when it passes target selection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bAffectInstigator = false;
    /** Additional recipient rule. Target preset processors determine initial target eligibility. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (ValidEnumValues="Any,Friendly,Hostile"))
    EAoETeamRule Recipients = EAoETeamRule::Any;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEAbilitiesFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Grant abilities at the captured spawn evaluation level (rounded down, minimum 1).
     * AoE-owned grants are removed on target exit, AoE termination, or replacement/removal of this fragment.
     * Add an Occupancy fragment to configure exit detection cadence. Without one, checks run every 0.1 seconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoEAbilityEntry> Abilities;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEOccupancyFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Seconds between scheduled evaluations. Missed evaluations during a hitch are skipped rather than replayed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Interval = 0.1f;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESustainFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Require an external sustain source; releasing that source ends this AoE. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bRequired = true;
};

UENUM(BlueprintType)
enum class EAoEMotionTrigger : uint8
{
    Telegraph UMETA(DisplayName="Telegraph Started", ToolTip="Starts when the warning phase begins."),
    Activation UMETA(ToolTip="Starts when gameplay becomes active."),
    Pulse UMETA(ToolTip="Starts after pulse acquisition. Manual pulses use the same policy."),
    Ended UMETA(ToolTip="Animates finishing presentation only; gameplay has terminated.")
};
UENUM(BlueprintType)
enum class EAoEMotionPulse : uint8 { Restart, Continue };
UENUM(BlueprintType)
enum class EAoEMotionDuration : uint8 { Automatic, Explicit };
UENUM(BlueprintType)
enum class EAoEMotionStart : uint8 { CurrentTransform, CapturedBaseline };
UENUM(BlueprintType)
enum class EAoEMotionCompletion : uint8 { HoldFinal, RestoreStart };
UENUM(BlueprintType)
enum class EAoEMotionInterruption : uint8 { HoldCurrent, CompleteToFinal };

/** Event-specific curve. Translation values are cm/s; scaling values multiply the entry baseline. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEMotionEntry
{
    GENERATED_BODY()
    /** Event that starts this track entry. One entry per trigger is allowed on each track. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(DisplayName="Motion Trigger"))
    EAoEMotionTrigger Trigger = EAoEMotionTrigger::Activation;
    /** Restart from the first pulse's captured baseline, or continue the existing motion clock. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="Trigger == EAoEMotionTrigger::Pulse", EditConditionHides))
    EAoEMotionPulse PulseBehavior = EAoEMotionPulse::Restart;
    /** Automatic: warning duration; pulse interval for restart; remaining active lifetime otherwise. Ended requires Explicit. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion")
    EAoEMotionDuration DurationSource = EAoEMotionDuration::Automatic;
    /** Override duration in seconds. Does not extend the phase. Required for Ended or an indefinite active lifetime. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="DurationSource == EAoEMotionDuration::Explicit", EditConditionHides, ClampMin="0.001"))
    float Duration = 1.f;
    /** Incoming event starts from the current transform or this entry's first captured baseline. Pulse restarts always use their first baseline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion")
    EAoEMotionStart StartFrom = EAoEMotionStart::CurrentTransform;
    /** Hold the final result, or restore the transform captured at entry start. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion")
    EAoEMotionCompletion Completion = EAoEMotionCompletion::HoldFinal;
    /** When a phase ends or another entry takes over, hold the current value or evaluate the final value first. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion")
    EAoEMotionInterruption Interruption = EAoEMotionInterruption::HoldCurrent;
    /** Use authored keys/an external curve instead of built-in easing. Input is normalized time 0..1. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion")
    bool bCustomCurve = false;
    /** Output is translation speed (cm/s) or a uniform scale multiplier relative to the captured baseline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="bCustomCurve", EditConditionHides))
    FRuntimeFloatCurve Curve;
    /** Built-in Unreal easing, including linear, sinusoidal and exponential options. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="!bCustomCurve", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> Easing = EEasingFunc::Linear;
    /** Exponent for exponential-style Ease In/Out functions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="!bCustomCurve", EditConditionHides))
    float Exponent = 2.f;
    /** Initial speed in cm/s on translation entries, or baseline scale multiplier on scaling entries. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="!bCustomCurve", EditConditionHides))
    float ValueStart = 1.f;
    /** Final speed in cm/s on translation entries, or baseline scale multiplier on scaling entries. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="!bCustomCurve", EditConditionHides))
    float ValueEnd = 1.f;
    float Evaluate(float Alpha) const
    {
        return bCustomCurve ? Curve.GetRichCurveConst()->Eval(Alpha, ValueStart)
            : float(UKismetMathLibrary::Ease(ValueStart, ValueEnd, Alpha, Easing, Exponent));
    }
};

/** Initial movement heading source; seeking can subsequently steer toward its target. */
UENUM(BlueprintType)
enum class EAoEDirectionPreset : uint8
{
    Authored UMETA(DisplayName="Authored Direction"),
    Random UMETA(DisplayName="Random Direction"),
    GroupOutward UMETA(DisplayName="Outward from Group Center"),
    GroupInward UMETA(DisplayName="Toward Group Center")
};

UENUM(BlueprintType)
enum class EAoEDirectionSpace : uint8
{
    World,
    InstigatorLocal
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEMotionFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** How the AoE transform changes: stationary, fixed direction, seeking, attached, or acquire direction once. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEMotion Mode = EAoEMotion::Stationary;
    /** Enable independently triggered translation/scaling tracks. Disabled preserves existing age-based definitions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(DisplayName="Use Event Motion"))
    bool bUseEventMotion = false;
    /** Event-specific travel/seeking entries. No entry means this property holds its current value. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="bUseEventMotion && Mode != EAoEMotion::Stationary", EditConditionHides))
    TArray<FAoEMotionEntry> TranslationEntries;
    /** Independent growth/shrink entries. Final scale is held across unselected events by default. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="bUseEventMotion", EditConditionHides))
    TArray<FAoEMotionEntry> ScalingEntries;
    bool UsesMotionEntries() const { return bUseEventMotion; }

    /** Initial heading source. Random samples are stable per instance; group presets use the final member spawn position and fixed group center. Seeking/Acquire Direction can replace this heading when a target is acquired. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    EAoEDirectionPreset DirectionPreset = EAoEDirectionPreset::Authored;
    /** Authored direction relative to the AoE transform. Also used if a group direction has no group or the member is exactly at its center; zero falls back to forward. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    FVector Direction = FVector::ForwardVector;
    /** World XY or the instigator's rotated local XY plane. Without an instigator, local space falls back to the AoE spawn rotation. Rotation is sampled when a movement phase starts; this does not attach the AoE. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="DirectionPreset == EAoEDirectionPreset::Random && (Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection)", EditConditionHides))
    EAoEDirectionSpace RandomDirectionSpace = EAoEDirectionSpace::World;
    /** Sample a uniform sphere instead of a uniform angle in the chosen XY plane. Full-sphere distributions look identical statistically in world and local space. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion", meta=(EditCondition="DirectionPreset == EAoEDirectionPreset::Random && (Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection)", EditConditionHides))
    bool bRandomDirection3D = false;
    /** Base travel speed in centimeters per second when Speed Curve is disabled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && ((Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection))", EditConditionHides))
    float Speed = 300.f;
    /** Linear change in travel speed in centimeters per second squared. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && ((Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection))", EditConditionHides))
    float Acceleration = 0.f;
    /** Maximum seeking rotation rate in degrees per second. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    float TurnDegreesPerSecond = 360.f;
    /** Use the speed curve instead of base speed and acceleration. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta=(EditCondition = "!bUseEventMotion && ((Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection))", EditConditionHides, ScriptName="use_speed_curve"))
    bool bSpeedCurve = false;
    /** Normalized age input (age / Curve Duration); output is speed in centimeters per second. Use keys or an external curve for ease in/out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && ((Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection) && bSpeedCurve && bCustomSpeedCurve)", EditConditionHides))
    FRuntimeFloatCurve SpeedCurve;
    /** Preserve custom keys/assets, or select a built-in Unreal easing function below. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bSpeedCurve)", EditConditionHides))
    bool bCustomSpeedCurve = true;
    /** Built-in interpolation between Start and End over Curve Duration. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bSpeedCurve && !bCustomSpeedCurve)", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> SpeedEasing = EEasingFunc::Linear;
    /** Exponent for Ease In, Out and In Out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bSpeedCurve && !bCustomSpeedCurve)", EditConditionHides))
    float SpeedExponent = 2.f;
    /** Value at normalized age zero for built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bSpeedCurve && !bCustomSpeedCurve)", EditConditionHides))
    float SpeedStart = 0.f;
    /** Value at normalized age one for built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bSpeedCurve && !bCustomSpeedCurve)", EditConditionHides))
    float SpeedEnd = 600.f;
    float EvaluateSpeed(float Alpha) const
    {
        return bCustomSpeedCurve ? SpeedCurve.GetRichCurveConst()->Eval(Alpha, Speed)
            : float(UKismetMathLibrary::Ease(SpeedStart, SpeedEnd, Alpha, SpeedEasing, SpeedExponent));
    }

    /** Seconds corresponding to normalized input 1 for the speed and scale curves. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve || ((Mode == EAoEMotion::Direction || Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection) && bSpeedCurve))", EditConditionHides))
    float CurveDuration = 5.f;
    /** Minimum seconds between target reacquisition attempts. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    float SearchInterval = 0.25f;
    /** Selection preset used on gameplay activation when no explicit spawn target is supplied, and during seeking reacquisition. Unlike payload presets, this preset must gather its own candidates. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    TSoftObjectPtr<UTargetingPreset> TargetPreset;
    /** Distance in centimeters from the target that counts as arrival. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    float ArrivalRadius = 25.f;
    /** Action when the current seeking target is lost: search again, hold position, or end with Target Lost. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    EAoELossAction OnTargetLoss = EAoELossAction::Reacquire;
    /** Maximum unsuccessful searches before applying On Search Exhausted. Zero or a negative value disables this attempt limit. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection) && OnTargetLoss == EAoELossAction::Reacquire", EditConditionHides))
    int32 MaxReacquisitionAttempts = 5;
    /** Maximum time spent searching before applying On Search Exhausted. Zero or a negative value disables this time limit. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection) && OnTargetLoss == EAoELossAction::Reacquire", EditConditionHides))
    float MaxReacquisitionDuration = 3.f;
    /** Fallback after the attempt or duration limit is reached. Choose Hold or End. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection) && OnTargetLoss == EAoELossAction::Reacquire", EditConditionHides, ValidEnumValues="Hold,End"))
    EAoELossAction OnSearchExhausted = EAoELossAction::End;
    /** Acquire a target using the new instigator context when ownership changes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek || Mode == EAoEMotion::AcquireDirection", EditConditionHides))
    bool bReacquireOnOwnershipChange = true;
    /** Stop seeking if the target matches this query. Empty disables this condition. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    FGameplayTagQuery StopTargetTags;
    /** Stop seeking if the instigator matches this query. Empty disables this condition. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    FGameplayTagQuery StopInstigatorTags;
    /** Stop seeking when the target is beyond this angle from current forward. 180 disables the angle condition. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    float StopAngleDegrees = 180.f;
    /** Require all enabled stop conditions; otherwise any enabled condition can stop seeking. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    bool bAllStopConditions = false;
    /** Motion after seeking is disabled: continue along last heading, hold position, or end. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    EAoESeekDisabled OnSeekDisabled = EAoESeekDisabled::LastHeading;
    /** Allow seeking to resume when stop conditions no longer hold. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Seek", EditConditionHides))
    bool bAllowResume = false;
    /** Copy rotation from the attachment anchor along with its position. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Attach", EditConditionHides))
    bool bInheritRotation = true;
    /** Copy scale from the attachment anchor along with its position. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Mode == EAoEMotion::Attach", EditConditionHides))
    bool bInheritScale = false;
    /** Multiply the captured spawn scale by an age-driven curve, including for stationary AoEs. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta=(EditCondition="!bUseEventMotion", EditConditionHides, ScriptName="use_scale_curve"))
    bool bScaleCurve = false;
    /** Normalized age input using Curve Duration; output is a uniform scale multiplier. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve && bCustomScaleCurve)", EditConditionHides))
    FRuntimeFloatCurve ScaleCurve;
    /** Preserve custom keys/assets, or select a built-in Unreal easing function below. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve)", EditConditionHides))
    bool bCustomScaleCurve = true;
    /** Built-in interpolation between Start and End over Curve Duration. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve && !bCustomScaleCurve)", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> ScaleEasing = EEasingFunc::Linear;
    /** Exponent for Ease In, Out and In Out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve && !bCustomScaleCurve)", EditConditionHides))
    float ScaleExponent = 2.f;
    /** Value at normalized age zero for built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve && !bCustomScaleCurve)", EditConditionHides))
    float ScaleStart = 0.f;
    /** Value at normalized age one for built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseEventMotion && (bScaleCurve && !bCustomScaleCurve)", EditConditionHides))
    float ScaleEnd = 1.f;
    float EvaluateScale(float Alpha) const
    {
        return bCustomScaleCurve ? ScaleCurve.GetRichCurveConst()->Eval(Alpha, 1.f)
            : float(UKismetMathLibrary::Ease(ScaleStart, ScaleEnd, Alpha, ScaleEasing, ScaleExponent));
    }

};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEWaveFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Radius at the start of the wave in centimeters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float StartRadius = 25.f;
    /** Radius at the end of wave travel in centimeters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float EndRadius = 500.f;
    /** Seconds for wave expansion or contraction to complete. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float TravelDuration = 2.f;
    /** Radial thickness of the moving ring in centimeters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bFilled", EditConditionHides))
    float BandThickness = 75.f;
    /** Use a filled expanding volume rather than a hollow moving band. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bFilled = false;
    /** Keep the final wave radius until AoE lifetime ends instead of ending when travel completes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bHoldAtEnd = false;
    /** Allow each target to be selected only once by this wave. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bOncePerWave = true;
    /** Use the authored runtime float curve instead of the built-in interpolation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bCustomCurve = false;
    /** Normalized input 0..1. For proximity, output is strength (1 near, 0 far); for waves, output is travel progress. Supports embedded keys or an external float curve. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bCustomCurve", EditConditionHides))
    FRuntimeFloatCurve Curve;
    /** Built-in travel-progress interpolation when no custom curve is selected. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bCustomCurve", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> Easing = EEasingFunc::Linear;
    /** Exponent used by Ease In, Out and In Out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bCustomCurve", EditConditionHides))
    float Exponent = 2.f;

    float EvaluateProgress(float Alpha) const
    {
        return bCustomCurve ? Curve.GetRichCurveConst()->Eval(Alpha, Alpha)
            : float(UKismetMathLibrary::Ease(0, 1, Alpha, Easing, Exponent));
    }

};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProjectileInteractionFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Destroy the projectile, deflect its heading, or reflect it toward its source. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEInteraction Response = EAoEInteraction::Reflect;
    /** Preset-based target selection for this trigger or interaction, independent of normal payload target selection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoESelectionFragment Eligibility;
    /** Assign redirected projectiles to this AoE owner and instigator. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Response != EAoEInteraction::Destroy", EditConditionHides))
    bool bTakeOwnership = true;
    /** Aim reflected projectiles toward their current shooter instead of reversing velocity. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Response == EAoEInteraction::Reflect", EditConditionHides))
    bool bAimAtOriginalShooter = false;
    /** Deflect away from the AoE epicenter instead of using Deflection Direction. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Response == EAoEInteraction::Deflect", EditConditionHides))
    bool bOutwardDeflection = true;
    /** World-space heading for fixed deflection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Response == EAoEInteraction::Deflect && !bOutwardDeflection", EditConditionHides))
    FVector DeflectionDirection = FVector::ForwardVector;
    /** Higher values win arbitration against overlapping entries of lower priority. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Priority = 0;
    /** Total projectiles the field can handle. -1 means unlimited. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Capacity = -1;
    /** Maximum projectile interactions in a one-second window. -1 means unlimited. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 PerSecondLimit = -1;
    /** Maximum number of AoE redirections permitted for a projectile. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Response != EAoEInteraction::Destroy", EditConditionHides))
    int32 MaxRedirections = 4;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProjectileEmissionFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** AoE or projectile definition to spawn. Soft references prepare asynchronously where supported. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TSoftObjectPtr<UGASC_ProjectileData> Definition;
    /** Lifecycle stages that execute this fragment. Multiple stages may be enabled; each stage uses its own selected targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Pulse};
    /** Number of members or projectiles to spawn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Count = 1;
    /** Angular spread in degrees for emitted projectiles. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float SpreadDegrees = 360.f;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoENiagaraParameter
{
    GENERATED_BODY()
    /** Exposed Niagara user parameter name discovered from the assigned system. */
    UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "AoE")
    FName Name = NAME_None;
    /** Parameter type discovered from the Niagara system. Unsupported types retain the asset default. */
    UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEParameterType Type = EAoEParameterType::Float;
    /** Keep the Niagara default, supply an explicit value, use general shape bounds, or bind a compatible value from the resolved runtime fragments. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEParameterSource Source = EAoEParameterSource::AssetDefault;
    /** Shape quantity supplied to the Niagara parameter. Scalar values are in centimeters; extents and epicenter require vector parameters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::ShapeBinding && (Type == EAoEParameterType::Float || Type == EAoEParameterType::Integer || (Type == EAoEParameterType::Vector || Type == EAoEParameterType::Position))", EditConditionHides))
    EAoEShapeBinding Binding = EAoEShapeBinding::Radius;
    /** Typed value from the runtime fragment copy. Shape dimensions are local centimeters: shape placement supplies world scale exactly once. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="Source == EAoEParameterSource::FragmentBinding", EditConditionHides))
    EAoEFragmentBinding FragmentBinding = EAoEFragmentBinding::ShapeOuterRadius;
    /** Explicit integer array. Fragment binding instead supplies the actual selected subdivision indices. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="Source == EAoEParameterSource::Override && Type == EAoEParameterType::IntegerArray", EditConditionHides))
    TArray<int32> IntegerArrayValue;

    /** Float override passed to this exposed Niagara parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::Override && Type == EAoEParameterType::Float", EditConditionHides))
    float FloatValue = 0.f;
    /** Integer override passed to this exposed Niagara parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::Override && Type == EAoEParameterType::Integer", EditConditionHides))
    int32 IntegerValue = 0;
    /** Boolean override passed to this exposed Niagara parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::Override && Type == EAoEParameterType::Boolean", EditConditionHides))
    bool BoolValue = false;
    /** Vector override passed to this exposed Niagara parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::Override && (Type == EAoEParameterType::Vector || Type == EAoEParameterType::Position)", EditConditionHides))
    FVector VectorValue = FVector::ZeroVector;
    /** Linear color override passed to this exposed Niagara parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Source == EAoEParameterSource::Override && Type == EAoEParameterType::Color", EditConditionHides))
    FLinearColor ColorValue = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEMediaEntry
{
    GENERATED_BODY()
    /** Presentation asset type. Only settings used by this type are shown. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Visualization Type"))
    EAoEMediaKind Kind = EAoEMediaKind::Niagara;
    /** Soft reference loaded asynchronously. Assign a Niagara system, mesh, sound, decal material, or force feedback asset matching Visualization Type. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind != EAoEMediaKind::Actor && Kind != EAoEMediaKind::CameraShake", EditConditionHides))
    TSoftObjectPtr<UObject> Asset;
    /** Blueprint or native presentation actor class loaded asynchronously and spawned at the presentation transform. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEMediaKind::Actor", EditConditionHides))
    TSoftClassPtr<AActor> ActorClass;
    /** Camera shake class loaded asynchronously and submitted to priority/limit feedback mixing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEMediaKind::CameraShake", EditConditionHides))
    TSoftClassPtr<UCameraShakeBase> ShakeClass;
    /** Local offset, rotation and scale relative to the AoE transform. Shape dimensions are in centimeters; query shapes require uniform positive scale. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FTransform LocalTransform = FTransform::Identity;
    /** Trace vertically onto blocking ground for this presentation only. Gameplay transforms and Niagara gameplay-position bindings remain unchanged. A miss preserves the unprojected position. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="Kind != EAoEMediaKind::CameraShake && Kind != EAoEMediaKind::ForceFeedback", EditConditionHides))
    bool bProjectPresentationOntoGround = false;
    /** Start the ground trace this many world centimeters above the composed presentation position. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="bProjectPresentationOntoGround && Kind != EAoEMediaKind::CameraShake && Kind != EAoEMediaKind::ForceFeedback", EditConditionHides, ClampMin="0"))
    float GroundTraceUpDistance = 100.f;
    /** End the ground trace this many world centimeters below the composed presentation position. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="bProjectPresentationOntoGround && Kind != EAoEMediaKind::CameraShake && Kind != EAoEMediaKind::ForceFeedback", EditConditionHides, ClampMin="0"))
    float GroundTraceDownDistance = 2000.f;
    /** Only surfaces blocking this channel receive projection. Owner, instigator and this AoE's presentation actors are ignored. Use an environment-only channel to exclude other characters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="bProjectPresentationOntoGround && Kind != EAoEMediaKind::CameraShake && Kind != EAoEMediaKind::ForceFeedback", EditConditionHides))
    TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_Visibility;
    /** World-centimeter offset along the hit surface normal. Rotation and scale stay authored; this does not align the visual to slopes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="bProjectPresentationOntoGround && Kind != EAoEMediaKind::CameraShake && Kind != EAoEMediaKind::ForceFeedback", EditConditionHides))
    float GroundSurfaceOffset = 1.f;
    /** Exposed Niagara user parameters discovered when the system asset is assigned. Choose defaults, explicit overrides, general shape bounds or typed runtime fragment bindings per parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEMediaKind::Niagara", EditConditionHides))
    TArray<FAoENiagaraParameter> UserParameters;
    /** Origin preserves legacy placement. Selected Shape uses its local transform; Active Sectors repeats this system at each selected wedge's center heading. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="Kind == EAoEMediaKind::Niagara", EditConditionHides))
    EAoENiagaraPlacement NiagaraPlacement = EAoENiagaraPlacement::AoEOrigin;
    /** Apply the current AoE/motion and selected-shape scale to bound radius, diameter, inner radius, height and extents. The Niagara component retains only the entry's presentation scale, avoiding double scaling. Enable Lingering on the purpose group and read the user parameter in Particle Update to animate existing particles. Disabled preserves local fragment dimensions and component scaling. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(DisplayName="Scale Shape Parameters", EditCondition="Kind == EAoEMediaKind::Niagara", EditConditionHides))
    bool bScaleNiagaraShapeParameters = false;
    /** Zero-based entry in the shape fragment, used by shape bindings and shape/sector placement. Invalid indices fail definition validation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(EditCondition="Kind == EAoEMediaKind::Niagara", EditConditionHides, ClampMin="0"))
    int32 ShapeIndex = 0;
    /** Internal identity for a repeated wedge. Designers select placement, not this runtime index. */
    UPROPERTY(Transient)
    int32 RuntimeSectorIndex = INDEX_NONE;

    /** Map general AoE bounds to mesh/actor scale, decal size or audio attenuation. Niagara uses explicit user parameter bindings instead. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind == EAoEMediaKind::StaticMesh || Kind == EAoEMediaKind::SkeletalMesh || Kind == EAoEMediaKind::Actor || Kind == EAoEMediaKind::Audio || Kind == EAoEMediaKind::Decal", EditConditionHides))
    bool bBindBounds = false;
    /** Presentation lifetime in seconds for one-shot actors, decals and feedback. Lingering scene presentation is cleaned up by the AoE lifecycle. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Kind != EAoEMediaKind::Niagara && Kind != EAoEMediaKind::Audio", EditConditionHides))
    float Lifetime = 2.f;
    /** Audio volume multiplier, or camera/controller feedback intensity before distance falloff and mixing limits. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) || Kind == EAoEMediaKind::Audio", EditConditionHides))
    float Intensity = 1.f;
    /** Higher values win arbitration against overlapping entries of lower priority. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback)", EditConditionHides))
    int32 Priority = 0;
    /** Distance in centimeters at or below which strength is 1. Must be less than Outer Distance. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    float InnerDistance = 0.f;
    /** Distance in centimeters at or beyond which strength is 0. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    float OuterDistance = 1000.f;
    /** Measure player distance in 3D instead of the default XY plane for feedback only. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    bool bDistance3D = false;
    /** Scale camera/controller feedback by distance from the player character to the epicenter. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback)", EditConditionHides))
    bool bDistanceFalloff=false;
    /** Built-in distance interpolation when Feedback Curve has no keys. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    TEnumAsByte<EEasingFunc::Type> FeedbackEasing=EEasingFunc::Linear;
    /** Exponent for the Ease In/Out feedback functions. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    float FeedbackExponent=2;
    /** Optional normalized-distance-to-strength curve. When it has keys it overrides Feedback Easing; near input is 0 and far input is 1. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "(Kind == EAoEMediaKind::CameraShake || Kind == EAoEMediaKind::ForceFeedback) && bDistanceFalloff", EditConditionHides))
    FRuntimeFloatCurve FeedbackCurve;
};

/** Bit values intentionally match the corresponding EAoETrigger ordinal. */
UENUM(BlueprintType, meta=(Bitflags, UseEnumValuesAsMaskValuesInEditor="true"))
enum class EAoEPresentationPurpose : uint8
{
    None = 0 UMETA(Hidden),
    Telegraph = 1 UMETA(DisplayName="Telegraph Started"),
    Activation = 2,
    Pulse = 4,
    Ended = 8 UMETA(DisplayName="End / Destruction"),
    OwnershipChanged = 16,
    Enter = 32,
    Exit = 64
};

UENUM(BlueprintType)
enum class EAoEPresentationFinishPolicy : uint8
{
    DestroyImmediately UMETA(DisplayName="Destroy Immediately", ToolTip="Remove spawned effects when their phase or AoE ends."),
    FinishNaturally UMETA(DisplayName="Finish Naturally", ToolTip="Release effects at their last transform. One-shots finish; looping Niagara deactivates gracefully.")
};

/** One independently configured set of presentation layers, reusable across several event purposes. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEPresentationPurposeGroup
{
    GENERATED_BODY()
    /** Select every event that should play these entries. Activation/Ended suppress a coincident Pulse only within this group. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation", meta=(Bitmask, BitmaskEnum="/Script/GASCourse.EAoEPresentationPurpose", DisplayName="Playback Purposes"))
    int32 Purposes = int32(EAoEPresentationPurpose::Activation);
    /** Keep this group's scene presentation following the AoE. Late loads may join the current phase. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
    bool bLingering = false;
    /** Cleanup of this group's already-spawned effects at phase changes, AoE termination or fragment replacement. Silent destruction always cleans up immediately. One-shot Niagara/audio finish; looping Niagara deactivates gracefully, looping audio fades out. Actors/meshes/decals use their remaining Lifetime, or Lifetime from release for lingering entries. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
    EAoEPresentationFinishPolicy FinishPolicy = EAoEPresentationFinishPolicy::DestroyImmediately;

    /** Enable this group's Ended playback, which finishes independently. This is separate from Finish Policy for effects already playing when the AoE ends. Silent termination plays nothing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation", meta=(DisplayName="Play Ending Effects", EditCondition="(Purposes & 8) != 0", EditConditionHides))
    bool bAllowEndEffectsToFinish = true;
    /** Play all entries or one random alternative each time a selected purpose occurs. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
    EAoEPlayback Playback = EAoEPlayback::All;
    /** Asset layers/alternatives for this group. Asset type, parameters and async loading behave as before. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
    TArray<FAoEMediaEntry> Entries;
    bool Matches(EAoETrigger Trigger) const { return (Purposes & (1 << uint8(Trigger))) != 0; }
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEPresentationFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Independent purpose groups. Reuse a group's settings by selecting multiple Playback Purposes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AoE", meta=(TitleProperty="Purposes", DisplayName="Purpose Groups"))
    TArray<FAoEPresentationPurposeGroup> PurposeGroups;

    // Serialized compatibility fields: old definitions are migrated into a single purpose group.
    // Keep the field names/types so existing assets and native callers can still be read.
    UPROPERTY()
    TArray<EAoETrigger> Events = {EAoETrigger::Activation};
    UPROPERTY()
    bool bLingering = false;
    UPROPERTY()
    bool bAllowEndEffectsToFinish = true;
    UPROPERTY()
    EAoEPlayback Playback = EAoEPlayback::All;
    UPROPERTY()
    TArray<FAoEMediaEntry> Entries;
    UPROPERTY()
    bool bPurposeGroupsMigrated = false;

    void NormalizePurposeGroups()
    {
        if (bPurposeGroupsMigrated) return;
        if (PurposeGroups.IsEmpty())
        {
            FAoEPresentationPurposeGroup Group;
            Group.Purposes = 0;
            for (EAoETrigger Trigger : Events) Group.Purposes |= 1 << uint8(Trigger);
            Group.bLingering = bLingering;
            Group.bAllowEndEffectsToFinish = bAllowEndEffectsToFinish;
            Group.Playback = Playback;
            Group.Entries = MoveTemp(Entries);
            PurposeGroups.Add(MoveTemp(Group));
        }
        // New grouped data takes precedence; never retain stale legacy soft references.
        Entries.Reset();
        Events.Reset();
        bPurposeGroupsMigrated = true;
    }
    void PostSerialize(const FArchive &Archive)
    {
        if (Archive.IsLoading() && Archive.IsPersistent()) NormalizePurposeGroups();
    }
    TArray<TArray<FAoEMediaEntry> *> GetMediaArrays()
    {
        TArray<TArray<FAoEMediaEntry> *> Arrays;
        if (!bPurposeGroupsMigrated && PurposeGroups.IsEmpty()) Arrays.Add(&Entries);
        else for (auto &Group : PurposeGroups) Arrays.Add(&Group.Entries);
        return Arrays;
    }
    TArray<const TArray<FAoEMediaEntry> *> GetMediaArrays() const
    {
        TArray<const TArray<FAoEMediaEntry> *> Arrays;
        if (!bPurposeGroupsMigrated && PurposeGroups.IsEmpty()) Arrays.Add(&Entries);
        else for (const auto &Group : PurposeGroups) Arrays.Add(&Group.Entries);
        return Arrays;
    }
};
template<> struct TStructOpsTypeTraits<FAoEPresentationFragment> : TStructOpsTypeTraitsBase2<FAoEPresentationFragment>
{
    enum { WithPostSerialize = true };
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEEventsFragment : public FAoEFragment
{
    GENERATED_BODY()
    FAoEEventsFragment();
    /** Gameplay event sent for this stage. Defaults to the native Event.Gameplay.AreaOfEffect hierarchy; clear to suppress this GAS event. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag ActivationTag;
    /** Gameplay event sent for this stage. Defaults to the native Event.Gameplay.AreaOfEffect hierarchy; clear to suppress this GAS event. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag PulseTag;
    /** Gameplay event sent for this stage. Defaults to the native Event.Gameplay.AreaOfEffect hierarchy; clear to suppress this GAS event. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag EndedTag;
    /** Gameplay event sent for this stage. Defaults to the native Event.Gameplay.AreaOfEffect hierarchy; clear to suppress this GAS event. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag SelectedTargetTag;
    /** Instigator summary tag for Telegraph. Clear to suppress this GAS notification. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag TelegraphTag;
    /** Instigator summary tag for OwnershipChanged. Clear to suppress this GAS notification. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag OwnershipChangedTag;
    /** Instigator summary tag for Enter. Clear to suppress this GAS notification. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag EnterTag;
    /** Instigator summary tag for Exit. Clear to suppress this GAS notification. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (Categories = "Event.Gameplay.AreaOfEffect"))
    FGameplayTag ExitTag;
    /** Send an additional selected-target GAS event to each final recipient. Suppressed targets receive none; the instigator summary event still fires. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bNotifyTargets = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEFragmentEntry
{
    GENERATED_BODY()
    /** Internal stable key matching inherited and runtime overrides. Generated automatically; designers choose a fragment type rather than editing this key. */
    UPROPERTY(BlueprintReadWrite, Category = "AoE")
    FName Id = NAME_None;
    /** Internal patch operation. Replace adds or overrides this entry; Remove suppresses an inherited entry. Use the asset editor Override, Remove and Revert buttons. */
    UPROPERTY(BlueprintReadWrite, Category = "AoE")
    EAoEEditOperation Operation = EAoEEditOperation::Replace;
    /** Instanced native fragment data. Choose a fragment type, then edit its parameters. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (BaseStruct = "/Script/GASCourse.AoEFragment"))
    FInstancedStruct Data;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESpawnRequest
{
    GENERATED_BODY()
    /** AoE or projectile definition to spawn. Soft references prepare asynchronously where supported. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<UGASC_AoEDefinition> Definition = nullptr;
    /** World-space spawn or captured event transform. Scale must remain positive and uniform for query geometry. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FTransform Transform = FTransform::Identity;
    /** Lifetime owner. Destroying it ends the AoE using the configured owner-destruction rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> Owner = nullptr;
    /** Gameplay attribution and team context used for target rules, outgoing effects and event callbacks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> Instigator = nullptr;
    /** Explicit scalable-float evaluation level captured at spawn. Supply card, weapon or character level as appropriate. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float EvaluationLevel = 1.f;
    /** Fragment copies or new entries applied over the resolved definition for this spawn. Copies retain internal keys for exact overrides. Default empty entries (no ID or data, Replace operation) are ignored for conditional Blueprint overrides. A constructed typed fragment still overrides even when its parameters are defaults. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoEFragmentEntry> Overrides;
    /** Optional movement target supplied by the caller. Otherwise seeking/acquire-direction runs its target preset at gameplay activation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> ExplicitTarget = nullptr;
    /** Scene component used as the attachment anchor when Follow is enabled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<USceneComponent> Anchor = nullptr;
    /** Bone or socket on the anchor; None uses the component transform. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FName Socket = NAME_None;
    /** Follow the anchor until detached/frozen. When disabled, the supplied transform is a world-space sample. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bFollow = false;
    /** Watch the instigator weapon anchor for swaps while following. Losing it silently ends the attached AoE. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bWeaponAttachment = false;
    /** Initial externally sustained state, used by the sustain fragment. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bSustained = false;
    /** Optional ability controlling the sustain lifetime. Ending that ability ends its sustain. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<UGameplayAbility> SustainAbility = nullptr;
    /** Runtime sibling group identity for shared cooldown and group control. Usually assigned by group spawning. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGuid GroupId;
    /** Internal fixed group center supplied by group spawning, retained independently of the group lifetime. */
    UPROPERTY(BlueprintReadOnly, Transient, Category="AoE")
    FVector GroupMovementCenter = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Transient, Category="AoE")
    bool bHasGroupMovementCenter = false;

    /** Runtime child-spawn depth used to bound recursive AoE creation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Generation = 0;
    /** Runtime ancestry identity used to track related child spawns. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGuid Ancestry;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoETargetRecord
{
    GENERATED_BODY()
    /** Actor represented by this selection or diagnostic record. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> Target = nullptr;
    /** Acquired mesh collision hit passed to the resource pipeline. Hit Source identifies overlap versus refined contact data. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FHitResult Hit;
    /** How Hit was obtained; overlap records do not claim a blocking surface contact. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEHitSource HitSource = EAoEHitSource::None;
    /** First rejection reason for a failed acquisition candidate. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FString Reason;
    /** Center of the designated gameplay collision bounds used for distance and visibility evaluation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FVector TargetCenter = FVector::ZeroVector;
    /** Per-payload diagnostic notes, including skipped or unavailable resource submissions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FString PayloadNotes;
    /** Whether this record passed final selection, including sibling protection and the target cap. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bSelected = false;
    /** Damage was submitted to the existing resource pipeline; does not guarantee nonzero damage after mitigation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bDamageSubmitted = false;
    /** Healing was submitted to the existing resource pipeline; does not guarantee a positive health change. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bHealingSubmitted = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEContext
{
    GENERATED_BODY()
    /** Runtime identity for this AoE. Copy context/snapshots when information must survive the short ended-instance retention window. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEHandle Handle;
    /** Lifecycle stage represented by this callback. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoETrigger Trigger = EAoETrigger::Activation;
    /** Whether target data was queried, resolved, cancelled or represents occupancy membership. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoETargetStatus TargetStatus = EAoETargetStatus::NotQueried;
    /** World-space spawn or captured event transform. Scale must remain positive and uniform for query geometry. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FTransform Transform = FTransform::Identity;
    /** Lifetime owner. Destroying it ends the AoE using the configured owner-destruction rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> Owner = nullptr;
    /** Gameplay attribution and team context used for target rules, outgoing effects and event callbacks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> Instigator = nullptr;
    /** Owner before the latest ownership transfer; available on ownership-change notifications. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> PreviousOwner = nullptr;
    /** Reason for the ending path. End payloads depend on the lifetime fragment reason allowlist. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEEndReason EndReason = EAoEEndReason::Expired;
    /** Final selected recipients. Targets suppressed by sibling priority or cooldown are excluded. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoETargetRecord> Targets;
    /** Occupancy enter/exit members; separate from final selected payload recipients. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoETargetRecord> MembershipTargets;
    /** World time in seconds when this context was captured. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    double Time = 0.0;
    /** Whether this ending finishes the instance permanently; reusable armed fields can end a cycle without terminating. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bTerminal = true;
};

/** Copyable motion inspection data; no references to mutable runtime storage. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEMotionSnapshot
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    bool bStarted = false;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    bool bRunning = false;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    EAoEMotionTrigger Trigger = EAoEMotionTrigger::Activation;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    float Elapsed = 0;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    float Duration = 0;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    float NormalizedTime = 0;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FTransform Baseline = FTransform::Identity;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESnapshot
{
    GENERATED_BODY()
    /** Gameplay motion clocks and baselines, retained after completion for inspection. */
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FAoEMotionSnapshot TranslationMotion;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FAoEMotionSnapshot ScalingMotion;
    /** Independent finishing-presentation clocks; never affect the gameplay Transform. */
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FAoEMotionSnapshot EndingTranslationMotion;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FAoEMotionSnapshot EndingScalingMotion;
    UPROPERTY(BlueprintReadOnly, Category="Motion")
    FTransform EndingPresentationTransform = FTransform::Identity;

    /** Runtime identity for this AoE. Copy context/snapshots when information must survive the short ended-instance retention window. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEHandle Handle;
    /** Current runtime lifecycle state. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEState State = EAoEState::Preparing;
    /** Captured request or shared spawn settings used for group members. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoESpawnRequest Spawn;
    /** World-space spawn or captured event transform. Scale must remain positive and uniform for query geometry. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FTransform Transform = FTransform::Identity;
    /** Resolved fragment data captured for this snapshot. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoEFragmentEntry> Fragments;
    /** Most recent event context and final selected recipients. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEContext Context;
    /** Rejected acquisition candidates and their recorded reasons. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<FAoETargetRecord> Diagnostics;
    /** Elapsed active gameplay lifetime in seconds, excluding paused time. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Age = 0.f;
    /** Measured CPU time for the instance update in milliseconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float CPUTimeMs = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TMap<FString, float> CapturedAmounts;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TMap<FString, float> AccountedAmounts;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    float NextPulse = 0;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    int32 SeekAttempts = 0;
    /** Runtime fragment revision used to identify accepted edits. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    int32 Revision = 0;
    /** Freeze gameplay lifetime and pulses; presentation may continue playing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bPaused = false;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEGroupRequest
{
    GENERATED_BODY()
    /** Captured request or shared spawn settings used for group members. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoESpawnRequest Spawn;
    /** Optional per-member definition sequence. Empty uses the shared spawn definition. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<TObjectPtr<UGASC_AoEDefinition>> Definitions;
    /** Layout used to place group members around the supplied spawn transform. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    EAoEPattern Pattern = EAoEPattern::Circle;
    /** Explicit world transforms, one per requested member. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Explicit", EditConditionHides))
    TArray<FTransform> Transforms;
    /** Number of members or projectiles to spawn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern != EAoEPattern::Explicit", EditConditionHides))
    int32 Count = 5;
    /** Outer radius in centimeters. For a sphere this applies on all three axes; sectors and rings combine this XY radius with Height. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Circle || Pattern == EAoEPattern::Arc || Pattern == EAoEPattern::Scatter", EditConditionHides))
    float Radius = 400.f;
    /** Distance in centimeters between adjacent line or grid members. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Line || Pattern == EAoEPattern::Grid", EditConditionHides))
    float Spacing = 150.f;
    /** Total angular coverage in degrees for arc placement. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Arc", EditConditionHides))
    float ArcDegrees = 180.f;
    /** Seconds between consecutive member spawns. Pending members remain cancellable. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Delay = 0.f;
    /** Optional per-member spawn offsets in seconds, overriding the regular delay. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<float> TimeOffsets;
    /** Deterministic seed used for random scatter placement. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Scatter", EditConditionHides))
    int32 Seed = 1;
    /** Cancel pending and active group members if any member fails to spawn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bCancelOnFailure = false;
    /** Spline component used to sample group placement positions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Spline", EditConditionHides))
    TObjectPtr<USplineComponent> Spline = nullptr;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAoEEvent, const FAoEContext &, Context);
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FAoEBeforeSpawn, int32, Index, UPARAM(ref) FTransform &, Transform,
                                     UPARAM(ref) bool &, bReject);

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEGroupSnapshot
{
    GENERATED_BODY()
    /** Internal stable key matching inherited and runtime overrides. Generated automatically; designers choose a fragment type rather than editing this key. */
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FGuid Id;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TArray<FAoEHandle> Members;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TArray<FString> Outcomes;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TArray<FTransform> Positions;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    bool bSpawningComplete = false;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    bool bEnded = false;
};
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAoEGroupEvent, const FAoEGroupSnapshot &, Snapshot);

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEChildSpawnFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** AoE or projectile definition to spawn. Soft references prepare asynchronously where supported. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TSoftObjectPtr<UGASC_AoEDefinition> Definition;
    /** Lifecycle stages that execute this fragment. Multiple stages may be enabled; each stage uses its own selected targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Pulse};
    /** Layout used to place group members around the supplied spawn transform. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (ValidEnumValues="Line,Circle,Arc,Grid,Scatter"))
    EAoEPattern Pattern = EAoEPattern::Circle;
    /** Number of members or projectiles to spawn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern != EAoEPattern::Explicit", EditConditionHides))
    int32 Count = 5;
    /** Outer radius in centimeters. For a sphere this applies on all three axes; sectors and rings combine this XY radius with Height. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Circle || Pattern == EAoEPattern::Arc || Pattern == EAoEPattern::Scatter", EditConditionHides))
    float Radius = 400;
    /** Distance in centimeters between adjacent line or grid members. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Line || Pattern == EAoEPattern::Grid", EditConditionHides))
    float Spacing = 150;
    /** Seconds between consecutive member spawns. Pending members remain cancellable. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float Delay = 0;
    /** Total angular coverage in degrees for arc placement. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "Pattern == EAoEPattern::Arc", EditConditionHides))
    float ArcDegrees = 180;
    /** Cancel spawned child members when their parent AoE ends. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bCancelWithParent = false;
};

USTRUCT()
struct FAoEFeedbackPlayback
{
    GENERATED_BODY()
    UPROPERTY()
    FAoEMediaEntry Entry;
    FGuid Source;
    UPROPERTY()
    TObjectPtr<UCameraShakeBase> Shake;
    UPROPERTY()
    TObjectPtr<UForceFeedbackEffect> Feedback;
    FVector Epicenter = FVector::ZeroVector;
    double Expires = 0;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEImpactCueFragment : public FAoEFragment
{
    GENERATED_BODY()
    /** Impact-only Gameplay Cue tags executed on selected targets. Persistent status visualization belongs to its Gameplay Effect. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FGameplayTagContainer Cues;
    /** Lifecycle stages that execute this fragment. Multiple stages may be enabled; each stage uses its own selected targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TArray<EAoETrigger> Events = {EAoETrigger::Activation, EAoETrigger::Pulse};
    /** Play impact cues only for targets for which damage or healing was submitted to the resource pipeline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bRequireResourceSubmission = true;
};
