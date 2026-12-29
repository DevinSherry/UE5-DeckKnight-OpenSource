#pragma once
#include "Commandlets/Commandlet.h"
#include "GASC_RepairLogWarningsCommandlet.generated.h"

/** Targeted repair of the authored asset warnings captured in the 2026-09-20 PIE log. */
UCLASS()
class UGASC_RepairLogWarningsCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    UGASC_RepairLogWarningsCommandlet();
    virtual int32 Main(const FString& Params) override;
};
