#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Game/Character/Player/GASCoursePlayerController.h"
#include "Game/Systems/Debugging/GASC_InspectionComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "InputKeyEventArgs.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UnrealClient.h"

/** Exercises actual Enhanced Input bindings across real PIE ticks, including paused ticks. */
class FGASCInspectionPIEExercise : public IAutomationLatentCommand
{
public:
    explicit FGASCInspectionPIEExercise(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds())
    {
        GetDefault<ULevelEditorPlaySettings>()->GetPlayNetMode(SavedNetMode);
        GetMutableDefault<ULevelEditorPlaySettings>()->SetPlayNetMode(PIE_Standalone);
    }
    virtual ~FGASCInspectionPIEExercise() override
    {
        GetMutableDefault<ULevelEditorPlaySettings>()->SetPlayNetMode(SavedNetMode);
    }
    bool Update() override
    {
        if (!PC.IsValid())
        {
            UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
            auto* Controller = World ? Cast<AGASCoursePlayerController>(World->GetFirstPlayerController()) : nullptr;
            if (!Controller || !Controller->GetPawn() || !Controller->InspectionComponent)
            {
                if (FPlatformTime::Seconds() - Started < 40) return false;
                Test->AddError(TEXT("PIE player controller was not ready after 40 seconds"));
                return true;
            }
            PC = Controller;
            // Test built-in bindings on this PIE instance, independent of user-authored IMCs.
            // No Blueprint defaults or asset mappings are modified or saved.
            auto* Inspection = Controller->InspectionComponent.Get();
            if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
            {
                Subsystem->RemoveMappingContext(Inspection->EntryMappingContext);
                Inspection->CreateDefaultMappings();
                Inspection->EntryMappingContext = NewObject<UInputMappingContext>(Inspection);
                for (const auto& Mapping : Inspection->MappingContext->GetMappings())
                    if (Mapping.Action == Inspection->ToggleAction)
                        Inspection->EntryMappingContext->MapKey(Inspection->ToggleAction, Mapping.Key) = Mapping;
                Subsystem->AddMappingContext(Inspection->EntryMappingContext, 10000);
            }
            BuildSequence();
            Next = FPlatformTime::Seconds() + .5;
        }
        if (FPlatformTime::Seconds() < Next) return false;
        if (Index >= Steps.Num()) return true;
        Test->AddInfo(Steps[Index].Name);
        Steps[Index].Action();
        if (Test->HasAnyErrors()) return true;
        Next = FPlatformTime::Seconds() + Steps[Index++].Delay;
        return false;
    }
private:
    struct FStep { FString Name; TFunction<void()> Action; double Delay; };
    TArray<FStep> Steps;
    TWeakObjectPtr<AGASCoursePlayerController> PC;
    FAutomationTestBase* Test;
    int32 Index = 0;
    double Started, Next = 0, Time = 0;
    FVector CameraLocation, PawnLocation;
    FRotator CameraRotation;
    TWeakObjectPtr<AActor> OriginalView;
    TWeakObjectPtr<APawn> OriginalPawn;
    bool bOriginalFixed = false;
    double OriginalFixedDelta = 0;
    EPlayNetMode SavedNetMode = PIE_Standalone;
    bool bConstrainAspect = false;
    double Speed = 0;
    TArray<FTransform> PausedPose;
    float InitialFOV = 0.f;
    float SavedZoomStep = 0.f;
    float InitialOrthoWidth = 0.f;
    UCameraComponent* InspectionCamera() const
    {
        return CastChecked<ACameraActor>(PC->GetViewTarget())->GetCameraComponent();
    }
    void Key(FKey Key, bool Down)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
    }
    void Axis(FKey Key, float Value)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Axis, Value));
    }
    void Add(const TCHAR* Name, TFunction<void()> Action, double Delay = .15)
    {
        Steps.Add({Name, MoveTemp(Action), Delay});
    }
    void Tap(FKey Input)
    {
        Add(TEXT("Press input"), [this, Input] { Key(Input, true); }, .05);
        Add(TEXT("Release input"), [this, Input] { Key(Input, false); });
    }
    void BuildSequence()
    {
        Add(TEXT("Save gameplay view and timing"), [this]
        {
            OriginalView = PC->GetViewTarget(); OriginalPawn = PC->GetPawn();
            CameraLocation = PC->PlayerCameraManager->GetCameraLocation();
            bConstrainAspect = PC->PlayerCameraManager->GetCameraCacheView().bConstrainAspectRatio;
            bOriginalFixed = FApp::UseFixedTimeStep(); OriginalFixedDelta = FApp::GetFixedDeltaTime();
        });
        Tap(EKeys::Backslash);
        Add(TEXT("Keyboard entry pauses and preserves possession"), [this]
        {
            Test->TestTrue(TEXT("Inspection is active"), PC->InspectionComponent->IsActive());
            Test->TestTrue(TEXT("World paused immediately"), PC->GetWorld()->IsPaused());
            Test->TestTrue(TEXT("Original pawn stays possessed"), PC->GetPawn() == OriginalPawn.Get());
            Test->TestTrue(TEXT("View is a free camera"), PC->GetViewTarget()->IsA<ACameraActor>());
            if (const auto* FreeCamera = Cast<ACameraActor>(PC->GetViewTarget()))
                Test->TestEqual(TEXT("Gameplay aspect constraint retained"), bool(FreeCamera->GetCameraComponent()->bConstrainAspectRatio), bConstrainAspect);
            Test->TestTrue(TEXT("Camera starts at gameplay view"), PC->GetViewTarget()->GetActorLocation().Equals(CameraLocation, 5.f));
            Time = PC->GetWorld()->GetTimeSeconds();
            PawnLocation = PC->GetPawn()->GetActorLocation();
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            Key(EKeys::W, true);
        }, .3);
        Add(TEXT("Camera flies while simulation stays frozen"), [this]
        {
            Key(EKeys::W, false);
            Test->TestTrue(TEXT("Paused camera moved"), FVector::Dist(CameraLocation, PC->GetViewTarget()->GetActorLocation()) > 10.f);
            Test->TestEqual(TEXT("Paused world time is unchanged"), double(PC->GetWorld()->GetTimeSeconds()), Time);
            Test->TestTrue(TEXT("Character did not move"), PC->GetPawn()->GetActorLocation().Equals(PawnLocation, .01f));
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            Key(EKeys::E, true);
        }, .2);
        Add(TEXT("Vertical keyboard flight works"), [this]
        {
            Key(EKeys::E, false);
            Test->TestTrue(TEXT("Camera ascended"), PC->GetViewTarget()->GetActorLocation().Z > CameraLocation.Z + 10.f);
            CameraRotation = PC->GetViewTarget()->GetActorRotation();
            Axis(EKeys::MouseX, 20.f);
        });
        Add(TEXT("Mouse look works while paused"), [this]
        {
            Test->TestFalse(TEXT("Camera yaw changed"), FMath::IsNearlyEqual(CameraRotation.Yaw, PC->GetViewTarget()->GetActorRotation().Yaw));
            Time = PC->GetWorld()->GetTimeSeconds();
        });
        Add(TEXT("Configure a custom zoom step"), [this]
        {
            InitialFOV = InspectionCamera()->FieldOfView;
            SavedZoomStep = PC->InspectionComponent->ZoomStepDegrees;
            PC->InspectionComponent->ZoomStepDegrees = 7.5f;
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            Time = PC->GetWorld()->GetTimeSeconds();
        });
        Tap(EKeys::Equals);
        Add(TEXT("Zoom in uses the custom step while paused"), [this]
        {
            Test->TestEqual(TEXT("Zoom in reduces FOV by 7.5 degrees"), InspectionCamera()->FieldOfView, InitialFOV - 7.5f);
            Test->TestTrue(TEXT("Zoom does not move the camera"), PC->GetViewTarget()->GetActorLocation().Equals(CameraLocation, .01f));
            Test->TestEqual(TEXT("Zoom does not advance simulation"), double(PC->GetWorld()->GetTimeSeconds()), Time);
        });
        Tap(EKeys::Hyphen);
        Add(TEXT("Zoom out reverses the custom step"), [this]
        {
            Test->TestEqual(TEXT("Zoom out increases FOV by 7.5 degrees"), InspectionCamera()->FieldOfView, InitialFOV);
            PC->InspectionComponent->ZoomStepDegrees = 1000.f;
        });
        Tap(EKeys::Equals);
        Add(TEXT("Zoom in stops at its limit"), [this]
        {
            Test->TestEqual(TEXT("Minimum FOV enforced"), InspectionCamera()->FieldOfView, PC->InspectionComponent->MinZoomFOV);
        });
        Tap(EKeys::Hyphen);
        Add(TEXT("Zoom out stops at its limit"), [this]
        {
            Test->TestEqual(TEXT("Maximum FOV enforced"), InspectionCamera()->FieldOfView, PC->InspectionComponent->MaxZoomFOV);
        });
        Tap(EKeys::Home);
        Add(TEXT("Reset zoom restores the entry FOV"), [this]
        {
            Test->TestEqual(TEXT("Reset restores entry FOV"), InspectionCamera()->FieldOfView, InitialFOV);
            PC->InspectionComponent->ZoomStepDegrees = SavedZoomStep;
            InspectionCamera()->SetProjectionMode(ECameraProjectionMode::Orthographic);
            InitialOrthoWidth = InspectionCamera()->OrthoWidth;
        });
        Tap(EKeys::Equals);
        Add(TEXT("Orthographic zoom changes width"), [this]
        {
            Test->TestEqual(TEXT("Orthographic width steps in"), InspectionCamera()->OrthoWidth,
                FMath::Max(PC->InspectionComponent->MinOrthoZoomWidth, InitialOrthoWidth - PC->InspectionComponent->OrthoZoomStep));
        });
        Tap(EKeys::Home);
        Add(TEXT("Orthographic zoom resets"), [this]
        {
            Test->TestEqual(TEXT("Original orthographic width restored"), InspectionCamera()->OrthoWidth, InitialOrthoWidth);
            InspectionCamera()->SetProjectionMode(ECameraProjectionMode::Perspective);
        });
        Add(TEXT("Camera remains still after releasing flight and look"), [this]
        {
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            CameraRotation = PC->GetViewTarget()->GetActorRotation();
        }, .2);
        Add(TEXT("No stale camera input during pause"), [this]
        {
            Test->TestTrue(TEXT("Released camera position stable"), PC->GetViewTarget()->GetActorLocation().Equals(CameraLocation, .01f));
            Test->TestTrue(TEXT("Released camera rotation stable"), PC->GetViewTarget()->GetActorRotation().Equals(CameraRotation, .01f));
            Speed = PC->InspectionComponent->CameraSpeed;
            Key(EKeys::Gamepad_DPad_Up, true);
        }, .2);
        Add(TEXT("Camera speed adjusts while paused"), [this]
        {
            Key(EKeys::Gamepad_DPad_Up, false);
            Test->TestTrue(TEXT("Speed increased"), PC->InspectionComponent->CameraSpeed > Speed);
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            Key(EKeys::LeftShift, true); Key(EKeys::W, true);
        }, .2);
        Add(TEXT("Speed boost works while paused"), [this]
        {
            Key(EKeys::W, false); Key(EKeys::LeftShift, false);
            Test->TestTrue(TEXT("Boost increases flight distance"), FVector::Dist(CameraLocation, PC->GetViewTarget()->GetActorLocation()) > PC->InspectionComponent->CameraSpeed * .35f);
            Time = PC->GetWorld()->GetTimeSeconds();
            if (const auto* PlayerCharacter = Cast<ACharacter>(PC->GetPawn()))
                PausedPose = PlayerCharacter->GetMesh()->GetComponentSpaceTransforms();
        });
        Tap(EKeys::Period);
        Add(TEXT("One tap advances exactly 1/60 second then pauses"), [this]
        {
            const double Advanced = PC->GetWorld()->GetTimeSeconds() - Time;
            Test->AddInfo(FString::Printf(TEXT("Single step advanced %.9f seconds"), Advanced));
            Test->TestTrue(TEXT("Exactly one fixed tick"), FMath::IsNearlyEqual(Advanced, double(1.f / 60.f), .0001));
            Test->TestTrue(TEXT("Paused again after step"), PC->GetWorld()->IsPaused());
            Test->TestEqual(TEXT("Fixed timing mode restored"), FApp::UseFixedTimeStep(), bOriginalFixed);
            Test->TestEqual(TEXT("Fixed delta restored"), FApp::GetFixedDeltaTime(), OriginalFixedDelta);
            if (const auto* PlayerCharacter = Cast<ACharacter>(PC->GetPawn()))
            {
                const auto& SteppedPose = PlayerCharacter->GetMesh()->GetComponentSpaceTransforms();
                bool bPoseAdvanced = false;
                for (int32 Bone = 0; Bone < FMath::Min(PausedPose.Num(), SteppedPose.Num()); ++Bone)
                    bPoseAdvanced |= !PausedPose[Bone].Equals(SteppedPose[Bone], .00001f);
                Test->TestTrue(TEXT("Skeletal animation pose advances with the step"), bPoseAdvanced);
            }
            Time = PC->GetWorld()->GetTimeSeconds(); Key(EKeys::Period, true);
        }, .8);
        Add(TEXT("Hold repeats fixed steps"), [this]
        {
            Key(EKeys::Period, false);
            Test->TestTrue(TEXT("Holding stepped more than once"), PC->GetWorld()->GetTimeSeconds() - Time > .04);
        });
        Add(TEXT("Releasing step stops repetition"), [this] { Time = PC->GetWorld()->GetTimeSeconds(); }, .25);
        Add(TEXT("Released step leaves world frozen"), [this]
        {
            Test->TestEqual(TEXT("No extra steps after release"), double(PC->GetWorld()->GetTimeSeconds()), Time);
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/InspectionPaused.png"), true, false);
        });
        Tap(EKeys::P);
        Add(TEXT("Unpause retains free camera and blocks character input"), [this]
        {
            Test->TestFalse(TEXT("World running"), PC->GetWorld()->IsPaused());
            Test->TestTrue(TEXT("Free camera retained"), PC->GetViewTarget()->IsA<ACameraActor>());
            Time = PC->GetWorld()->GetTimeSeconds();
            PawnLocation = PC->GetPawn()->GetActorLocation();
            CameraLocation = PC->GetViewTarget()->GetActorLocation(); Key(EKeys::W, true);
        }, .3);
        Add(TEXT("Running camera moves independently"), [this]
        {
            Key(EKeys::W, false);
            Test->TestTrue(TEXT("World time advances"), PC->GetWorld()->GetTimeSeconds() > Time);
            Test->TestTrue(TEXT("Camera moves while running"), FVector::Dist(CameraLocation, PC->GetViewTarget()->GetActorLocation()) > 10.f);
            Test->TestTrue(TEXT("W did not steer character"), PC->GetPawn()->GetActorLocation().Equals(PawnLocation, 1.f));
        });
        Tap(EKeys::Equals);
        Add(TEXT("Zoom works during running simulation"), [this]
        {
            Test->TestFalse(TEXT("Zoom leaves running simulation unpaused"), PC->GetWorld()->IsPaused());
            Test->TestEqual(TEXT("Running zoom changes FOV"), InspectionCamera()->FieldOfView, InitialFOV - SavedZoomStep);
        });
        Tap(EKeys::Home);
        Tap(EKeys::P);
        Add(TEXT("Pause again and exit"), [this] { Test->TestTrue(TEXT("Paused again"), PC->GetWorld()->IsPaused()); });
        Tap(EKeys::Backslash);
        Add(TEXT("Exit restores gameplay and resumes"), [this]
        {
            Test->TestFalse(TEXT("Inspection inactive"), PC->InspectionComponent->IsActive());
            Test->TestFalse(TEXT("Exit resumes simulation"), PC->GetWorld()->IsPaused());
            Test->TestEqual(TEXT("Original view restored"), PC->GetViewTarget(), OriginalView.Get());
            Test->TestFalse(TEXT("Movement input restored"), PC->IsMoveInputIgnored());
            Test->TestFalse(TEXT("Look input restored"), PC->IsLookInputIgnored());
            PawnLocation = PC->GetPawn()->GetActorLocation(); Key(EKeys::W, true);
        }, .3);
        Add(TEXT("Gameplay movement works after exit"), [this]
        {
            Key(EKeys::W, false);
            Test->TestTrue(TEXT("W steers character again"), FVector::Dist(PawnLocation, PC->GetPawn()->GetActorLocation()) > 1.f);
        });
        Tap(EKeys::Gamepad_Special_Left);
        Add(TEXT("Re-entry starts with gameplay zoom"), [this]
        {
            Test->TestEqual(TEXT("Debug zoom never changes gameplay FOV"), InspectionCamera()->FieldOfView, InitialFOV);
        });
        Tap(EKeys::Gamepad_RightShoulder);
        Add(TEXT("Gamepad zooms in"), [this]
        {
            Test->TestEqual(TEXT("Right shoulder zooms in"), InspectionCamera()->FieldOfView, InitialFOV - SavedZoomStep);
        });
        Tap(EKeys::Gamepad_LeftShoulder);
        Add(TEXT("Gamepad zooms out"), [this]
        {
            Test->TestEqual(TEXT("Left shoulder zooms out"), InspectionCamera()->FieldOfView, InitialFOV);
        });
        Tap(EKeys::Gamepad_RightShoulder);
        Tap(EKeys::Gamepad_RightThumbstick);
        Add(TEXT("Gamepad resets zoom"), [this]
        {
            Test->TestEqual(TEXT("Right stick click resets FOV"), InspectionCamera()->FieldOfView, InitialFOV);
        });
        Add(TEXT("Gamepad enters inspection"), [this]
        {
            Test->TestTrue(TEXT("Gamepad entry works"), PC->InspectionComponent->IsActive() && PC->GetWorld()->IsPaused());
            CameraLocation = PC->GetViewTarget()->GetActorLocation();
            Axis(EKeys::Gamepad_LeftY, .03f);
            CameraRotation = PC->GetViewTarget()->GetActorRotation();
            Axis(EKeys::Gamepad_RightX, .03f);
        }, .2);
        Add(TEXT("Stick dead zones prevent idle drift"), [this]
        {
            Test->TestTrue(TEXT("Small stick input does not move camera"), PC->GetViewTarget()->GetActorLocation().Equals(CameraLocation, .01f));
            Test->TestTrue(TEXT("Small stick input does not rotate camera"), PC->GetViewTarget()->GetActorRotation().Equals(CameraRotation, .01f));
            Axis(EKeys::Gamepad_RightX, 0.f);
            Axis(EKeys::Gamepad_LeftY, 1.f);
        }, .3);
        Add(TEXT("Gamepad flies while paused"), [this]
        {
            Axis(EKeys::Gamepad_LeftY, 0.f);
            Test->TestTrue(TEXT("Left stick moves camera"), FVector::Dist(CameraLocation, PC->GetViewTarget()->GetActorLocation()) > 10.f);
            CameraRotation = PC->GetViewTarget()->GetActorRotation();
            Axis(EKeys::Gamepad_RightX, 1.f);
        }, .2);
        Add(TEXT("Gamepad looks while paused"), [this]
        {
            Axis(EKeys::Gamepad_RightX, 0.f);
            Test->TestFalse(TEXT("Right stick rotates camera"), FMath::IsNearlyEqual(CameraRotation.Yaw, PC->GetViewTarget()->GetActorRotation().Yaw));
            Time = PC->GetWorld()->GetTimeSeconds();
        });
        Tap(EKeys::Gamepad_FaceButton_Right);
        Add(TEXT("Gamepad steps once"), [this]
        {
            Test->TestTrue(TEXT("Gamepad step is 1/60 second"), FMath::IsNearlyEqual(double(PC->GetWorld()->GetTimeSeconds()) - Time, double(1.f / 60.f), .0001));
        });
        Tap(EKeys::Gamepad_FaceButton_Bottom);
        Add(TEXT("Gamepad unpauses without leaving camera"), [this]
        {
            Test->TestTrue(TEXT("Gamepad unpause retains camera"), !PC->GetWorld()->IsPaused() && PC->GetViewTarget()->IsA<ACameraActor>());
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/InspectionRunning.png"), true, false);
        });
        Tap(EKeys::Gamepad_Special_Left);
        Add(TEXT("Gamepad exits while running"), [this]
        {
            Test->TestTrue(TEXT("Gamepad exit restores gameplay"), !PC->InspectionComponent->IsActive() && !PC->GetWorld()->IsPaused() && PC->GetViewTarget() == OriginalView.Get());
        });
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCInspectionPIETest, "GASCourse.Debug.Inspection.PIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCInspectionPIETest::RunTest(const FString&)
{
    if (GEditor->PlayWorld)
    {
        AddError(TEXT("Stop the current PIE session before running this test"));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/GASCourse/Game/Maps/GASCourse_Default")));
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FGASCInspectionPIEExercise(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

/** Reproduces head-only culling and compares the corrected render at the same paused pose. */
class FGASCInspectionCloseupPIEExercise : public IAutomationLatentCommand
{
public:
    explicit FGASCInspectionCloseupPIEExercise(FAutomationTestBase* InTest):Test(InTest) {}
    bool Update() override
    {
        if (FPlatformTime::Seconds()<Next) return false;
        UWorld* World=GEditor?GEditor->PlayWorld:nullptr;
        auto* PC=World?Cast<AGASCoursePlayerController>(World->GetFirstPlayerController()):nullptr;
        auto* Character=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
        if (!Character || World->TimeSeconds<1)
        {
            if (FPlatformTime::Seconds()-Started<40) return false;
            Test->AddError(TEXT("Close-up PIE player was not ready")); return true;
        }
        auto* Inspection=PC->InspectionComponent.Get();
        auto* Leader=Character->GetMesh();
        if (Phase==0)
        {
            OriginalView=PC->GetViewTarget();
            Inspection->Toggle();
            Character->GetComponents<USkeletalMeshComponent>(Meshes);
            Test->TestFalse(TEXT("Modular leader uses animated rather than head-only fixed bounds"),bool(Leader->bComponentUseFixedSkelBounds));
            if (!Test->TestTrue(TEXT("Character has a spine bone for the close-up"),Leader->GetBoneIndex(TEXT("spine_03"))!=INDEX_NONE)) return true;
            Target=Leader->GetBoneLocation(TEXT("spine_03"));
            Test->TestTrue(TEXT("Shared culling bounds include the animated torso"),Leader->Bounds.GetBox().IsInside(Target));
            Test->TestTrue(TEXT("Shared culling bounds span the body"),Leader->Bounds.BoxExtent.Z>60);
            Test->AddInfo(FString::Printf(TEXT("Animated body bounds: origin=%s extent=%s | torso=%s"),*Leader->Bounds.Origin.ToString(),*Leader->Bounds.BoxExtent.ToString(),*Target.ToString()));
            PlaceCamera(PC,Inspection,60);
            // Recreate the old setting only on this PIE instance; no asset is edited by the test.
            SetFixedBounds(Leader,true);
            Test->TestFalse(TEXT("Legacy head-only bounds exclude the visible torso"),Leader->Bounds.GetBox().IsInside(Target));
            Phase=1; Next=FPlatformTime::Seconds()+.5; return false;
        }
        if (Phase==1)
        {
            ReadCenter(PC,Before);
            Screenshot(TEXT("LegacyBounds-60"));
            Phase=5; Next=FPlatformTime::Seconds()+.2; return false;
        }
        if (Phase==5)
        {
            // Screenshot requests render on the next frame, before changing the old bounds.
            SetFixedBounds(Leader,false);
            Phase=2; Next=FPlatformTime::Seconds()+.5; return false;
        }
        if (Phase==2)
        {
            TArray<FColor> After; ReadCenter(PC,After);
            int32 Changed=0;
            if (Before.Num()==After.Num()) for (int32 I=0; I<After.Num(); ++I)
                if (FMath::Max3(FMath::Abs(int32(Before[I].R)-After[I].R),FMath::Abs(int32(Before[I].G)-After[I].G),FMath::Abs(int32(Before[I].B)-After[I].B))>16) ++Changed;
            Test->TestTrue(TEXT("Corrected bounds restore rendered torso pixels at the same paused camera and pose"),After.Num()>0 && Changed>After.Num()/10);
            Test->AddInfo(FString::Printf(TEXT("Restored torso pixels: %d / %d"),Changed,After.Num()));
            Screenshot(TEXT("CorrectedBounds-60"));
            Phase=3; Next=FPlatformTime::Seconds()+.2; return false;
        }
        if (Phase==4)
        {
            const auto& View=PC->PlayerCameraManager->GetCameraCacheView();
            Test->TestTrue(TEXT("Debug view retains the project near clip"),FMath::IsNearlyEqual(View.GetFinalPerspectiveNearClipPlane(),GNearClippingPlane));
            Test->TestTrue(TEXT("Body bounds remain valid during close-up inspection"),Leader->Bounds.GetBox().IsInside(Leader->GetBoneLocation(TEXT("spine_03"))));
            Test->AddInfo(FString::Printf(TEXT("Closeup distance=%.1f paused=%d near=%.3f"),Distance,Inspection->bPaused,View.GetFinalPerspectiveNearClipPlane()));
            Screenshot(*FString::Printf(TEXT("%s-%.0f"),Inspection->bPaused?TEXT("Paused"):TEXT("Running"),Distance));
            Phase=3; Next=FPlatformTime::Seconds()+.2; return false;
        }
        const float Distances[]={500,250,120,60,30,15,120,60,30};
        if (Stage<UE_ARRAY_COUNT(Distances))
        {
            if (Stage==6) Inspection->TogglePause();
            Target=Leader->GetBoneLocation(TEXT("spine_03"));
            Distance=Distances[Stage++]; PlaceCamera(PC,Inspection,Distance);
            Phase=4; Next=FPlatformTime::Seconds()+.4; return false;
        }
        Inspection->Exit();
        Test->TestTrue(TEXT("Close-up inspection restores gameplay view and resumes"),!Inspection->IsActive() && !World->IsPaused() && PC->GetViewTarget()==OriginalView.Get());
        return true;
    }
private:
    void SetFixedBounds(USkeletalMeshComponent* Leader,bool Fixed)
    {
        Leader->bComponentUseFixedSkelBounds=Fixed;
        for (auto* Mesh:Meshes) { Mesh->InvalidateCachedBounds(); Mesh->UpdateBounds(); Mesh->MarkRenderTransformDirty(); }
    }
    void PlaceCamera(APlayerController* PC,UGASC_InspectionComponent* Inspection,float InDistance)
    {
        const FVector Offset=PC->GetPawn()->GetActorForwardVector()*InDistance;
        Inspection->Camera->SetActorLocationAndRotation(Target+Offset,(-Offset).Rotation());
    }
    void ReadCenter(APlayerController* PC,TArray<FColor>& Pixels)
    {
        FViewport* Viewport=PC->GetLocalPlayer()->ViewportClient->Viewport;
        const FIntPoint Center=Viewport->GetSizeXY()/2;
        Test->TestTrue(TEXT("Read rendered close-up pixels"),Viewport->ReadPixels(Pixels,FReadSurfaceDataFlags(),FIntRect(Center.X-80,Center.Y-80,Center.X+80,Center.Y+80)));
    }
    void Screenshot(const TCHAR* Suffix)
    {
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Automation/InspectionCloseup-%s.png"),Suffix),true,false);
    }
    FAutomationTestBase* Test;
    double Started=FPlatformTime::Seconds(),Next=0;
    int32 Phase=0,Stage=0;
    float Distance=0;
    FVector Target;
    TWeakObjectPtr<AActor> OriginalView;
    TArray<USkeletalMeshComponent*> Meshes;
    TArray<FColor> Before;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCInspectionCloseupPIETest,"GASCourse.Debug.Inspection.CloseupPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGASCInspectionCloseupPIETest::RunTest(const FString&)
{
    if (GEditor->PlayWorld) { AddError(TEXT("Stop PIE before running this test")); return false; }
    ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/GASCourse/Game/Maps/GASCourse_Default")));
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FGASCInspectionCloseupPIEExercise(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
