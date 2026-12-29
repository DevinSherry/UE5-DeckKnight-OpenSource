#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "Components/ActorComponent.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "GASC_AoEBlueprint.generated.h"

UCLASS()
class GASCOURSE_API UGASC_AoEBlueprint : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
  public:
	
    static USceneComponent *ResolveWeaponAnchor(AActor *Actor);
	
    // World context is implicit in actor/component Blueprint graphs; C++ callers supply any world-owned object.
    /** Prepare an instance without starting it. Bind callbacks before Start for instant effects. */
	
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Prepare AoE"))
    static UGASC_AoEInstance * Prepare(const UObject *WorldContextObject, const FAoESpawnRequest &Request);
	
    /** Spawn immediately. Use Spawn AoE And Observe when callbacks must capture instant effects. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Spawn AoE"))
    static UGASC_AoEInstance * Spawn(const UObject *WorldContextObject, const FAoESpawnRequest &Request);
	
    /** Resolve a handle in the calling world. Ended records may remain briefly available. */
    UFUNCTION(BlueprintPure, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Find AoE"))
    static UGASC_AoEInstance * Find(const UObject *WorldContextObject, FAoEHandle Handle);
	
    /** End the instance and invalidate the handle. Without a valid world only the supplied handle is cleared. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Clear And End AoE"))
    static void ClearAndEnd(const UObject *WorldContextObject, UPARAM(ref) FAoEHandle &Handle, EAoEEndReason Reason = EAoEEndReason::Cancelled);
	
    /** Return live handles using combined current Owner, Instigator and Team Id filters. Null actors/-1 disable filters. Active Only excludes preparation, armed and warning phases; Ending/Ended are always excluded. Team uses instigator, owner if absent, then pawn controller if needed. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Query AoEs", AdvancedDisplay = "bActiveOnly"))
    static TArray<FAoEHandle> Query(const UObject *WorldContextObject, bool bPulseCapableOnly = false, AActor *Instigator = nullptr, AActor *Owner = nullptr, int32 TeamId = -1, bool bActiveOnly = false);
	
    /** Temporarily transfer unique instance handles; results include individual errors and release tokens. Duration must be positive and finite. Optional active instanced ability releases transfers when it ends. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Transfer AoEs"))
    static TArray<FAoETransferResult> TransferAoEs(const UObject *WorldContextObject, const TArray<FAoEHandle> &Handles, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility = nullptr);
	
    /** Transfer AoE instance GUIDs, not group GUIDs or transfer tokens. Uses the same rules as Transfer AoEs. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Transfer AoEs By Ids"))
    static TArray<FAoETransferResult> TransferAoEsByIds(const UObject *WorldContextObject, const TArray<FGuid> &InstanceIds, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility = nullptr);
	
    /** Release successful batch transfer tokens; unavailable instances are skipped. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Release AoE Transfers"))
    static void ReleaseAoETransfers(const UObject *WorldContextObject, const TArray<FAoETransferResult> &Transfers);
	
    /** Spawn a group with an optional bound before-spawn delegate. Returns the group GUID. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Spawn AoE Group"))
    static FGuid SpawnGroup(const UObject *WorldContextObject, const FAoEGroupRequest &Request, FAoEBeforeSpawn BeforeSpawn);
	
    /** Copy the current group state, including pending spawns and completion status. */
    UFUNCTION(BlueprintPure, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Get AoE Group Snapshot"))
    static FAoEGroupSnapshot GetGroupSnapshot(const UObject *WorldContextObject, FGuid Group);
	
    /** Return groups with a matching live member, or matching pending ownership when enabled. Filters combine on the same member; Active Only and Pulse Capable Only require an active spawned member. */
    UFUNCTION(BlueprintPure, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Query AoE Groups"))
    static TArray<FGuid> QueryGroups(const UObject *WorldContextObject, bool bPulseCapableOnly = false, AActor *Instigator = nullptr, AActor *Owner = nullptr, int32 TeamId = -1, bool bActiveOnly = false, bool bIncludePendingSpawns = true);
	
    /** Cancel pending spawns and active members of this group. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Cancel AoE Group"))
    static void CancelGroup(const UObject *WorldContextObject, FGuid Group);
	
    /** Return the handles supplied by the subsystem for this group. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Get AoE Group Members"))
    static TArray<FAoEHandle> GroupMembers(const UObject *WorldContextObject, FGuid Group);
	
    /** Temporarily transfer existing and pending group members; pending members inherit remaining time. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Transfer AoE Group"))
    static FGuid TransferGroup(const UObject *WorldContextObject, FGuid Group, AActor *Owner, AActor *Instigator, float Duration, UGameplayAbility *SourceAbility = nullptr);
    /** Release a group transfer token and restore applicable previous ownership. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Release AoE Group Transfer"))
    static void ReleaseGroupTransfer(const UObject *WorldContextObject, FGuid Group, FGuid Token);
    /** Start presentation-only telegraph preview without gameplay activation. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Preview AoE Telegraph"))
    static FAoEHandle PreviewTelegraph(const UObject *WorldContextObject, const FAoESpawnRequest &Request);
    /** Stop a telegraph preview in the calling world. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Stop AoE Preview"))
    static void StopPreview(const UObject *WorldContextObject, FAoEHandle Handle);
    /** Pause or resume debugger history recording; gameplay continues. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Set AoE History Frozen"))
    static void SetHistoryFrozen(const UObject *WorldContextObject, bool bFrozen);
    /** Clear the calling world's recorded AoE debug history. */
    UFUNCTION(BlueprintCallable, Category = "AoE", meta = (WorldContext = "WorldContextObject", DisplayName = "Clear AoE History"))
    static void ClearHistory(const UObject *WorldContextObject);

    UFUNCTION(BlueprintPure, Category = "AoE", meta = (WorldContext = "WorldContext"))
    static UGASC_AoESubsystem *AoESystem(const UObject *WorldContext);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    static FAoEFragmentEntry MakeFragment(FName Id, const FInstancedStruct &Data);
    UFUNCTION(BlueprintCallable, Category = "AoE")
    static bool ReadFragment(UGASC_AoEInstance *Instance, FName Id, FInstancedStruct &Data);
};
UCLASS()
class GASCOURSE_API UGASC_SpawnAoEAsync : public UBlueprintAsyncActionBase
{
    GENERATED_BODY()
  public:
    UPROPERTY(BlueprintAssignable)
    FAoEEvent Activated;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent PulseResolved;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent TelegraphStarted;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent Ended;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent Failed;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent OwnershipChanged;
    UFUNCTION(BlueprintCallable, Category = "AoE",
              meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContext"))
    static UGASC_SpawnAoEAsync *SpawnAoEAndObserve(UObject *WorldContext, const FAoESpawnRequest &Request);
    virtual void Activate() override;
    UPROPERTY(BlueprintReadOnly)
    TObjectPtr<UGASC_AoEInstance> Instance;

  private:
    UPROPERTY()
    TObjectPtr<UObject> Context;
    UPROPERTY()
    FAoESpawnRequest SpawnRequest;
    UFUNCTION()
    void Receive(const FAoEContext &Event);
};
UCLASS(ClassGroup = (AoE), meta = (BlueprintSpawnableComponent))
class GASCOURSE_API UGASC_AoEHostComponent : public UActorComponent
{
    GENERATED_BODY()
  public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoESpawnRequest SpawnRequest;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TObjectPtr<UGASC_AoEInstance> Instance;
    UPROPERTY(BlueprintAssignable)
    FAoEEvent OnAoEEvent;
    UFUNCTION(BlueprintCallable, Category = "AoE")
    UGASC_AoEInstance *SpawnAoE();

  private:
    UFUNCTION()
    void Receive(const FAoEContext &Event)
    {
        OnAoEEvent.Broadcast(Event);
    }
};
UCLASS()
class GASCOURSE_API UGASC_AoENotify : public UAnimNotify
{
    GENERATED_BODY()
  public:
    UGASC_AoENotify();
    /** Author a definition inside this notify instead of using a shared Content Browser asset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bUseInlineDefinition = false;
    /** Shared AoE definition. Used only when Use Inline Definition is disabled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseInlineDefinition", EditConditionHides))
    TObjectPtr<UGASC_AoEDefinition> Definition;
    /** Definition owned by this notify and saved with its animation. Edit its parent/fragments here;
     * duplicating the notify duplicates this definition rather than modifying a shared asset.
     */
    UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bUseInlineDefinition", EditConditionHides))
    TObjectPtr<UGASC_AoEDefinition> InlineDefinition;
    /** Resolve attachment on the equipped weapon. Disabled: use the animation's character mesh. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Attach To Weapon"))
    bool bWeapon = false;
    /** Bone or socket from this animation's owning skeleton. None uses the mesh component transform.
     * When overriding the component, the chosen name must also exist on that component.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (AnimNotifyBoneName = "true", DisplayName = "Character Bone / Socket", EditCondition = "!bWeapon", EditConditionHides))
    FName CharacterSocket;
    /** Raw bone/socket name on the weapon component, whose skeleton may differ from the character.
     * None uses the weapon component transform. An unavailable named attachment prevents spawning.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Weapon Bone / Socket", EditCondition = "bWeapon", EditConditionHides))
    FName Socket;
    /** Optional component name or component tag on the character. Leave empty for its animation mesh
     * or the equipped weapon; an explicit override takes precedence over automatic weapon selection.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FName ComponentNameOrTag;
    UGASC_AoEDefinition *GetAoEDefinition() const { return bUseInlineDefinition ? InlineDefinition.Get() : Definition.Get(); }
    FName GetAttachmentSocket() const { return bWeapon ? Socket : CharacterSocket; }
    virtual void Serialize(FArchive &Archive) override;
    virtual void PostLoad() override;

    /** Follow the attachment while active. Disabled samples its world transform once at notify execution. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bFollow = false;
    /** Level used to evaluate scalable values once at spawn; not recalculated during the AoE lifetime. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float EvaluationLevel = 1;
    virtual void Notify(USkeletalMeshComponent *Mesh, UAnimSequenceBase *Animation,
                        const FAnimNotifyEventReference &Reference) override;
  private:
    bool bMigrateLegacySocket = false;
};
UCLASS()
class GASCOURSE_API UGASC_AoENotifyState : public UAnimNotifyState
{
    GENERATED_BODY()
  public:
    UGASC_AoENotifyState();
    /** Author a definition inside this notify instead of using a shared Content Browser asset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bUseInlineDefinition = false;
    /** Shared AoE definition. Used only when Use Inline Definition is disabled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "!bUseInlineDefinition", EditConditionHides))
    TObjectPtr<UGASC_AoEDefinition> Definition;
    /** Definition owned by this notify and saved with its animation. Edit its parent/fragments here;
     * duplicating the notify duplicates this definition rather than modifying a shared asset.
     */
    UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bUseInlineDefinition", EditConditionHides))
    TObjectPtr<UGASC_AoEDefinition> InlineDefinition;
    /** Resolve attachment on the equipped weapon. Disabled: use the animation's character mesh. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Attach To Weapon"))
    bool bWeapon = false;
    /** Bone or socket from this animation's owning skeleton. None uses the mesh component transform.
     * When overriding the component, the chosen name must also exist on that component.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (AnimNotifyBoneName = "true", DisplayName = "Character Bone / Socket", EditCondition = "!bWeapon", EditConditionHides))
    FName CharacterSocket;
    /** Raw bone/socket name on the weapon component, whose skeleton may differ from the character.
     * None uses the weapon component transform. An unavailable named attachment prevents spawning.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (DisplayName = "Weapon Bone / Socket", EditCondition = "bWeapon", EditConditionHides))
    FName Socket;
    /** Optional component name or component tag on the character. Leave empty for its animation mesh
     * or the equipped weapon; an explicit override takes precedence over automatic weapon selection.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FName ComponentNameOrTag;
    UGASC_AoEDefinition *GetAoEDefinition() const { return bUseInlineDefinition ? InlineDefinition.Get() : Definition.Get(); }
    FName GetAttachmentSocket() const { return bWeapon ? Socket : CharacterSocket; }
    virtual void Serialize(FArchive &Archive) override;
    virtual void PostLoad() override;

    /** Follow the attachment while active. Disabled samples its world transform once at notify execution. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bFollow = true;
    /** Allow the AoE to outlive the notify state; its own lifetime still ends it normally. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bPersistAfterState = false;
    /** When persisting, stop following at the final sampled attachment transform when the state ends. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE", meta = (EditCondition = "bPersistAfterState && bFollow", EditConditionHides))
    bool bFreezeAfterState = true;
    /** Level used to evaluate scalable values once at spawn; not recalculated during the AoE lifetime. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float EvaluationLevel = 1;
    virtual void NotifyBegin(USkeletalMeshComponent *Mesh, UAnimSequenceBase *Animation, float Duration,
                             const FAnimNotifyEventReference &Reference) override;
    virtual void NotifyEnd(USkeletalMeshComponent *Mesh, UAnimSequenceBase *Animation,
                           const FAnimNotifyEventReference &Reference) override;

  private:
    bool bMigrateLegacySocket = false;
    struct FWindow
    {
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        TWeakObjectPtr<UGASC_AoEInstance> Instance;
        FAnimNotifyEvent Event;
        int32 MontageId = INDEX_NONE;
    };
    TArray<FWindow> Windows;
};

UCLASS(ClassGroup = (AoE), meta = (BlueprintSpawnableComponent))
class GASCOURSE_API UGASC_AoETargetComponent : public UActorComponent
{
    GENERATED_BODY()
  public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float SelectionPriority = 0;
};
