#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "NiagaraSystem.h"
#include "NiagaraDataInterfaceArrayInt.h"
#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "NiagaraTypes.h"
#include "Engine/AssetManager.h"

void UGASC_AoEDefinition::EnsureFragmentIds()
{
    TSet<FName> Used;
    TSet<const UGASC_AoEDefinition *> Visited;
    for (auto *AncestorDefinition = this; AncestorDefinition && !Visited.Contains(AncestorDefinition);
         AncestorDefinition = AncestorDefinition->Parent.Get())
    {
        Visited.Add(AncestorDefinition);
        for (const auto &FragmentEntry : AncestorDefinition->Fragments)
            if (!FragmentEntry.Id.IsNone())
                Used.Add(FragmentEntry.Id);
    }
    for (auto &FragmentEntry : Fragments)
        if (FragmentEntry.Id.IsNone() && FragmentEntry.Data.IsValid())
        {
            const FString Base = FragmentEntry.Data.GetScriptStruct()->GetName();
            FName Key(*Base);
            for (int32 Suffix = 2; Used.Contains(Key); ++Suffix)
                Key = FName(*FString::Printf(TEXT("%s_%d"), *Base, Suffix));
            FragmentEntry.Id = Key;
            Used.Add(Key);
        }
}
void UGASC_AoEDefinition::PostLoad()
{
    Super::PostLoad();
    EnsureFragmentIds();
}

bool UGASC_AoEDefinition::ApplyOverrides(TArray<FAoEFragmentEntry> &Entries, const TArray<FAoEFragmentEntry> &Overrides,
                                         FString &Error)
{
    // Commit only after the entire override batch succeeds: an invalid later entry must not leave
    // earlier replacements applied to the caller's definition or running instance.
    auto Working = Entries;
    Error.Reset();
    TSet<FName> Seen;
    for (auto OverrideEntry : Overrides)
    {
        // Conditional Blueprint builders can return a default entry for an unused array slot.
        // Ignore only that no-op; keyed entries with missing data and explicit removals must
        // still reach validation so a broken patch is not mistaken for an optional one.
        if (OverrideEntry.Id.IsNone() && !OverrideEntry.Data.IsValid() &&
            OverrideEntry.Operation == EAoEEditOperation::Replace)
            continue;
        // Runtime callers can construct a fragment without knowing its internal key.
        // Prefer the first unmatched existing entry of that type; copies retain exact IDs for repeated payloads.
        if (OverrideEntry.Id.IsNone() && OverrideEntry.Data.IsValid())
        {
            const auto *Match = Working.FindByPredicate([&](const auto &Existing) {
                return Existing.Data.GetScriptStruct() == OverrideEntry.Data.GetScriptStruct() &&
                       !Seen.Contains(Existing.Id);
            });
            OverrideEntry.Id = Match ? Match->Id : OverrideEntry.Data.GetScriptStruct()->GetFName();
            if (!Match)
            {
                const FString Base = OverrideEntry.Id.ToString();
                for (int32 Suffix = 2;
                     Seen.Contains(OverrideEntry.Id) || Working.ContainsByPredicate([&](const auto &ExistingEntry) {
                         return ExistingEntry.Id == OverrideEntry.Id;
                     });
                     ++Suffix)
                    OverrideEntry.Id = FName(*FString::Printf(TEXT("%s_%d"), *Base, Suffix));
            }
        }
        if (OverrideEntry.Id.IsNone() || Seen.Contains(OverrideEntry.Id))
        {
            Error = TEXT("Each override needs a unique nonempty entry ID.");
            return false;
        }
        Seen.Add(OverrideEntry.Id);
        const int32 Index =
            Working.IndexOfByPredicate([&](const auto &Existing) { return Existing.Id == OverrideEntry.Id; });
        if (OverrideEntry.Operation == EAoEEditOperation::Remove)
        {
            if (Index != INDEX_NONE)
                Working.RemoveAt(Index);
            continue;
        }
        if (!OverrideEntry.Data.IsValid() ||
            !OverrideEntry.Data.GetScriptStruct()->IsChildOf(FAoEFragment::StaticStruct()))
        {
            Error = TEXT("Entry is not an AoE fragment: ") + OverrideEntry.Id.ToString();
            return false;
        }
        if (Index == INDEX_NONE)
            Working.Add(OverrideEntry);
        else
            Working[Index] = OverrideEntry;
    }
    for (auto &Entry : Working)
        if (auto *Presentation = Entry.Data.GetMutablePtr<FAoEPresentationFragment>()) Presentation->NormalizePurposeGroups();
    Entries = MoveTemp(Working);
    return true;
}

