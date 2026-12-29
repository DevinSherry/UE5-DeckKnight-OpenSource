#include "Tests/GASC_ProjectileTrailTestTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "NiagaraSystem.h"
#include "Game/Projectile/GASCourseProjectile.h"
#include "Game/Systems/Subsystems/ProjectilePooling/GASC_ProjectilePoolingSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCProjectileTrailPoolTest,
    "GASCourse.Projectile.Trail.PoolLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCProjectileTrailPoolTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world"), World)) return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    UGASC_ProjectilePoolingSubsystem* Pool = World->GetSubsystem<UGASC_ProjectilePoolingSubsystem>();
    if (!TestNotNull(TEXT("Projectile pool"), Pool))
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        return false;
    }
    AGASCourseProjectile* Projectile = Pool->GetAvailableProjectile();
    if (!TestNotNull(TEXT("Claimed projectile"), Projectile))
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        return false;
    }

    Projectile->ProjectileNiagaraComponent->DestroyComponent();
    UGASCProjectileTrailTestComponent* Trail = NewObject<UGASCProjectileTrailTestComponent>(Projectile);
    Trail->SetAutoActivate(false);
    Trail->SetupAttachment(Projectile->GetRootComponent());
    Trail->RegisterComponent();
    Projectile->ProjectileNiagaraComponent = Trail;
    UNiagaraSystem* Asset = NewObject<UNiagaraSystem>();

    for (int32 Shot = 0; Shot < 2; ++Shot)
    {
        if (Shot > 0)
            TestEqual(TEXT("Pool reuses the same actor"), Pool->GetAvailableProjectile(), Projectile);
        Projectile->SetActorLocation(FVector(1000.0 * (Shot + 1), 200.0, 300.0));
        Projectile->ProjectileVisualsFragment.ProjectileTrailTransformOverride =
            FTransform(FVector(25.0, 0.0, 10.0));
        Projectile->ApplyProjectileTrailVFX(Asset);

        TestEqual(TEXT("Exactly one activation per shot"), Trail->ActivationCount, Shot + 1);
        TestTrue(TEXT("Each shot resets the simulation"), Trail->bLastActivationReset);
        TestTrue(TEXT("Trail offset is applied before activation"),
            Trail->ActivationTransform.GetLocation().Equals(Projectile->GetActorLocation() + FVector(25.0, 0.0, 10.0)));
        TestTrue(TEXT("Active trail renders"), Trail->GetRenderingEnabled() && !Trail->bHiddenInGame);

        Projectile->ReturnProjectileToPool();
        TestEqual(TEXT("Return never restarts Niagara"), Trail->ActivationCount, Shot + 1);
        TestFalse(TEXT("Pooled trail is inactive"), Trail->IsActive());
        TestTrue(TEXT("Pooled trail is hidden"), Trail->bHiddenInGame);
        TestFalse(TEXT("Pooled trail cannot render"), Trail->GetRenderingEnabled());
        TestFalse(TEXT("Pooled trail does not tick"), Trail->IsComponentTickEnabled());
        TestEqual(TEXT("Asset is retained for reuse"), Trail->GetAsset(), Asset);
        Projectile->ReturnProjectileToPool();
        Projectile->ApplyProjectileTrailVFX(Asset);
        TestEqual(TEXT("Late activation cannot restart a returned projectile"), Trail->ActivationCount, Shot + 1);
    }

    Pool->GetAvailableProjectile();
    Projectile->ApplyProjectileTrailVFX(Asset);
    Projectile->ApplyProjectileTrailVFX(nullptr);
    TestFalse(TEXT("A shot without a trail stops the previous effect"), Trail->IsActive());
    TestFalse(TEXT("A shot without a trail cannot render the previous effect"), Trail->GetRenderingEnabled());
    Projectile->ReturnProjectileToPool();
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return true;
}
#endif
