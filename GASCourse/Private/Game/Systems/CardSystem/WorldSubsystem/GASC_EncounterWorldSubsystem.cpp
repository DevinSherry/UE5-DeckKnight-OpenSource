#include "Game/Systems/CardSystem/WorldSubsystem/GASC_EncounterWorldSubsystem.h"

#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#include "Game/Character/Player/GASCoursePlayerState.h"
#include "Game/Systems/CardSystem/CardSystemGlobalSettings.h"
#include "Game/Systems/CardSystem/Components/GASC_CardCombatComponent.h"
#include "Game/Systems/CardSystem/Components/GASC_CardSystem_CardManager.h"
#include "Game/Systems/CardSystem/Definitions/CardDefinition.h"
#include "Game/Systems/CardSystem/Fragments/CardAbilitySetFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardDescriptionFragment.h"
#include "Game/Systems/CardSystem/Fragments/CardPresentationFragment.h"


void UGASC_EncounterWorldSubsystem::Initialize(
    FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
}

void UGASC_EncounterWorldSubsystem::Deinitialize()
{
    // Prevent new work and invalidate outstanding callbacks.
    bShuttingDown = true;
    ++PreparationGeneration;

    bPreparingEncounter = false;
    bEndingEncounter = true;

    if (UGASC_CardCombatComponent* CardCombat =
            PendingCardCombatComponent.Get())
    {
        CardCombat->OnCardCombatEnded.RemoveDynamic(
            this,
            &ThisClass::HandleCardCombatEnded);
    }

    // Detach before cancellation can invoke external code.
    TSharedPtr<FStreamableHandle> Handle =
        MoveTemp(EncounterAssetLoadHandle);

    EncounterAssetLoadHandle.Reset();

    if (Handle.IsValid())
    {
        Handle->CancelHandle();
        Handle.Reset();
    }

    PreparedStartingDeck.Reset();
    PendingCardCombatComponent.Reset();

    bEncounterActive = false;
    bPreparationCancellationRequested = false;

    // Shutdown does not publish ordinary encounter-completion events.
    OnEncounterStartedEvent.Clear();
    OnEncounterEndedEvent.Clear();

    Super::Deinitialize();
}

bool UGASC_EncounterWorldSubsystem::ShouldCreateSubsystem(
    UObject* Outer) const
{
    return Super::ShouldCreateSubsystem(Outer);
}

void UGASC_EncounterWorldSubsystem::OnWorldBeginPlay(
    UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
}

void UGASC_EncounterWorldSubsystem::OnEncounterStarted_Implementation()
{
    UWorld* World = GetWorld();

    if (bShuttingDown ||
        !World ||
        World->bIsTearingDown ||
        !bEncounterActive ||
        bEndingEncounter)
    {
        return;
    }

    OnEncounterStartedEvent.Broadcast();
}

void UGASC_EncounterWorldSubsystem::StartEncounter()
{
    UWorld* World = GetWorld();

    if (bShuttingDown ||
        !World ||
        World->bIsTearingDown ||
        bPreparingEncounter ||
        bEncounterActive ||
        bEndingEncounter)
    {
        return;
    }

    if (!PreparePlayerDeck())
    {
        FailEncounterPreparation(
            TEXT("Player card data is unavailable."));
        return;
    }

    bPreparingEncounter = true;
    bPreparationCancellationRequested = false;
    ++PreparationGeneration;

    if (!BeginEncounterAssetLoad())
    {
        FailEncounterPreparation(
            TEXT("Could not begin the encounter asset request."));
    }
}

