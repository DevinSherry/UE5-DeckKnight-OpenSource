#pragma once
#include "Subsystems/WorldSubsystem.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "GASC_AoERuntime.generated.h"

/** Lightweight, bounded debug text; holds no actor/asset references or fragment snapshots. */
struct FAoEDebugEventText
{
    FGuid InstanceId;
    EAoETrigger Trigger = EAoETrigger::Activation;
    FVector Position = FVector::ZeroVector;
    FString Text;
    FColor Color = FColor::White;
    double CreatedAt = 0;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FAoEDebugHitCaptured, const FAoEDebugEventText&);

/** Exclusive CPU stages: nested AoE work is counted once, including reentrant callbacks. */
enum class EAoECPUStage : uint8
{
    Lifecycle,
    Query,
    Payload,
    Callbacks,
    Presentation,
    Scheduling,
    Count
};
struct FAoECPUFrame
{
    double Stages[static_cast<int32>(EAoECPUStage::Count)] = {};
    double TotalMs = 0;
};
struct FAoECPUOverrun
{
    FString Preset;
    FAoECPUFrame Peak;
    double CombinedMsAtPeak = 0;
    float BudgetAtPeak = 0;
    uint64 OverBudgetFrames = 0;
    uint64 IndividuallyOverBudgetFrames = 0;
};
class UGASC_AoESubsystem;
class UStreamableRenderAsset;
struct FAoEInstanceState;
struct FAoEGroupState;
struct FStreamableHandle;

UCLASS(BlueprintType)
class GASCOURSE_API UGASC_AoEInstance : public UObject
{
    GENERATED_BODY()
  public:
    UGASC_AoEInstance();
    virtual ~UGASC_AoEInstance() override;
    virtual UWorld *GetWorld() const override;
    UPROPERTY(BlueprintAssignable, Category = "AoE")
    FAoEEvent OnEvent;
    FSimpleMulticastDelegate OnTerminated;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FAoEHandle Handle;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    EAoEState State = EAoEState::Preparing;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    FString LastError;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool Start();
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void End(EAoEEndReason Reason = EAoEEndReason::Cancelled, bool bForcePayload = false, bool bSilent = false);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool ForceActivate(AActor *Takeover = nullptr);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool ManualPulse(float MagnitudeOverride = -1.f);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool ApplyEdits(const TArray<FAoEFragmentEntry> &Edits, FString &Error);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    bool RefreshDefinition(FString &Error);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void SetPaused(bool bPaused);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ReleaseSustain();
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void FreezeInWorld();
    UFUNCTION(BlueprintPure, Category = "AoE")
    FAoESnapshot GetSnapshot() const;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    FGuid Transfer(AActor *Owner, AActor *Instigator, float Duration, class UGameplayAbility *SourceAbility = nullptr);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ReleaseTransfer(FGuid Token);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void Takeover(AActor *Owner, AActor *Instigator);
    FString GetPerformancePreset() const;
    void Advance(float DeltaTime);
    void ResolveEvent(EAoETrigger Trigger, const TArray<FAoETargetRecord> &Targets, float Manual = -1.f,
                      bool bManual = false);
    void CollectTargets(TArray<FAoETargetRecord> &Targets, bool bTrigger = false);
    void FinishEnd();
    void DrawDebug(const FColor &Color) const;
    const TArray<FAoEFragmentEntry> &GetFragments() const
    {
        return Resolved;
    }
    UFUNCTION(BlueprintPure, Category = "AoE")
    TArray<FAoEFragmentEntry> GetSpawnFragments() const
    {
        return SpawnResolved;
    }
    FAoEInstanceState &Internal();
    const FAoEInstanceState &Internal() const;

  private:
    friend class UGASC_AoESubsystem;
    UPROPERTY()
    FAoESpawnRequest Request;
    UPROPERTY()
    TArray<FAoEFragmentEntry> Resolved;
    UPROPERTY()
    TArray<FAoEFragmentEntry> SpawnResolved;
    UPROPERTY()
    TArray<FAoEFragmentEntry> PendingEditRoots;
    UPROPERTY()
    TArray<TObjectPtr<UObject>> ResidentAssets;
    UPROPERTY()
    TArray<TObjectPtr<USceneComponent>> MediaComponents;
    UPROPERTY()
    TArray<TObjectPtr<AActor>> MediaActors;
    TSharedPtr<FAoEInstanceState> Runtime;
    void Emit(EAoETrigger Trigger, EAoETargetStatus Status = EAoETargetStatus::NotQueried,
              const TArray<FAoETargetRecord> &Targets = {});
    void StartMotion(EAoEMotionTrigger Trigger);
    void AdvanceMotion(float DeltaTime, bool bPresentationOnly = false);
    void InterruptMotion();
    void AdvanceTranslation(float DeltaTime, const FAoEMotionFragment &Motion, float NormalizedAge, float SpeedOverride = -1.f);
    void BeginGameplay();
    void BeginWarning();
    void PlayPresentation(EAoETrigger Trigger, bool bPreview = false);
    void CleanupPresentation(FName OnlyFragment = NAME_None);
    void CleanupOccupancy(AActor *OnlyTarget = nullptr);
    void UpdateOwnership();
    void AcquireMovementTarget();
    void CommitEdits();
    void UpdatePresentation();
};

