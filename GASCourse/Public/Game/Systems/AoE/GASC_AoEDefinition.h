#pragma once
#include "Engine/DataAsset.h"
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "GASC_AoEDefinition.generated.h"

UCLASS(BlueprintType, EditInlineNew)
class GASCOURSE_API UGASC_AoEDefinition : public UPrimaryDataAsset
{
    GENERATED_BODY()
  public:
    /** Optional base definition. Unmodified fragments remain inherited and track changes to the parent. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<UGASC_AoEDefinition> Parent;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (TitleProperty = "Data"))
    TArray<FAoEFragmentEntry> Fragments;
    /** Assign stable internal keys to newly authored fragments; existing inherited keys are preserved. */
    void EnsureFragmentIds();
    virtual void PostLoad() override;
    /** Discover exposed Niagara parameters without blocking gameplay on asset loading. */
    void RefreshNiagaraParametersAsync();
    void RefreshLoadedNiagaraParameters();
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool Resolve(TArray<FAoEFragmentEntry> &Result, FString &Error) const;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    static bool Validate(const TArray<FAoEFragmentEntry> &Entries, FString &Error);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    static bool ApplyOverrides(TArray<FAoEFragmentEntry> &Entries, const TArray<FAoEFragmentEntry> &Overrides,
                               FString &Error);
#if WITH_EDITOR
    virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent &Event) override;
#endif
};

namespace GASC_AoE
{
template <class FragmentType> const FragmentType *Find(const TArray<FAoEFragmentEntry> &Entries)
{
    for (const auto &FragmentEntry : Entries)
        if (const FragmentType *Fragment = FragmentEntry.Data.GetPtr<FragmentType>())
            return Fragment;
    return nullptr;
}
template <class FragmentType> FragmentType *FindMutable(TArray<FAoEFragmentEntry> &Entries)
{
    for (auto &FragmentEntry : Entries)
        if (FragmentType *Fragment = FragmentEntry.Data.GetMutablePtr<FragmentType>())
            return Fragment;
    return nullptr;
}
template <class FragmentType> FAoEFragmentEntry Make(FName Id, const FragmentType &Data)
{
    FAoEFragmentEntry FragmentEntry;
    FragmentEntry.Id = Id;
    FragmentEntry.Data.InitializeAs<FragmentType>(Data);
    return FragmentEntry;
}
} // namespace GASC_AoE
