// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Character/Player/GASCoursePlayerController.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "GASCourse/GASCourseCharacter.h"
#include "Components/StateTreeComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Game/Systems/CardEnergy/ActiveCardEnergy/GASC_ActiveCardResourceManager.h"
#include "Kismet/GameplayStatics.h"
#include "Game/Systems/Debugging/GASC_InspectionComponent.h"
#include "Game/Character/Player/GASCoursePlayerCharacter.h"
#include "Game/Input/GASC_InputDiagnostics.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/InputKeyDelegateBinding.h"

AGASCoursePlayerController::AGASCoursePlayerController(const FObjectInitializer& ObjectInitializer)
{
	bEnableMouseOverEvents = true;
    InspectionComponent = CreateDefaultSubobject<UGASC_InspectionComponent>(TEXT("DebugInspection"));
	PlayerStateTreeComponent = CreateDefaultSubobject<UStateTreeComponent>(TEXT("StateTreeComponent"));
	PlayerStateTreeComponent->SetTickGroup(TG_PrePhysics);
	PlayerStateTreeComponent->AddTickPrerequisiteActor(this);
}


void AGASCoursePlayerController::InitializeStateTree()
{
	
}

void AGASCoursePlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
}

void AGASCoursePlayerController::BeginPlayingState()
{
	Super::BeginPlayingState();
}

void AGASCoursePlayerController::BeginPlay()
{
	Super::BeginPlay();
    if (GASCInputDiagnostics::IsEnabled())
    {
        UE_LOG(LogTemp, Display, TEXT("[DeckInput] Diagnostics enabled; mappings below are from this executable's cooked content."));
        const TCHAR* ContextPaths[] = {
            TEXT("/Game/GASCourse/Game/Character/Input/Context/IMC_GASCharacter_DefaultGamepad.IMC_GASCharacter_DefaultGamepad"),
            TEXT("/Game/GASCourse/Game/Character/Input/Context/IMC_GASCharacter_ActiveAbilities.IMC_GASCharacter_ActiveAbilities")
        };
        for (const TCHAR* Path : ContextPaths)
        {
            if (const UInputMappingContext* MappingContext = LoadObject<UInputMappingContext>(nullptr, Path))
            {
                for (const FEnhancedActionKeyMapping& Mapping : MappingContext->GetMappings())
                {
                    UE_LOG(LogTemp, Display, TEXT("[DeckInput] Mapping Context=%s Key=%s Action=%s"),
                        *MappingContext->GetName(), *Mapping.Key.ToString(), *GetNameSafe(Mapping.Action));
                    for (const UInputTrigger* Trigger : Mapping.Triggers)
                    {
                        const UInputTriggerHold* Hold = Cast<UInputTriggerHold>(Trigger);
                        UE_LOG(LogTemp, Display, TEXT("[DeckInput]   Trigger=%s HoldThreshold=%.3f OneShot=%d"),
                            *GetNameSafe(Trigger ? Trigger->GetClass() : nullptr), Hold ? Hold->HoldTimeThreshold : 0.f,
                            Hold ? int32(Hold->bIsOneShot) : -1);
                    }
                }
            }
        }
        if (UClass* HandClass = LoadClass<UObject>(nullptr, TEXT("/Game/GASCourse/Game/UI/Game/Card/WBP_CurrentHand.WBP_CurrentHand_C")))
        {
            if (const UInputKeyDelegateBinding* Binding = Cast<UInputKeyDelegateBinding>(
                UBlueprintGeneratedClass::GetDynamicBindingObject(HandClass, UInputKeyDelegateBinding::StaticClass())))
            {
                for (const FBlueprintInputKeyDelegateBinding& KeyBinding : Binding->InputKeyDelegateBindings)
                {
                    UE_LOG(LogTemp, Display, TEXT("[DeckInput] CardWidget Key=%s Event=%d Function=%s"),
                        *KeyBinding.InputChord.Key.ToString(), int32(KeyBinding.InputKeyEvent), *KeyBinding.FunctionNameToBind.ToString());
                }
            }
        }
    }
}

bool AGASCoursePlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if (GASCInputDiagnostics::IsEnabled() && !Params.Key.IsAnalog())
    {
        const TCHAR* EventName = Params.Event == IE_Pressed ? TEXT("Pressed") :
            Params.Event == IE_Released ? TEXT("Released") : Params.Event == IE_Repeat ? TEXT("Repeat") : TEXT("Other");
        UE_LOG(LogTemp, Display, TEXT("[DeckInput] Raw Frame=%llu Key=%s Event=%s Device=%d Gamepad=%d Value=%.3f"),
            GFrameCounter, *Params.Key.ToString(), EventName, Params.InputDevice.GetId(), Params.Key.IsGamepadKey(), Params.AmountDepressed);
    }
    return Super::InputKey(Params);
}

void AGASCoursePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
}

AGASCoursePlayerState* AGASCoursePlayerController::GetGASCoursePlayerState() const
{
	return CastChecked<AGASCoursePlayerState>(PlayerState, ECastCheckedType::NullAllowed);
}

UGASCourseAbilitySystemComponent* AGASCoursePlayerController::GetGASCourseAbilitySystemComponent() const
{
	const AGASCoursePlayerState* PS = GetGASCoursePlayerState();
	return (PS ? PS->GetAbilitySystemComponent() : nullptr);
}

void AGASCoursePlayerController::PreProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PreProcessInput(DeltaTime, bGamePaused);
}

void AGASCoursePlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
    if (InspectionComponent && InspectionComponent->IsActive())
        if (auto* PlayerCharacter = Cast<AGASCoursePlayerCharacter>(GetPawn()))
            PlayerCharacter->ClearInspectionMovementInput();
	if (UGASCourseAbilitySystemComponent* ASC = GetGASCourseAbilitySystemComponent())
	{
        if (InspectionComponent && InspectionComponent->IsActive())
            ASC->ClearAbilityInput();
        else
            ASC->ProcessAbilityInput(DeltaTime, bGamePaused);
	}
	
	Super::PostProcessInput(DeltaTime, bGamePaused);
}

void AGASCoursePlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	AGASCoursePlayerState* PS = GetPlayerState<AGASCoursePlayerState>();
	if (PS)
	{
		// Init ASC with PS (Owner) and our new Pawn (AvatarActor)
		PS->GetAbilitySystemComponent()->InitAbilityActorInfo(PS, InPawn);
	}
	
	if (PlayerStateTreeComponent)
	{
        // Enforce this after Blueprint defaults have loaded: input -> StateTree -> movement/pose.
        PlayerStateTreeComponent->SetTickGroup(TG_PrePhysics);
        PlayerStateTreeComponent->AddTickPrerequisiteActor(this);
        if (ACharacter* ControlledCharacter = Cast<ACharacter>(InPawn))
        {
            ControlledCharacter->GetCharacterMovement()->AddTickPrerequisiteComponent(PlayerStateTreeComponent);
            ControlledCharacter->GetMesh()->AddTickPrerequisiteComponent(PlayerStateTreeComponent);
        }
		InitializeStateTree();
		PlayerStateTreeComponent->StartLogic();
	}

	if (UGASC_ActiveCardResourceManager* ActiveCardResourceManager = GetLocalPlayer()->GetSubsystem<UGASC_ActiveCardResourceManager>())
	{
		ActiveCardResourceManager->RegisterPlayer(this);
	}
}

void AGASCoursePlayerController::OnUnPossess()
{
    // StateTree exit tasks need the pawn/ASC context, which Super clears during unpossession.
    if (ACharacter* ControlledCharacter = Cast<ACharacter>(GetPawn()))
    {
        ControlledCharacter->GetCharacterMovement()->RemoveTickPrerequisiteComponent(PlayerStateTreeComponent);
        ControlledCharacter->GetMesh()->RemoveTickPrerequisiteComponent(PlayerStateTreeComponent);
    }
    TInlineComponentArray<UStateTreeComponent*> StateTrees(this);
    for (auto* StateTree : StateTrees)
        StateTree->StopLogic(TEXT("Unpossessed"));
	if (GetLocalPlayer())
	{
		if (UGASC_ActiveCardResourceManager* ActiveCardResourceManager = GetLocalPlayer()->GetSubsystem<UGASC_ActiveCardResourceManager>())
		{
			ActiveCardResourceManager->UnRegisterPlayer(this);
		}
	}
	Super::OnUnPossess();
}

void AGASCoursePlayerController::CreateHUD_Implementation()
{

}

void AGASCoursePlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	// Needed in case the PC wasn't valid when we Init-ed the ASC.
	if (AGASCoursePlayerState* PS = GetPlayerState<AGASCoursePlayerState>())
	{
		PS->GetAbilitySystemComponent()->InitAbilityActorInfo(PS, GetPawn());
	}
	CreateHUD();
}

void AGASCoursePlayerController::OnRep_Pawn()
{
	Super::OnRep_Pawn();
}

void AGASCoursePlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	GetMousePositionInViewport();
}

void AGASCoursePlayerController::OnDamageDealtCallback(const FGameplayEventData& Payload)
{
	OnDamageDealt(Payload);
	OnDamageDealtDelegate.Broadcast(Payload);
}

void AGASCoursePlayerController::GetMousePositionInViewport()
{
	const FVector2D MousePositionInViewport = UWidgetLayoutLibrary::GetMousePositionOnViewport(this);
	UGameplayStatics::DeprojectScreenToWorld(this, MousePositionInViewport, MousePositionDeprojectedToWorld, MouseDirectionDeprojectedToWorld);
}
