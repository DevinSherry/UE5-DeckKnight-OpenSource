#include "Game/Systems/AoE/GASC_AoEFragmentLibrary.h"
#include "Game/Systems/AoE/GASC_AoEBlueprint.h"
#include "GASC_AoEState.h"

namespace
{
const TArray<FAoEFragmentEntry>& LatestFragments(UGASC_AoEInstance* Instance)
{
    return Instance->Internal().bPendingEdit ? Instance->Internal().PendingEdits : Instance->GetFragments();
}
bool BuildEdit(const TArray<FAoEFragmentEntry>& Entries, const FInstancedStruct& Data,
    EAoEFragmentWrite Operation, FName EntryId, FAoEFragmentEntry& Edit, FString& Error)
{
    Error.Reset();
    const UScriptStruct* FragmentType = Data.GetScriptStruct();
    if (Operation != EAoEFragmentWrite::Remove && (!FragmentType || !FragmentType->IsChildOf(FAoEFragment::StaticStruct())))
    { Error = TEXT("Supply a valid AoE fragment."); return false; }
    const FAoEFragmentEntry* Match = nullptr;
    for (const FAoEFragmentEntry& Entry : Entries)
    {
        if (EntryId.IsNone() ? Entry.Data.GetScriptStruct() == FragmentType : Entry.Id == EntryId)
        {
            if (Match && Operation != EAoEFragmentWrite::Add)
            { Error = TEXT("Multiple matching fragments: supply the entry ID returned by a read."); return false; }
            Match = &Entry;
        }
    }
    if (Operation == EAoEFragmentWrite::Add)
    {
        if (!EntryId.IsNone() && Match) { Error = TEXT("Entry ID already exists."); return false; }
        Edit.Id = EntryId.IsNone() ? FragmentType->GetFName() : EntryId;
        const FString BaseName = Edit.Id.ToString();
        for (int32 Suffix = 2; Entries.ContainsByPredicate([&](const FAoEFragmentEntry& Entry) { return Entry.Id == Edit.Id; }); ++Suffix)
            Edit.Id = FName(*FString::Printf(TEXT("%s_%d"), *BaseName, Suffix));
    }
    else
    {
        if (!Match && Operation != EAoEFragmentWrite::AddOrReplace)
        { Error = TEXT("Fragment not found."); return false; }
        if (Match && Operation == EAoEFragmentWrite::Modify && Match->Data.GetScriptStruct() != FragmentType)
        { Error = TEXT("Modify cannot change fragment type; use Replace."); return false; }
        Edit.Id = Match ? Match->Id : (EntryId.IsNone() ? FragmentType->GetFName() : EntryId);
    }
    Edit.Data = Data;
    Edit.Operation = Operation == EAoEFragmentWrite::Remove ? EAoEEditOperation::Remove : EAoEEditOperation::Replace;
    return true;
}
}