bool UGASC_AoEDefinition::Resolve(TArray<FAoEFragmentEntry> &Result, FString &Error) const
{
    Result.Reset();
    Error.Reset();
    TArray<const UGASC_AoEDefinition *> Chain;
    for (const auto *AncestorDefinition = this; AncestorDefinition; AncestorDefinition = AncestorDefinition->Parent)
    {
        if (Chain.Contains(AncestorDefinition))
        {
            Error = TEXT("AoE parent cycle.");
            return false;
        }
        Chain.Add(AncestorDefinition);
    }
    // Apply ancestors from root to child so a child's matching internal key replaces the inherited
    // slot in place. Resolve the full parent chain before doing so to reject inheritance cycles.
    for (int32 AncestorIndex = Chain.Num() - 1; AncestorIndex >= 0; --AncestorIndex)
        if (!ApplyOverrides(Result, Chain[AncestorIndex]->Fragments, Error))
            return false;
    return Validate(Result, Error);
}

bool UGASC_AoEDefinition::Validate(const TArray<FAoEFragmentEntry> &Entries, FString &Error)
{
    using namespace GASC_AoE;
    Error.Reset();
    TSet<FName> Ids;
    TSet<const UScriptStruct *> SingletonTypes;
    for (const auto &FragmentEntry : Entries)
    {
        if (FragmentEntry.Id.IsNone() || Ids.Contains(FragmentEntry.Id) || !FragmentEntry.Data.IsValid())
        {
            Error = TEXT("Invalid/duplicate fragment entry.");
            return false;
        }
        Ids.Add(FragmentEntry.Id);
        const UScriptStruct *FragmentType = FragmentEntry.Data.GetScriptStruct();
        const bool Repeatable = FragmentType->IsChildOf(FAoEResourceFragment::StaticStruct()) ||
                                FragmentType == FAoECombinedFragment::StaticStruct() ||
                                FragmentType == FAoEAbilitiesFragment::StaticStruct() ||
                                FragmentType == FAoEEffectsFragment::StaticStruct() ||
                                FragmentType == FAoEPresentationFragment::StaticStruct() ||
                                FragmentType == FAoEProjectileEmissionFragment::StaticStruct() ||
                                FragmentType == FAoEChildSpawnFragment::StaticStruct() ||
                                FragmentType == FAoEImpactCueFragment::StaticStruct();
        if (!Repeatable && SingletonTypes.Contains(FragmentType))
        {
            Error = TEXT("Duplicate structural fragment: ") + FragmentType->GetName();
            return false;
        }
        SingletonTypes.Add(FragmentType);
    }
    const auto *Shape = Find<FAoEShapeFragment>(Entries);
    const auto *Life = Find<FAoELifetimeFragment>(Entries);
    if (!Shape || Shape->Shapes.IsEmpty() || !Life)
    {
        Error = TEXT("Shape and lifetime fragments are required.");
        return false;
    }
    for (const auto &Entry : Entries)
        if (const auto *Presentation = Entry.Data.GetPtr<FAoEPresentationFragment>())
            for (const auto *MediaArray : Presentation->GetMediaArrays())
                for (const auto &Media : *MediaArray)
                    if (!GASC_AoENiagara::Validate(Media, Entries, Error)) return false;
    for (const auto &ShapeData : Shape->Shapes)
    {
        const bool Curved = ShapeData.Kind == EAoEShape::Sector || ShapeData.Kind == EAoEShape::Ring;
        const bool BadDimensions = ShapeData.Kind == EAoEShape::Box
                                       ? ShapeData.HalfExtents.ContainsNaN() || ShapeData.HalfExtents.GetMin() <= 0
                                       : !FMath::IsFinite(ShapeData.Radius) || ShapeData.Radius <= 0;
        if (ShapeData.LocalTransform.ContainsNaN() || ShapeData.LocalTransform.GetScale3D().GetMin() <= 0 ||
            BadDimensions ||
            (Curved && (!FMath::IsFinite(ShapeData.InnerRadius) || ShapeData.InnerRadius < 0 ||
                        ShapeData.InnerRadius >= ShapeData.Radius || !FMath::IsFinite(ShapeData.Height) ||
                        ShapeData.Height <= 0 || ShapeData.Subdivisions < 1 || ShapeData.Subdivisions > 64)) ||
            (ShapeData.Kind == EAoEShape::Sector &&
             (!FMath::IsFinite(ShapeData.AngleDegrees) || ShapeData.AngleDegrees <= 0 || ShapeData.AngleDegrees > 360)))
        {
            Error = TEXT("Invalid shape dimensions or subdivisions.");
            return false;
        }
        if (!ShapeData.LocalTransform.GetScale3D().Equals(FVector(ShapeData.LocalTransform.GetScale3D().X)))
        {
            Error = TEXT("Nonuniform local shape scale is unsupported; author dimensions explicitly.");
            return false;
        }
        if (Curved && ShapeData.bRandomizeActiveSectors &&
            (ShapeData.RandomActiveSectorCount < 0 || ShapeData.RandomActiveSectorCount > ShapeData.Subdivisions))
        {
            Error = TEXT("Random active sector count must be between zero and Subdivisions.");
            return false;
        }
        if (Curved && ShapeData.Subdivisions > 1 && !ShapeData.bRandomizeActiveSectors)
            for (int32 Sector : ShapeData.ActiveSectors)
                if (Sector < 0 || Sector >= ShapeData.Subdivisions)
                {
                    Error = TEXT("Invalid active sector index.");
                    return false;
                }
    }
    if ((!Life->bInstant && Life->Duration == 0) || !FMath::IsFinite(Life->Duration))
    {
        Error = TEXT("Use instant mode for zero lifetime.");
        return false;
    }
    if (const auto *PulseFragment = Find<FAoEPulseFragment>(Entries))
        if (PulseFragment->Interval <= 0 || !FMath::IsFinite(PulseFragment->Interval))
        {
            Error = TEXT("Pulse interval must be positive.");
            return false;
        }
    if (const auto *ProximityFragment = Find<FAoEProximityFragment>(Entries))
        if (ProximityFragment->InnerDistance < 0 ||
            ProximityFragment->OuterDistance <= ProximityFragment->InnerDistance)
        {
            Error = TEXT("Invalid proximity bounds.");
            return false;
        }
    if (const auto *SelectionFragment = Find<FAoESelectionFragment>(Entries))
        if (SelectionFragment->TargetCap < -1)
        {
            Error = TEXT("Target cap must be -1 or nonnegative.");
            return false;
        }
    if (const auto *WaveFragment = Find<FAoEWaveFragment>(Entries))
        if (WaveFragment->TravelDuration <= 0 || WaveFragment->StartRadius <= 0 || WaveFragment->EndRadius <= 0 ||
            (!WaveFragment->bFilled && WaveFragment->BandThickness <= 0))
        {
            Error = TEXT("Invalid wave dimensions/timing.");
            return false;
        }
    if (const auto *MotionFragment = Find<FAoEMotionFragment>(Entries))
        if (((MotionFragment->Mode == EAoEMotion::Seek || MotionFragment->Mode == EAoEMotion::AcquireDirection) &&
             MotionFragment->SearchInterval <= 0) ||
            (!MotionFragment->UsesMotionEntries() && (MotionFragment->bSpeedCurve || MotionFragment->bScaleCurve) && MotionFragment->CurveDuration <= 0))
        {
            Error = TEXT("Invalid motion query/curve interval.");
            return false;
        }
    if (const auto *Motion = Find<FAoEMotionFragment>(Entries); Motion && Motion->UsesMotionEntries())
    {
        const auto *Lifetime = Find<FAoELifetimeFragment>(Entries);
        const auto *Warning = Find<FAoETelegraphFragment>(Entries);
        const auto *Pulse = Find<FAoEPulseFragment>(Entries);
        for (const auto *Track : {&Motion->TranslationEntries, &Motion->ScalingEntries})
        {
            TSet<EAoEMotionTrigger> Triggers;
            for (const auto &Entry : *Track)
            {
                if (Triggers.Contains(Entry.Trigger) || !FMath::IsFinite(Entry.Duration) || Entry.Duration <= 0 ||
                    !FMath::IsFinite(Entry.ValueStart) || !FMath::IsFinite(Entry.ValueEnd) ||
                    !FMath::IsFinite(Entry.Exponent) || Entry.Exponent <= 0)
                { Error = TEXT("Motion entries need unique triggers per track and finite positive duration/exponent."); return false; }
                Triggers.Add(Entry.Trigger);
                if (Entry.Trigger == EAoEMotionTrigger::Telegraph && (!Warning || Warning->Duration <= 0))
                { Error = TEXT("Telegraph motion requires a positive warning duration."); return false; }
                if (Entry.Trigger == EAoEMotionTrigger::Pulse && !Pulse)
                { Error = TEXT("Pulse motion requires a pulse fragment."); return false; }
                if (Entry.DurationSource == EAoEMotionDuration::Automatic &&
                    (Entry.Trigger == EAoEMotionTrigger::Ended ||
                     ((Entry.Trigger == EAoEMotionTrigger::Activation ||
                       (Entry.Trigger == EAoEMotionTrigger::Pulse && Entry.PulseBehavior == EAoEMotionPulse::Continue)) &&
                      (!Lifetime || Lifetime->bInstant || Lifetime->Duration <= 0))))
                { Error = TEXT("Ended motion or motion with no finite active lifetime requires Explicit duration."); return false; }
                if (Lifetime && Lifetime->bInstant && Entry.Trigger != EAoEMotionTrigger::Telegraph && Entry.Trigger != EAoEMotionTrigger::Ended)
                { Error = TEXT("Instant bursts cannot run timed gameplay motion; use Telegraph or Ended presentation motion."); return false; }
            }
        }
        if (Motion->Mode == EAoEMotion::Stationary && !Motion->TranslationEntries.IsEmpty())
        { Error = TEXT("Stationary motion supports scaling entries only; choose a travel mode for translation."); return false; }
    }
    for (const auto &Entry : Entries)
        if (const auto *Presentation = Entry.Data.GetPtr<FAoEPresentationFragment>())
            for (const auto &Group : Presentation->PurposeGroups)
                if ((Group.Purposes & ~127) != 0)
                { Error = TEXT("Presentation purpose mask contains unsupported event flags."); return false; }
    if (const auto *OccupancyFragment = Find<FAoEOccupancyFragment>(Entries))
        if (OccupancyFragment->Interval <= 0)
        {
            Error = TEXT("Membership interval must be positive.");
            return false;
        }
    if (const auto *ArmedFragment = Find<FAoEArmedFragment>(Entries))
    {
        if (ArmedFragment->QueryInterval <= 0 || ArmedFragment->ArmingDelay < 0)
        {
            Error = TEXT("Invalid arming timings.");
            return false;
        }
        if (ArmedFragment->bOverrideShape)
        {
            const auto *TelegraphFragment = Find<FAoETelegraphFragment>(Entries);
            if (!TelegraphFragment || TelegraphFragment->Duration <= 0)
            {
                Error = TEXT("Different trigger coverage requires a positive telegraph.");
                return false;
            }
        }
    }
    if (const auto *TelegraphFragment = Find<FAoETelegraphFragment>(Entries);
        TelegraphFragment && (!FMath::IsFinite(TelegraphFragment->Duration) || TelegraphFragment->Duration < 0))
    {
        Error = TEXT("Invalid warning duration.");
        return false;
    }
    if (const auto *ProtectionFragment = Find<FAoEProtectionFragment>(Entries);
        ProtectionFragment && (!FMath::IsFinite(ProtectionFragment->Cooldown) || ProtectionFragment->Cooldown < 0))
    {
        Error = TEXT("Invalid shared cooldown.");
        return false;
    }
    for (const auto &FragmentEntry : Entries)
    {
        if (const auto *Child = FragmentEntry.Data.GetPtr<FAoEChildSpawnFragment>();
            Child && (Child->Count < 1 || Child->Count > 1024 || Child->Delay < 0 ||
                      Child->Pattern == EAoEPattern::Explicit || Child->Pattern == EAoEPattern::Spline))
        {
            Error = TEXT("Child fragment requires a procedural placement pattern and bounded positive count; "
                         "explicit/spline use SpawnGroup.");
            return false;
        }
        TArray<const FAoEResourceFragment *> ResourceFragments;
        if (auto *ResourceFragment = FragmentEntry.Data.GetPtr<FAoEResourceFragment>())
            ResourceFragments.Add(ResourceFragment);
        if (auto *CombinedFragment = FragmentEntry.Data.GetPtr<FAoECombinedFragment>())
        {
            ResourceFragments.Add(&CombinedFragment->Damage);
            ResourceFragments.Add(&CombinedFragment->Healing);
        }
        for (auto *ResourceFragment : ResourceFragments)
            if (ResourceFragment->ActivationWeight < 0 || ResourceFragment->PulseWeight < 0 ||
                ResourceFragment->EndWeight < 0)
            {
                Error = TEXT("Resource stage weights cannot be negative.");
                return false;
            }
        for (auto *ResourceFragment : ResourceFragments)
            if (ResourceFragment->bTotalDuration && Find<FAoEPulseFragment>(Entries) && Life->Duration < 0)
            {
                Error = TEXT("Total amounts require finite duration.");
                return false;
            }
    }
    return true;
}

