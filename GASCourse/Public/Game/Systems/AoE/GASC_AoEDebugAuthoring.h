#pragma once
#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"
class UGASC_AoEDefinition;
class UScriptStruct;
struct FAoEFragmentEntry;
namespace GASC_AoEDebugAuthoring
{
/** Collect every directly authored soft reference, including nested instanced structs and containers. */
GASCOURSE_API TArray<FSoftObjectPath> CollectSoftReferences(const TArray<FAoEFragmentEntry> &Fragments);
/** Confirm all non-null authored soft references loaded and match their reflected property type. */
GASCOURSE_API bool ValidateLoadedSoftReferences(const TArray<FAoEFragmentEntry> &Fragments, FString &Error);
/** Creates a standalone transient copy of resolved fragment data, with no mutable parent link. */
GASCOURSE_API UGASC_AoEDefinition *CopyDefinition(const UGASC_AoEDefinition *Source, FString &Error);
/** Adds native fragment data and generates a stable internal key. Structural duplicates are caught at validation. */
GASCOURSE_API bool AddFragment(UGASC_AoEDefinition *Draft, UScriptStruct *Type, FString &Error);
/** Prompts for a new asset name and folder in editor builds. Never overwrites an existing asset. */
GASCOURSE_API bool PromptSave(const UGASC_AoEDefinition *Draft, FString &Error);
#if WITH_EDITOR
/** Validated standalone asset export shared by the dialog and editor automation. */
GASCOURSE_API bool SaveAsset(const UGASC_AoEDefinition *Draft, const FString &PackageName, FString &Error);
#endif
} // namespace GASC_AoEDebugAuthoring
