#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "Subsystems/WorldSubsystem.h"
#include "GASC_TimeDilation_Subsystem.generated.h"

class UCurveFloat;
class USkeletalMeshComponent;

UENUM(BlueprintType)
enum class EGASC_TimeDilation_Type : uint8
{
    Global,
    Local,
    Animation
};

UENUM(BlueprintType)
enum class EGASC_TimeDilation_Priority : uint8
{
    Low,
    Normal,
    High,
    Critical
};

UENUM(BlueprintType)
enum class EGASC_TimeDilation_EndReason : uint8
{
    Completed,
    Cancelled,
    TargetsLost
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGASC_TimeDilationEnded, FGuid, Handle, EGASC_TimeDilation_EndReason, Reason);

enum class EGASC_TimeDilation_Profile : uint8 { Constant, Blend, Curve };

/** Internal request storage. Curves are retained; targets are weak and never kept alive by effects. */
USTRUCT()
struct FGASC_TimeDilation_Request
{
    GENERATED_BODY()

#if !UE_BUILD_SHIPPING
    FString DebugSource;
    FString DebugCallstack;
#endif
    FGuid Handle;
    EGASC_TimeDilation_Type Type = EGASC_TimeDilation_Type::Global;
    EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal;
    EGASC_TimeDilation_Profile Profile = EGASC_TimeDilation_Profile::Constant;
    EAlphaBlendOption BlendOption = EAlphaBlendOption::Linear;
    double StartTime = 0.0;
    float Duration = 1.0f;
    float MinValue = 1.0f;
    float MaxValue = 1.0f;
    float CurveStart = 0.0f;
    float CurveEnd = 1.0f;
    bool bReverse = false;
    TArray<TWeakObjectPtr<AActor>> Actors;
    TArray<TWeakObjectPtr<USkeletalMeshComponent>> Meshes;

    UPROPERTY(Transient)
    TObjectPtr<UCurveFloat> Curve = nullptr;

    float Evaluate(double Now) const;
};

#if !UE_BUILD_SHIPPING
/** Copied, read-only debug data; one row per request/target so partial suppression is visible. */
struct FGASC_TimeDilation_DebugEntry
{
    FGuid Handle;
    EGASC_TimeDilation_Type Type;
    FString TargetName, TargetPath, Source, Callstack, Profile, Priority;
    float Elapsed = 0.0f, Duration = 0.0f, Evaluated = 1.0f, Applied = 1.0f;
    bool bWinning = false;
    TArray<float> Samples;
};
#endif

/** Single-player, world-scoped request arbitration. Larger priority wins; newest wins ties. */
UCLASS()
class GASCOURSE_API UGASC_TimeDilation_Subsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Tick(float DeltaTime) override;
    virtual void Deinitialize() override;
    virtual TStatId GetStatId() const override;
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

    /** Duration must be positive, or -1 for an indefinite constant effect. Global ignores Actors. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation", meta=(AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel"))
    FGuid RequestConstantDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        float Scale = 1.0f, float Duration = 1.0f, EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal, FName SourceLabel = NAME_None);

    /** Finite Min -> Max transition; Reverse uses Max -> Min. Custom must use RequestCurveDilation. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation", meta=(AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel"))
    FGuid RequestBlendDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        float Duration = 1.0f, float MinValue = 0.0f, float MaxValue = 1.0f,
        EAlphaBlendOption BlendOption = EAlphaBlendOption::Linear, bool bReverse = false,
        EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal, FName SourceLabel = NAME_None);

    /** Y is scale directly. OverrideDuration=0 uses the key time range; positive values stretch it. No min/max pins. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation", meta=(AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel"))
    FGuid RequestCurveDilation(EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        UCurveFloat* Curve, float OverrideDuration = 0.0f,
        EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal, FName SourceLabel = NAME_None);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation")
    bool CancelDilation(FGuid Handle);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation")
    void CancelAllDilations();

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation")
    void CancelDilationsOfType(EGASC_TimeDilation_Type Type);

    /** True while registered, including when suppressed by a higher priority. */
    UFUNCTION(BlueprintPure, Category="GASCourse|Time Dilation")
    bool IsDilationActive(FGuid Handle) const;

    /** Broadcast after state and affected properties have been updated. Invalid submissions emit no event. */
    UPROPERTY(BlueprintAssignable, Category="GASCourse|Time Dilation")
    FGASC_TimeDilationEnded OnDilationEnded;

#if !UE_BUILD_SHIPPING
    void GetDebugEntries(EGASC_TimeDilation_Type Type, TArray<FGASC_TimeDilation_DebugEntry>& OutEntries) const;
#endif

private:
    UPROPERTY(Transient)
    TArray<FGASC_TimeDilation_Request> Requests;

    TMap<TWeakObjectPtr<AActor>, float> ActorBaselines;
    TMap<TWeakObjectPtr<USkeletalMeshComponent>, float> MeshBaselines;
    TOptional<float> GlobalBaseline;
    bool bShuttingDown = false;

    FGuid Submit(FGASC_TimeDilation_Request Request, const TArray<AActor*>& Actors, FName SourceLabel);
    void ApplyWinners();
    void CancelMatching(TOptional<EGASC_TimeDilation_Type> Type);
};