bool UGASC_EncounterWorldSubsystem::PreparePlayerDeck()
{
    UWorld* World = GetWorld();

    if (bShuttingDown || !World || World->bIsTearingDown)
    {
        return false;
    }

    APlayerController* PlayerController =
        World->GetFirstPlayerController();

    if (!IsValid(PlayerController))
    {
        return false;
    }

    AGASCoursePlayerState* PlayerState =
        PlayerController->GetPlayerState<AGASCoursePlayerState>();

    if (!IsValid(PlayerState))
    {
        return false;
    }

    const UGASC_CardSystem_CardManager* CardManager =
        PlayerState->GetCardSystemCardManager();

    UGASC_CardCombatComponent* CardCombat =
        PlayerState->GetCardCombatComponent();

    if (!IsValid(CardManager) || !IsValid(CardCombat))
    {
        return false;
    }

    const TArray<FCardStartingDeckEntry>& PlayerDeck =
        CardManager->GetPlayerDeck();

    if (PlayerDeck.IsEmpty())
    {
        return false;
    }

    for (const FCardStartingDeckEntry& Entry : PlayerDeck)
    {
        if (!IsValid(Entry.CardDefinition.Get()))
        {
            return false;
        }
    }

    PreparedStartingDeck = PlayerDeck;
    PendingCardCombatComponent = CardCombat;

    return true;
}

bool UGASC_EncounterWorldSubsystem::CollectEncounterAssetPaths(
    TArray<FSoftObjectPath>& OutPaths) const
{
    OutPaths.Reset();

    TSet<FSoftObjectPath> UniquePaths;
    TSet<const UCardDefinition*> VisitedDefinitions;

    const UCardSystemGlobalSettings* Settings =
        GetDefault<UCardSystemGlobalSettings>();

    if (!Settings || Settings->CardPlayCostGameplayEffect.IsNull())
    {
        return false;
    }

    UniquePaths.Add(
        Settings->CardPlayCostGameplayEffect.ToSoftObjectPath());

    for (const FCardStartingDeckEntry& Entry : PreparedStartingDeck)
    {
        const UCardDefinition* Definition = Entry.CardDefinition.Get();

        if (!IsValid(Definition))
        {
            return false;
        }

        if (VisitedDefinitions.Contains(Definition))
        {
            continue;
        }

        VisitedDefinitions.Add(Definition);

        bool bFound = false;

        const UCardAbilitySetFragment* AbilityFragment =
            Cast<UCardAbilitySetFragment>(
                Definition->GetCardFragmentClass(
                    UCardAbilitySetFragment::StaticClass(),
                    bFound));

        if (!bFound || !IsValid(AbilityFragment))
        {
            return false;
        }

        for (const auto& Ability : AbilityFragment->GetCardAbilities())
        {
            if (Ability.IsNull())
            {
                return false;
            }

            UniquePaths.Add(Ability.ToSoftObjectPath());
        }

        for (const auto& Effect : AbilityFragment->GetCardEffects())
        {
            if (Effect.IsNull())
            {
                return false;
            }

            UniquePaths.Add(Effect.ToSoftObjectPath());
        }

        const UCardPresentationFragment* Presentation =
            Cast<UCardPresentationFragment>(
                Definition->GetCardFragmentClass(
                    UCardPresentationFragment::StaticClass(),
                    bFound));

        if (Presentation)
        {
            bool bRowFound = false;

            const FCardPresentationRow Row =
                Presentation->GetCardPresentationRow(bRowFound);

            if (!bRowFound)
            {
                return false;
            }

            if (!Row.CardIconTexture.IsNull())
            {
                UniquePaths.Add(
                    Row.CardIconTexture.ToSoftObjectPath());
            }

            if (!Row.CardArtworkTexture.IsNull())
            {
                UniquePaths.Add(
                    Row.CardArtworkTexture.ToSoftObjectPath());
            }
        }

        const UCardDescriptionFragment* Description =
            Cast<UCardDescriptionFragment>(
                Definition->GetCardFragmentClass(
                    UCardDescriptionFragment::StaticClass(),
                    bFound));

        if (Description)
        {
            const auto Provider =
                Description->GetCardDescriptionProviderClass();

            if (!Provider.IsNull())
            {
                UniquePaths.Add(Provider.ToSoftObjectPath());
            }
        }
    }

    OutPaths = UniquePaths.Array();
    return true;
}

