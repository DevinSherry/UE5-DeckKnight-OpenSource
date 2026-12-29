#include "Game/Systems/Debugging/GASC_InspectionComponent.h"
#include "Game/Character/Player/GASCoursePlayerController.h"
#include "Game/Character/Player/GASCoursePlayerCharacter.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

UGASC_InspectionComponent::UGASC_InspectionComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bTickEvenWhenPaused = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    const auto Action = [this](const TCHAR* Name, EInputActionValueType Type)
    {
        UInputAction* Result = CreateDefaultSubobject<UInputAction>(Name);
        Result->ValueType = Type;
        Result->bTriggerWhenPaused = true;
        Result->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
        return Result;
    };
    ToggleAction = Action(TEXT("InspectToggle"), EInputActionValueType::Boolean);
    PauseAction = Action(TEXT("InspectPause"), EInputActionValueType::Boolean);
    StepAction = Action(TEXT("InspectStep"), EInputActionValueType::Boolean);
    MoveAction = Action(TEXT("InspectMove"), EInputActionValueType::Axis3D);
    LookAction = Action(TEXT("InspectLook"), EInputActionValueType::Axis2D);
    MouseLookAction = Action(TEXT("InspectMouseLook"), EInputActionValueType::Axis2D);
    BoostAction = Action(TEXT("InspectBoost"), EInputActionValueType::Boolean);
    SpeedAction = Action(TEXT("InspectSpeed"), EInputActionValueType::Axis1D);
    ZoomInAction = Action(TEXT("InspectZoomIn"), EInputActionValueType::Boolean);
    ZoomOutAction = Action(TEXT("InspectZoomOut"), EInputActionValueType::Boolean);
    ResetZoomAction = Action(TEXT("InspectResetZoom"), EInputActionValueType::Boolean);
}

void UGASC_InspectionComponent::CreateDefaultMappings()
{
    MappingContext = NewObject<UInputMappingContext>(this);
    const auto Map = [this](UInputAction* Action, FKey Key, int32 Axis = 0, bool Negative = false)
    {
        FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(Action, Key);
        if (Key == EKeys::Gamepad_LeftX || Key == EKeys::Gamepad_LeftY ||
            Key == EKeys::Gamepad_RightX || Key == EKeys::Gamepad_RightY)
        {
            auto* DeadZone = NewObject<UInputModifierDeadZone>(MappingContext);
            DeadZone->LowerThreshold = .15f;
            Mapping.Modifiers.Add(DeadZone);
        }
        if (Negative) Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
        if (Axis)
        {
            auto* Swizzle = NewObject<UInputModifierSwizzleAxis>(MappingContext);
            Swizzle->Order = Axis == 1 ? EInputAxisSwizzle::YXZ : EInputAxisSwizzle::ZYX;
            Mapping.Modifiers.Add(Swizzle);
        }
    };
    Map(ToggleAction, EKeys::Backslash); Map(ToggleAction, EKeys::Gamepad_Special_Left);
    Map(PauseAction, EKeys::P); Map(PauseAction, EKeys::Gamepad_FaceButton_Bottom);
    Map(StepAction, EKeys::Period); Map(StepAction, EKeys::Gamepad_FaceButton_Right);
    Map(MoveAction, EKeys::W); Map(MoveAction, EKeys::S, 0, true);
    Map(MoveAction, EKeys::D, 1); Map(MoveAction, EKeys::A, 1, true);
    Map(MoveAction, EKeys::E, 2); Map(MoveAction, EKeys::Q, 2, true);
    Map(MoveAction, EKeys::Gamepad_LeftY); Map(MoveAction, EKeys::Gamepad_LeftX, 1);
    Map(MoveAction, EKeys::Gamepad_RightTriggerAxis, 2);
    Map(MoveAction, EKeys::Gamepad_LeftTriggerAxis, 2, true);
    Map(LookAction, EKeys::Gamepad_RightX); Map(LookAction, EKeys::Gamepad_RightY, 1);
    Map(MouseLookAction, EKeys::MouseX); Map(MouseLookAction, EKeys::MouseY, 1);
    Map(BoostAction, EKeys::LeftShift); Map(BoostAction, EKeys::Gamepad_LeftThumbstick);
    Map(SpeedAction, EKeys::MouseWheelAxis);
    Map(SpeedAction, EKeys::Gamepad_DPad_Up); Map(SpeedAction, EKeys::Gamepad_DPad_Down, 0, true);
    Map(ZoomInAction, EKeys::Equals); Map(ZoomInAction, EKeys::Gamepad_RightShoulder);
    Map(ZoomOutAction, EKeys::Hyphen); Map(ZoomOutAction, EKeys::Gamepad_LeftShoulder);
    Map(ResetZoomAction, EKeys::Home); Map(ResetZoomAction, EKeys::Gamepad_RightThumbstick);
}

