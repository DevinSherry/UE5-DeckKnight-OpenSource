#include "Game/Systems/AoE/GASC_AoERuntime.h"
#if !UE_BUILD_SHIPPING
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "String/LexFromString.h"

namespace
{
void Message(const FString &Text) { UE_LOG(LogTemp, Display, TEXT("AoE: %s"), *Text); }
bool ReadNumber(const FString &Text, float &Value)
{
    return LexTryParseString(Value, *Text) && FMath::IsFinite(Value);
}
bool ReadBool(const FString &Text, bool &Value)
{
    if (Text != TEXT("0") && Text != TEXT("1")) return false;
    Value = Text == TEXT("1");
    return true;
}
AActor *ResolveActor(UWorld *World, const FString &Name)
{
    if (Name.Equals(TEXT("player"), ESearchCase::IgnoreCase))
        return UGameplayStatics::GetPlayerPawn(World, 0);
    AActor *Match = nullptr;
    for (TActorIterator<AActor> ActorIterator(World); ActorIterator; ++ActorIterator)
        if (ActorIterator->GetName().Equals(Name, ESearchCase::IgnoreCase) || ActorIterator->GetPathName() == Name)
        {
            if (Match) { Message(TEXT("Ambiguous actor name; use its full path.")); return nullptr; }
            Match = *ActorIterator;
        }
    if (!Match) Message(TEXT("Actor not found. Use AoE.Actors or player."));
    return Match;
}
TArray<FAssetData> Definitions()
{
    TArray<FAssetData> Assets;
    FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByClass(
        UGASC_AoEDefinition::StaticClass()->GetClassPathName(), Assets, true);
    return Assets;
}
FSoftObjectPath ResolveDefinition(const FString &Name)
{
    FSoftObjectPath Match;
    for (const FAssetData &Asset : Definitions())
        if (Asset.AssetName.ToString().Equals(Name, ESearchCase::IgnoreCase) ||
            Asset.PackageName.ToString() == Name || Asset.GetSoftObjectPath().ToString() == Name)
        {
            if (Match.IsValid()) { Message(TEXT("Ambiguous definition; use the full asset path.")); return {}; }
            Match = Asset.GetSoftObjectPath();
        }
    if (!Match.IsValid()) Message(TEXT("Definition not found in this build. Use AoE.Definitions; packaged assets must be cooked."));
    return Match;
}
void SpawnLoadedDefinition(UWorld *World, AActor *Owner, const FSoftObjectPath &Path,
                           float Level, TOptional<FVector> Position, bool bPreview)
{
    // Never keep a world or actor alive for a debug load. Resolve the owner's position only when
    // loading finishes, so a moving owner does not spawn an AoE at an obsolete command-time location.
    TWeakObjectPtr<UWorld> WeakWorld(World);
    TWeakObjectPtr<AActor> WeakOwner(Owner);
    UAssetManager::GetStreamableManager().RequestAsyncLoad(Path,
        FStreamableDelegate::CreateLambda([WeakWorld, WeakOwner, Path, Level, Position, bPreview]() {
            if (!WeakWorld.IsValid() || WeakWorld->bIsTearingDown || !WeakOwner.IsValid())
            { Message(TEXT("Spawn abandoned: world or owner disappeared during loading.")); return; }
            auto *Definition = Cast<UGASC_AoEDefinition>(Path.ResolveObject());
            auto *Subsystem = WeakWorld->GetSubsystem<UGASC_AoESubsystem>();
            if (!Definition || !Subsystem) { Message(TEXT("Definition load failed.")); return; }
            FAoESpawnRequest Request;
            Request.Definition = Definition;
            Request.Owner = Request.Instigator = WeakOwner.Get();
            Request.EvaluationLevel = Level;
            Request.Transform.SetLocation(Position.IsSet() ? Position.GetValue() : WeakOwner->GetActorLocation());
            if (bPreview)
                Message(TEXT("Preview ID: ") + Subsystem->PreviewTelegraph(Request).Id.ToString());
            else if (auto *Instance = Subsystem->Spawn(Request))
                Message(TEXT("Instance ID: ") + Instance->Handle.Id.ToString() + TEXT(" ") + Instance->LastError);
        }));
    Message(TEXT("Definition load requested."));
}
void Execute(const FString &Command, const TArray<FString> &Arguments, UWorld *World)
{
    auto *Subsystem = World ? World->GetSubsystem<UGASC_AoESubsystem>() : nullptr;
    if (!Subsystem || World->bIsTearingDown) { Message(TEXT("No active gameplay world.")); return; }
    auto Usage = [&Command]() { Message(TEXT("Invalid arguments. Enter: ") + Command + TEXT(" ? (or AoE.Help)")); };
    if (Command == TEXT("AoE.Actors"))
    {
        if (!Arguments.IsEmpty()) { Usage(); return; }
        for (TActorIterator<AActor> ActorIterator(World); ActorIterator; ++ActorIterator)
            Message(ActorIterator->GetName() + TEXT(" | ") + ActorIterator->GetPathName());
        return;
    }
    if (Command == TEXT("AoE.Definitions"))
    {
        if (!Arguments.IsEmpty()) { Usage(); return; }
        for (const FAssetData &Asset : Definitions()) Message(Asset.GetSoftObjectPath().ToString());
        return;
    }
    if (Command == TEXT("AoE.List") || Command == TEXT("AoE.Group.List"))
    {
        AActor *Owner = nullptr, *Instigator = nullptr;
        int32 TeamId = -1;
        bool bActive = false, bPulses = false;
        for (const FString &Argument : Arguments)
        {
            FString Key, Value;
            if (!Argument.Split(TEXT("="), &Key, &Value)) { Usage(); return; }
            if (Key.Equals(TEXT("owner"), ESearchCase::IgnoreCase))
            { Owner = ResolveActor(World, Value); if (!Owner) return; }
            else if (Key.Equals(TEXT("instigator"), ESearchCase::IgnoreCase))
            { Instigator = ResolveActor(World, Value); if (!Instigator) return; }
            else if (Key.Equals(TEXT("team"), ESearchCase::IgnoreCase))
            { if (!LexTryParseString(TeamId, *Value) || TeamId < -1 || TeamId > 255) { Usage(); return; } }
            else if (Key.Equals(TEXT("active"), ESearchCase::IgnoreCase))
            { if (!ReadBool(Value, bActive)) { Usage(); return; } }
            else if (Key.Equals(TEXT("pulses"), ESearchCase::IgnoreCase))
            { if (!ReadBool(Value, bPulses)) { Usage(); return; } }
            else { Usage(); return; }
        }
        if (Command == TEXT("AoE.Group.List"))
        {
            const auto Groups = Subsystem->QueryGroups(bPulses, Instigator, Owner, TeamId, bActive);
            for (const FGuid &GroupId : Groups) Message(TEXT("Group ") + GroupId.ToString());
            Message(FString::Printf(TEXT("%d matching groups (any member or pending ownership)."), Groups.Num()));
        }
        else
        {
            const auto Handles = Subsystem->Query(bPulses, Instigator, Owner, TeamId, bActive);
            for (const FAoEHandle &Handle : Handles)
                if (const auto *Instance = Subsystem->Find(Handle))
                {
                    const auto Snapshot = Instance->GetSnapshot();
                    Message(FString::Printf(TEXT("%s | %s | %s | owner=%s instigator=%s paused=%d"),
                        *Handle.Id.ToString(), *GetNameSafe(Snapshot.Spawn.Definition),
                        *StaticEnum<EAoEState>()->GetNameStringByValue(int64(Snapshot.State)),
                        *GetNameSafe(Snapshot.Context.Owner), *GetNameSafe(Snapshot.Context.Instigator), Snapshot.bPaused));
                }
            Message(FString::Printf(TEXT("%d matching instances."), Handles.Num()));
        }
        return;
    }
    if (Command == TEXT("AoE.Spawn") || Command == TEXT("AoE.Preview"))
    {
        if (Arguments.IsEmpty() || Arguments.Num() > 6) { Usage(); return; }
        const auto Path = ResolveDefinition(Arguments[0]);
        if (!Path.IsValid()) return;
        AActor *Owner = ResolveActor(World, Arguments.Num() >= 2 ? Arguments[1] : TEXT("player"));
        if (!Owner) return;
        float Level = 1;
        TOptional<FVector> Position;
        if (Arguments.Num() == 3 && !ReadNumber(Arguments[2], Level)) { Usage(); return; }
        if (Arguments.Num() == 4) { Usage(); return; }
        if (Arguments.Num() >= 5)
        {
            float PositionX, PositionY, PositionZ;
            if (!ReadNumber(Arguments[2], PositionX) || !ReadNumber(Arguments[3], PositionY) ||
                !ReadNumber(Arguments[4], PositionZ)) { Usage(); return; }
            Position = FVector(PositionX, PositionY, PositionZ);
            if (Arguments.Num() == 6 && !ReadNumber(Arguments[5], Level)) { Usage(); return; }
        }
        SpawnLoadedDefinition(World, Owner, Path, Level, Position, Command == TEXT("AoE.Preview"));
        return;
    }
    if (Command == TEXT("AoE.History.List"))
    {
        if (!Arguments.IsEmpty()) { Usage(); return; }
        for (const auto &Snapshot : Subsystem->History)
            Message(FString::Printf(TEXT("%s | %.2fs | %s | %s"), *Snapshot.Handle.Id.ToString(), Snapshot.Context.Time,
                *GetNameSafe(Snapshot.Spawn.Definition), *StaticEnum<EAoETrigger>()->GetNameStringByValue(int64(Snapshot.Context.Trigger))));
        return;
    }
    if (Command == TEXT("AoE.History.Clear") || Command == TEXT("AoE.Perf.Clear"))
    {
        if (!Arguments.IsEmpty()) { Usage(); return; }
        if (Command == TEXT("AoE.History.Clear")) Subsystem->ClearHistory();
        else { Subsystem->PerformanceOverruns.Reset(); Subsystem->DroppedPerformancePresets = 0; }
        Message(TEXT("Cleared.")); return;
    }
    if (Command == TEXT("AoE.Shapes") || Command == TEXT("AoE.History.Record") || Command == TEXT("AoE.History.Freeze"))
    {
        bool bEnabled;
        if (Arguments.Num() != 1 || !ReadBool(Arguments[0], bEnabled)) { Usage(); return; }
        if (Command == TEXT("AoE.Shapes")) Subsystem->bDrawShapes = bEnabled;
        else if (Command == TEXT("AoE.History.Record")) Subsystem->bRecordHistory = bEnabled;
        else Subsystem->SetHistoryFrozen(bEnabled);
        Message(Command + TEXT(" = ") + Arguments[0]); return;
    }
    if (Command == TEXT("AoE.Perf.BudgetMs"))
    {
        float Budget;
        if (Arguments.Num() != 1 || !ReadNumber(Arguments[0], Budget) || Budget <= 0) { Usage(); return; }
        Subsystem->CPUBudgetMs = Budget;
        Message(TEXT("CPU budget ms = ") + Arguments[0]); return;
    }
    FGuid InstanceId;
    if (Arguments.IsEmpty() || !FGuid::Parse(Arguments[0], InstanceId) || !InstanceId.IsValid()) { Usage(); return; }
    if (Command == TEXT("AoE.Respawn"))
    {
        if (Arguments.Num() > 2) { Usage(); return; }
        // History indexes move as retention expires. Use the full instance GUID and newest retained event.
        for (int32 HistoryIndex = Subsystem->History.Num() - 1; HistoryIndex >= 0; --HistoryIndex)
            if (Subsystem->History[HistoryIndex].Handle.Id == InstanceId)
            {
                const auto Snapshot = Subsystem->History[HistoryIndex];
                AActor *Owner = Arguments.Num() == 2 ? ResolveActor(World, Arguments[1]) : Snapshot.Spawn.Owner.Get();
                if (!IsValid(Owner) || !Snapshot.Spawn.Definition)
                { Message(TEXT("Historical owner/definition unavailable; supply a valid owner.")); return; }
                SpawnLoadedDefinition(World, Owner, FSoftObjectPath(Snapshot.Spawn.Definition),
                                      Snapshot.Spawn.EvaluationLevel, Snapshot.Spawn.Transform.GetLocation(), false);
                return;
            }
        Message(TEXT("No retained history for this instance.")); return;
    }
    if (Command == TEXT("AoE.Group.Cancel"))
    {
        if (Arguments.Num() != 1) { Usage(); return; }
        if (!Subsystem->QueryGroups().Contains(InstanceId)) { Message(TEXT("Unknown group.")); return; }
        Subsystem->CancelGroup(InstanceId); Message(TEXT("Group cancellation requested.")); return;
    }
    FAoEHandle Handle; Handle.Id = InstanceId;
    auto *Instance = Subsystem->Find(Handle);
    if (!Instance) { Message(TEXT("Unknown instance ID in this world.")); return; }
    if (Command == TEXT("AoE.Preview.Stop"))
    {
        if (Arguments.Num() != 1) { Usage(); return; }
        Subsystem->StopPreview(Handle); Message(TEXT("Preview stop requested.")); return;
    }
    if (Instance->State == EAoEState::Ended || Instance->State == EAoEState::Ending)
    { Message(TEXT("Instance is ending or ended.")); return; }
    if (Command == TEXT("AoE.Pause"))
    {
        bool bPaused;
        if (Arguments.Num() != 2 || !ReadBool(Arguments[1], bPaused)) { Usage(); return; }
        Instance->SetPaused(bPaused); Message(TEXT("Pause state updated."));
    }
    else if (Command == TEXT("AoE.Transfer"))
    {
        float Duration;
        if (Arguments.Num() != 3 || !ReadNumber(Arguments[2], Duration) || Duration <= 0) { Usage(); return; }
        AActor *Owner = ResolveActor(World, Arguments[1]);
        if (!Owner) return;
        const FGuid Token = Instance->Transfer(Owner, Owner, Duration);
        Message(Token.IsValid() ? TEXT("Transfer token: ") + Token.ToString() : TEXT("Transfer rejected."));
    }
    else if (Command == TEXT("AoE.Cancel"))
    {
        if (Arguments.Num() > 2) { Usage(); return; }
        const int64 Reason = Arguments.Num() == 2 ? StaticEnum<EAoEEndReason>()->GetValueByNameString(Arguments[1]) : int64(EAoEEndReason::Cancelled);
        if (Reason < 0 || Reason > int64(EAoEEndReason::WorldTeardown)) { Usage(); return; }
        Instance->End(EAoEEndReason(Reason), true); Message(TEXT("Force cancel requested; mandatory warnings still finish first."));
    }
    else
    {
        if (Arguments.Num() != 1) { Usage(); return; }
        if (Command == TEXT("AoE.Pulse")) Message(Instance->ManualPulse() ? TEXT("Pulse accepted.") : TEXT("Pulse rejected."));
        else if (Command == TEXT("AoE.Activate")) Message(Instance->ForceActivate() ? TEXT("Activation accepted.") : TEXT("Activation had no effect."));
        else if (Command == TEXT("AoE.ReleaseSustain")) { Instance->ReleaseSustain(); Message(TEXT("Sustain released.")); }
    }
}
struct FCommandSpec { const TCHAR *Name; const TCHAR *Syntax; };
const FCommandSpec CommandSpecs[] = {
    {TEXT("AoE.List"), TEXT("[owner=<actor>] [instigator=<actor>] [team=-1..255] [active=0|1] [pulses=0|1]")},
    {TEXT("AoE.Group.List"), TEXT("[owner=<actor>] [instigator=<actor>] [team=-1..255] [active=0|1] [pulses=0|1]")},
    {TEXT("AoE.Actors"), TEXT("List actor names and paths; player resolves local player pawn 0.")},
    {TEXT("AoE.Definitions"), TEXT("List available definition asset paths.")},
    {TEXT("AoE.Spawn"), TEXT("<definition> [owner=player] [level] OR <definition> <owner> <x> <y> <z> [level]")},
    {TEXT("AoE.Preview"), TEXT("<definition> [owner=player] [level] OR <definition> <owner> <x> <y> <z> [level]")},
    {TEXT("AoE.Preview.Stop"), TEXT("<instance-guid>")},
    {TEXT("AoE.History.List"), TEXT("List retained event history with instance GUIDs.")},
    {TEXT("AoE.Respawn"), TEXT("<historical-instance-guid> [owner] (current definition, original spawn location/level)")},
    {TEXT("AoE.Pause"), TEXT("<instance-guid> <0|1>")},
    {TEXT("AoE.Pulse"), TEXT("<instance-guid>")},
    {TEXT("AoE.Activate"), TEXT("<instance-guid>")},
    {TEXT("AoE.Cancel"), TEXT("<instance-guid> [Cancelled|Expired|OwnerDestroyed|SourceEnded|TargetLost|Completed|AttachmentLost|PreparationFailed|WorldTeardown]")},
    {TEXT("AoE.Transfer"), TEXT("<instance-guid> <owner> <positive-seconds> (sets both owner and instigator)")},
    {TEXT("AoE.ReleaseSustain"), TEXT("<instance-guid>")},
    {TEXT("AoE.Group.Cancel"), TEXT("<group-guid>")},
    {TEXT("AoE.Shapes"), TEXT("<0|1>")},
    {TEXT("AoE.History.Record"), TEXT("<0|1>")},
    {TEXT("AoE.History.Freeze"), TEXT("<0|1>")},
    {TEXT("AoE.History.Clear"), TEXT("Clear retained history.")},
    {TEXT("AoE.Perf.BudgetMs"), TEXT("<positive-ms>")},
    {TEXT("AoE.Perf.Clear"), TEXT("Clear recorded CPU overruns.")}
};
// RAII registrations are removed on module shutdown; no dangling console callbacks after hot reload.
struct FConsoleRegistrations
{
    TArray<TUniquePtr<FAutoConsoleCommandWithWorldAndArgs>> Commands;
    FConsoleRegistrations()
    {
        for (const FCommandSpec &Spec : CommandSpecs)
        {
            const FString Name(Spec.Name), Syntax(Spec.Syntax);
            Commands.Add(MakeUnique<FAutoConsoleCommandWithWorldAndArgs>(Spec.Name, Spec.Syntax,
                FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([Name, Syntax](const TArray<FString> &Arguments, UWorld *World) {
                    if (Arguments.Num() == 1 && Arguments[0] == TEXT("?")) Message(Name + TEXT(" ") + Syntax);
                    else Execute(Name, Arguments, World);
                })));
        }
        Commands.Add(MakeUnique<FAutoConsoleCommandWithWorldAndArgs>(TEXT("AoE.Help"), TEXT("List AoE console controls."),
            FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &, UWorld *) {
                for (const auto &Spec : CommandSpecs) Message(FString(Spec.Name) + TEXT(" ") + Spec.Syntax);
                Message(TEXT("AoE.Events.WorldText/Feed <0|1>; Duration <seconds>; Filter <All|trigger>; Clear"));
            })));
    }
} ConsoleRegistrations;
}
#endif