UCLASS(BlueprintType)
class GASCOURSE_API UGASC_AoESubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
    friend class UGASC_AoEFragmentLibrary;
  public:
    virtual void Initialize(FSubsystemCollectionBase &Collection) override;
    virtual void Tick(float DeltaTime) override;
    // Non-shipping event visualization. Drawing and formatting are excluded from gameplay CPU attribution.
    bool bWorldEventText = !UE_BUILD_SHIPPING;
    bool bShowEventFeed = !UE_BUILD_SHIPPING;
    float EventTextSeconds = 4.f;
    int32 EventTextFilter = -1;
    double DebugEventSeconds = 0;
    TArray<FAoEDebugEventText> DebugEventTexts;
    TArray<FAoEDebugEventText> DebugHitEvents;
    FAoEDebugHitCaptured OnDebugHitCaptured;
    bool bDrawHitSquares = !UE_BUILD_SHIPPING;
    float HitSquareSeconds = 1.f;
    float HitSquareSize = 24.f;
    void CaptureDebugHits(FAoEHandle Handle, EAoETrigger Trigger, const TArray<FAoETargetRecord>& Targets, const FString& DefinitionName);

    void CaptureDebugEvent(const FAoEContext &Context, const FString &DefinitionName);
    void DrawDebugEvents();
    void DrawHitOverlay(class UCanvas* Canvas, APlayerController* PlayerController);
    FDelegateHandle HitOverlayHandle;
    void AccumulateCPU(const FString &Preset, EAoECPUStage Stage, double Milliseconds);
    void FinishPerformanceFrame();
    TArray<FAoECPUOverrun> PerformanceOverruns;
    int32 DroppedPerformancePresets = 0;
    float SharedCPUTimeMs = 0;
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    UGASC_AoEInstance *Prepare(const FAoESpawnRequest &Request);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    UGASC_AoEInstance *Spawn(const FAoESpawnRequest &Request);
    UFUNCTION(BlueprintPure, Category = "AoE")
    UGASC_AoEInstance *Find(FAoEHandle Handle) const;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ClearAndEnd(UPARAM(ref) FAoEHandle &Handle, EAoEEndReason Reason = EAoEEndReason::Cancelled);
    /** Returns live AoEs; Ending/Ended are always excluded. Null actor filters and TeamId=-1 match all.
     * Filters combine with AND and use current identities, including temporary transfers.
     * TeamId matches the instigator (owner if absent), using its team interface or pawn controller.
     * Team 255 means NoTeam; bActiveOnly excludes Preparing, Armed and Telegraphing.
     * Pulse-capable queries always require Active state. Paused Active AoEs remain eligible.
     */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (AdvancedDisplay = "bActiveOnly"))
    TArray<FAoEHandle> Query(bool bPulseCapableOnly = false, AActor *Instigator = nullptr,
                           AActor *Owner = nullptr, int32 TeamId = -1, bool bActiveOnly = false) const;
    /** Temporarily transfers each unique live handle. Results follow first occurrence order.
     * Missing/ending instances fail individually; successful transfers are not rolled back.
     * SourceAbility must be active and instanced; ending it releases these transfers.
     * Affects only supplied instances, not pending siblings. Use TransferGroup for whole groups.
     */
    UFUNCTION(BlueprintCallable, Category = "AoE")
    TArray<FAoETransferResult> TransferAoEs(const TArray<FAoEHandle> &Handles, AActor *Owner,
                                         AActor *Instigator, float Duration, UGameplayAbility *SourceAbility = nullptr);
    /** Same as Transfer AoEs, accepting AoE instance IDs (not group IDs or transfer tokens). */
    UFUNCTION(BlueprintCallable, Category = "AoE")
    TArray<FAoETransferResult> TransferAoEsByIds(const TArray<FGuid> &InstanceIds, AActor *Owner,
                                              AActor *Instigator, float Duration, UGameplayAbility *SourceAbility = nullptr);
    /** Releases successful batch tokens still present on live instances. Safe to call again after expiry. */
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ReleaseAoETransfers(const TArray<FAoETransferResult> &Transfers);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    FGuid SpawnGroup(const FAoEGroupRequest &Request, FAoEBeforeSpawn BeforeSpawn);
    UPROPERTY(BlueprintAssignable, Category = "AoE")
    FAoEGroupEvent OnGroupChanged;
    UFUNCTION(BlueprintPure, Category = "AoE")
    FAoEGroupSnapshot GetGroupSnapshot(FGuid Group) const;
    /** Return groups with at least one member passing all filters together; Ending/Ended members never qualify.
     * Owner/Instigator and TeamId use current identities, so mixed-ownership groups can match different queries.
     * IncludePendingSpawns also tests pending ownership after group transfers, unless ActiveOnly or PulseCapableOnly.
     * Null actors and TeamId=-1 disable those filters. Completed groups are excluded.
     */
    UFUNCTION(BlueprintPure, Category = "AoE")
    TArray<FGuid> QueryGroups(bool bPulseCapableOnly = false, AActor *Instigator = nullptr, AActor *Owner = nullptr, int32 TeamId = -1, bool bActiveOnly = false, bool bIncludePendingSpawns = true) const;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void CancelGroup(FGuid Group);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    TArray<FAoEHandle> GroupMembers(FGuid Group) const;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    FGuid TransferGroup(FGuid Group, AActor *Owner, AActor *Instigator, float Duration,
                        class UGameplayAbility *SourceAbility = nullptr);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ReleaseGroupTransfer(FGuid Group, FGuid Token);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    FAoEHandle PreviewTelegraph(const FAoESpawnRequest &Request);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void StopPreview(FAoEHandle Handle);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void SetHistoryFrozen(bool bFrozen)
    {
        bHistoryFrozen = bFrozen;
    }
    bool IsHistoryFrozen() const { return bHistoryFrozen; }
    UFUNCTION(BlueprintCallable, Category = "AoE")
    void ClearHistory()
    {
        History.Reset();
        HistorySizes.Reset();
        HistoryBytes = 0;
    }
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    float CPUBudgetMs = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    float HistorySeconds = 30.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    int32 MaxHistoryEvents = 2048;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    float HistoryMemoryLimitMB = 32;
    /** Show coverage in debug builds for asset-free prototypes; ImGui can disable it per world. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    bool bDrawShapes = !UE_BUILD_SHIPPING;
    /** Minimum active-age plus ended debug visibility, in world seconds. Keeps instant/short AoE shapes visible without extending gameplay. Zero disables ended-shape retention. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug", meta=(ClampMin="0", ClampMax="30"))
    float MinimumDebugDrawLifetime = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Debug")
    bool bRecordHistory = true;
    UPROPERTY(BlueprintReadOnly, Category = "AoE|Debug")
    float FrameCPUTimeMs = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "AoE|Debug")
    TArray<FAoESnapshot> History;
    void QueueEvent(UGASC_AoEInstance *Instance, EAoETrigger Trigger, float Manual = -1.f, bool bManual = false);
    void QueueSelectedEvent(UGASC_AoEInstance *Instance, EAoETrigger Trigger, const TArray<FAoETargetRecord> &Targets);
    void Record(UGASC_AoEInstance *Instance);
    static void DrawSnapshot(UWorld *World, const FAoESnapshot &Snapshot, const FColor &Color);
    void SubmitFeedback(const FAoEMediaEntry &Entry, const FVector &Epicenter, FGuid Source = {});
    void RemoveFeedback(FGuid Source);
    /** Delay pulse-only presentation until lifecycle events for the frame can take precedence. */
    void QueuePulsePresentation(TFunction<void()> Playback);
    void FlushPulsePresentations();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE|Presentation")
    float FeedbackLimit = 1.f;
    void BindGroupClock(FGuid Id, UGASC_AoEInstance *Parent, bool bCancelWithParent);
    void ProcessProjectile(class AGASCourseProjectile *Projectile, const FVector &Start, const FVector &End);

  private:
    UPROPERTY()
    TMap<FGuid, TObjectPtr<UGASC_AoEInstance>> Instances;
    TMap<FGuid, TSharedPtr<FAoEGroupState>> Groups;
    struct FQueuedEvent
    {
        TWeakObjectPtr<UGASC_AoEInstance> Instance;
        EAoETrigger Trigger;
        float Manual;
        bool bManual;
        bool bProvidedTargets = false;
        TArray<FAoETargetRecord> Targets;
    };
    TArray<FQueuedEvent> Events;
    TArray<TFunction<void()>> PendingPulsePresentations;
    FDelegateHandle PulsePresentationFrameHandle;
    TMap<FString, FAoECPUFrame> PendingCPUFrames;
    TMap<FGuid, TMap<TWeakObjectPtr<AActor>, double>> Cooldowns;
    bool bResolving = false;
    bool bTicking = false;
    UPROPERTY()
    TArray<FAoEGroupRequest> GroupRoots;
    UPROPERTY()
    TArray<FAoEFeedbackPlayback> ActiveFeedback;
    UPROPERTY()
    TArray<FAoEMediaEntry> FeedbackQueue;
    TArray<FVector> FeedbackPositions;
    TArray<FGuid> FeedbackSources;
    TArray<int64> HistorySizes;
    int64 HistoryBytes = 0;
    bool bHistoryFrozen = false;
    void FlushFeedback();
    void FlushEvents();
};
