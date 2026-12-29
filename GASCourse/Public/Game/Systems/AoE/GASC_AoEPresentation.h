#pragma once
#include "UObject/Interface.h"
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "GASC_AoEPresentation.generated.h"
UINTERFACE(BlueprintType)
class GASCOURSE_API UGASC_AoEPresentation : public UInterface
{
    GENERATED_BODY()
};
class GASCOURSE_API IGASC_AoEPresentation
{
    GENERATED_BODY()
  public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "AoE")
    void ConfigureAoEPresentation(const FAoESnapshot &Snapshot, bool bPreviewOnly);
};
