#include "Game/Systems/WeaponTrails/GASC_WeaponTrailSubsystem.h"
#include "Game/Systems/WeaponTrails/AnimNotifyState/GASC_WeaponTrail_AnimNotifyState.h"
#include "Game/Systems/WeaponTrails/GASC_WeaponTrails_DataAsset.h"
#include "Game/Character/Components/WeaponInventoryComponent/GASC_WeaponInventoryComponent.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveLinearColor.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraFunctionLibrary.h"

namespace
{
    int32 GetMontageID(const FAnimNotifyEventReference& Reference)
    {
        const auto* Context = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
        return Context ? Context->MontageInstanceID : INDEX_NONE;
    }
}

bool UGASC_WeaponTrailSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::EditorPreview;
}

TStatId UGASC_WeaponTrailSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UGASC_WeaponTrailSubsystem, STATGROUP_Tickables);
}

bool UGASC_WeaponTrailSubsystem::IsValidTarget(const AActor* Actor) const
{
    return !bShuttingDown && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld();
}

bool UGASC_WeaponTrailSubsystem::SetWeaponTrailOverride(AActor* TargetActor, UGASC_WeaponTrails_DataAsset* TrailData)
{
    if (!IsValidTarget(TargetActor) || !IsValid(TrailData) || !IsValid(TrailData->WeaponTrailNiagaraSystem))
    {
        return false;
    }
    auto* Entry = Overrides.FindByPredicate([=](const auto& Item) { return Item.Actor == TargetActor; });
    if (!Entry) { Entry = &Overrides.AddDefaulted_GetRef(); }
    Entry->Actor = TargetActor;
    Entry->Data = TrailData;
    RefreshActor(TargetActor);
    return true;
}

bool UGASC_WeaponTrailSubsystem::ClearWeaponTrailOverride(AActor* TargetActor)
{
    if (!IsValidTarget(TargetActor)) { return false; }
    const int32 Removed = Overrides.RemoveAll([=](const auto& Item) { return Item.Actor == TargetActor; });
    if (Removed) { RefreshActor(TargetActor); }
    return Removed > 0;
}

UGASC_WeaponTrails_DataAsset* UGASC_WeaponTrailSubsystem::GetWeaponTrailOverride(AActor* TargetActor) const
{
    if (!IsValidTarget(TargetActor)) { return nullptr; }
    const auto* Entry = Overrides.FindByPredicate([=](const auto& Item) { return Item.Actor == TargetActor; });
    return Entry && IsValid(Entry->Data) && IsValid(Entry->Data->WeaponTrailNiagaraSystem) ? Entry->Data.Get() : nullptr;
}

int32 UGASC_WeaponTrailSubsystem::FindNotify(USkeletalMeshComponent* Mesh, const UGASC_WeaponTrail_AnimNotifyState* Notify,
    const FAnimNotifyEventReference& Reference) const
{
    return ActiveTrails.IndexOfByPredicate([&](const auto& Trail)
    {
        // Queued state ticks/ends refer to copies in UAnimInstance's active-state array,
        // not the asset event passed to Begin. Match the same way the engine does,
        // using our own snapshot so no pointer into a temporary array is retained.
        const FAnimNotifyEvent* Event = Reference.GetNotify();
        const bool bSameEvent = Event ? Trail.bHasNotifyEvent && Trail.NotifyEvent == *Event : !Trail.bHasNotifyEvent;
        return Trail.Mesh == Mesh && Trail.Notify == Notify && bSameEvent
            && Trail.NotifySource == Reference.GetSourceObject() && Trail.MontageInstanceID == GetMontageID(Reference);
    });
}

