#include "Game/Systems/AoE/GASC_AoEBlueprint.h"
#include "Engine/Engine.h"
#include "Serialization/CustomVersion.h"
#include "Game/Character/Player/GASCoursePlayerCharacter.h"
#include "Game/Character/Components/WeaponInventoryComponent/GASC_WeaponInventoryComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"

USceneComponent *UGASC_AoEBlueprint::ResolveWeaponAnchor(AActor *Actor)
{
    if (auto *Player = Cast<AGASCoursePlayerCharacter>(Actor))
        if (auto *Mesh = Player->ActiveWeaponMeshComponent())
            return Mesh;
    if (Actor)
        if (auto *Inventory = Actor->FindComponentByClass<UGASC_WeaponInventoryComponent>())
            if (auto *Weapon = Inventory->GetPrimaryWeaponObject())
                return Weapon->GetPrimaryWeaponMeshComponent();
    return nullptr;
}
UGASC_AoESubsystem *UGASC_AoEBlueprint::AoESystem(const UObject *Context)
{
    if (!GEngine || !IsValid(Context))
        return nullptr;
    UWorld *CurrentWorld = GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull);
    return CurrentWorld ? CurrentWorld->GetSubsystem<UGASC_AoESubsystem>() : nullptr;
}
UGASC_AoEInstance * UGASC_AoEBlueprint::Prepare(const UObject *WorldContextObject, const FAoESpawnRequest &Request)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->Prepare(Request);
    return nullptr;
}

UGASC_AoEInstance * UGASC_AoEBlueprint::Spawn(const UObject *WorldContextObject, const FAoESpawnRequest &Request)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->Spawn(Request);
    return nullptr;
}

UGASC_AoEInstance * UGASC_AoEBlueprint::Find(const UObject *WorldContextObject, FAoEHandle Handle)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->Find(Handle);
    return nullptr;
}

void UGASC_AoEBlueprint::ClearAndEnd(const UObject *WorldContextObject, FAoEHandle &Handle, EAoEEndReason Reason)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->ClearAndEnd(Handle, Reason);
        return;
    }
    Handle.Id.Invalidate();
}

TArray<FAoEHandle> UGASC_AoEBlueprint::Query(const UObject *WorldContextObject, bool bPulseCapableOnly, AActor *Instigator, AActor *Owner, int32 TeamId, bool bActiveOnly)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->Query(bPulseCapableOnly, Instigator, Owner, TeamId, bActiveOnly);
    return {};
}

TArray<FAoETransferResult> UGASC_AoEBlueprint::TransferAoEs(const UObject *WorldContextObject, const TArray<FAoEHandle> &Handles, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->TransferAoEs(Handles, Owner, Instigator, Duration, SourceAbility);
    return {};
}

TArray<FAoETransferResult> UGASC_AoEBlueprint::TransferAoEsByIds(const UObject *WorldContextObject, const TArray<FGuid> &InstanceIds, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->TransferAoEsByIds(InstanceIds, Owner, Instigator, Duration, SourceAbility);
    return {};
}

void UGASC_AoEBlueprint::ReleaseAoETransfers(const UObject *WorldContextObject, const TArray<FAoETransferResult> &Transfers)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->ReleaseAoETransfers(Transfers);
        return;
    }
}

FGuid UGASC_AoEBlueprint::SpawnGroup(const UObject *WorldContextObject, const FAoEGroupRequest &Request, FAoEBeforeSpawn BeforeSpawn)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->SpawnGroup(Request, BeforeSpawn);
    return {};
}

FAoEGroupSnapshot UGASC_AoEBlueprint::GetGroupSnapshot(const UObject *WorldContextObject, FGuid Group)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->GetGroupSnapshot(Group);
    return {};
}

TArray<FGuid> UGASC_AoEBlueprint::QueryGroups(const UObject *WorldContextObject, bool bPulseCapableOnly, AActor *Instigator, AActor *Owner, int32 TeamId, bool bActiveOnly, bool bIncludePendingSpawns)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->QueryGroups(bPulseCapableOnly, Instigator, Owner, TeamId, bActiveOnly, bIncludePendingSpawns);
    return {};
}

void UGASC_AoEBlueprint::CancelGroup(const UObject *WorldContextObject, FGuid Group)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->CancelGroup(Group);
        return;
    }
}

TArray<FAoEHandle> UGASC_AoEBlueprint::GroupMembers(const UObject *WorldContextObject, FGuid Group)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->GroupMembers(Group);
    return {};
}

