#pragma once
#include "GameplayEffect.h"
#include "GameFramework/Actor.h"
#include "Game/Systems/AoE/GASC_AoEBlueprint.h"
#include "GASC_AoEExamples.generated.h"
UCLASS()
class GASCOURSE_API UGASC_AoEExampleStatus : public UGameplayEffect
{
    GENERATED_BODY()
  public:
    UGASC_AoEExampleStatus();
    static void ConfigureProjectile(UGASC_ProjectileData *Data, UGASC_AoEDefinition *Trail);
};
UCLASS(BlueprintType)
class GASCOURSE_API UGASC_AoEGroupDefinition : public UDataAsset
{
    GENERATED_BODY()
  public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    FAoEGroupRequest Request;
};
/** Place in a test map, assign a generated definition and call SpawnExample from BP or details. */
UCLASS(Blueprintable)
class GASCOURSE_API AGASC_AoEExampleActor : public AActor
{
    GENERATED_BODY()
  public:
    AGASC_AoEExampleActor();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<UGASC_AoEDefinition> Definition;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<UGASC_AoEGroupDefinition> Group;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> GameplayOwner;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    TObjectPtr<AActor> MovementTarget;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    float EvaluationLevel = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bSpawnOnBeginPlay = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AoE")
    bool bEnablePrototypeVisualization = true;
    UPROPERTY(BlueprintReadOnly, Category = "AoE")
    TObjectPtr<UGASC_AoEInstance> Instance;
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "AoE")
    void SpawnExample();
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "AoE")
    void StopExample();
    virtual void BeginPlay() override;

  private:
    FGuid GroupHandle;
};
