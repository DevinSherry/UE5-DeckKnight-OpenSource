#pragma once
#include "Commandlets/Commandlet.h"
#include "GASC_AuditTimeDilationCommandlet.generated.h"

/** Read-only graph audit of packages listed by the time dilation asset scan. Never saves assets. */
UCLASS()
class UGASC_AuditTimeDilationCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    UGASC_AuditTimeDilationCommandlet();
    virtual int32 Main(const FString& Params) override;
};