void UGASC_InspectionComponent::BeginPlay()
{
    Super::BeginPlay();
#if WITH_EDITOR || UE_BUILD_DEVELOPMENT
    Controller = Cast<APlayerController>(GetOwner());
    if (!Controller || !Controller->IsLocalController() || GetWorld()->GetNetMode() != NM_Standalone) return;
    if (!MappingContext) CreateDefaultMappings();
    for (UInputAction* Action : {ToggleAction.Get(), PauseAction.Get(), StepAction.Get(), MoveAction.Get(), LookAction.Get(), MouseLookAction.Get(), BoostAction.Get(), SpeedAction.Get()})
    {
        if (!ensureMsgf(Action, TEXT("Debug inspection requires all input actions to be assigned"))) return;
        Action->bTriggerWhenPaused = true;
    }
    Controls = NewObject<UEnhancedInputComponent>(Controller);
    Controls->RegisterComponent();
    Controls->Priority = 10000;
    Controls->BindAction(ToggleAction, ETriggerEvent::Started, this, &ThisClass::Toggle);
    Controls->BindAction(PauseAction, ETriggerEvent::Started, this, &ThisClass::TogglePause);
    Controls->BindAction(StepAction, ETriggerEvent::Started, this, &ThisClass::StartStep);
    Controls->BindAction(StepAction, ETriggerEvent::Completed, this, &ThisClass::StopStep);
    Controls->BindAction(StepAction, ETriggerEvent::Canceled, this, &ThisClass::StopStep);
    // Optional for existing custom contexts; zoom is independent of flight and simulation controls.
    if (ZoomInAction)
    {
        ZoomInAction->bTriggerWhenPaused = true;
        Controls->BindAction(ZoomInAction, ETriggerEvent::Started, this, &ThisClass::ZoomIn);
    }
    if (ZoomOutAction)
    {
        ZoomOutAction->bTriggerWhenPaused = true;
        Controls->BindAction(ZoomOutAction, ETriggerEvent::Started, this, &ThisClass::ZoomOut);
    }
    if (ResetZoomAction)
    {
        ResetZoomAction->bTriggerWhenPaused = true;
        Controls->BindAction(ResetZoomAction, ETriggerEvent::Started, this, &ThisClass::ResetZoom);
    }
    for (UInputAction* Action : {MoveAction.Get(), LookAction.Get(), MouseLookAction.Get(), BoostAction.Get(), SpeedAction.Get()})
        Controls->BindActionValue(Action);
    Controller->PushInputComponent(Controls);
    // Only the entry action is mapped during normal play.
    auto* EntryContext = NewObject<UInputMappingContext>(this);
    for (const auto& Mapping : MappingContext->GetMappings())
        if (Mapping.Action == ToggleAction) EntryContext->MapKey(ToggleAction, Mapping.Key) = Mapping;
    EntryMappingContext = EntryContext;
    if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
        Subsystem->AddMappingContext(EntryMappingContext, 10000);
    TickEndHandle = FWorldDelegates::OnWorldTickEnd.AddUObject(this, &ThisClass::WorldTickEnd);
#endif
}