bool UGASC_EncounterWorldSubsystem::BeginEncounterAssetLoad()
{
    if (bShuttingDown ||
        !bPreparingEncounter ||
        bPreparationCancellationRequested ||
        EncounterAssetLoadHandle.IsValid())
    {
        return false;
    }

    TArray<FSoftObjectPath> Paths;

    if (!CollectEncounterAssetPaths(Paths))
    {
        return false;
    }

    EncounterAssetLoadHandle =
        UAssetManager::GetStreamableManager().RequestAsyncLoad(
            Paths,
            FStreamableDelegate::CreateUObject(
                this,
                &ThisClass::OnEncounterAssetsLoaded,
                PreparationGeneration),
            FStreamableManager::DefaultAsyncLoadPriority,
            false,
            true,
            TEXT("DeckKnight_EncounterCards"));

    if (!EncounterAssetLoadHandle.IsValid())
    {
        return false;
    }

    // The member is assigned before completion can execute.
    EncounterAssetLoadHandle->StartStalledHandle();

    return true;
}

void UGASC_EncounterWorldSubsystem::OnEncounterAssetsLoaded(
    uint64 RequestGeneration)
{
    UWorld* World = GetWorld();

    if (bShuttingDown ||
        !World ||
        World->bIsTearingDown ||
        RequestGeneration != PreparationGeneration ||
        !bPreparingEncounter ||
        bPreparationCancellationRequested)
    {
        return;
    }

    if (!EncounterAssetLoadHandle.IsValid() ||
        EncounterAssetLoadHandle->WasCanceled() ||
        !EncounterAssetLoadHandle->HasLoadCompleted())
    {
        FailEncounterPreparation(
            TEXT("Asset request did not complete."));
        return;
    }

    TArray<UObject*> LoadedAssets;
    EncounterAssetLoadHandle->GetLoadedAssets(LoadedAssets);

    if (LoadedAssets.IsEmpty())
    {
        FailEncounterPreparation(
            TEXT("No encounter assets were loaded."));
        return;
    }

    for (UObject* Asset : LoadedAssets)
    {
        if (!IsValid(Asset))
        {
            FailEncounterPreparation(
                TEXT("One or more encounter assets failed to load."));
            return;
        }
    }

    UGASC_CardCombatComponent* CardCombat =
        PendingCardCombatComponent.Get();

    if (!IsValid(CardCombat))
    {
        FailEncounterPreparation(
            TEXT("The player's Card Combat Component is unavailable."));
        return;
    }

    bool bInitialized = false;

    {
        TGuardValue<bool> InitializationGuard(
            bInitializingCardCombat,
            true);

        // MVP default: start at Maximum Card Points.
        bInitialized = CardCombat->InitializeEncounter(
            PreparedStartingDeck,
            false,
            0.0f);
    }

    // Initialization callbacks may have initiated world shutdown.
    World = GetWorld();

    if (bShuttingDown || !World || World->bIsTearingDown)
    {
        return;
    }

    // Cancellation also changes the generation, so handle it first.
    if (bPreparationCancellationRequested)
    {
        FinishPreparationCancellation();
        return;
    }

    if (RequestGeneration != PreparationGeneration ||
        !bPreparingEncounter)
    {
        return;
    }

    if (!bInitialized || !IsValid(CardCombat))
    {
        FailEncounterPreparation(
            TEXT("Card Combat initialization failed."));
        return;
    }

    CardCombat->OnCardCombatEnded.AddUniqueDynamic(
        this,
        &ThisClass::HandleCardCombatEnded);

    bPreparingEncounter = false;
    bEncounterActive = true;

    // Retain EncounterAssetLoadHandle throughout the encounter.
    OnEncounterStarted();
}