bool UGASC_AoEFragmentLibrary::GetFragmentByType(const UObject* WorldContextObject, FAoEHandle Handle,
    UScriptStruct* FragmentType, FInstancedStruct& Data, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Data.Reset(); ResolvedEntryId = NAME_None; Error.Reset();
    UGASC_AoEInstance* Instance = UGASC_AoEBlueprint::Find(WorldContextObject, Handle);
    if (!Instance || !FragmentType || !FragmentType->IsChildOf(FAoEFragment::StaticStruct()))
    { Error = TEXT("Invalid AoE handle or fragment type."); return false; }
    for (const FAoEFragmentEntry& Entry : LatestFragments(Instance))
        if (Entry.Data.GetScriptStruct() == FragmentType && (EntryId.IsNone() || Entry.Id == EntryId))
        {
            if (Data.IsValid()) { Data.Reset(); ResolvedEntryId = NAME_None; Error = TEXT("Multiple matching fragments; supply EntryId."); return false; }
            Data = Entry.Data; ResolvedEntryId = Entry.Id;
        }
    if (!Data.IsValid()) { Error = TEXT("Fragment not found."); return false; }
    return true;
}
bool UGASC_AoEFragmentLibrary::WriteFragment(const UObject* WorldContextObject, FAoEHandle Handle,
    const FInstancedStruct& Data, EAoEFragmentWrite Operation, FString& Error, FName EntryId)
{
    UGASC_AoEInstance* Instance = UGASC_AoEBlueprint::Find(WorldContextObject, Handle);
    if (!Instance) { Error = TEXT("AoE handle is unavailable."); return false; }
    FAoEFragmentEntry Edit;
    return BuildEdit(LatestFragments(Instance), Data, Operation, EntryId, Edit, Error) && Instance->ApplyEdits({Edit}, Error);
}
bool UGASC_AoEFragmentLibrary::RemoveFragmentByType(const UObject* WorldContextObject, FAoEHandle Handle,
    UScriptStruct* FragmentType, FString& Error, FName EntryId)
{
    FInstancedStruct Data; FName ResolvedId;
    return GetFragmentByType(WorldContextObject, Handle, FragmentType, Data, ResolvedId, Error, EntryId) &&
        WriteFragment(WorldContextObject, Handle, Data, EAoEFragmentWrite::Remove, Error, ResolvedId);
}
bool UGASC_AoEFragmentLibrary::GetShapeFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEShapeFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEShapeFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEShapeFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEShapeFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetShapeFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEShapeFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetSelectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoESelectionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoESelectionFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoESelectionFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoESelectionFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetSelectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoESelectionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetLifetimeFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoELifetimeFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoELifetimeFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoELifetimeFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoELifetimeFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetLifetimeFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoELifetimeFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetPulseFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEPulseFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEPulseFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEPulseFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEPulseFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetPulseFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEPulseFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetTelegraphFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoETelegraphFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoETelegraphFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoETelegraphFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoETelegraphFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetTelegraphFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoETelegraphFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetArmedFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEArmedFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEArmedFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEArmedFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEArmedFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetArmedFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEArmedFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetProtectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProtectionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEProtectionFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEProtectionFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEProtectionFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetProtectionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProtectionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetDamageFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEDamageFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEDamageFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEDamageFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEDamageFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetDamageFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEDamageFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetHealingFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEHealingFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEHealingFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEHealingFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEHealingFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetHealingFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEHealingFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetCombinedFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoECombinedFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoECombinedFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoECombinedFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoECombinedFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetCombinedFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoECombinedFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetProximityFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProximityFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEProximityFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEProximityFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEProximityFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetProximityFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProximityFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetEffectsFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEEffectsFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEEffectsFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEEffectsFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEEffectsFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetEffectsFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEEffectsFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetAbilitiesFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEAbilitiesFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEAbilitiesFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEAbilitiesFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEAbilitiesFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetAbilitiesFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEAbilitiesFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetOccupancyFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEOccupancyFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEOccupancyFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEOccupancyFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEOccupancyFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetOccupancyFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEOccupancyFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetSustainFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoESustainFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoESustainFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoESustainFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoESustainFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetSustainFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoESustainFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetMotionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEMotionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEMotionFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEMotionFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEMotionFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetMotionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEMotionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetWaveFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEWaveFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEWaveFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEWaveFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEWaveFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetWaveFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEWaveFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetProjectileInteractionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProjectileInteractionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEProjectileInteractionFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEProjectileInteractionFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEProjectileInteractionFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetProjectileInteractionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProjectileInteractionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetProjectileEmissionFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEProjectileEmissionFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEProjectileEmissionFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEProjectileEmissionFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEProjectileEmissionFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetProjectileEmissionFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEProjectileEmissionFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetPresentationFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEPresentationFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEPresentationFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEPresentationFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEPresentationFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetPresentationFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEPresentationFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetEventsFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEEventsFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEEventsFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEEventsFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEEventsFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetEventsFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEEventsFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetChildSpawnFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEChildSpawnFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEChildSpawnFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEChildSpawnFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEChildSpawnFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetChildSpawnFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEChildSpawnFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}
bool UGASC_AoEFragmentLibrary::GetImpactCueFragment(const UObject* WorldContextObject, FAoEHandle Handle, FAoEImpactCueFragment& Fragment, FName& ResolvedEntryId, FString& Error, FName EntryId)
{
    Fragment = FAoEImpactCueFragment();
    FInstancedStruct Data;
    if (!GetFragmentByType(WorldContextObject, Handle, FAoEImpactCueFragment::StaticStruct(), Data, ResolvedEntryId, Error, EntryId)) return false;
    Fragment = Data.Get<FAoEImpactCueFragment>(); return true;
}
bool UGASC_AoEFragmentLibrary::SetImpactCueFragment(const UObject* WorldContextObject, FAoEHandle Handle, const FAoEImpactCueFragment& Fragment, FString& Error, EAoEFragmentWrite Operation, FName EntryId)
{
    return WriteFragment(WorldContextObject, Handle, FInstancedStruct::Make(Fragment), Operation, Error, EntryId);
}