void UGASC_InspectionComponent::Toggle()
{
    if (bActive) { Exit(); return; }
    if (!Controller || !Controls || !Controller->GetPawn()) return;
    PreviousView = Controller->GetViewTarget();
    Camera = GetWorld()->SpawnActor<ACameraActor>();
    if (!Camera) return;
    Camera->SetActorLocationAndRotation(Controller->PlayerCameraManager->GetCameraLocation(), Controller->PlayerCameraManager->GetCameraRotation());
    Camera->GetCameraComponent()->FieldOfView = Controller->PlayerCameraManager->GetFOVAngle();
    const FMinimalViewInfo& GameplayView = Controller->PlayerCameraManager->GetCameraCacheView();
    UCameraComponent* CameraComponent = Camera->GetCameraComponent();
    CameraComponent->AspectRatio = GameplayView.AspectRatio;
    CameraComponent->bOverrideAspectRatioAxisConstraint = GameplayView.AspectRatioAxisConstraint.IsSet();
    if (GameplayView.AspectRatioAxisConstraint.IsSet())
        CameraComponent->AspectRatioAxisConstraint = GameplayView.AspectRatioAxisConstraint.GetValue();
    CameraComponent->bConstrainAspectRatio = GameplayView.bConstrainAspectRatio;
    CameraComponent->ProjectionMode = GameplayView.ProjectionMode;
    CameraComponent->OrthoWidth = GameplayView.OrthoWidth;
    CameraComponent->PostProcessSettings = GameplayView.PostProcessSettings;
    CameraComponent->PostProcessBlendWeight = GameplayView.PostProcessBlendWeight;
    EntryFOV = CameraComponent->FieldOfView;
    EntryOrthoWidth = CameraComponent->OrthoWidth;
    bSavedFullTick = CastChecked<AGASCoursePlayerController>(Controller)->SetInspectionFullTick(true);
    bSavedCursor = Controller->bShowMouseCursor;
    Controller->bShowMouseCursor = false;
    Controller->SetIgnoreMoveInput(true);
    Controller->SetIgnoreLookInput(true);
    Controller->GetPawn()->ConsumeMovementInputVector();
    if (auto* Character = Cast<AGASCoursePlayerCharacter>(Controller->GetPawn()))
        Character->ClearInspectionMovementInput();
    Controls->bBlockInput = true;
    bActive = true;
    SetComponentTickEnabled(true);
    bSavedCameraMoveable = GetWorld()->bIsCameraMoveableWhenPaused;
    GetWorld()->bIsCameraMoveableWhenPaused = true;
    bPaused = true;
    LastRealTime = FPlatformTime::Seconds();
    Controller->SetViewTarget(Camera);
    if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
        Subsystem->AddMappingContext(MappingContext, 10001);
    UGameplayStatics::SetGamePaused(this, true);
    if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
    {
        if (UGameViewportClient* Viewport = LocalPlayer->ViewportClient)
        {
            OverlayWidget = SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
                + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(16.f)
                [
                    SNew(SBox).WidthOverride(440.f)
                    [
                        SNew(SBorder)
                        .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                        .BorderBackgroundColor(FLinearColor(0.015f, 0.02f, 0.03f, .92f))
                        .Padding(14.f)
                        [
                            SNew(STextBlock)
                            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                            .ColorAndOpacity(FLinearColor(.6f, .95f, 1.f))
                            .WrapTextAt(412.f)
                            .Text_UObject(this, &ThisClass::GetOverlayText)
                        ]
                    ]
                ];
            Viewport->AddViewportWidgetForPlayer(LocalPlayer, OverlayWidget.ToSharedRef(), 10000);
        }
    }
    OnDebugModeChanged.Broadcast(true);
}

void UGASC_InspectionComponent::TogglePause()
{
    if (!bActive) return;
    bPaused = !bPaused;
    bStepRequested = bStepHeld = false;
    UGameplayStatics::SetGamePaused(this, bPaused);
}

