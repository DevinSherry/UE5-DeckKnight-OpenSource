#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "GASC_StateTreeDebugLibrary.generated.h"

/** Optional instrumentation for project-specific broadcasts outside StateTree/GAS/message router. */
UCLASS()
class GASCOURSE_API UGASC_StateTreeDebugLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Debug|StateTree", meta=(DevelopmentOnly))
    static void RecordDelegateBroadcast(UObject* Source, FName DelegateName, const FString& Details);
    UFUNCTION(BlueprintCallable, Category="Debug|StateTree", meta=(DevelopmentOnly))
    static void RecordTagBroadcast(UObject* Source, FGameplayTag Tag, const FString& Details);
};
