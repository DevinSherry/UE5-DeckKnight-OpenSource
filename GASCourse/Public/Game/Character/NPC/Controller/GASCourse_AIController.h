// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "AIController.h"
#include "GASCourse_AIController.generated.h"

/**
 * @class AGASCourse_AIController
 * @brief Custom AI Controller for the GASCourse module.
 *
 * This class is responsible for managing AI behavior and interactions
 * within the GASCourse module. It inherits from the AAIController
 * class, allowing for customization of AI-related functionality.
 */
UCLASS()
class GASCOURSE_API AGASCourse_AIController : public AAIController
{
	GENERATED_BODY()
protected:
    virtual void OnUnPossess() override;
	
};
