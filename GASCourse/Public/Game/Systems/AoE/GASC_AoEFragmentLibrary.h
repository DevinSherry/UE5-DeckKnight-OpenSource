#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEFragmentLibrary.generated.h"

UENUM(BlueprintType)
enum class EAoEFragmentWrite : uint8
{
    Add, Modify, Replace, Remove, AddOrReplace
};

/** One member/entry result. Pending members have an invalid Handle and a valid MemberIndex. */
USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEFragmentAccessResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEHandle Handle;
    UPROPERTY(BlueprintReadOnly, Category="AoE") int32 MemberIndex = INDEX_NONE;
    UPROPERTY(BlueprintReadOnly, Category="AoE") bool bPendingSpawn = false;
    UPROPERTY(BlueprintReadOnly, Category="AoE") bool bSuccess = false;
    UPROPERTY(BlueprintReadOnly, Category="AoE") FName EntryId;
    UPROPERTY(BlueprintReadOnly, Category="AoE") FInstancedStruct Data;
    UPROPERTY(BlueprintReadOnly, Category="AoE") FString Error;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEShapeFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEShapeFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESelectionFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoESelectionFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoELifetimeFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoELifetimeFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEPulseFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEPulseFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoETelegraphFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoETelegraphFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEArmedFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEArmedFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProtectionFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEProtectionFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEDamageFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEDamageFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEHealingFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEHealingFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoECombinedFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoECombinedFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProximityFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEProximityFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEEffectsFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEEffectsFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEAbilitiesFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEAbilitiesFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEOccupancyFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEOccupancyFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoESustainFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoESustainFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEMotionFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEMotionFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEWaveFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEWaveFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProjectileInteractionFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEProjectileInteractionFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEProjectileEmissionFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEProjectileEmissionFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEPresentationFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEPresentationFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEEventsFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEEventsFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEChildSpawnFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEChildSpawnFragment Fragment;
};

USTRUCT(BlueprintType)
struct GASCOURSE_API FAoEImpactCueFragmentResult
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="AoE") FAoEFragmentAccessResult Member;
    UPROPERTY(BlueprintReadWrite, Category="AoE") FAoEImpactCueFragment Fragment;
};

