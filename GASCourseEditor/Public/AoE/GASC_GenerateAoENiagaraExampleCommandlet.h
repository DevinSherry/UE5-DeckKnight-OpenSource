#pragma once
#include "Commandlets/Commandlet.h"
#include "GASC_GenerateAoENiagaraExampleCommandlet.generated.h"
UCLASS()
class UGASC_GenerateAoENiagaraExampleCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    UGASC_GenerateAoENiagaraExampleCommandlet();
    int32 Main(const FString &Params) override;
};
