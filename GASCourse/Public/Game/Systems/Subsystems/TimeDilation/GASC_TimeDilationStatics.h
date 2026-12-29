#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilation_Subsystem.h"
#include "GASC_TimeDilationStatics.generated.h"

/** World-context variants of the subsystem API. Blueprint callers supply their world automatically. */
UCLASS()
class GASCOURSE_API UGASC_TimeDilationStatics : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /** Returns the current world's subsystem, including access to OnDilationEnded. Null without a supported world. */
    UFUNCTION(BlueprintPure, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject"))
    static UGASC_TimeDilation_Subsystem* GetTimeDilationSubsystem(const UObject* WorldContextObject);

    /** Duration > 0, or -1 for indefinite. Global ignores Actors. Invalid context returns an invalid GUID. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel", DisplayName="Request Constant Dilation"))
    static FGuid RequestConstantDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        float Scale = 1.0f, float Duration = 1.0f, EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal,
        FName SourceLabel = NAME_None);

    /** Finite Min -> Max transition; Reverse uses Max -> Min. Custom uses Request Curve Dilation instead. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel", DisplayName="Request Blend Dilation"))
    static FGuid RequestBlendDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        float Duration = 1.0f, float MinValue = 0.0f, float MaxValue = 1.0f,
        EAlphaBlendOption BlendOption = EAlphaBlendOption::Linear, bool bReverse = false,
        EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal, FName SourceLabel = NAME_None);

    /** Curve Y is scale directly. OverrideDuration=0 uses the key time range; >0 stretches the whole curve. No min/max pins. */
    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", AutoCreateRefTerm="Actors", AdvancedDisplay="SourceLabel", DisplayName="Request Curve Dilation"))
    static FGuid RequestCurveDilation(UObject* WorldContextObject, EGASC_TimeDilation_Type Type, const TArray<AActor*>& Actors,
        UCurveFloat* Curve, float OverrideDuration = 0.0f,
        EGASC_TimeDilation_Priority Priority = EGASC_TimeDilation_Priority::Normal, FName SourceLabel = NAME_None);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", DisplayName="Cancel Dilation"))
    static bool CancelDilation(const UObject* WorldContextObject, FGuid Handle);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", DisplayName="Cancel All Dilations"))
    static void CancelAllDilations(const UObject* WorldContextObject);

    UFUNCTION(BlueprintCallable, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", DisplayName="Cancel Dilations Of Type"))
    static void CancelDilationsOfType(const UObject* WorldContextObject, EGASC_TimeDilation_Type Type);

    /** Includes suppressed requests. False for an invalid context or unknown handle. */
    UFUNCTION(BlueprintPure, Category="GASCourse|Time Dilation|Statics", meta=(WorldContext="WorldContextObject", DisplayName="Is Dilation Active"))
    static bool IsDilationActive(const UObject* WorldContextObject, FGuid Handle);
};
