#include "Game/Systems/Debugging/GASC_StateTreeDebugLibrary.h"
#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"

void UGASC_StateTreeDebugLibrary::RecordDelegateBroadcast(UObject* Source, FName DelegateName, const FString& Details)
{
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
    GASC_StateTreeDiagnostic(Source,TEXT("Delegate.Project"),DelegateName.ToString()+TEXT(" | ")+Details);
#endif
}
void UGASC_StateTreeDebugLibrary::RecordTagBroadcast(UObject* Source, FGameplayTag Tag, const FString& Details)
{
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
    GASC_StateTreeDiagnostic(Source,TEXT("Tag.Project"),Tag.ToString()+TEXT(" | ")+Details);
#endif
}
