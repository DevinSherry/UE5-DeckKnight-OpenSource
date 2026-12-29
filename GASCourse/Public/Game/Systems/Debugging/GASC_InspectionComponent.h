#pragma once

#include "Components/ActorComponent.h"
#include "GASC_InspectionComponent.generated.h"

class UInputAction;
class UInputMappingContext;
class UEnhancedInputComponent;
class ACameraActor;
class APlayerController;
class SWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGASC_InspectionModeChanged, bool, bEnabled);

/** Local, development-only simulation inspection. Never changes pawn possession. */
UCLASS(ClassGroup=Debug, meta=(BlueprintSpawnableComponent))
class GASCOURSE_API UGASC_InspectionComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UGASC_InspectionComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

    /** Fired after a mode transition completes: true on entry, false on exit (including active teardown). */
    UPROPERTY(BlueprintAssignable, Category="Debug Inspection|Events")
    FGASC_InspectionModeChanged OnDebugModeChanged;

    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> ToggleAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> PauseAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> StepAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> MoveAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> LookAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> MouseLookAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> BoostAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> SpeedAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> ZoomInAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> ZoomOutAction;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputAction> ResetZoomAction;
    /** Supply a context mapping the actions above, or leave empty for built-in defaults. */
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Input") TObjectPtr<UInputMappingContext> MappingContext;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection", meta=(ClampMin="1")) float CameraSpeed = 1000.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection", meta=(ClampMin="0.01")) float StepSeconds = 1.f / 60.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection", meta=(ClampMin="0.1")) float RepeatDelay = .35f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection", meta=(ClampMin="0.01")) float RepeatInterval = .1f;

    /** FOV change per press for perspective cameras. Smaller FOV zooms in. */
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="0.01", Units="deg"))
    float ZoomStepDegrees = 5.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="1", ClampMax="179", Units="deg"))
    float MinZoomFOV = 15.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="1", ClampMax="179", Units="deg"))
    float MaxZoomFOV = 120.f;
    /** Width change per press when inspecting an orthographic gameplay camera. */
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="0.01", Units="cm"))
    float OrthoZoomStep = 100.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="1", Units="cm"))
    float MinOrthoZoomWidth = 10.f;
    UPROPERTY(EditDefaultsOnly, Category="Debug Inspection|Zoom", meta=(ClampMin="1", Units="cm"))
    float MaxOrthoZoomWidth = 100000.f;

    UFUNCTION(BlueprintCallable, Category="Debug Inspection|Zoom")
    void ZoomIn();
    UFUNCTION(BlueprintCallable, Category="Debug Inspection|Zoom")
    void ZoomOut();
    /** Restore the FOV and orthographic width captured each time inspection is entered. */
    UFUNCTION(BlueprintCallable, Category="Debug Inspection|Zoom")
    void ResetZoom();
    UFUNCTION(BlueprintPure, Category="Debug Inspection")
    bool IsDebugModeActive() const { return bActive; }

    bool IsActive() const { return bActive; }
private:
    friend class FGASCInspectionPIEExercise;
    friend class FGASCInspectionCloseupPIEExercise;
    void Toggle();
    void TogglePause();
    void StartStep();
    void StopStep();
    void Exit();
    void WorldTickEnd(UWorld* World, ELevelTick TickType, float DeltaSeconds);
    void CreateDefaultMappings();
    void ApplyZoomStep(float Direction);
    FText GetOverlayText() const;
    TSharedPtr<SWidget> OverlayWidget;
    UPROPERTY(Transient) TObjectPtr<UEnhancedInputComponent> Controls;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> EntryMappingContext;
    UPROPERTY(Transient) TObjectPtr<ACameraActor> Camera;
    UPROPERTY(Transient) TObjectPtr<AActor> PreviousView;
    APlayerController* Controller = nullptr;
    FDelegateHandle TickEndHandle;
    bool bActive = false;
    bool bPaused = true;
    bool bStepHeld = false;
    bool bStepRequested = false;
    bool bStepRunning = false;
    bool bSavedFixedStep = false;
    bool bSavedFullTick = false;
    bool bSavedCursor = false;
    bool bSavedCameraMoveable = false;
    double SavedFixedDelta = 0;
    double LastRealTime = 0;
    double NextRepeat = 0;
    float EntryFOV = 90.f;
    float EntryOrthoWidth = 512.f;
};