void UGASC_WeaponTrailSubsystem::BeginNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify,
    const FAnimNotifyEventReference& Reference)
{
    if (!IsValid(Mesh) || !IsValid(Notify) || !IsValidTarget(Mesh->GetOwner())) { return; }
    // Repeated begin for the same engine event replaces only that execution, never another mesh/montage.
    EndNotify(Mesh, Notify, Reference);
    auto& Trail = ActiveTrails.AddDefaulted_GetRef();
    Trail.Mesh = Mesh;
    Trail.Notify = Notify;
    if (const FAnimNotifyEvent* Event = Reference.GetNotify())
    {
        Trail.NotifyEvent = *Event;
        Trail.bHasNotifyEvent = true;
    }
    Trail.NotifySource = Reference.GetSourceObject();
    Trail.MontageInstanceID = GetMontageID(Reference);
    Trail.FallbackData = Notify->WeaponTrailData;
    Trail.WeaponIndex = Notify->WeaponIndex;
    Trail.SocketName = Notify->SocketName;
    Trail.LocationOffset = Notify->LocationOffset;
    Trail.RotationOffset = Notify->RotationOffset;
    Trail.bTransformByWeaponSocket = Notify->bTransformByWeaponSocket;
    Trail.bDestroyAtEnd = Notify->bDestroyAtEnd;
    RefreshTrail(Trail, true);
}

void UGASC_WeaponTrailSubsystem::TickNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify,
    const FAnimNotifyEventReference& Reference)
{
    const int32 Index = FindNotify(Mesh, Notify, Reference);
    if (Index == INDEX_NONE) { return; }
    auto& Trail = ActiveTrails[Index];
    Trail.TimeRatio = UAnimNotifyLibrary::GetCurrentAnimationNotifyStateTimeRatio(Reference);
    RefreshTrail(Trail);
}

void UGASC_WeaponTrailSubsystem::EndNotify(USkeletalMeshComponent* Mesh, UGASC_WeaponTrail_AnimNotifyState* Notify,
    const FAnimNotifyEventReference& Reference)
{
    const int32 Index = FindNotify(Mesh, Notify, Reference);
    if (Index == INDEX_NONE) { return; }
    StopTrail(ActiveTrails[Index], ActiveTrails[Index].bDestroyAtEnd);
    ActiveTrails.RemoveAt(Index);
}

UNiagaraComponent* UGASC_WeaponTrailSubsystem::GetActiveEffect(UMeshComponent* Mesh, const UGASC_WeaponTrail_AnimNotifyState* Notify) const
{
    for (int32 Index = ActiveTrails.Num() - 1; Index >= 0; --Index)
    {
        if (ActiveTrails[Index].Mesh.Get() == Mesh && ActiveTrails[Index].Notify == Notify)
        {
            return IsValid(ActiveTrails[Index].Component) ? ActiveTrails[Index].Component.Get() : nullptr;
        }
    }
    return nullptr;
}

void UGASC_WeaponTrailSubsystem::RefreshActor(AActor* Actor)
{
    for (auto& Trail : ActiveTrails)
    {
        if (Trail.Mesh.IsValid() && Trail.Mesh->GetOwner() == Actor) { RefreshTrail(Trail); }
    }
}

void UGASC_WeaponTrailSubsystem::RefreshTrail(FGASC_WeaponTrailInstance& Trail, bool bForce)
{
    if (!Trail.Mesh.IsValid()) { return; }
    UGASC_WeaponTrails_DataAsset* Override = GetWeaponTrailOverride(Trail.Mesh->GetOwner());
    UGASC_WeaponTrails_DataAsset* Selected = Override ? Override : Trail.FallbackData.Get();
    if (bForce || Trail.AppliedData != Selected || Trail.bAppliedOverride != (Override != nullptr))
    {
        // Replace immediately so particles from the old contextual style cannot linger after a clear.
        StopTrail(Trail, true);
        Trail.AppliedData = Selected;
        Trail.bAppliedOverride = Override != nullptr;
        if (IsValid(Selected) && IsValid(Selected->WeaponTrailNiagaraSystem))
        {
            Trail.Component = SpawnTrail(Trail, Selected, Override != nullptr);
        }
    }
    UpdateColor(Trail);
}

