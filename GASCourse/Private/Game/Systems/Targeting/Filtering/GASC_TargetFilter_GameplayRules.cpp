#include "Game/Systems/Targeting/Filtering/GASC_TargetFilter_GameplayRules.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Containers/SortedMap.h"
#include "EngineUtils.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Game/Systems/Targeting/AreaofEffect/GASC_TargetFilter_ActorClass.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagAssetInterface.h"
#include "GenericTeamAgentInterface.h"
#include "Misc/ScopeExit.h"
#include "TargetingSystem/TargetingPreset.h"
#include "TargetingSystem/TargetingSubsystem.h"

namespace
{
// Entries exist only during a synchronous AoE request, and are removed even if execution fails.
TSortedMap<FTargetingRequestHandle, TMap<TWeakObjectPtr<AActor>, FString>> RejectionReasons;
FGameplayTagContainer OwnedTags(AActor *Actor)
{
    FGameplayTagContainer Tags;
    if (auto *ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor))
        ASC->GetOwnedGameplayTags(Tags);
    else if (auto *Interface = Cast<IGameplayTagAssetInterface>(Actor))
        Interface->GetOwnedGameplayTags(Tags);
    return Tags;
}
int32 TeamId(AActor *Actor)
{
    auto *Team = Cast<IGenericTeamAgentInterface>(Actor);
    if (!Team)
        if (auto *Pawn = Cast<APawn>(Actor))
            Team = Cast<IGenericTeamAgentInterface>(Pawn->GetController());
    return Team ? Team->GetGenericTeamId().GetId() : 255;
}
} // namespace
bool UGASC_TargetFilter_GameplayRule::ShouldFilterTarget(const FTargetingRequestHandle &H,
                                                         const FTargetingDefaultResultData &T) const
{
    const FString Reason = RejectionReason(H, T);
    if (!Reason.IsEmpty())
        if (auto *Reasons = RejectionReasons.Find(H))
            Reasons->FindOrAdd(T.HitResult.GetActor()) = Reason;
    return !Reason.IsEmpty();
}
FString UGASC_TargetFilter_GameplayRule::GetEvaluationDebugTargetInfo_Implementation(
    const FTargetingRequestHandle &, const FTargetingDefaultResultData &, bool bFiltered) const
{
    return FString::Printf(TEXT("%s: %s"), *GetClass()->GetName(), bFiltered ? TEXT("Rejected") : TEXT("Passed"));
}
FString UGASC_TargetFilter_Team::RejectionReason(const FTargetingRequestHandle &H,
                                                 const FTargetingDefaultResultData &T) const
{
    const auto *Context = FTargetingSourceContext::Find(H);
    AActor *Actor = T.HitResult.GetActor();
    if (bUseTargetInstigator && Actor)
        Actor = Actor->GetInstigator();
    const int32 SourceTeam = TeamId(Context ? Context->InstigatorActor.Get() : nullptr), TargetTeam = TeamId(Actor);
    const bool Pass =
        Rule == EAoETeamRule::Any ||
        (Rule == EAoETeamRule::Friendly && SourceTeam != 255 && SourceTeam == TargetTeam) ||
        (Rule == EAoETeamRule::Hostile && SourceTeam != 255 && TargetTeam != 255 && SourceTeam != TargetTeam) ||
        (Rule == EAoETeamRule::Explicit && TeamIds.Contains(TargetTeam));
    return Pass ? FString() : TEXT("Team ID");
}
UGASC_TargetFilter_Alive::UGASC_TargetFilter_Alive()
{
    DeathTag = Status_Death;
}
FString UGASC_TargetFilter_Alive::RejectionReason(const FTargetingRequestHandle &,
                                                  const FTargetingDefaultResultData &T) const
{
    return OwnedTags(T.HitResult.GetActor()).HasTag(DeathTag) ? TEXT("Dead") : FString();
}
FString UGASC_TargetFilter_TagQuery::RejectionReason(const FTargetingRequestHandle &,
                                                     const FTargetingDefaultResultData &T) const
{
    AActor *Actor = T.HitResult.GetActor();
    if (bUseTargetInstigator && Actor)
        Actor = Actor->GetInstigator();
    return Query.IsEmpty() || Query.Matches(OwnedTags(Actor)) ? FString() : TEXT("Gameplay tag query");
}
FString UGASC_TargetFilter_EnvironmentVisibility::RejectionReason(const FTargetingRequestHandle &H,
                                                                  const FTargetingDefaultResultData &T) const
{
    const auto *Context = FTargetingSourceContext::Find(H);
    AActor *Target = T.HitResult.GetActor();
    if (!Context || !IsValid(Target) || !Target->GetWorld())
        return TEXT("Visibility context unavailable");
    FCollisionQueryParams Params(SCENE_QUERY_STAT(TargetPresetEnvironmentVisibility), false);
    Params.AddIgnoredActor(Target);
    Params.AddIgnoredActor(Context->SourceActor.Get());
    Params.AddIgnoredActor(Context->InstigatorActor.Get());
    for (TActorIterator<APawn> It(Target->GetWorld()); It; ++It)
        Params.AddIgnoredActor(*It);
    return Target->GetWorld()->LineTraceTestByChannel(T.HitResult.Location,
                                                      Context->SourceLocation + FVector(0, 0, EpicenterOffsetZ),
                                                      EnvironmentChannel, Params)
               ? TEXT("Environment visibility blocked")
               : FString();
}
void GASC_AoETargeting::FilterCandidates(UWorld *World, UObject *Source, AActor *Owner, AActor *Instigator,
                                         const FVector &Epicenter, const FAoESelectionFragment &Selection,
                                         TArray<FAoETargetRecord> &Candidates, TArray<FAoETargetRecord> &Rejected,
                                         bool bProjectile)
{
    UTargetingPreset *Preset = Selection.TargetPreset.Get();
    // Old serialized rules are translated to the same native processors. New fragments have no legacy rules.
    const bool Legacy = Selection.bIgnoreDead || !Selection.Classes.IsEmpty() ||
                        Selection.TeamRule != EAoETeamRule::Any || !Selection.TagQuery.IsEmpty() ||
                        Selection.bLineOfSight;
    if (Selection.TargetPreset.IsNull() && !Legacy)
        return;
    auto *TS = UTargetingSubsystem::Get(World);
    if (!TS || (!Selection.TargetPreset.IsNull() && !Preset))
    {
        for (auto &T : Candidates)
        {
            T.Reason = TEXT("Target preset unavailable");
            Rejected.Add(T);
        }
        Candidates.Reset();
        return;
    }
    // Local task set keeps inherited preset tasks unchanged. NewObject is needed only for legacy assets.
    FTargetingTaskSet Tasks;
    if (Legacy)
    {
        if (Selection.bIgnoreDead)
            Tasks.Tasks.Add(NewObject<UGASC_TargetFilter_Alive>());
        if (!Selection.Classes.IsEmpty())
        {
            auto *Task = NewObject<UGASC_TargetFilter_ActorClass>();
            for (auto Class : Selection.Classes)
                Task->AddRequiredActorClassFilter(Class.Get());
            Tasks.Tasks.Add(Task);
        }
        if (Selection.TeamRule != EAoETeamRule::Any)
        {
            auto *Task = NewObject<UGASC_TargetFilter_Team>();
            Task->Rule = Selection.TeamRule;
            Task->TeamIds = Selection.TeamIds;
            Task->bUseTargetInstigator = bProjectile;
            Tasks.Tasks.Add(Task);
        }
        if (!Selection.TagQuery.IsEmpty())
        {
            auto *Task = NewObject<UGASC_TargetFilter_TagQuery>();
            Task->Query = Selection.TagQuery;
            Task->bUseTargetInstigator = bProjectile;
            Tasks.Tasks.Add(Task);
        }
        if (Selection.bLineOfSight)
        {
            auto *Task = NewObject<UGASC_TargetFilter_EnvironmentVisibility>();
            Task->EpicenterOffsetZ = Selection.LOSOffsetZ;
            Task->EnvironmentChannel = Selection.EnvironmentChannel;
            Tasks.Tasks.Add(Task);
        }
    }
    if (Preset)
        Tasks.Tasks.Append(Preset->GetTargetingTaskSet()->Tasks);
    FTargetingSourceContext Context;
    Context.SourceActor = Owner;
    Context.InstigatorActor = Instigator;
    Context.SourceLocation = Epicenter;
    Context.SourceObject = Source;
    // Seed the request with shape/visibility candidates. Preset filters refine that set; the temporary
    // request and rejection diagnostics must be released together, including early scope exits.
    auto TargetRequestHandle =
        UTargetingSubsystem::MakeTargetRequestHandle(Preset ? Preset : GetDefault<UTargetingPreset>(), Context);
    // MakeTargetRequestHandle accepts a null preset; supply the compatibility task set explicitly.
    FTargetingTaskSet::FindOrAdd(TargetRequestHandle) = &Tasks;
    RejectionReasons.Add(TargetRequestHandle);
    ON_SCOPE_EXIT
    {
        RejectionReasons.Remove(TargetRequestHandle);
        UTargetingSubsystem::ReleaseTargetRequestHandle(TargetRequestHandle);
    };
    auto &Results = FTargetingDefaultResultsSet::FindOrAdd(TargetRequestHandle).TargetResults;
    for (const auto &TargetRecord : Candidates)
    {
        FTargetingDefaultResultData TargetResult;
        TargetResult.HitResult = TargetRecord.Hit;
        TargetResult.HitResult.Location = TargetRecord.TargetCenter;
        Results.Add(TargetResult);
    }
    TS->ExecuteTargetingRequestWithHandle(TargetRequestHandle);
    TMap<AActor *, int32> Order;
    const auto *FinalResults = FTargetingDefaultResultsSet::Find(TargetRequestHandle);
    if (FinalResults)
        for (int32 Index = 0; Index < FinalResults->TargetResults.Num(); ++Index)
            Order.FindOrAdd(FinalResults->TargetResults[Index].HitResult.GetActor(), Index);
    for (int32 Index = Candidates.Num() - 1; Index >= 0; --Index)
        if (!Order.Contains(Candidates[Index].Target))
        {
            auto TargetRecord = Candidates[Index];
            TargetRecord.Reason = RejectionReasons.FindChecked(TargetRequestHandle).FindRef(TargetRecord.Target.Get());
            if (TargetRecord.Reason.IsEmpty())
                TargetRecord.Reason = TEXT("Target preset");
            Rejected.Add(MoveTemp(TargetRecord));
            Candidates.RemoveAt(Index);
        }
    Candidates.StableSort([&](const auto &LeftTarget, const auto &RightTarget) {
        return Order.FindChecked(LeftTarget.Target) < Order.FindChecked(RightTarget.Target);
    });
}