#if WITH_EDITOR
void UGASC_AoEDefinition::PostEditChangeChainProperty(FPropertyChangedChainEvent &Event)
{
    EnsureFragmentIds();
    Super::PostEditChangeChainProperty(Event);
    RefreshNiagaraParametersAsync();
}
#endif
void UGASC_AoEDefinition::RefreshLoadedNiagaraParameters()
{
    bool bChanged = false;
    for (auto &FragmentEntry : Fragments)
        if (auto *PresentationFragment = FragmentEntry.Data.GetMutablePtr<FAoEPresentationFragment>())
            for (auto *MediaArray : PresentationFragment->GetMediaArrays())
            for (auto &MediaEntry : *MediaArray)
            {
                if (MediaEntry.Kind != EAoEMediaKind::Niagara)
                    continue;
                if (MediaEntry.Asset.IsNull())
                {
                    bChanged |= !MediaEntry.UserParameters.IsEmpty();
                    MediaEntry.UserParameters.Reset();
                    continue;
                }
                auto *System = Cast<UNiagaraSystem>(MediaEntry.Asset.Get());
                if (!System)
                    continue;
                TArray<FNiagaraVariable> Vars;
                System->GetExposedParameters().GetParameters(Vars);
                TArray<FAoENiagaraParameter> Updated;
                for (const auto &ExposedVariable : Vars)
                {
                    FAoENiagaraParameter Parameter;
                    Parameter.Name = ExposedVariable.GetName();
                    Parameter.Type = EAoEParameterType::Unsupported;
                    if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetFloatDef())
                        Parameter.Type = EAoEParameterType::Float;
                    else if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetIntDef())
                        Parameter.Type = EAoEParameterType::Integer;
                    else if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetBoolDef())
                        Parameter.Type = EAoEParameterType::Boolean;
                    else if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetPositionDef())
                        Parameter.Type = EAoEParameterType::Position;
                    else if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetVec3Def())
                        Parameter.Type = EAoEParameterType::Vector;
                    else if (ExposedVariable.GetType().GetClass() == UNiagaraDataInterfaceArrayInt32::StaticClass())
                        Parameter.Type = EAoEParameterType::IntegerArray;
                    else if (ExposedVariable.GetType() == FNiagaraTypeDefinition::GetColorDef())
                        Parameter.Type = EAoEParameterType::Color;
                    if (const auto *Existing =
                            MediaEntry.UserParameters.FindByPredicate([&](const auto &ExistingParameter) {
                                return ExistingParameter.Name == Parameter.Name &&
                                       (ExistingParameter.Type == Parameter.Type || (ExistingParameter.Type == EAoEParameterType::Vector && Parameter.Type == EAoEParameterType::Position));
                            }))
                    {
                        const auto DiscoveredType = Parameter.Type;
                        Parameter = *Existing;
                        Parameter.Type = DiscoveredType;
                    }
                    Updated.Add(Parameter);
                }
                bool bDifferent = MediaEntry.UserParameters.Num() != Updated.Num();
                for (int32 ParameterIndex = 0; !bDifferent && ParameterIndex < Updated.Num(); ++ParameterIndex)
                    bDifferent = !FAoENiagaraParameter::StaticStruct()->CompareScriptStruct(
                        &MediaEntry.UserParameters[ParameterIndex], &Updated[ParameterIndex], 0);
                bChanged |= bDifferent;
                MediaEntry.UserParameters = MoveTemp(Updated);
            }
#if WITH_EDITOR
    if (bChanged && GetOutermost() != GetTransientPackage())
    {
        MarkPackageDirty();
        PostEditChange();
    }
#endif
}
void UGASC_AoEDefinition::RefreshNiagaraParametersAsync()
{
    TArray<FSoftObjectPath> Pending;
    for (const auto &FragmentEntry : Fragments)
        if (const auto *PresentationFragment = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
            for (const auto *MediaArray : PresentationFragment->GetMediaArrays())
            for (const auto &MediaEntry : *MediaArray)
                if (MediaEntry.Kind == EAoEMediaKind::Niagara && !MediaEntry.Asset.IsNull() &&
                    !MediaEntry.Asset.IsValid())
                    Pending.AddUnique(MediaEntry.Asset.ToSoftObjectPath());
    RefreshLoadedNiagaraParameters();
    if (!Pending.IsEmpty())
    {
        TWeakObjectPtr<UGASC_AoEDefinition> Weak = this;
        UAssetManager::GetStreamableManager().RequestAsyncLoad(Pending, FStreamableDelegate::CreateLambda([Weak] {
                                                                   if (auto *Definition = Weak.Get())
                                                                       Definition->RefreshLoadedNiagaraParameters();
                                                               }));
    }
}