UNiagaraComponent* UGASC_WeaponTrailSubsystem::SpawnTrail(const FGASC_WeaponTrailInstance& Trail,
    UGASC_WeaponTrails_DataAsset* Data, bool bOverridden)
{
    UMeshComponent* AttachComponent = Trail.Mesh.Get();
    FVector Location = Trail.LocationOffset;
    FRotator Rotation = Trail.RotationOffset;
    float Width = Data->TrailWidth;
    if (Trail.bTransformByWeaponSocket)
    {
        auto* Inventory = Trail.Mesh->GetOwner()->FindComponentByClass<UGASC_WeaponInventoryComponent>();
        auto* Weapon = Inventory ? Inventory->GetPrimaryWeaponObject() : nullptr;
        if (IsValid(Weapon))
        {
            Location += Weapon->GetWeaponTrailMidPoint(Trail.WeaponIndex);
            Rotation = Weapon->GetWeaponTrailRotation(Trail.WeaponIndex);
            if (UMeshComponent* WeaponMesh = Weapon->GetPrimaryWeaponMeshComponent(Trail.WeaponIndex)) { AttachComponent = WeaponMesh; }
            // Fallback preserves legacy weapon-sized width. Runtime data can explicitly replace it.
            if (!bOverridden) { Width = Weapon->GetWeaponTrailWidth(Trail.WeaponIndex); }
        }
    }
    if (!IsValid(AttachComponent)) { return nullptr; }
    auto* Component = UNiagaraFunctionLibrary::SpawnSystemAttached(Data->WeaponTrailNiagaraSystem, AttachComponent,
        Trail.SocketName, Location, Rotation, EAttachLocation::KeepWorldPosition, false, false, ENCPoolMethod::None, true);
    if (!IsValid(Component)) { return nullptr; }
    if (IsValid(Data->WeaponTrailMaterialInterface)) { Component->SetVariableMaterial(TEXT("TrailMaterial"), Data->WeaponTrailMaterialInterface); }
    Component->SetVariableFloat(TEXT("LifeTime"), FMath::Max(0.0f, Data->TrailLifeTime));
    Component->SetVariableFloat(TEXT("TrailWidth"), FMath::Max(0.0f, Width));
    if (IsValid(Data->ColorCurve))
    {
        UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayColor(Component, TEXT("Color Selection Array_Color"),
            {Data->ColorCurve->GetLinearColorValue(Trail.TimeRatio)});
    }
    Component->Activate(true);
    return Component;
}

void UGASC_WeaponTrailSubsystem::UpdateColor(FGASC_WeaponTrailInstance& Trail)
{
    if (IsValid(Trail.Component) && IsValid(Trail.AppliedData) && IsValid(Trail.AppliedData->ColorCurve))
    {
        UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayColor(Trail.Component, TEXT("Color Selection Array_Color"),
            {Trail.AppliedData->ColorCurve->GetLinearColorValue(FMath::Clamp(Trail.TimeRatio, 0.0f, 1.0f))});
    }
}

void UGASC_WeaponTrailSubsystem::StopTrail(FGASC_WeaponTrailInstance& Trail, bool bImmediate)
{
    if (IsValid(Trail.Component))
    {
        if (bImmediate)
        {
            Trail.Component->DeactivateImmediate();
            Trail.Component->DestroyComponent();
        }
        else
        {
            Trail.Component->SetAutoDestroy(true);
            Trail.Component->Deactivate();
            FadingTrails.Add(Trail.Component.Get());
        }
    }
    Trail.Component = nullptr;
}

void UGASC_WeaponTrailSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    Overrides.RemoveAll([this](const auto& Entry) { return !IsValidTarget(Entry.Actor.Get()); });
    for (int32 Index = ActiveTrails.Num() - 1; Index >= 0; --Index)
    {
        auto& Trail = ActiveTrails[Index];
        if (!Trail.Mesh.IsValid() || !Trail.Notify.IsValid() || !IsValidTarget(Trail.Mesh->GetOwner()))
        {
            StopTrail(Trail, true);
            ActiveTrails.RemoveAt(Index);
        }
    }
    FadingTrails.RemoveAll([](const auto& Component) { return !Component.IsValid(); });
}

void UGASC_WeaponTrailSubsystem::Deinitialize()
{
    bShuttingDown = true;
    for (auto& Trail : ActiveTrails) { StopTrail(Trail, true); }
    for (const auto& Component : FadingTrails) { if (Component.IsValid()) { Component->DestroyComponent(); } }
    ActiveTrails.Reset();
    FadingTrails.Reset();
    Overrides.Reset();
    Super::Deinitialize();
}
