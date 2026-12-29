#include "Game/Systems/AoE/GASC_AoEExamples.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Kismet/GameplayStatics.h"
#include "Game/Projectile/GASC_ProjectileData.h"
UGASC_AoEExampleStatus::UGASC_AoEExampleStatus()
{
    DurationPolicy = EGameplayEffectDurationType::Infinite;
    FInheritedTagContainer Tags;
    Tags.AddTag(Status_AoE_ExampleUtility);
    auto *Component = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("ExampleStatusTags"));
    GEComponents.Add(Component);
    Component->SetAndApplyTargetTagChanges(Tags);
}
AGASC_AoEExampleActor::AGASC_AoEExampleActor()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}
void AGASC_AoEExampleActor::BeginPlay()
{
    Super::BeginPlay();
    if (bSpawnOnBeginPlay)
        SpawnExample();
}
void AGASC_AoEExampleActor::SpawnExample()
{
    auto *Subsystem = GetWorld()->GetSubsystem<UGASC_AoESubsystem>();
    if (!Subsystem)
        return;
    if (bEnablePrototypeVisualization)
        Subsystem->bDrawShapes = true;
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = Definition;
    SpawnRequest.Owner = SpawnRequest.Instigator =
        GameplayOwner ? GameplayOwner.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
    SpawnRequest.Transform = GetActorTransform();
    SpawnRequest.ExplicitTarget = MovementTarget;
    SpawnRequest.EvaluationLevel = EvaluationLevel;
    SpawnRequest.bSustained = true;
    if (Group)
    {
        auto GroupRequest = Group->Request;
        GroupRequest.Spawn.Owner = SpawnRequest.Owner;
        GroupRequest.Spawn.Instigator = SpawnRequest.Instigator;
        GroupRequest.Spawn.Transform = SpawnRequest.Transform;
        GroupRequest.Spawn.EvaluationLevel = SpawnRequest.EvaluationLevel;
        GroupHandle = Subsystem->SpawnGroup(GroupRequest, FAoEBeforeSpawn());
    }
    else
        Instance = Subsystem->Spawn(SpawnRequest);
}
void AGASC_AoEExampleActor::StopExample()
{
    if (Instance)
        Instance->End();
    if (auto *Subsystem = GetWorld()->GetSubsystem<UGASC_AoESubsystem>(); Subsystem && GroupHandle.IsValid())
        Subsystem->CancelGroup(GroupHandle);
}

void UGASC_AoEExampleStatus::ConfigureProjectile(UGASC_ProjectileData *Data, UGASC_AoEDefinition *Trail)
{
    Data->ProjectilePoolingData.LifeTime = 3;
    FProjectileMovementFragment Movement;
    FProjectileCollisionFragment Collision;
    FProjectileAoERuntimeFragment AoE;
    AoE.Definition = Trail;
    AoE.bTrail = true;
    AoE.MaxPatches = 12;
    Data->ProjectileDataFragments = {FInstancedStruct::Make(Movement), FInstancedStruct::Make(Collision),
                                     FInstancedStruct::Make(AoE)};
}