void UGASC_InspectionComponent::StartStep()
{
    if (!bActive) return;
    bPaused = true;
    bStepHeld = bStepRequested = true;
    NextRepeat = FPlatformTime::Seconds() + RepeatDelay;
    UGameplayStatics::SetGamePaused(this, true);
}

void UGASC_InspectionComponent::StopStep() { bStepHeld = false; }

void UGASC_InspectionComponent::ZoomIn() { ApplyZoomStep(-1.f); }
void UGASC_InspectionComponent::ZoomOut() { ApplyZoomStep(1.f); }

void UGASC_InspectionComponent::ApplyZoomStep(float Direction)
{
    if (!bActive || !IsValid(Camera)) return;
    UCameraComponent* CameraComponent = Camera->GetCameraComponent();
    if (CameraComponent->ProjectionMode == ECameraProjectionMode::Orthographic)
    {
        const float Minimum = FMath::Max(1.f, MinOrthoZoomWidth);
        const float Maximum = FMath::Max(Minimum, MaxOrthoZoomWidth);
        CameraComponent->SetOrthoWidth(FMath::Clamp(CameraComponent->OrthoWidth + Direction * FMath::Max(.01f, OrthoZoomStep), Minimum, Maximum));
    }
    else
    {
        const float Minimum = FMath::Clamp(MinZoomFOV, 1.f, 179.f);
        const float Maximum = FMath::Clamp(MaxZoomFOV, Minimum, 179.f);
        CameraComponent->SetFieldOfView(FMath::Clamp(CameraComponent->FieldOfView + Direction * FMath::Max(.01f, ZoomStepDegrees), Minimum, Maximum));
    }
}

void UGASC_InspectionComponent::ResetZoom()
{
    if (!bActive || !IsValid(Camera)) return;
    Camera->GetCameraComponent()->SetFieldOfView(EntryFOV);
    Camera->GetCameraComponent()->SetOrthoWidth(EntryOrthoWidth);
}

void UGASC_InspectionComponent::WorldTickEnd(UWorld* World, ELevelTick, float)
{
    if (!bActive || World != GetWorld()) return;
    if (bStepRunning)
    {
        UGameplayStatics::SetGamePaused(this, bPaused);
        FApp::SetUseFixedTimeStep(bSavedFixedStep);
        FApp::SetFixedDeltaTime(SavedFixedDelta);
        bStepRunning = false;
    }
    if (bStepRequested)
    {
        bStepRequested = false;
        bSavedFixedStep = FApp::UseFixedTimeStep();
        SavedFixedDelta = FApp::GetFixedDeltaTime();
        FApp::SetFixedDeltaTime(StepSeconds);
        FApp::SetUseFixedTimeStep(true);
        bStepRunning = true;
        UGameplayStatics::SetGamePaused(this, false);
    }
}

void UGASC_InspectionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!bActive || !Camera || !Controls) return;
    const double Now = FPlatformTime::Seconds();
    const float RealDelta = FMath::Clamp(float(Now - LastRealTime), 0.f, .1f);
    LastRealTime = Now;
    if (bStepHeld && Now >= NextRepeat)
    {
        bStepRequested = true;
        NextRepeat = Now + RepeatInterval;
    }
    const FVector Move = Controls->GetBoundActionValue(MoveAction).Get<FVector>();
    const FVector2D Stick = Controls->GetBoundActionValue(LookAction).Get<FVector2D>();
    const FVector2D Mouse = Controls->GetBoundActionValue(MouseLookAction).Get<FVector2D>();
    FRotator Rotation = Camera->GetActorRotation();
    Rotation.Yaw += Stick.X * 120.f * RealDelta + Mouse.X * .15f;
    Rotation.Pitch = FMath::Clamp(Rotation.Pitch + Stick.Y * 120.f * RealDelta + Mouse.Y * .15f, -89.f, 89.f);
    Camera->SetActorRotation(Rotation);
    const float SpeedInput = Controls->GetBoundActionValue(SpeedAction).Get<float>();
    CameraSpeed = FMath::Clamp(CameraSpeed * FMath::Pow(2.f, SpeedInput * RealDelta * 4.f), 10.f, 100000.f);
    const float Boost = Controls->GetBoundActionValue(BoostAction).Get<bool>() ? 4.f : 1.f;
    Camera->AddActorWorldOffset((Rotation.Vector() * Move.X + FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y) * Move.Y + FVector::UpVector * Move.Z).GetClampedToMaxSize(1.f) * CameraSpeed * Boost * RealDelta);
}

