#pragma once
#include "Commandlets/Commandlet.h"
#include "GASC_GenerateAoEExamplesCommandlet.generated.h"
UCLASS()
class UGASC_GenerateAoEExamplesCommandlet : public UCommandlet
{
    GENERATED_BODY()
  public:
    UGASC_GenerateAoEExamplesCommandlet();
    virtual int32 Main(const FString &Params) override;
};
