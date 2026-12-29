#include "Game/Systems/AoE/GASC_AoEPresentation.h"
#include "GASC_AoEPerformance.h"
#include "GASC_AoEGroundProjection.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEState.h"
#include "Engine/AssetManager.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Sound/SoundAttenuation.h"
namespace
{
FVector PresentationExtents(const FAoESnapshot &Snapshot)
{
    FBox Bounds(ForceInit);
    if (const auto *Shapes = GASC_AoE::Find<FAoEShapeFragment>(Snapshot.Fragments))
        for (auto Shape : Shapes->Shapes)
        {
            if (const auto *WaveFragment = GASC_AoE::Find<FAoEWaveFragment>(Snapshot.Fragments))
                Shape.Radius = FMath::Lerp(WaveFragment->StartRadius, WaveFragment->EndRadius,
                                           WaveFragment->EvaluateProgress(
                                               FMath::Clamp(Snapshot.Age / WaveFragment->TravelDuration, 0.f, 1.f)));
            const FVector ShapeExtents = Shape.Kind == EAoEShape::Box ? Shape.HalfExtents
                                         : Shape.Kind == EAoEShape::Sphere
                                             ? FVector(Shape.Radius)
                                             : FVector(Shape.Radius, Shape.Radius, Shape.Height * .5f);
            Bounds += FBox(-ShapeExtents, ShapeExtents).TransformBy(Shape.LocalTransform);
        }
    return Bounds.IsValid ? Bounds.GetExtent() * Snapshot.Transform.GetScale3D() : FVector::OneVector;
}
void BindNiagara(UNiagaraComponent *NiagaraComponent, const FAoEMediaEntry &MediaEntry, const FAoESnapshot &Snapshot)
{
    GASC_AoENiagara::Bind(NiagaraComponent, MediaEntry, Snapshot);
    const FVector Extents = PresentationExtents(Snapshot);
    for (const auto &Parameter : MediaEntry.UserParameters)
        if (Parameter.Source != EAoEParameterSource::AssetDefault && Parameter.Source != EAoEParameterSource::FragmentBinding)
        {
            float Scalar = Parameter.FloatValue;
            FVector Vector = Parameter.VectorValue;
            if (Parameter.Source == EAoEParameterSource::ShapeBinding)
            {
                Scalar = Parameter.Binding == EAoEShapeBinding::Height     ? Extents.Z * 2
                         : Parameter.Binding == EAoEShapeBinding::Diameter ? FMath::Max(Extents.X, Extents.Y) * 2
                                                                           : FMath::Max(Extents.X, Extents.Y);
                Vector = Parameter.Binding == EAoEShapeBinding::Epicenter ? Snapshot.Transform.GetLocation()
                         : Parameter.Binding == EAoEShapeBinding::Extents ? Extents
                                                                          : FVector(Scalar);
            }
            switch (Parameter.Type)
            {
            case EAoEParameterType::Float:
                NiagaraComponent->SetVariableFloat(Parameter.Name, Scalar);
                break;
            case EAoEParameterType::Integer:
                NiagaraComponent->SetVariableInt(Parameter.Name, Parameter.Source == EAoEParameterSource::Override
                                                                     ? Parameter.IntegerValue
                                                                     : FMath::RoundToInt(Scalar));
                break;
            case EAoEParameterType::Boolean:
                NiagaraComponent->SetVariableBool(Parameter.Name, Parameter.BoolValue);
                break;
            case EAoEParameterType::Vector:
                NiagaraComponent->SetVariableVec3(Parameter.Name, Vector);
                break;
            case EAoEParameterType::Position:
                NiagaraComponent->SetVariablePosition(Parameter.Name, Vector);
                break;
            case EAoEParameterType::Color:
                NiagaraComponent->SetVariableLinearColor(Parameter.Name, Parameter.ColorValue);
                break;
            default:
                break;
            }
        }
}
} // namespace