FText UGASC_InspectionComponent::GetOverlayText() const
{
    const auto KeysFor = [this](const UInputAction* Action)
    {
        FString Keys;
        for (const auto& Mapping : MappingContext->GetMappings())
        {
            if (Mapping.Action != Action) continue;
            if (!Keys.IsEmpty()) Keys += TEXT(" / ");
            Keys += Mapping.Key.GetDisplayName().ToString();
        }
        return Keys;
    };
    return FText::FromString(FString::Printf(
        TEXT("DEBUG CAMERA | %s\nStep: %.5f s | Speed: %.0f\nZoom: %.1f %s | Zoom step: %.1f\n\nExit: %s\nPause / resume: %s\nStep (hold to repeat): %s\n\nFly: %s\nLook: %s / %s\nBoost: %s\nSpeed: %s\nZoom in: %s\nZoom out: %s\nReset zoom: %s"),
        bPaused ? TEXT("PAUSED") : TEXT("RUNNING"), StepSeconds, CameraSpeed,
        Camera->GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic ? Camera->GetCameraComponent()->OrthoWidth : Camera->GetCameraComponent()->FieldOfView,
        Camera->GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic ? TEXT("cm width") : TEXT("deg FOV"),
        Camera->GetCameraComponent()->ProjectionMode == ECameraProjectionMode::Orthographic ? OrthoZoomStep : ZoomStepDegrees,
        *KeysFor(ToggleAction), *KeysFor(PauseAction), *KeysFor(StepAction), *KeysFor(MoveAction),
        *KeysFor(MouseLookAction), *KeysFor(LookAction), *KeysFor(BoostAction), *KeysFor(SpeedAction),
        *KeysFor(ZoomInAction), *KeysFor(ZoomOutAction), *KeysFor(ResetZoomAction)));
}

void UGASC_InspectionComponent::Exit()
{
    if (!bActive) return;
    if (OverlayWidget.IsValid())
    {
        if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
            if (UGameViewportClient* Viewport = LocalPlayer->ViewportClient)
                Viewport->RemoveViewportWidgetForPlayer(LocalPlayer, OverlayWidget.ToSharedRef());
        OverlayWidget.Reset();
    }
    if (bStepRunning)
    {
        FApp::SetUseFixedTimeStep(bSavedFixedStep);
        FApp::SetFixedDeltaTime(SavedFixedDelta);
    }
    bActive = bStepHeld = bStepRequested = bStepRunning = false;
    SetComponentTickEnabled(false);
    GetWorld()->bIsCameraMoveableWhenPaused = bSavedCameraMoveable;
    Controls->bBlockInput = false;
    if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
        Subsystem->RemoveMappingContext(MappingContext);
    Controller->SetIgnoreMoveInput(false);
    Controller->SetIgnoreLookInput(false);
    CastChecked<AGASCoursePlayerController>(Controller)->SetInspectionFullTick(bSavedFullTick);
    Controller->bShowMouseCursor = bSavedCursor;
    Controller->SetViewTarget(IsValid(PreviousView) ? PreviousView.Get() : Controller->GetPawn());
    if (Camera) Camera->Destroy();
    Camera = nullptr;
    UGameplayStatics::SetGamePaused(this, false);
    OnDebugModeChanged.Broadcast(false);
}

void UGASC_InspectionComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    Exit();
    FWorldDelegates::OnWorldTickEnd.Remove(TickEndHandle);
    if (Controller && Controls)
    {
        Controller->PopInputComponent(Controls);
        if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
            Subsystem->RemoveMappingContext(EntryMappingContext);
    }
    Super::EndPlay(Reason);
}
