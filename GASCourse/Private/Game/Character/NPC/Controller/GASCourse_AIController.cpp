// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/Character/NPC/Controller/GASCourse_AIController.h"

#include "Components/StateTreeComponent.h"

void AGASCourse_AIController::OnUnPossess()
{
    // Stop while the pawn is still accessible: AIController's base cleanup runs after clearing it.
    TInlineComponentArray<UStateTreeComponent*> StateTrees(this);
    for (auto* StateTree : StateTrees)
        StateTree->StopLogic(TEXT("Unpossessed"));
    Super::OnUnPossess();
}