void UGASC_AoEInstance::PlayPresentation(EAoETrigger Trigger, bool Preview)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Presentation);
    TRACE_CPUPROFILER_EVENT_SCOPE(AoE_Presentation);
    auto &RuntimeState = *Runtime;
    for (const auto &FragmentEntry : Resolved)
        if (const auto *PresentationFragment = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
        for (int32 PurposeIndex = 0; PurposeIndex < PresentationFragment->PurposeGroups.Num(); ++PurposeIndex)
        {
            const auto &PurposeGroup = PresentationFragment->PurposeGroups[PurposeIndex];
            if (!PurposeGroup.Matches(Trigger)) continue;
            // Precedence is scoped to this group; an activation-only group cannot suppress a
            // separate pulse-only group, even when they are in the same fragment.
            const FString PurposeKey = FragmentEntry.Id.ToString() + TEXT(":") + FString::FromInt(PurposeIndex);
            const uint64 EventFrame = GFrameCounter;
            if (Trigger == EAoETrigger::Activation || Trigger == EAoETrigger::Ended)
                RuntimeState.PreferredPresentationFrames.Add(PurposeKey, EventFrame);
            // Immediate destruction gives an ending effect no playable lifetime. Suppress it before
            // requesting assets/spawning objects; this also prevents late async resurrection.
            if (Trigger == EAoETrigger::Ended && !PurposeGroup.bAllowEndEffectsToFinish)
                continue;
            if (Trigger == EAoETrigger::Ended)
                RuntimeState.EndPresentationRevision = RuntimeState.MediaRevision;
            TArray<FAoEMediaEntry> Entries = PurposeGroup.Entries;
            if (PurposeGroup.Playback == EAoEPlayback::RandomAlternative && Entries.Num() > 1)
                Entries = {Entries[FMath::RandRange(0, Entries.Num() - 1)]};
            TArray<FAoEMediaEntry> PlacedEntries;
            for (auto MediaEntry : Entries)
            {
                MediaEntry.RuntimeSectorIndex = INDEX_NONE;
                if (MediaEntry.Kind == EAoEMediaKind::Niagara && MediaEntry.NiagaraPlacement == EAoENiagaraPlacement::ActiveSectors)
                {
                    const auto *ShapeFragment = GASC_AoE::Find<FAoEShapeFragment>(Resolved);
                    if (ShapeFragment && ShapeFragment->Shapes.IsValidIndex(MediaEntry.ShapeIndex))
                        for (int32 SectorIndex : GASC_AoENiagara::ActiveSectors(ShapeFragment->Shapes[MediaEntry.ShapeIndex]))
                        {
                            MediaEntry.RuntimeSectorIndex = SectorIndex;
                            PlacedEntries.Add(MediaEntry);
                        }
                }
                else PlacedEntries.Add(MediaEntry);
            }
            for (const auto &MediaEntry : PlacedEntries)
            {
                TArray<FSoftObjectPath> Paths;
                if (MediaEntry.Kind != EAoEMediaKind::Actor && MediaEntry.Kind != EAoEMediaKind::CameraShake &&
                    !MediaEntry.Asset.IsNull())
                    Paths.Add(MediaEntry.Asset.ToSoftObjectPath());
                if (MediaEntry.Kind == EAoEMediaKind::Actor && !MediaEntry.ActorClass.IsNull())
                    Paths.Add(MediaEntry.ActorClass.ToSoftObjectPath());
                if (MediaEntry.Kind == EAoEMediaKind::CameraShake && !MediaEntry.ShakeClass.IsNull())
                    Paths.Add(MediaEntry.ShakeClass.ToSoftObjectPath());
                if (Paths.IsEmpty())
                    continue;
                const FName EntryId = FragmentEntry.Id;
                const FTransform CapturedTransform = RuntimeState.Transform;
                const int32 Revision = RuntimeState.MediaRevision;
                // End effects use the captured transform and finish independently, even when the same
                // array is configured as lingering for activation or pulses.
                const bool Lingering = PurposeGroup.bLingering && Trigger != EAoETrigger::Ended;
                const bool bFinishNaturally = PurposeGroup.FinishPolicy == EAoEPresentationFinishPolicy::FinishNaturally;
                auto Weak = TWeakObjectPtr<UGASC_AoEInstance>(this);
                auto Play = [Weak, MediaEntry, Paths, Revision, Lingering, bFinishNaturally, Trigger, Preview, EntryId, PurposeKey, EventFrame,
                             CapturedTransform]() {
                    if (!Weak.IsValid())
                        return;
                    auto *Instance = Weak.Get();
                    FAoECPUScope PlaybackScope(Instance, EAoECPUStage::Presentation);
                    auto &State = Instance->Internal();
                    // The instance may have ended or its presentation fragment may have changed while
                    // loading. The captured revision prevents stale assets from restoring replaced visuals.
                    // Evaluate at frame end, not at pulse submission: an ending event can arrive later
                    // in the same frame. A primary event suppresses only this shared array's pulse copy.
                    const uint64 *PreferredFrame = State.PreferredPresentationFrames.Find(PurposeKey);
                    if (Trigger == EAoETrigger::Pulse && PreferredFrame && *PreferredFrame == EventFrame)
                        return;
                    if (State.bSilent ||
                        (Trigger == EAoETrigger::Ended ? State.EndPresentationRevision != Revision : State.MediaRevision != Revision) ||
                        ((Instance->State == EAoEState::Ending || Instance->State == EAoEState::Ended) &&
                         Trigger != EAoETrigger::Ended))
                        return;
                    if (Lingering && Instance->State != EAoEState::Active &&
                        !(Trigger == EAoETrigger::Telegraph && Instance->State == EAoEState::Telegraphing))
                        return;
                    if (Trigger == EAoETrigger::Pulse &&
                        (Instance->State != EAoEState::Active || State.MediaRevision != Revision))
                        return;
                    for (const auto &Path : Paths)
                    {
                        auto *Asset = Path.ResolveObject();
                        if (!Asset)
                            return;
                        Instance->ResidentAssets.AddUnique(Asset);
                    }
                    // Lingering visuals join the current moving AoE; one-shot effects keep the event's
                    // sampled transform, even when asynchronous loading finishes at a later position.
                    FTransform PresentationTransform =
                        MediaEntry.LocalTransform * (Trigger == EAoETrigger::Ended ? State.EndingTransform : (Lingering ? State.Transform : CapturedTransform));
                    auto Snapshot = Instance->GetSnapshot();
                    Snapshot.Transform = Trigger == EAoETrigger::Ended ? State.EndingTransform : (Lingering ? State.Transform : CapturedTransform);
                    if (MediaEntry.Kind == EAoEMediaKind::Niagara)
                        PresentationTransform = GASC_AoENiagara::PlacementTransform(MediaEntry, Snapshot);
                    const FVector Extents = PresentationExtents(Snapshot);
                    if (MediaEntry.bBindBounds &&
                        (MediaEntry.Kind == EAoEMediaKind::StaticMesh ||
                         MediaEntry.Kind == EAoEMediaKind::SkeletalMesh || MediaEntry.Kind == EAoEMediaKind::Actor))
                        PresentationTransform.SetScale3D(MediaEntry.LocalTransform.GetScale3D() * Extents / 100.f);
                    FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(AoEPresentationGround), false);
                    GroundQuery.AddIgnoredActor(Snapshot.Spawn.Owner);
                    GroundQuery.AddIgnoredActor(Snapshot.Spawn.Instigator);
                    for (const auto& PresentationActor : Instance->MediaActors)
                        GroundQuery.AddIgnoredActor(PresentationActor);
                    PresentationTransform = GASC_AoEPresentation::ProjectOntoGround(
                        Instance->GetWorld(), MediaEntry, PresentationTransform, GroundQuery);
                    USceneComponent *Component = nullptr;
                    AActor *Actor = nullptr;
                    switch (MediaEntry.Kind)
                    {
                    case EAoEMediaKind::Niagara: {
                        auto *System = Cast<UNiagaraSystem>(MediaEntry.Asset.Get());
                        if (!System)
                            break;
                        auto *NiagaraComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
                            Instance->GetWorld(), System, PresentationTransform.GetLocation(),
                            PresentationTransform.Rotator(), PresentationTransform.GetScale3D(), !Lingering, false);
                        Component = NiagaraComponent;
                        if (NiagaraComponent)
                        {
                            BindNiagara(NiagaraComponent, MediaEntry, Snapshot);
                            NiagaraComponent->Activate();
                        }
                        break;
                    }
                    case EAoEMediaKind::Audio:
                        Component = UGameplayStatics::SpawnSoundAtLocation(
                            Instance->GetWorld(), Cast<USoundBase>(MediaEntry.Asset.Get()),
                            PresentationTransform.GetLocation(), PresentationTransform.Rotator(), MediaEntry.Intensity);
                        break;
                    case EAoEMediaKind::Decal:
                        Component = UGameplayStatics::SpawnDecalAtLocation(
                            Instance->GetWorld(), Cast<UMaterialInterface>(MediaEntry.Asset.Get()),
                            (MediaEntry.bBindBounds ? Extents : PresentationTransform.GetScale3D() * 100),
                            PresentationTransform.GetLocation(), PresentationTransform.Rotator(),
                            Lingering ? 0 : MediaEntry.Lifetime);
                        break;
                    case EAoEMediaKind::Actor:
                        Actor = Instance->GetWorld()->SpawnActor<AActor>(MediaEntry.ActorClass.Get(),
                                                                         PresentationTransform);
                        if (Actor && Actor->Implements<UGASC_AoEPresentation>())
                            IGASC_AoEPresentation::Execute_ConfigureAoEPresentation(Actor, Instance->GetSnapshot(),
                                                                                    Preview);
                        break;
                    case EAoEMediaKind::StaticMesh:
                    case EAoEMediaKind::SkeletalMesh: {
                        Actor = Instance->GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), PresentationTransform);
                        if (!Actor)
                            break;
                        if (MediaEntry.Kind == EAoEMediaKind::StaticMesh)
                        {
                            auto *MeshComponent = NewObject<UStaticMeshComponent>(Actor);
                            MeshComponent->SetStaticMesh(Cast<UStaticMesh>(MediaEntry.Asset.Get()));
                            Component = MeshComponent;
                        }
                        else
                        {
                            auto *MeshComponent = NewObject<USkeletalMeshComponent>(Actor);
                            MeshComponent->SetSkeletalMeshAsset(Cast<USkeletalMesh>(MediaEntry.Asset.Get()));
                            Component = MeshComponent;
                        }
                        Actor->SetRootComponent(Component);
                        Component->RegisterComponent();
                        Component->SetWorldTransform(PresentationTransform);
                        if (auto *Primitive = Cast<UPrimitiveComponent>(Component))
                            Primitive->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                        break;
                    }
                    case EAoEMediaKind::CameraShake:
                    case EAoEMediaKind::ForceFeedback: {
                        // Each playback has its own source so mixed finish policies cannot stop
                        // another group's feedback. Natural requests retain their normal duration.
                        const FGuid FeedbackSource = Trigger == EAoETrigger::Ended ? FGuid() : FGuid::NewGuid();
                        if (FeedbackSource.IsValid()) State.OwnedFeedback.Add({FeedbackSource, EntryId, bFinishNaturally, Instance->GetWorld()->GetTimeSeconds() + FMath::Max(.01f, MediaEntry.Lifetime)});
                        Instance->GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->SubmitFeedback(
                            MediaEntry, PresentationTransform.GetLocation(), FeedbackSource);
                        break;
                    }
                    }
                    // A presentation actor's configuration callback can synchronously cancel its AoE.
                    // If cleanup ran before this spawn was registered, dispose of the new objects here.
                    if (Trigger != EAoETrigger::Ended &&
                        (State.MediaRevision != Revision || Instance->State == EAoEState::Ended ||
                         Instance->State == EAoEState::Ending))
                    {
                        if (IsValid(Component))
                            Component->DestroyComponent();
                        if (IsValid(Actor))
                            Actor->Destroy();
                        return;
                    }
                    if (auto *Audio = Cast<UAudioComponent>(Component); Audio && MediaEntry.bBindBounds)
                    {
                        FSoundAttenuationSettings Settings;
                        Settings.bAttenuate = true;
                        Settings.AttenuationShapeExtents = FVector(FMath::Max(Extents.X, Extents.Y), 0, 0);
                        Settings.FalloffDistance = FMath::Max(Extents.X, Extents.Y);
                        Audio->AdjustAttenuation(Settings);
                    }
                    // One-shot media is still owned by the AoE and must be stoppable at termination.
                    // Only lingering media follows motion; tracking ownership does not imply attachment.
                    if (Trigger != EAoETrigger::Ended)
                    {
                        if (Component)
                            Instance->MediaComponents.Add(Component);
                        if (Actor)
                            Instance->MediaActors.Add(Actor);
                        if (Component || Actor)
                        {
                            const FAoEInstanceState::FMedia Owned = {Component, Actor, MediaEntry.LocalTransform,
                                EntryId, MediaEntry, bFinishNaturally, Lingering, Instance->GetWorld()->GetTimeSeconds()};
                            State.OwnedMedia.Add(Owned);
                            if (Lingering) State.Media.Add(Owned);
                        }
                    }
                    if (Trigger == EAoETrigger::Ended && (Component || Actor))
                        State.EndingMedia.Add({Component, Actor, MediaEntry.LocalTransform, EntryId, MediaEntry});
                    if (!Lingering && Actor)
                        Actor->SetLifeSpan(FMath::Max(.01f, MediaEntry.Lifetime));
                };
                if (Paths.ContainsByPredicate([](const auto &Path) { return !Path.ResolveObject(); }))
                {
                    // A pulse with unloaded media is discarded; async residency benefits a later pulse.
                    if (Trigger == EAoETrigger::Pulse)
                        RuntimeState.Loads.Add(UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths));
                    else
                        RuntimeState.Loads.Add(UAssetManager::GetStreamableManager().RequestAsyncLoad(
                            Paths, FStreamableDelegate::CreateLambda(Play)));
                }
                else if (Trigger == EAoETrigger::Pulse)
                    GetWorld()->GetSubsystem<UGASC_AoESubsystem>()->QueuePulsePresentation(MoveTemp(Play));
                else
                    Play();
            }
        }
}
void UGASC_AoEInstance::CleanupPresentation(FName OnlyFragment)
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Presentation);
    // Retiring media never authorizes stale async callbacks to spawn another copy.
    if (OnlyFragment.IsNone()) ++Runtime->MediaRevision;
    auto *World = GetWorld();
    const bool bForceImmediate = Runtime->bSilent || !World || World->bIsTearingDown;
    const double Now = World ? World->GetTimeSeconds() : 0;
    if (auto *Subsystem = World ? World->GetSubsystem<UGASC_AoESubsystem>() : nullptr)
    {
        if (OnlyFragment.IsNone()) Subsystem->RemoveFeedback(Handle.Id);
        for (int32 FeedbackIndex = Runtime->OwnedFeedback.Num() - 1; FeedbackIndex >= 0; --FeedbackIndex)
        {
            const auto &Feedback = Runtime->OwnedFeedback[FeedbackIndex];
            if (!OnlyFragment.IsNone() && Feedback.EntryId != OnlyFragment) continue;
            if (bForceImmediate || !Feedback.bFinishNaturally) Subsystem->RemoveFeedback(Feedback.Source);
            Runtime->OwnedFeedback.RemoveAt(FeedbackIndex);
        }
    }
    for (int32 MediaIndex = Runtime->OwnedMedia.Num() - 1; MediaIndex >= 0; --MediaIndex)
    {
        const auto &Media = Runtime->OwnedMedia[MediaIndex];
        if (!OnlyFragment.IsNone() && Media.EntryId != OnlyFragment) continue;
        auto *Component = Media.Component.Get();
        auto *Actor = Media.Actor.Get();
        const bool bFinish = Media.bFinishNaturally && !bForceImmediate;
        if (bFinish)
        {
            // Stop following the AoE but preserve the last world transform. Registered Niagara/audio
            // components own their completion; finite mesh/actor/decal tails use their authored lifetime.
            if (auto *Niagara = Cast<UNiagaraComponent>(Component))
            {
                Niagara->SetAutoDestroy(true);
                if (Niagara->GetAsset() && Niagara->GetAsset()->IsLooping()) Niagara->Deactivate();
                else if (Niagara->IsComplete()) Niagara->DestroyComponent();
            }
            else if (auto *Audio = Cast<UAudioComponent>(Component))
            {
                Audio->bAutoDestroy = true;
                if (Audio->Sound && Audio->Sound->IsLooping()) Audio->FadeOut(.2f, 0.f);
                else if (!Audio->IsPlaying()) Audio->DestroyComponent();
            }
            const float Remaining = Media.bLingering ? Media.Data.Lifetime :
                FMath::Max(0.f, Media.Data.Lifetime - float(Now - Media.SpawnedAt));
            if (Actor) Actor->SetLifeSpan(FMath::Max(.01f, Remaining));
            else if (auto *Decal = Cast<UDecalComponent>(Component)) Decal->SetLifeSpan(FMath::Max(.01f, Remaining));
        }
        else
        {
            if (auto *Audio = Cast<UAudioComponent>(Component)) Audio->Stop();
            if (IsValid(Component)) Component->DestroyComponent();
            if (IsValid(Actor)) Actor->Destroy();
        }
        MediaComponents.Remove(Component);
        MediaActors.Remove(Actor);
        Runtime->OwnedMedia.RemoveAt(MediaIndex);
    }
    Runtime->Media.RemoveAll([&](const auto &Media) { return OnlyFragment.IsNone() || Media.EntryId == OnlyFragment; });
    if (OnlyFragment.IsNone())
    {
        MediaComponents.Reset();
        MediaActors.Reset();
    }
}
void UGASC_AoEInstance::UpdatePresentation()
{
    FAoECPUScope PerformanceScope(this, EAoECPUStage::Presentation);
    MediaComponents.RemoveAll([](const auto &Component) { return !IsValid(Component); });
    MediaActors.RemoveAll([](const auto &Actor) { return !IsValid(Actor); });
    Runtime->OwnedFeedback.RemoveAll([&](const auto &Feedback) { return Feedback.ExpiresAt <= GetWorld()->GetTimeSeconds(); });
    Runtime->OwnedMedia.RemoveAll([](const auto &Media) { return !Media.Component.IsValid() && !Media.Actor.IsValid(); });
    Runtime->EndingMedia.RemoveAll([](const auto &Media) { return !Media.Component.IsValid() && !Media.Actor.IsValid(); });
    for (bool bEnding : {false, true})
    {
    auto Snapshot = GetSnapshot();
    if (bEnding) Snapshot.Transform = Runtime->EndingTransform;
    for (const auto &Media : bEnding ? Runtime->EndingMedia : Runtime->Media)
    {
        FTransform PresentationTransform = Media.Data.Kind == EAoEMediaKind::Niagara
            ? GASC_AoENiagara::PlacementTransform(Media.Data, Snapshot) : Media.Local * Snapshot.Transform;
        if (Media.Data.bBindBounds &&
            (Media.Data.Kind == EAoEMediaKind::StaticMesh || Media.Data.Kind == EAoEMediaKind::SkeletalMesh ||
             Media.Data.Kind == EAoEMediaKind::Actor))
            PresentationTransform.SetScale3D(Media.Local.GetScale3D() * PresentationExtents(Snapshot) / 100.f);
        FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(AoEPresentationGround), false);
        GroundQuery.AddIgnoredActor(Snapshot.Spawn.Owner);
        GroundQuery.AddIgnoredActor(Snapshot.Spawn.Instigator);
        for (const auto& PresentationActor : MediaActors)
            GroundQuery.AddIgnoredActor(PresentationActor);
        PresentationTransform = GASC_AoEPresentation::ProjectOntoGround(
            GetWorld(), Media.Data, PresentationTransform, GroundQuery);
        if (auto *MediaComponent = Media.Component.Get())
        {
            MediaComponent->SetWorldTransform(PresentationTransform);
            if (auto *NiagaraComponent = Cast<UNiagaraComponent>(MediaComponent))
                BindNiagara(NiagaraComponent, Media.Data, Snapshot);
        }
        if (auto *MediaActor = Media.Actor.Get())
        {
            MediaActor->SetActorTransform(PresentationTransform);
            if (MediaActor->Implements<UGASC_AoEPresentation>())
                IGASC_AoEPresentation::Execute_ConfigureAoEPresentation(MediaActor, Snapshot, Runtime->bPreview);
        }
    }
    }
}