namespace
{
bool ResolvePendingMember(const FAoEGroupState& GroupState, int32 Slot, TArray<FAoEFragmentEntry>& Entries, FString& Error)
{
    if (const auto* Edited = GroupState.PendingDefinitions.Find(Slot))
    { Entries = Edited->Get()->Fragments; return true; }
    UGASC_AoEDefinition* Definition = GroupState.Request.Definitions.IsEmpty() ? GroupState.Request.Spawn.Definition.Get() : GroupState.Request.Definitions[Slot % GroupState.Request.Definitions.Num()].Get();
    if (!Definition) { Error = TEXT("Pending member has no definition."); return false; }
    return Definition->Resolve(Entries, Error) && UGASC_AoEDefinition::ApplyOverrides(Entries, GroupState.Request.Spawn.Overrides, Error);
}
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::GetGroupFragmentsByType(const UObject* WorldContextObject, FGuid Group, UScriptStruct* FragmentType, bool bIncludePending)
{
    TArray<FAoEFragmentAccessResult> Results;
    UGASC_AoESubsystem* Subsystem = UGASC_AoEBlueprint::AoESystem(WorldContextObject);
    const auto GroupState = Subsystem ? Subsystem->Groups.FindRef(Group) : nullptr;
    if (!GroupState || !FragmentType || !FragmentType->IsChildOf(FAoEFragment::StaticStruct()))
    { FAoEFragmentAccessResult Failure; Failure.Error = TEXT("Invalid group or fragment type."); Results.Add(Failure); return Results; }
    auto AppendEntries = [&](const TArray<FAoEFragmentEntry>& Entries, FAoEFragmentAccessResult Result)
    {
        bool bFound = false;
        for (const FAoEFragmentEntry& Entry : Entries)
            if (Entry.Data.GetScriptStruct() == FragmentType)
            { Result.Data = Entry.Data; Result.EntryId = Entry.Id; Result.bSuccess = true; Results.Add(Result); bFound = true; }
        if (!bFound) { Result.Error = TEXT("Fragment not found."); Results.Add(Result); }
    };
    for (FAoEHandle Handle : GroupState->Members)
    {
        FAoEFragmentAccessResult Result; Result.Handle = Handle;
        if (UGASC_AoEInstance* Instance = Subsystem->Find(Handle)) AppendEntries(LatestFragments(Instance), Result);
        else { Result.Error = TEXT("Member record is unavailable."); Results.Add(Result); }
    }
    if (bIncludePending && !GroupState->bCancelled)
        for (int32 Slot = GroupState->Next; Slot < GroupState->Transforms.Num(); ++Slot)
        {
            FAoEFragmentAccessResult Result; Result.MemberIndex = Slot; Result.bPendingSpawn = true;
            TArray<FAoEFragmentEntry> Entries;
            if (ResolvePendingMember(*GroupState, Slot, Entries, Result.Error)) AppendEntries(Entries, Result);
            else Results.Add(Result);
        }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::WriteGroupFragment(const UObject* WorldContextObject, FGuid Group, const FInstancedStruct& Data, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    TArray<FAoEFragmentAccessResult> Results;
    UGASC_AoESubsystem* Subsystem = UGASC_AoEBlueprint::AoESystem(WorldContextObject);
    const auto GroupState = Subsystem ? Subsystem->Groups.FindRef(Group) : nullptr;
    if (!GroupState) { FAoEFragmentAccessResult Failure; Failure.Error = TEXT("Group is unavailable."); Results.Add(Failure); return Results; }
    // Copy handles because committed edits can invoke lifecycle callbacks that mutate group state.
    const TArray<FAoEHandle> Members = GroupState->Members;
    for (FAoEHandle Handle : Members)
    {
        FAoEFragmentAccessResult Result; Result.Handle = Handle; Result.EntryId = EntryId;
        Result.bSuccess = WriteFragment(WorldContextObject, Handle, Data, Operation, Result.Error, EntryId);
        Results.Add(Result);
    }
    if (bIncludePending && !GroupState->bCancelled)
        for (int32 Slot = GroupState->Next; Slot < GroupState->Transforms.Num(); ++Slot)
        {
            FAoEFragmentAccessResult Result; Result.MemberIndex = Slot; Result.bPendingSpawn = true;
            TArray<FAoEFragmentEntry> Candidate; FAoEFragmentEntry Edit;
            if (ResolvePendingMember(*GroupState, Slot, Candidate, Result.Error) &&
                BuildEdit(Candidate, Data, Operation, EntryId, Edit, Result.Error) &&
                UGASC_AoEDefinition::ApplyOverrides(Candidate, {Edit}, Result.Error) &&
                UGASC_AoEDefinition::Validate(Candidate, Result.Error))
            {
                // Each slot can have a different base definition/entry ID. Keep its validated copy
                // rooted until spawning; do not mutate shared assets or reuse one member's fragments.
                auto PrivateDefinition = TStrongObjectPtr<UGASC_AoEDefinition>(NewObject<UGASC_AoEDefinition>());
                PrivateDefinition->Fragments = MoveTemp(Candidate);
                GroupState->PendingDefinitions.Add(Slot, MoveTemp(PrivateDefinition));
                Result.bSuccess = true; Result.EntryId = Edit.Id;
            }
            Results.Add(Result);
        }
    return Results;
}

TArray<FAoEShapeFragmentResult> UGASC_AoEFragmentLibrary::GetGroupShapeFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEShapeFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEShapeFragment::StaticStruct(), bIncludePending))
    {
        FAoEShapeFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEShapeFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupShapeFragment(const UObject* WorldContextObject, FGuid Group, const FAoEShapeFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoESelectionFragmentResult> UGASC_AoEFragmentLibrary::GetGroupSelectionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoESelectionFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoESelectionFragment::StaticStruct(), bIncludePending))
    {
        FAoESelectionFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoESelectionFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupSelectionFragment(const UObject* WorldContextObject, FGuid Group, const FAoESelectionFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoELifetimeFragmentResult> UGASC_AoEFragmentLibrary::GetGroupLifetimeFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoELifetimeFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoELifetimeFragment::StaticStruct(), bIncludePending))
    {
        FAoELifetimeFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoELifetimeFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupLifetimeFragment(const UObject* WorldContextObject, FGuid Group, const FAoELifetimeFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEPulseFragmentResult> UGASC_AoEFragmentLibrary::GetGroupPulseFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEPulseFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEPulseFragment::StaticStruct(), bIncludePending))
    {
        FAoEPulseFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEPulseFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupPulseFragment(const UObject* WorldContextObject, FGuid Group, const FAoEPulseFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoETelegraphFragmentResult> UGASC_AoEFragmentLibrary::GetGroupTelegraphFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoETelegraphFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoETelegraphFragment::StaticStruct(), bIncludePending))
    {
        FAoETelegraphFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoETelegraphFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupTelegraphFragment(const UObject* WorldContextObject, FGuid Group, const FAoETelegraphFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEArmedFragmentResult> UGASC_AoEFragmentLibrary::GetGroupArmedFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEArmedFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEArmedFragment::StaticStruct(), bIncludePending))
    {
        FAoEArmedFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEArmedFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupArmedFragment(const UObject* WorldContextObject, FGuid Group, const FAoEArmedFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEProtectionFragmentResult> UGASC_AoEFragmentLibrary::GetGroupProtectionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEProtectionFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEProtectionFragment::StaticStruct(), bIncludePending))
    {
        FAoEProtectionFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEProtectionFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupProtectionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProtectionFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEDamageFragmentResult> UGASC_AoEFragmentLibrary::GetGroupDamageFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEDamageFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEDamageFragment::StaticStruct(), bIncludePending))
    {
        FAoEDamageFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEDamageFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupDamageFragment(const UObject* WorldContextObject, FGuid Group, const FAoEDamageFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEHealingFragmentResult> UGASC_AoEFragmentLibrary::GetGroupHealingFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEHealingFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEHealingFragment::StaticStruct(), bIncludePending))
    {
        FAoEHealingFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEHealingFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupHealingFragment(const UObject* WorldContextObject, FGuid Group, const FAoEHealingFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoECombinedFragmentResult> UGASC_AoEFragmentLibrary::GetGroupCombinedFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoECombinedFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoECombinedFragment::StaticStruct(), bIncludePending))
    {
        FAoECombinedFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoECombinedFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupCombinedFragment(const UObject* WorldContextObject, FGuid Group, const FAoECombinedFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEProximityFragmentResult> UGASC_AoEFragmentLibrary::GetGroupProximityFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEProximityFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEProximityFragment::StaticStruct(), bIncludePending))
    {
        FAoEProximityFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEProximityFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupProximityFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProximityFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEEffectsFragmentResult> UGASC_AoEFragmentLibrary::GetGroupEffectsFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEEffectsFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEEffectsFragment::StaticStruct(), bIncludePending))
    {
        FAoEEffectsFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEEffectsFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupEffectsFragment(const UObject* WorldContextObject, FGuid Group, const FAoEEffectsFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEAbilitiesFragmentResult> UGASC_AoEFragmentLibrary::GetGroupAbilitiesFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEAbilitiesFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEAbilitiesFragment::StaticStruct(), bIncludePending))
    {
        FAoEAbilitiesFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEAbilitiesFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupAbilitiesFragment(const UObject* WorldContextObject, FGuid Group, const FAoEAbilitiesFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEOccupancyFragmentResult> UGASC_AoEFragmentLibrary::GetGroupOccupancyFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEOccupancyFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEOccupancyFragment::StaticStruct(), bIncludePending))
    {
        FAoEOccupancyFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEOccupancyFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupOccupancyFragment(const UObject* WorldContextObject, FGuid Group, const FAoEOccupancyFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoESustainFragmentResult> UGASC_AoEFragmentLibrary::GetGroupSustainFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoESustainFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoESustainFragment::StaticStruct(), bIncludePending))
    {
        FAoESustainFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoESustainFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupSustainFragment(const UObject* WorldContextObject, FGuid Group, const FAoESustainFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEMotionFragmentResult> UGASC_AoEFragmentLibrary::GetGroupMotionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEMotionFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEMotionFragment::StaticStruct(), bIncludePending))
    {
        FAoEMotionFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEMotionFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupMotionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEMotionFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEWaveFragmentResult> UGASC_AoEFragmentLibrary::GetGroupWaveFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEWaveFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEWaveFragment::StaticStruct(), bIncludePending))
    {
        FAoEWaveFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEWaveFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupWaveFragment(const UObject* WorldContextObject, FGuid Group, const FAoEWaveFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEProjectileInteractionFragmentResult> UGASC_AoEFragmentLibrary::GetGroupProjectileInteractionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEProjectileInteractionFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEProjectileInteractionFragment::StaticStruct(), bIncludePending))
    {
        FAoEProjectileInteractionFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEProjectileInteractionFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupProjectileInteractionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProjectileInteractionFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEProjectileEmissionFragmentResult> UGASC_AoEFragmentLibrary::GetGroupProjectileEmissionFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEProjectileEmissionFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEProjectileEmissionFragment::StaticStruct(), bIncludePending))
    {
        FAoEProjectileEmissionFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEProjectileEmissionFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupProjectileEmissionFragment(const UObject* WorldContextObject, FGuid Group, const FAoEProjectileEmissionFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEPresentationFragmentResult> UGASC_AoEFragmentLibrary::GetGroupPresentationFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEPresentationFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEPresentationFragment::StaticStruct(), bIncludePending))
    {
        FAoEPresentationFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEPresentationFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupPresentationFragment(const UObject* WorldContextObject, FGuid Group, const FAoEPresentationFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEEventsFragmentResult> UGASC_AoEFragmentLibrary::GetGroupEventsFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEEventsFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEEventsFragment::StaticStruct(), bIncludePending))
    {
        FAoEEventsFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEEventsFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupEventsFragment(const UObject* WorldContextObject, FGuid Group, const FAoEEventsFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEChildSpawnFragmentResult> UGASC_AoEFragmentLibrary::GetGroupChildSpawnFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEChildSpawnFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEChildSpawnFragment::StaticStruct(), bIncludePending))
    {
        FAoEChildSpawnFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEChildSpawnFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupChildSpawnFragment(const UObject* WorldContextObject, FGuid Group, const FAoEChildSpawnFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}

TArray<FAoEImpactCueFragmentResult> UGASC_AoEFragmentLibrary::GetGroupImpactCueFragments(const UObject* WorldContextObject, FGuid Group, bool bIncludePending)
{
    TArray<FAoEImpactCueFragmentResult> Results;
    for (const FAoEFragmentAccessResult& Member : GetGroupFragmentsByType(WorldContextObject, Group, FAoEImpactCueFragment::StaticStruct(), bIncludePending))
    {
        FAoEImpactCueFragmentResult Result; Result.Member = Member;
        if (Member.bSuccess) Result.Fragment = Member.Data.Get<FAoEImpactCueFragment>();
        Results.Add(MoveTemp(Result));
    }
    return Results;
}
TArray<FAoEFragmentAccessResult> UGASC_AoEFragmentLibrary::SetGroupImpactCueFragment(const UObject* WorldContextObject, FGuid Group, const FAoEImpactCueFragment& Fragment, EAoEFragmentWrite Operation, FName EntryId, bool bIncludePending)
{
    return WriteGroupFragment(WorldContextObject, Group, FInstancedStruct::Make(Fragment), Operation, EntryId, bIncludePending);
}