FGuid UGASC_AoEBlueprint::TransferGroup(const UObject *WorldContextObject, FGuid Group, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->TransferGroup(Group, Owner, Instigator, Duration, SourceAbility);
    return {};
}

void UGASC_AoEBlueprint::ReleaseGroupTransfer(const UObject *WorldContextObject, FGuid Group, FGuid Token)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->ReleaseGroupTransfer(Group, Token);
        return;
    }
}

FAoEHandle UGASC_AoEBlueprint::PreviewTelegraph(const UObject *WorldContextObject, const FAoESpawnRequest &Request)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
        return Subsystem->PreviewTelegraph(Request);
    return {};
}

void UGASC_AoEBlueprint::StopPreview(const UObject *WorldContextObject, FAoEHandle Handle)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->StopPreview(Handle);
        return;
    }
}

void UGASC_AoEBlueprint::SetHistoryFrozen(const UObject *WorldContextObject, bool bFrozen)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->SetHistoryFrozen(bFrozen);
        return;
    }
}

void UGASC_AoEBlueprint::ClearHistory(const UObject *WorldContextObject)
{
    if (UGASC_AoESubsystem *Subsystem = AoESystem(WorldContextObject))
    {
        Subsystem->ClearHistory();
        return;
    }
}

FAoEFragmentEntry UGASC_AoEBlueprint::MakeFragment(FName Id, const FInstancedStruct &Data)
{
    FAoEFragmentEntry FragmentEntry;
    FragmentEntry.Id = Id;
    FragmentEntry.Data = Data;
    return FragmentEntry;
}
bool UGASC_AoEBlueprint::ReadFragment(UGASC_AoEInstance *Instance, FName Id, FInstancedStruct &Data)
{
    if (Instance)
        for (const auto &FragmentEntry : Instance->GetFragments())
            if (FragmentEntry.Id == Id)
            {
                Data = FragmentEntry.Data;
                return true;
            }
    Data.Reset();
    return false;
}
UGASC_SpawnAoEAsync *UGASC_SpawnAoEAsync::SpawnAoEAndObserve(UObject *WorldContextObject,
                                                             const FAoESpawnRequest &SpawnRequest)
{
    auto *AsyncAction = NewObject<UGASC_SpawnAoEAsync>();
    AsyncAction->Context = WorldContextObject;
    AsyncAction->SpawnRequest = SpawnRequest;
    AsyncAction->RegisterWithGameInstance(WorldContextObject);
    return AsyncAction;
}
void UGASC_SpawnAoEAsync::Activate()
{
    auto *Subsystem = UGASC_AoEBlueprint::AoESystem(Context);
    if (!Subsystem)
    {
        Failed.Broadcast(FAoEContext());
        SetReadyToDestroy();
        return;
    }
    Instance = Subsystem->Prepare(SpawnRequest);
    Instance->OnEvent.AddDynamic(this, &UGASC_SpawnAoEAsync::Receive);
    Instance->OnTerminated.AddWeakLambda(this, [this]() {
        if (Instance)
            Instance->OnEvent.RemoveAll(this);
        SetReadyToDestroy();
    });
    if (!Instance->Start() && Instance->State != EAoEState::Ended)
    {
        FAoEContext FailureContext;
        FailureContext.Handle = Instance->Handle;
        FailureContext.TargetStatus = EAoETargetStatus::Failed;
        Failed.Broadcast(FailureContext);
        Instance->OnEvent.RemoveAll(this);
        SetReadyToDestroy();
    }
}
void UGASC_SpawnAoEAsync::Receive(const FAoEContext &EventContext)
{
    switch (EventContext.Trigger)
    {
    case EAoETrigger::Activation:
        Activated.Broadcast(EventContext);
        break;
    case EAoETrigger::Pulse:
        PulseResolved.Broadcast(EventContext);
        break;
    case EAoETrigger::Telegraph:
        TelegraphStarted.Broadcast(EventContext);
        break;
    case EAoETrigger::OwnershipChanged:
        OwnershipChanged.Broadcast(EventContext);
        break;
    case EAoETrigger::Ended:
        if (EventContext.EndReason == EAoEEndReason::PreparationFailed)
            Failed.Broadcast(EventContext);
        else
            Ended.Broadcast(EventContext);
        if (EventContext.bTerminal)
        {
            if (Instance)
                Instance->OnEvent.RemoveAll(this);
            SetReadyToDestroy();
        }
        break;
    default:
        break;
    }
}
UGASC_AoEInstance *UGASC_AoEHostComponent::SpawnAoE()
{
    auto *Subsystem = UGASC_AoEBlueprint::AoESystem(this);
    if (!Subsystem)
        return nullptr;
    auto RequestToSpawn = SpawnRequest;
    if (!RequestToSpawn.Owner)
        RequestToSpawn.Owner = GetOwner();
    if (!RequestToSpawn.Instigator)
        RequestToSpawn.Instigator = GetOwner();
    RequestToSpawn.Transform = SpawnRequest.Transform * GetOwner()->GetActorTransform();
    Instance = Subsystem->Prepare(RequestToSpawn);
    Instance->OnEvent.AddDynamic(this, &UGASC_AoEHostComponent::Receive);
    Instance->Start();
    return Instance;
}
namespace
{
USceneComponent *ResolveAnchor(USkeletalMeshComponent *Mesh, FName Name, bool Weapon)
{
    if (!Mesh)
        return nullptr;
    if (!Weapon && Name.IsNone())
        return Mesh;
    if (Weapon && Name.IsNone())
        return UGASC_AoEBlueprint::ResolveWeaponAnchor(Mesh->GetOwner());
    TArray<AActor *> Actors;
    Actors.Add(Mesh->GetOwner());
    if (Mesh->GetOwner())
        Mesh->GetOwner()->GetAttachedActors(Actors, false, true);
    for (AActor *AttachedActor : Actors)
        if (AttachedActor)
        {
            TArray<UMeshComponent *> Components;
            AttachedActor->GetComponents(Components);
            for (auto *SceneComponent : Components)
                if ((!Weapon || SceneComponent != Mesh) &&
                    (Name.IsNone() || SceneComponent->GetFName() == Name || SceneComponent->ComponentHasTag(Name)))
                    return SceneComponent;
        }
    return nullptr;
}
FAoESpawnRequest MakeNotifyRequest(USkeletalMeshComponent *Mesh, UGASC_AoEDefinition *Definition, FName Socket,
                                   FName Name, bool Weapon, bool Follow, float Level)
{
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = Definition;
    SpawnRequest.Owner = SpawnRequest.Instigator = Mesh->GetOwner();
    SpawnRequest.Anchor = ResolveAnchor(Mesh, Name, Weapon);
    SpawnRequest.Socket = Socket;
    SpawnRequest.bFollow = Follow;
    SpawnRequest.bWeaponAttachment = Weapon;
    SpawnRequest.EvaluationLevel = Level;
    if (SpawnRequest.Anchor && !Socket.IsNone() && !SpawnRequest.Anchor->DoesSocketExist(Socket))
        SpawnRequest.Anchor = nullptr;
    if (SpawnRequest.Anchor && !Follow)
        SpawnRequest.Transform = SpawnRequest.Anchor->GetSocketTransform(Socket);
    return SpawnRequest;
}
int32 MontageId(const FAnimNotifyEventReference &EventReference)
{
    auto *MontageContext = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    return MontageContext ? MontageContext->MontageInstanceID : INDEX_NONE;
}
} // namespace
namespace
{
const FGuid AoENotifyVersionGuid(0x60BC3A12, 0x579B45C1, 0x9A0741D2, 0xBB38EDFA);
constexpr int32 SeparateCharacterSocketVersion = 1;
FCustomVersionRegistration AoENotifyVersion(AoENotifyVersionGuid, SeparateCharacterSocketVersion, TEXT("AoENotifyVersion"));
void InitializeInlineDefinition(UGASC_AoEDefinition *InlineDefinition)
{
    FAoEShapeFragment Shape;
    Shape.Shapes.AddDefaulted();
    FAoELifetimeFragment Lifetime;
    InlineDefinition->Fragments = {GASC_AoE::Make(TEXT("Shape"), Shape), GASC_AoE::Make(TEXT("Lifetime"), Lifetime)};
}
}
UGASC_AoENotify::UGASC_AoENotify()
{
    InlineDefinition = CreateDefaultSubobject<UGASC_AoEDefinition>(TEXT("InlineAoEDefinition"));
    InitializeInlineDefinition(InlineDefinition);
}
UGASC_AoENotifyState::UGASC_AoENotifyState()
{
    InlineDefinition = CreateDefaultSubobject<UGASC_AoEDefinition>(TEXT("InlineAoEDefinition"));
    InitializeInlineDefinition(InlineDefinition);
}
void UGASC_AoENotify::Serialize(FArchive &Archive)
{
    Archive.UsingCustomVersion(AoENotifyVersionGuid);
    Super::Serialize(Archive);
    if (Archive.IsLoading() && Archive.IsPersistent())
        bMigrateLegacySocket = Archive.CustomVer(AoENotifyVersionGuid) < SeparateCharacterSocketVersion;
}
void UGASC_AoENotifyState::Serialize(FArchive &Archive)
{
    Archive.UsingCustomVersion(AoENotifyVersionGuid);
    Super::Serialize(Archive);
    if (Archive.IsLoading() && Archive.IsPersistent())
        bMigrateLegacySocket = Archive.CustomVer(AoENotifyVersionGuid) < SeparateCharacterSocketVersion;
}
void UGASC_AoENotify::PostLoad()
{
    Super::PostLoad();
    // Older assets stored both character and weapon names in Socket. Only migrate old archives;
    // an intentionally empty character attachment in a new asset must remain empty after reload.
    if (bMigrateLegacySocket && !bWeapon)
        CharacterSocket = Socket;
    bMigrateLegacySocket = false;
}
void UGASC_AoENotifyState::PostLoad()
{
    Super::PostLoad();
    if (bMigrateLegacySocket && !bWeapon)
        CharacterSocket = Socket;
    bMigrateLegacySocket = false;
}
void UGASC_AoENotify::Notify(USkeletalMeshComponent *MeshComponent, UAnimSequenceBase *Animation,
                             const FAnimNotifyEventReference &EventReference)
{
    Super::Notify(MeshComponent, Animation, EventReference);
    if (!MeshComponent || !MeshComponent->GetWorld())
        return;
    if (auto *Subsystem = MeshComponent->GetWorld()->GetSubsystem<UGASC_AoESubsystem>())
    {
        auto SpawnRequest =
            MakeNotifyRequest(MeshComponent, GetAoEDefinition(), GetAttachmentSocket(), ComponentNameOrTag, bWeapon, bFollow, EvaluationLevel);
        if (SpawnRequest.Anchor)
            Subsystem->Spawn(SpawnRequest);
    }
}
void UGASC_AoENotifyState::NotifyBegin(USkeletalMeshComponent *MeshComponent, UAnimSequenceBase *Animation,
                                       float Duration, const FAnimNotifyEventReference &EventReference)
{
    Super::NotifyBegin(MeshComponent, Animation, Duration, EventReference);
    if (!MeshComponent || !MeshComponent->GetWorld() || !EventReference.GetNotify())
        return;
    Windows.RemoveAll(
        [](const auto &NotifyWindow) { return !NotifyWindow.Mesh.IsValid() || !NotifyWindow.Instance.IsValid(); });
    if (auto *Subsystem = MeshComponent->GetWorld()->GetSubsystem<UGASC_AoESubsystem>())
    {
        auto SpawnRequest =
            MakeNotifyRequest(MeshComponent, GetAoEDefinition(), GetAttachmentSocket(), ComponentNameOrTag, bWeapon, bFollow, EvaluationLevel);
        if (SpawnRequest.Anchor)
            Windows.Add({MeshComponent, Subsystem->Spawn(SpawnRequest), *EventReference.GetNotify(),
                         MontageId(EventReference)});
    }
}
void UGASC_AoENotifyState::NotifyEnd(USkeletalMeshComponent *MeshComponent, UAnimSequenceBase *Animation,
                                     const FAnimNotifyEventReference &EventReference)
{
    Super::NotifyEnd(MeshComponent, Animation, EventReference);
    // Notify objects can be shared across actors and overlapping montage plays. Match the mesh,
    // notify event and montage instance so ending one window cannot terminate another actor's AoE.
    for (int32 WindowIndex = Windows.Num() - 1; WindowIndex >= 0; --WindowIndex)
        if (Windows[WindowIndex].Mesh == MeshComponent && EventReference.GetNotify() &&
            Windows[WindowIndex].Event == *EventReference.GetNotify() &&
            Windows[WindowIndex].MontageId == MontageId(EventReference))
        {
            if (auto *Instance = Windows[WindowIndex].Instance.Get())
            {
                if (!bPersistAfterState)
                    Instance->End(EAoEEndReason::SourceEnded);
                else if (bFreezeAfterState)
                    Instance->FreezeInWorld();
            }
            Windows.RemoveAt(WindowIndex);
        }
}