void UGASC_EncounterWorldSubsystem::FailEncounterPreparation(
    const TCHAR* Reason)
{
    if (bShuttingDown)
    {
        return;
    }

    UE_LOG(
        LogTemp,
        Error,
        TEXT("Encounter preparation failed: %s"),
        Reason);

    ++PreparationGeneration;
    bPreparingEncounter = false;

    TSharedPtr<FStreamableHandle> Handle =
        MoveTemp(EncounterAssetLoadHandle);

    EncounterAssetLoadHandle.Reset();

    if (Handle.IsValid())
    {
        Handle->CancelHandle();
        Handle.Reset();
    }

    PreparedStartingDeck.Reset();
    PendingCardCombatComponent.Reset();

    bPreparationCancellationRequested = false;
    bEndingEncounter = false;
}

void UGASC_EncounterWorldSubsystem::EndEncounter()
{
    UWorld* World = GetWorld();

    if (bShuttingDown ||
        !World ||
        World->bIsTearingDown ||
        bEndingEncounter)
    {
        return;
    }

    if (bPreparingEncounter)
    {
        CancelEncounterPreparation();
        return;
    }

    if (!bEncounterActive)
    {
        return;
    }

    UGASC_CardCombatComponent* CardCombat =
        PendingCardCombatComponent.Get();

    if (!IsValid(CardCombat))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("Cannot end encounter: Card Combat Component is unavailable."));
        return;
    }

    // Completion may occur synchronously.
    bEndingEncounter = true;

    CardCombat->RequestEncounterTeardown();

    // Assets remain resident until HandleCardCombatEnded.
}

void UGASC_EncounterWorldSubsystem::HandleCardCombatEnded()
{
    UWorld* World = GetWorld();

    if (bShuttingDown || !World || World->bIsTearingDown)
    {
        // Deinitialize releases remaining subsystem references.
        return;
    }

    if (!bEncounterActive)
    {
        return;
    }

    bEndingEncounter = true;

    if (UGASC_CardCombatComponent* CardCombat =
            PendingCardCombatComponent.Get())
    {
        CardCombat->OnCardCombatEnded.RemoveDynamic(
            this,
            &ThisClass::HandleCardCombatEnded);
    }

    // TODO: Despawn tracked encounter enemies and finish other
    // encounter-owned cleanup before releasing their assets.

    PreparedStartingDeck.Reset();
    PendingCardCombatComponent.Reset();

    if (EncounterAssetLoadHandle.IsValid())
    {
        EncounterAssetLoadHandle->ReleaseHandle();
        EncounterAssetLoadHandle.Reset();
    }

    bPreparingEncounter = false;
    bEncounterActive = false;
    bPreparationCancellationRequested = false;

    // Prevent a nested start during completion callbacks.
    OnEncounterEndedEvent.Broadcast();

    if (!bShuttingDown)
    {
        bEndingEncounter = false;
    }
}

void UGASC_EncounterWorldSubsystem::CancelEncounterPreparation()
{
    if (bShuttingDown ||
        !bPreparingEncounter ||
        bPreparationCancellationRequested)
    {
        return;
    }

    bEndingEncounter = true;
    bPreparationCancellationRequested = true;

    ++PreparationGeneration;

    if (bInitializingCardCombat)
    {
        if (UGASC_CardCombatComponent* CardCombat =
                PendingCardCombatComponent.Get())
        {
            CardCombat->RequestEncounterTeardown();
        }

        // Completion waits for InitializeEncounter to return.
        return;
    }

    FinishPreparationCancellation();
}

void UGASC_EncounterWorldSubsystem::FinishPreparationCancellation()
{
    check(!bInitializingCardCombat);

    if (bShuttingDown)
    {
        return;
    }

    bPreparingEncounter = false;

    TSharedPtr<FStreamableHandle> Handle =
        MoveTemp(EncounterAssetLoadHandle);

    EncounterAssetLoadHandle.Reset();

    if (Handle.IsValid())
    {
        Handle->CancelHandle();
        Handle.Reset();
    }

    PreparedStartingDeck.Reset();
    PendingCardCombatComponent.Reset();

    bPreparationCancellationRequested = false;
    bEndingEncounter = false;

    UE_LOG(
        LogTemp,
        Log,
        TEXT("Encounter preparation cancelled."));
}