/** Reads return copies. Write nodes validate and commit through ApplyEdits; definition assets are never changed. */
UCLASS()
class GASCOURSE_API UGASC_AoEFragmentLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Read the latest accepted candidate (including queued edits). Exact type match; repeated types require EntryId. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments", meta=(WorldContext="WorldContextObject"))
    static bool GetFragmentByType(const UObject* WorldContextObject, FAoEHandle Handle, UScriptStruct* FragmentType, FInstancedStruct& Data, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Explicit edit operation. Modify requires the same type; Replace with an EntryId can change type. Success means accepted, possibly awaiting async loading/event completion. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments", meta=(WorldContext="WorldContextObject"))
    static bool WriteFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FInstancedStruct& Data, EAoEFragmentWrite Operation, FString& Error, FName EntryId = NAME_None);
    /** Remove an exact fragment type, optionally disambiguated by the ID returned from a read. Required fragments cannot be removed if validation would fail. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments", meta=(WorldContext="WorldContextObject"))
    static bool RemoveFragmentByType(const UObject* WorldContextObject, FAoEHandle Handle, UScriptStruct* FragmentType, FString& Error, FName EntryId = NAME_None);
    /** Return all matching entries per spawned/pending member, with member identity. Per-member failures are included. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> GetGroupFragmentsByType(const UObject* WorldContextObject, FGuid Group, UScriptStruct* FragmentType, bool bIncludePending = true);
    /** Edit independently per member, including pending spawns by default. Inspect every result; this is not an all-or-nothing group transaction. Remove accepts typed Data as a selector, or an EntryId. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> WriteGroupFragment(const UObject* WorldContextObject, FGuid Group, const FInstancedStruct& Data, EAoEFragmentWrite Operation, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Read an editable copy. Submit changes using Set Shape Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetShapeFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEShapeFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetShapeFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEShapeFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Selection Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetSelectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoESelectionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetSelectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoESelectionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Lifetime Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetLifetimeFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoELifetimeFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetLifetimeFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoELifetimeFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Pulse Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetPulseFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEPulseFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetPulseFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEPulseFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Telegraph Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetTelegraphFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoETelegraphFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetTelegraphFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoETelegraphFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Armed Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetArmedFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEArmedFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetArmedFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEArmedFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Protection Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetProtectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProtectionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetProtectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProtectionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Damage Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetDamageFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEDamageFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetDamageFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEDamageFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Healing Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetHealingFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEHealingFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetHealingFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEHealingFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Combined Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetCombinedFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoECombinedFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetCombinedFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoECombinedFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Proximity Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetProximityFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProximityFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetProximityFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProximityFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Effects Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetEffectsFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEEffectsFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetEffectsFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEEffectsFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Abilities Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetAbilitiesFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEAbilitiesFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetAbilitiesFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEAbilitiesFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Occupancy Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetOccupancyFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEOccupancyFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetOccupancyFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEOccupancyFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Sustain Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetSustainFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoESustainFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetSustainFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoESustainFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Motion Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetMotionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEMotionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetMotionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEMotionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Wave Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetWaveFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEWaveFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetWaveFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEWaveFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set ProjectileInteraction Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetProjectileInteractionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProjectileInteractionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetProjectileInteractionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProjectileInteractionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set ProjectileEmission Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetProjectileEmissionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProjectileEmissionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetProjectileEmissionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProjectileEmissionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Presentation Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetPresentationFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEPresentationFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetPresentationFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEPresentationFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set Events Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetEventsFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEEventsFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetEventsFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEEventsFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set ChildSpawn Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetChildSpawnFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEChildSpawnFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetChildSpawnFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEChildSpawnFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Read an editable copy. Submit changes using Set ImpactCue Fragment; repeated entries require their returned ID. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool GetImpactCueFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEImpactCueFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId = NAME_None);
    /** Validate and submit this fragment to the live instance. AddOrReplace adds if absent; other operations provide stricter control. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Typed", meta=(WorldContext="WorldContextObject"))
    static bool SetImpactCueFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEImpactCueFragment& Fragment, FString& Error, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEShapeFragmentResult> GetGroupShapeFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupShapeFragment(const UObject* WorldContextObject, FGuid Group, const FAoEShapeFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoESelectionFragmentResult> GetGroupSelectionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupSelectionFragment(const UObject* WorldContextObject, FGuid Group, const FAoESelectionFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoELifetimeFragmentResult> GetGroupLifetimeFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupLifetimeFragment(const UObject* WorldContextObject, FGuid Group, const FAoELifetimeFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEPulseFragmentResult> GetGroupPulseFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupPulseFragment(const UObject* WorldContextObject, FGuid Group, const FAoEPulseFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoETelegraphFragmentResult> GetGroupTelegraphFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupTelegraphFragment(const UObject* WorldContextObject, FGuid Group, const FAoETelegraphFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEArmedFragmentResult> GetGroupArmedFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupArmedFragment(const UObject* WorldContextObject, FGuid Group, const FAoEArmedFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEProtectionFragmentResult> GetGroupProtectionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupProtectionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProtectionFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEDamageFragmentResult> GetGroupDamageFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupDamageFragment(const UObject* WorldContextObject, FGuid Group, const FAoEDamageFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEHealingFragmentResult> GetGroupHealingFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupHealingFragment(const UObject* WorldContextObject, FGuid Group, const FAoEHealingFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoECombinedFragmentResult> GetGroupCombinedFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupCombinedFragment(const UObject* WorldContextObject, FGuid Group, const FAoECombinedFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEProximityFragmentResult> GetGroupProximityFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupProximityFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProximityFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEEffectsFragmentResult> GetGroupEffectsFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupEffectsFragment(const UObject* WorldContextObject, FGuid Group, const FAoEEffectsFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEAbilitiesFragmentResult> GetGroupAbilitiesFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupAbilitiesFragment(const UObject* WorldContextObject, FGuid Group, const FAoEAbilitiesFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEOccupancyFragmentResult> GetGroupOccupancyFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupOccupancyFragment(const UObject* WorldContextObject, FGuid Group, const FAoEOccupancyFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoESustainFragmentResult> GetGroupSustainFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupSustainFragment(const UObject* WorldContextObject, FGuid Group, const FAoESustainFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEMotionFragmentResult> GetGroupMotionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupMotionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEMotionFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEWaveFragmentResult> GetGroupWaveFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupWaveFragment(const UObject* WorldContextObject, FGuid Group, const FAoEWaveFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEProjectileInteractionFragmentResult> GetGroupProjectileInteractionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupProjectileInteractionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProjectileInteractionFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEProjectileEmissionFragmentResult> GetGroupProjectileEmissionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupProjectileEmissionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProjectileEmissionFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEPresentationFragmentResult> GetGroupPresentationFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupPresentationFragment(const UObject* WorldContextObject, FGuid Group, const FAoEPresentationFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEEventsFragmentResult> GetGroupEventsFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupEventsFragment(const UObject* WorldContextObject, FGuid Group, const FAoEEventsFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEChildSpawnFragmentResult> GetGroupChildSpawnFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupChildSpawnFragment(const UObject* WorldContextObject, FGuid Group, const FAoEChildSpawnFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
    /** Typed copies for each spawned/pending group member. Member includes identity, entry ID and success/error. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEImpactCueFragmentResult> GetGroupImpactCueFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending = true);
    /** Apply a typed fragment to existing and pending group members; inspect individual results. */
    UFUNCTION(BlueprintCallable, Category="AoE|Fragments|Groups", meta=(WorldContext="WorldContextObject"))
    static TArray<FAoEFragmentAccessResult> SetGroupImpactCueFragment(const UObject* WorldContextObject, FGuid Group, const FAoEImpactCueFragment& Fragment, EAoEFragmentWrite Operation = EAoEFragmentWrite::AddOrReplace, FName EntryId = NAME_None, bool bIncludePending = true);
};
