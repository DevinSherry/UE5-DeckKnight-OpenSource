#pragma once

#include "Engine/DeveloperSettings.h"
#include "GASC_StateTreeDebuggerSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="StateTree Debugger"))
class GASCOURSE_API UGASC_StateTreeDebuggerSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Game"); }

    /** Maximum retained execution and character pose history. Memory limits may retain less. */
    UPROPERTY(Config, EditAnywhere, Category="Recording", meta=(ClampMin="1.0", Units="s"))
    float HistoryLengthSeconds = 120.f;

    /** Decimal places used to display floating-point values; recordings retain full precision. */
    UPROPERTY(Config, EditAnywhere, Category="Inspector", meta=(ClampMin="0", ClampMax="8"))
    int32 FloatDecimalPlaces = 2;
};
