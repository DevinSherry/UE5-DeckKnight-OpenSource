#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "Misc/AutomationTest.h"
#include "HAL/IConsoleManager.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "GASC_AoEGeometry.h"
#include "Game/Systems/Damage/Pipeline/GASC_ResourceHitContext.h"
#include "Game/Systems/Damage/Statics/GASC_ResourcePipelineStatics.h"
#include "GASC_AoEGroundProjection.h"
#include "GASC_AoEState.h"
#include "GASC_AoEDirection.h"
#include "GASC_AoETestAbility.h"
#include "Game/Systems/AoE/GASC_AoEBlueprint.h"
#include "Game/Systems/AoE/GASC_AoEFragmentLibrary.h"
#include "Game/Systems/AoE/GASC_AoEExamples.h"
#include "Engine/World.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNotifyQueue.h"
#include "EngineUtils.h"
#include "Components/SphereComponent.h"
#include "Components/BoxComponent.h"
#include "Game/Systems/AoE/GASC_AoEDebugAuthoring.h"
#include "Game/Systems/AoE/GASC_AoEDraftPreparation.h"
#include "Game/Systems/Targeting/Filtering/GASC_TargetFilter_GameplayRules.h"
#include "Game/Systems/Targeting/AreaofEffect/GASC_TargetFilter_ActorClass.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "TargetingSystem/TargetingPreset.h"
#include "AIController.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraDataInterfaceArrayInt.h"
#include "NiagaraTypes.h"
#include "Engine/GameInstance.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "PackageTools.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#endif
namespace AoETests
{
UGASC_AoEDefinition *Definition(bool Instant = false)
{
    auto *ResultDefinition = NewObject<UGASC_AoEDefinition>();
    FAoEShapeFragment Shape;
    Shape.Shapes.AddDefaulted();
    FAoELifetimeFragment Life;
    Life.bInstant = Instant;
    Life.Duration = 3;
    ResultDefinition->Fragments = {GASC_AoE::Make(TEXT("Shape"), Shape), GASC_AoE::Make(TEXT("Lifetime"), Life)};
    return ResultDefinition;
}
struct FWorld
{
    UWorld *World;
    FWorld()
    {
        const auto Values = UWorld::InitializationValues()
                                .AllowAudioPlayback(false)
                                .CreatePhysicsScene(true)
                                .CreateNavigation(false)
                                .CreateAISystem(false)
                                .ShouldSimulatePhysics(false);
        World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    }
    ~FWorld()
    {
        World->DestroyWorld(false);
    }
};
} // namespace AoETests
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEResourceHitCopyTest, "DeckKnight.AoE.Runtime.ResourceHitPropagation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEResourceHitCopyTest::RunTest(const FString&)
{
    AoETests::FWorld TestWorld;
    AActor* Target = TestWorld.World->SpawnActor<AActor>();
    UBoxComponent* Collision = NewObject<UBoxComponent>(Target);
    Target->SetRootComponent(Collision); Collision->RegisterComponent();
    FGameplayEffectContextHandle Original(new FGASCourseGameplayEffectContext());
    FHitResult StaleHit(Target, Collision, FVector(999), FVector::UpVector);
    Original.AddHitResult(StaleHit);
    // A real definition is required when SetContext recaptures source data.
    FGameplayEffectSpec ResourceSpec(GetDefault<UGameplayEffect>(), Original, 1.0f);
    FHitResult OverlapHit(Target, Collision, FVector(10, 20, 30), FVector::ZeroVector);
    OverlapHit.TraceStart = FVector(1, 2, 3); OverlapHit.TraceEnd = FVector(10, 20, 30);
    GASC_ResourcePipeline::CopyHitToResourceSpec(ResourceSpec, OverlapHit);
    const FHitResult* Copied = ResourceSpec.GetContext().GetHitResult();
    TestNotNull(TEXT("Nonblocking overlap is propagated"), Copied);
    if (!Copied) return false;
    TestFalse(TEXT("Overlap is not fabricated as blocking"), Copied->bBlockingHit);
    TestEqual(TEXT("Target preserved"), Copied->GetActor(), Target);
    TestEqual(TEXT("Collision component preserved"), Copied->GetComponent(), static_cast<UPrimitiveComponent*>(Collision));
    TestEqual(TEXT("Query origin preserved"), Copied->TraceStart, OverlapHit.TraceStart);
    TestEqual(TEXT("Original shared context untouched"), Original.GetHitResult()->ImpactPoint, StaleHit.ImpactPoint);
    // Exercise the same presence predicate used by the resource panel and both Blueprint getters.
    // A nonblocking overlap must not disappear merely because no surface trace was requested.
    const auto* OverlapLogContext = static_cast<const FGASCourseGameplayEffectContext*>(ResourceSpec.GetContext().Get());
    TestTrue(TEXT("Resource panel recognizes overlap log data"),
        UGASC_ResourcePipelineStatics::HasHitResultData(OverlapLogContext->ResourceModLogEntry.HitResult));
    TestFalse(TEXT("Resource panel rejects empty hit data"),
        UGASC_ResourcePipelineStatics::HasHitResultData(FHitResult()));
    FHitContext HitContext;
    HitContext.HitResult = *Copied;
    TestEqual(TEXT("Blueprint hit getter preserves overlap target"),
        UGASC_ResourcePipelineStatics::GetHitResultCopy(HitContext).GetActor(), Target);
    FResourceModificationContext ModificationContext;
    ModificationContext.HitContext = HitContext;
    TestEqual(TEXT("Blueprint resource getter preserves overlap target"),
        UGASC_ResourcePipelineStatics::GetHitResultCopyFromDamageContext(ModificationContext).GetActor(), Target);
    FHitResult ContactHit = OverlapHit;
    ContactHit.bBlockingHit = true; ContactHit.BoneName = TEXT("spine_01");
    ContactHit.ImpactPoint = FVector(4, 5, 6); ContactHit.ImpactNormal = FVector::UpVector;
    GASC_ResourcePipeline::CopyHitToResourceSpec(ResourceSpec, ContactHit);
    const auto* LogContext = static_cast<const FGASCourseGameplayEffectContext*>(ResourceSpec.GetContext().Get());
    TestEqual(TEXT("Refined hit replaces prior hit"), ResourceSpec.GetContext().GetHitResult()->BoneName, ContactHit.BoneName);
    TestEqual(TEXT("Log retains same impact"), LogContext->ResourceModLogEntry.HitResult.ImpactPoint, ContactHit.ImpactPoint);
    TestEqual(TEXT("Log retains normal"), LogContext->ResourceModLogEntry.HitResult.ImpactNormal, ContactHit.ImpactNormal);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEFragmentBlueprintTest, "DeckKnight.AoE.Authoring.LiveFragmentBlueprintAPI",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEFragmentBlueprintTest::RunTest(const FString&)
{
    AoETests::FWorld TestWorld;
    auto* Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    FAoESpawnRequest Request; Request.Definition = AoETests::Definition();
    auto* Instance = Subsystem->Spawn(Request);
    FString Error; FName EntryId; FAoEShapeFragment Shape;
    TestTrue(TEXT("Typed read"), UGASC_AoEFragmentLibrary::GetShapeFragment(TestWorld.World, Instance->Handle, Shape, EntryId, Error));
    Shape.Shapes[0].Radius = 450;
    TestTrue(TEXT("Typed live modify"), UGASC_AoEFragmentLibrary::SetShapeFragment(TestWorld.World, Instance->Handle, Shape, Error, EAoEFragmentWrite::Modify, EntryId));
    TestEqual(TEXT("Runtime shape updated"), GASC_AoE::Find<FAoEShapeFragment>(Instance->GetFragments())->Shapes[0].Radius, 450.f);
    FAoEPulseFragment Pulse; Pulse.Interval = .75f;
    Instance->Internal().bInEvent = true;
    TestTrue(TEXT("First queued edit"), UGASC_AoEFragmentLibrary::SetPulseFragment(TestWorld.World, Instance->Handle, Pulse, Error));
    FAoEProtectionFragment Protection; Protection.Cooldown = .8f;
    TestTrue(TEXT("Second queued edit"), UGASC_AoEFragmentLibrary::SetProtectionFragment(TestWorld.World, Instance->Handle, Protection, Error));
    TestNotNull(TEXT("Queued edits compose"), GASC_AoE::Find<FAoEPulseFragment>(Instance->Internal().PendingEdits));
    Instance->Internal().bInEvent = false;
    Subsystem->Tick(.01f);
    TestNotNull(TEXT("First queued edit committed"), GASC_AoE::Find<FAoEPulseFragment>(Instance->GetFragments()));
    TestTrue(TEXT("Remove by type"), UGASC_AoEFragmentLibrary::RemoveFragmentByType(TestWorld.World, Instance->Handle, FAoEProtectionFragment::StaticStruct(), Error));
    TestNull(TEXT("Removed live fragment"), GASC_AoE::Find<FAoEProtectionFragment>(Instance->GetFragments()));
    FAoEGroupRequest GroupRequest; GroupRequest.Spawn = Request; GroupRequest.Count = 2; GroupRequest.Delay = 1;
    const FGuid Group = Subsystem->SpawnGroup(GroupRequest, {});
    Subsystem->Tick(.01f);
    const auto Writes = UGASC_AoEFragmentLibrary::SetGroupShapeFragment(TestWorld.World, Group, Shape, EAoEFragmentWrite::Modify);
    TestEqual(TEXT("Existing and pending results"), Writes.Num(), 2);
    for (const auto& Result : Writes) TestTrue(TEXT("Member edit accepted"), Result.bSuccess);
    const auto Reads = UGASC_AoEFragmentLibrary::GetGroupShapeFragments(TestWorld.World, Group);
    TestEqual(TEXT("Typed group read includes pending"), Reads.Num(), 2);
    for (const auto& Result : Reads) TestEqual(TEXT("Each group candidate modified"), Result.Fragment.Shapes[0].Radius, 450.f);
    TestEqual(TEXT("Shared asset unchanged"), GASC_AoE::Find<FAoEShapeFragment>(Request.Definition->Fragments)->Shapes[0].Radius, 200.f);
    GroupRequest.Delay = 0;
    const FGuid PendingGroup = Subsystem->SpawnGroup(GroupRequest, {});
    UGASC_AoEFragmentLibrary::SetGroupShapeFragment(TestWorld.World, PendingGroup, Shape, EAoEFragmentWrite::Modify);
    Subsystem->Tick(.01f);
    for (const auto& Member : UGASC_AoEFragmentLibrary::GetGroupShapeFragments(TestWorld.World, PendingGroup))
    {
        TestFalse(TEXT("Pending edited member actually spawned"), Member.Member.bPendingSpawn);
        TestEqual(TEXT("Spawn uses edited private definition"), Member.Fragment.Shapes[0].Radius, 450.f);
    }
    FAoEDamageFragment Damage;
    TestTrue(TEXT("Add repeated damage entry"), UGASC_AoEFragmentLibrary::SetDamageFragment(TestWorld.World, Instance->Handle, Damage, Error, EAoEFragmentWrite::Add));
    TestTrue(TEXT("Add second damage entry"), UGASC_AoEFragmentLibrary::SetDamageFragment(TestWorld.World, Instance->Handle, Damage, Error, EAoEFragmentWrite::Add));
    TestFalse(TEXT("Ambiguous type reads fail"), UGASC_AoEFragmentLibrary::GetDamageFragment(TestWorld.World, Instance->Handle, Damage, EntryId, Error));
    FAoEHealingFragment Healing;
    TestTrue(TEXT("Replace selected entry with another type"), UGASC_AoEFragmentLibrary::SetHealingFragment(TestWorld.World, Instance->Handle, Healing, Error, EAoEFragmentWrite::Replace, FAoEDamageFragment::StaticStruct()->GetFName()));
    Shape.Shapes[0].Radius = -1;
    TestFalse(TEXT("Invalid edit rejected"), UGASC_AoEFragmentLibrary::SetShapeFragment(TestWorld.World, Instance->Handle, Shape, Error));
    TestEqual(TEXT("Rejected edit preserves committed geometry"), GASC_AoE::Find<FAoEShapeFragment>(Instance->GetFragments())->Shapes[0].Radius, 450.f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEDirectionPresetTest, "DeckKnight.AoE.Motion.DirectionPresets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEDirectionPresetTest::RunTest(const FString&)
{
    FAoEMotionFragment Motion;
    FAoESpawnRequest Request;
    Request.Transform = FTransform(FRotator(0, 90, 0), FVector(100, 0, 0));
    TestTrue(TEXT("Authored direction retains spawn-local behavior"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42).Equals(FVector::RightVector, .001f));
    Motion.DirectionPreset = EAoEDirectionPreset::Random;
    const FVector WorldRandom = GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42);
    TestTrue(TEXT("Random defaults to unit XY direction"), FMath::IsNearlyZero(WorldRandom.Z) && WorldRandom.IsNormalized());
    TestEqual(TEXT("Random sample is stable between phases"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42), WorldRandom);
    Motion.RandomDirectionSpace = EAoEDirectionSpace::InstigatorLocal;
    TestTrue(TEXT("Missing instigator uses spawn rotation"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42).Equals(Request.Transform.GetRotation().RotateVector(WorldRandom), .001f));
    Motion.bRandomDirection3D = true;
    TestTrue(TEXT("Full 3D sample is normalized"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42).IsNormalized());
    Request.bHasGroupMovementCenter = true;
    Request.GroupMovementCenter = FVector::ZeroVector;
    Motion.DirectionPreset = EAoEDirectionPreset::GroupOutward;
    TestEqual(TEXT("Outward from fixed center"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42), FVector::ForwardVector);
    Motion.DirectionPreset = EAoEDirectionPreset::GroupInward;
    TestEqual(TEXT("Inward toward fixed center"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42), -FVector::ForwardVector);
    Request.GroupMovementCenter = Request.Transform.GetLocation();
    TestTrue(TEXT("Center member has a valid authored fallback"), GASC_AoEMotion::ResolveDirection(Motion, Request, Request.Transform, 42).Equals(FVector::RightVector, .001f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEGroundProjectionTest, "DeckKnight.AoE.Presentation.GroundProjection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEGroundProjectionTest::RunTest(const FString&)
{
    AoETests::FWorld TestWorld;
    AActor* FloorActor = TestWorld.World->SpawnActor<AActor>();
    UBoxComponent* FloorCollision = NewObject<UBoxComponent>(FloorActor);
    FloorActor->SetRootComponent(FloorCollision);
    FloorCollision->SetBoxExtent(FVector(500, 500, 10));
    FloorCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    FloorCollision->SetCollisionResponseToAllChannels(ECR_Block);
    FloorCollision->RegisterComponent();
    FloorCollision->SetWorldLocation(FVector(0, 0, -10));
    const FTransform OriginalTransform(FRotator(15, 30, 45), FVector(0, 0, 100), FVector(2));
    FAoEMediaEntry Entry;
    FCollisionQueryParams QueryParams;
    TestTrue(TEXT("Disabled projection preserves placement"),
        GASC_AoEPresentation::ProjectOntoGround(TestWorld.World, Entry, OriginalTransform, QueryParams).Equals(OriginalTransform));
    Entry.bProjectPresentationOntoGround = true;
    Entry.GroundSurfaceOffset = 2;
    const FTransform Projected = GASC_AoEPresentation::ProjectOntoGround(TestWorld.World, Entry, OriginalTransform, QueryParams);
    TestTrue(TEXT("Projects to floor plus surface offset"), Projected.GetLocation().Equals(FVector(0, 0, 2), .01f));
    TestTrue(TEXT("Retains authored rotation"), Projected.GetRotation().Equals(OriginalTransform.GetRotation()));
    TestEqual(TEXT("Retains authored scale"), Projected.GetScale3D(), OriginalTransform.GetScale3D());
    TestEqual(TEXT("Does not mutate gameplay/source origin"), OriginalTransform.GetLocation(), FVector(0, 0, 100));
    QueryParams.AddIgnoredActor(FloorActor);
    TestTrue(TEXT("Ignored surfaces or misses preserve original placement"),
        GASC_AoEPresentation::ProjectOntoGround(TestWorld.World, Entry, OriginalTransform, QueryParams).Equals(OriginalTransform));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEEventMotionTest, "DeckKnight.AoE.Runtime.EventMotion",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEEventMotionTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Target = TestWorld.World->SpawnActor<AActor>();
    auto *TargetCollision = NewObject<USphereComponent>(Target);
    Target->SetRootComponent(TargetCollision);
    TargetCollision->SetSphereRadius(5);
    TargetCollision->SetCollisionProfileName(TEXT("Mesh"));
    TargetCollision->RegisterComponent();
    TargetCollision->SetWorldLocation(FVector(150, 0, 0));
    auto *Definition = AoETests::Definition();
    GASC_AoE::FindMutable<FAoEShapeFragment>(Definition->Fragments)->Shapes[0].Radius = 200;
    FAoETelegraphFragment Warning;
    Warning.Duration = 1;
    FAoEPulseFragment Pulse;
    Pulse.Interval = 1;
    Pulse.bPulseOnActivation = false;
    FAoEMotionFragment Motion;
    Motion.bUseEventMotion = true;
    FAoEMotionEntry Growth;
    Growth.Trigger = EAoEMotionTrigger::Telegraph;
    Growth.ValueStart = .1f;
    Growth.ValueEnd = 1;
    Motion.ScalingEntries.Add(Growth);
    FAoEMotionEntry Ending;
    Ending.Trigger = EAoEMotionTrigger::Ended;
    Ending.DurationSource = EAoEMotionDuration::Explicit;
    Ending.Duration = .5f;
    Ending.ValueStart = 1;
    Ending.ValueEnd = .1f;
    Motion.ScalingEntries.Add(Ending);
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Warning"), Warning));
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Pulse"), Pulse));
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Motion"), Motion));
    FAoESpawnRequest Request;
    Request.Definition = Definition;
    auto *Instance = Subsystem->Spawn(Request);
    TestEqual(TEXT("Telegraph entry starts immediately"), Instance->State, EAoEState::Telegraphing);
    TestTrue(TEXT("Telegraph initial scale"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.1f)));
    Subsystem->Tick(.5f);
    TestTrue(TEXT("Telegraph uses warning duration"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.55f), .001));
    Instance->SetPaused(true);
    Subsystem->Tick(.5f);
    TestEqual(TEXT("Pause freezes motion clock"), Instance->GetSnapshot().ScalingMotion.Elapsed, .5f);
    Instance->SetPaused(false);
    Subsystem->Tick(.5f);
    TestEqual(TEXT("Warning completes into active"), Instance->State, EAoEState::Active);
    TestTrue(TEXT("Activation holds warning final scale"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(1)));
    TestEqual(TEXT("Activation acquires using completed warning size"), Instance->GetSnapshot().Context.Targets.Num(), 1);
    Subsystem->Tick(1.f);
    TestTrue(TEXT("Unselected pulse holds scale"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(1)));
    Instance->End(EAoEEndReason::Expired);
    const FTransform Termination = Instance->GetSnapshot().Transform;
    TestEqual(TEXT("Ending motion does not retain gameplay"), Instance->State, EAoEState::Ended);
    Subsystem->Tick(.25f);
    TestTrue(TEXT("Ended snapshot geometry is immutable"), Instance->GetSnapshot().Transform.Equals(Termination));
    TestTrue(TEXT("Ending presentation has independent scale"), Instance->GetSnapshot().EndingPresentationTransform.GetScale3D().Equals(FVector(.55f), .001));
    Subsystem->Tick(.25f);
    TestFalse(TEXT("Ending track completes"), Instance->Internal().bEndingMotion);

    // Pulse restarts use a stable baseline; continuous entries retain one clock across manual pulses.
    Definition->Fragments.RemoveAll([](const FAoEFragmentEntry &Entry) { return Entry.Id == TEXT("Warning"); });
    Motion.ScalingEntries.Reset();
    Growth.Trigger = EAoEMotionTrigger::Pulse;
    Growth.ValueStart = .5f;
    Growth.ValueEnd = 1;
    Motion.ScalingEntries.Add(Growth);
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    Instance = Subsystem->Spawn(Request);
    Instance->ManualPulse();
    TestEqual(TEXT("Pulse query precedes scale restart"), Instance->GetSnapshot().Context.Targets.Num(), 1);
    TestTrue(TEXT("First pulse applies curve start after acquisition"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.5f)));
    Subsystem->Tick(.5f);
    TestTrue(TEXT("Pulse automatic duration is interval"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.75f)));
    const float Schedule = Instance->GetSnapshot().NextPulse;
    Instance->ManualPulse();
    TestTrue(TEXT("Manual restart uses original baseline"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.5f)));
    TestEqual(TEXT("Manual pulse does not shift schedule"), Instance->GetSnapshot().NextPulse, Schedule);
    Instance->End();
    Motion.ScalingEntries[0].PulseBehavior = EAoEMotionPulse::Continue;
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    Instance = Subsystem->Spawn(Request);
    Instance->ManualPulse();
    Subsystem->Tick(.5f);
    const float Elapsed = Instance->GetSnapshot().ScalingMotion.Elapsed;
    Instance->ManualPulse();
    TestEqual(TEXT("Continuous manual pulse keeps clock"), Instance->GetSnapshot().ScalingMotion.Elapsed, Elapsed);
    TestEqual(TEXT("Continuous motion uses remaining lifetime"), Instance->GetSnapshot().ScalingMotion.Duration, 3.f);
    Instance->End();

    // Definition validation rejects ambiguous clocks and duplicate trigger entries.
    FString Error;
    GASC_AoE::FindMutable<FAoELifetimeFragment>(Definition->Fragments)->Duration = -1;
    TestFalse(TEXT("Indefinite continuous motion needs duration override"), UGASC_AoEDefinition::Validate(Definition->Fragments, Error));
    Motion.ScalingEntries[0].DurationSource = EAoEMotionDuration::Explicit;
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    TestTrue(TEXT("Explicit duration supports indefinite life"), UGASC_AoEDefinition::Validate(Definition->Fragments, Error));
    const FAoEMotionEntry Duplicate = Motion.ScalingEntries[0];
    Motion.ScalingEntries.Add(Duplicate);
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    TestFalse(TEXT("Duplicate trigger is rejected"), UGASC_AoEDefinition::Validate(Definition->Fragments, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEMotionBoundaryTest, "DeckKnight.AoE.Runtime.MotionBoundaries",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEMotionBoundaryTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Definition = AoETests::Definition();
    FAoETelegraphFragment Warning;
    Warning.Duration = 1;
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Warning"), Warning));
    FAoEMotionFragment Motion;
    Motion.bUseEventMotion = true;
    Motion.Mode = EAoEMotion::Direction;
    FAoEMotionEntry Growth;
    Growth.Trigger = EAoEMotionTrigger::Telegraph;
    Growth.DurationSource = EAoEMotionDuration::Explicit;
    Growth.Duration = 2;
    Growth.ValueStart = 1;
    Growth.ValueEnd = 3;
    Motion.ScalingEntries.Add(Growth);
    FAoEMotionEntry Travel;
    Travel.ValueStart = Travel.ValueEnd = 100;
    Motion.TranslationEntries.Add(Travel);
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Motion"), Motion));
    FAoESpawnRequest Request;
    Request.Definition = Definition;
    auto *Instance = Subsystem->Spawn(Request);
    Subsystem->Tick(1);
    TestTrue(TEXT("Override does not extend warning; holds interrupted scale"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(2)));
    Subsystem->Tick(.5f);
    TestTrue(TEXT("Translation starts independently on activation"), Instance->GetSnapshot().Transform.GetLocation().Equals(FVector(50,0,0), .01));
    TestTrue(TEXT("Translation leaves held scaling unchanged"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(2)));
    Instance->End();
    Motion.ScalingEntries[0].Interruption = EAoEMotionInterruption::CompleteToFinal;
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    Instance = Subsystem->Spawn(Request);
    Subsystem->Tick(1);
    TestTrue(TEXT("Opted-in boundary completes scale"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(3)));
    Instance->End();

    // An attached scaling track follows the socket frame and survives a world-space freeze.
    auto *AnchorActor = TestWorld.World->SpawnActor<AActor>();
    auto *Anchor = NewObject<USceneComponent>(AnchorActor);
    AnchorActor->SetRootComponent(Anchor);
    Anchor->RegisterComponent();
    Motion.Mode = EAoEMotion::Stationary;
    Motion.TranslationEntries.Reset();
    Motion.ScalingEntries[0].Duration = 1;
    Motion.ScalingEntries[0].Completion = EAoEMotionCompletion::RestoreStart;
    *GASC_AoE::FindMutable<FAoEMotionFragment>(Definition->Fragments) = Motion;
    Request.bFollow = true;
    Request.Anchor = Anchor;
    Instance = Subsystem->Spawn(Request);
    Anchor->SetWorldLocation(FVector(100,0,0));
    Subsystem->Tick(.5f);
    TestTrue(TEXT("Motion remains relative to moving anchor"), Instance->GetSnapshot().Transform.GetLocation().Equals(FVector(100,0,0)));
    Instance->FreezeInWorld();
    Anchor->SetWorldLocation(FVector(200,0,0));
    Subsystem->Tick(.5f);
    TestTrue(TEXT("Frozen frame survives anchor movement"), Instance->GetSnapshot().Transform.GetLocation().Equals(FVector(100,0,0)));
    TestTrue(TEXT("Restore start restores scale only"), Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(1)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEPurposeGroupsTest, "DeckKnight.AoE.Runtime.PresentationPurposeGroups",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEPurposeGroupsTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto CountActors = [&]() {
        int32 Count = 0;
        for (TActorIterator<AActor> ActorIterator(TestWorld.World); ActorIterator; ++ActorIterator) ++Count;
        return Count;
    };
    FAoEMediaEntry Media;
    Media.Kind = EAoEMediaKind::Actor;
    Media.ActorClass = AActor::StaticClass();
    FAoEPresentationFragment Presentation;
    FAoEPresentationPurposeGroup Shared;
    Shared.Purposes = int32(EAoEPresentationPurpose::Activation) | int32(EAoEPresentationPurpose::Pulse);
    Shared.Entries = {Media};
    Shared.bLingering = true;
    Presentation.PurposeGroups.Add(Shared);
    FAoEPresentationPurposeGroup PulseOnly;
    PulseOnly.Purposes = int32(EAoEPresentationPurpose::Pulse);
    PulseOnly.Playback = EAoEPlayback::RandomAlternative;
    PulseOnly.Entries = {Media, Media};
    Presentation.PurposeGroups.Add(PulseOnly);
    FAoEPresentationPurposeGroup EndOnly;
    EndOnly.Purposes = int32(EAoEPresentationPurpose::Ended);
    EndOnly.Entries = {Media};
    EndOnly.bAllowEndEffectsToFinish = false;
    Presentation.PurposeGroups.Add(EndOnly);
    EndOnly.bAllowEndEffectsToFinish = true;
    Presentation.PurposeGroups.Add(EndOnly);
    auto *Definition = AoETests::Definition();
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Presentation"), Presentation));
    FAoESpawnRequest Request;
    Request.Definition = Definition;
    auto *Instance = Subsystem->Prepare(Request);
    Instance->State = EAoEState::Active;
    const int32 InitialCount = CountActors();
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    Instance->ResolveEvent(EAoETrigger::Activation, {});
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Shared pulse suppressed but separate pulse group plays one random alternative"), CountActors(), InitialCount + 2);
    TestEqual(TEXT("Only activation group lingers"), Instance->Internal().Media.Num(), 1);
    Instance->End(EAoEEndReason::Expired, true);
    TestEqual(TEXT("Only enabled ending group survives cleanup"), CountActors(), InitialCount + 1);

    FAoEPresentationFragment Legacy;
    Legacy.Events = {EAoETrigger::Telegraph, EAoETrigger::Pulse};
    Legacy.Entries = {Media};
    Legacy.bLingering = true;
    Legacy.Playback = EAoEPlayback::RandomAlternative;
    Legacy.bAllowEndEffectsToFinish = false;
    Legacy.NormalizePurposeGroups();
    TestEqual(TEXT("Legacy migrates to one group"), Legacy.PurposeGroups.Num(), 1);
    TestTrue(TEXT("All legacy purposes preserved"), Legacy.PurposeGroups[0].Matches(EAoETrigger::Telegraph) && Legacy.PurposeGroups[0].Matches(EAoETrigger::Pulse));
    TestTrue(TEXT("Legacy options preserved"), Legacy.PurposeGroups[0].bLingering && !Legacy.PurposeGroups[0].bAllowEndEffectsToFinish && Legacy.PurposeGroups[0].Playback == EAoEPlayback::RandomAlternative);
    TestEqual(TEXT("Legacy assets preserved"), Legacy.PurposeGroups[0].Entries.Num(), 1);
    Legacy.PurposeGroups.Reset();
    Legacy.NormalizePurposeGroups();
    TestTrue(TEXT("Removing every migrated group does not resurrect legacy data"), Legacy.PurposeGroups.IsEmpty());
    TArray<FAoEFragmentEntry> Fragments = {GASC_AoE::Make(TEXT("Presentation"), Presentation)};
    TestEqual(TEXT("Draft recursively discovers and deduplicates grouped assets"), GASC_AoEDebugAuthoring::CollectSoftReferences(Fragments).Num(), 1);
    FString Error;
    TestTrue(TEXT("Grouped references validate"), GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Fragments, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoENiagaraAssetTest, "DeckKnight.AoE.Runtime.NiagaraSectorExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoENiagaraAssetTest::RunTest(const FString &)
{
    auto *Definition = LoadObject<UGASC_AoEDefinition>(nullptr, TEXT("/Game/GASCourse/Game/Systems/AoE/Examples/Niagara/DA_AoE_NiagaraActiveSectors.DA_AoE_NiagaraActiveSectors"));
    if (!TestNotNull(TEXT("Example definition saved"), Definition)) return false;
    TArray<FAoEFragmentEntry> Fragments;
    FString Error;
    if (!TestTrue(TEXT("Saved example resolves"), Definition->Resolve(Fragments, Error))) return false;
    auto *Presentation = GASC_AoE::Find<FAoEPresentationFragment>(Fragments);
    if (!Presentation || Presentation->PurposeGroups.IsEmpty()) return false;
    auto Media = Presentation->PurposeGroups[0].Entries[0];
    auto *System = Cast<UNiagaraSystem>(Media.Asset.LoadSynchronous());
    if (!TestNotNull(TEXT("Niagara system saved"), System)) return false;
    if (!TestEqual(TEXT("Saved system contains an emitter"), System->GetEmitterHandles().Num(), 1)) return false;
    if (!TestNotNull(TEXT("Emitter survives asset reload"), System->GetEmitterHandles()[0].GetInstance().Emitter.Get())) return false;
    Definition->RefreshLoadedNiagaraParameters();
    auto *Component = NewObject<UNiagaraComponent>();
    Component->SetAsset(System);
    FAoESnapshot Snapshot; Snapshot.Fragments = Fragments;
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    bool bValid = false;
    TestEqual(TEXT("Outer radius bound in local centimeters"), Component->GetVariableFloat(TEXT("User.OuterRadius"), bValid), 400.f);
    TestTrue(TEXT("Float override exists"), bValid);
    TestEqual(TEXT("Complete shape subdivision count"), Component->GetVariableInt(TEXT("User.SubdivisionCount"), bValid), 8);
    TestTrue(TEXT("Active array matches saved targeting"), UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayInt32(Component, TEXT("User.ActiveSectors")) == TArray<int32>({0, 2, 4, 6}));
    Media.NiagaraPlacement = EAoENiagaraPlacement::ActiveSectors;
    Media.RuntimeSectorIndex = 2;
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestEqual(TEXT("Repeated system receives one wedge"), Component->GetVariableInt(TEXT("User.SubdivisionCount"), bValid), 1);
    TestEqual(TEXT("Repeated system receives wedge width"), Component->GetVariableFloat(TEXT("User.AngleDegrees"), bValid), 45.f);
    TestTrue(TEXT("Repeated active index is local zero"), UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayInt32(Component, TEXT("User.ActiveSectors")) == TArray<int32>({0}));
    Media.RuntimeSectorIndex = 3;
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestTrue(TEXT("Inactive repeated wedge supplies no coverage"), UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayInt32(Component, TEXT("User.ActiveSectors")).IsEmpty());
    // Motion changes Snapshot.Transform; parameter-driven effects must receive that evaluated
    // size on every presentation update without also inheriting it from the component transform.
    Media.RuntimeSectorIndex = 2;
    Media.bScaleNiagaraShapeParameters = true;
    Snapshot.Transform.SetScale3D(FVector(.25f));
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestEqual(TEXT("Motion shrinks bound radius"), Component->GetVariableFloat(TEXT("User.OuterRadius"), bValid), 100.f);
    TestEqual(TEXT("Inner radius shrinks consistently"), Component->GetVariableFloat(TEXT("User.InnerRadius"), bValid), 25.f);
    TestTrue(TEXT("Parameter-driven motion is not applied twice"), GASC_AoENiagara::PlacementTransform(Media, Snapshot).GetScale3D().Equals(FVector::OneVector));
    Snapshot.Transform.SetScale3D(FVector(2.f));
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestEqual(TEXT("Subsequent motion update grows radius"), Component->GetVariableFloat(TEXT("User.OuterRadius"), bValid), 800.f);
    for (auto &Parameter : Media.UserParameters)
        if (Parameter.FragmentBinding == EAoEFragmentBinding::ShapeOuterRadius)
            Parameter.FragmentBinding = EAoEFragmentBinding::ShapeDiameter;
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestEqual(TEXT("Diameter is twice the motion-scaled radius"), Component->GetVariableFloat(TEXT("User.OuterRadius"), bValid), 1600.f);
    Media.bScaleNiagaraShapeParameters = false;
    GASC_AoENiagara::Bind(Component, Media, Snapshot);
    TestEqual(TEXT("Default bindings retain local dimensions"), Component->GetVariableFloat(TEXT("User.OuterRadius"), bValid), 800.f);
    TestTrue(TEXT("Default placement retains component scale"), GASC_AoENiagara::PlacementTransform(Media, Snapshot).GetScale3D().Equals(FVector(2.f)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoENiagaraBindingTest, "DeckKnight.AoE.Runtime.NiagaraFragmentBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoENiagaraBindingTest::RunTest(const FString &)
{
    FAoEShapeData Shape;
    Shape.Kind = EAoEShape::Ring; Shape.Subdivisions = 8;
    TestEqual(TEXT("Authored empty means all wedges"), GASC_AoENiagara::ActiveSectors(Shape).Num(), 8);
    Shape.ActiveSectors = {0, 3, 7};
    TestTrue(TEXT("Only authored wedges"), GASC_AoENiagara::ActiveSectors(Shape) == Shape.ActiveSectors);
    Shape.bRandomizeActiveSectors = true;
    TestTrue(TEXT("Random empty means no wedges"), GASC_AoENiagara::ActiveSectors(Shape).IsEmpty());
    Shape.ResolvedActiveSectors = {1, 5};
    TestTrue(TEXT("Visualization consumes gameplay random choices"), GASC_AoENiagara::ActiveSectors(Shape) == Shape.ResolvedActiveSectors);
    FAoEShapeFragment Shapes; Shapes.Shapes.Add(Shape);
    FAoESnapshot Snapshot;
    Snapshot.Transform = FTransform(FRotator::ZeroRotator, FVector(100, 200, 0), FVector(2));
    Snapshot.Fragments = {GASC_AoE::Make(TEXT("Shape"), Shapes), GASC_AoE::Make(TEXT("Lifetime"), FAoELifetimeFragment())};
    FAoEMediaEntry Media;
    Media.NiagaraPlacement = EAoENiagaraPlacement::ActiveSectors; Media.RuntimeSectorIndex = 0;
    const auto Transform = GASC_AoENiagara::PlacementTransform(Media, Snapshot);
    TestTrue(TEXT("First wedge center follows targeting convention"), FMath::IsNearlyEqual(Transform.Rotator().Yaw, -157.5, .001));
    TestTrue(TEXT("Scale applied exactly once by placement"), Transform.GetScale3D().Equals(FVector(2)));
    FAoENiagaraParameter Parameter;
    Parameter.Source = EAoEParameterSource::FragmentBinding;
    Parameter.FragmentBinding = EAoEFragmentBinding::ShapeActiveSectors;
    Media.UserParameters = {Parameter};
    FString Error;
    TestFalse(TEXT("Reject float destination for sector array"), GASC_AoENiagara::Validate(Media, Snapshot.Fragments, Error));
    Media.UserParameters[0].Type = EAoEParameterType::IntegerArray;
    TestTrue(TEXT("Accept integer-array destination"), GASC_AoENiagara::Validate(Media, Snapshot.Fragments, Error));
    Media.ShapeIndex = 9;
    TestFalse(TEXT("Reject invalid shape selector"), GASC_AoENiagara::Validate(Media, Snapshot.Fragments, Error));
    Media.ShapeIndex = 0;
    Media.UserParameters[0].Type = EAoEParameterType::Float;
    Media.UserParameters[0].FragmentBinding = EAoEFragmentBinding::PulseInterval;
    TestFalse(TEXT("Reject absent source fragment"), GASC_AoENiagara::Validate(Media, Snapshot.Fragments, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEPresentationFinishTest, "DeckKnight.AoE.Runtime.PresentationFinishPolicy",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEPresentationFinishTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Definition = AoETests::Definition();
    FAoETelegraphFragment Warning;
    Warning.Duration = 1;
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Warning"), Warning));
    FAoEPresentationFragment Presentation;
    FAoEPresentationPurposeGroup Natural;
    Natural.Purposes = int32(EAoEPresentationPurpose::Telegraph);
    Natural.bLingering = true;
    Natural.FinishPolicy = EAoEPresentationFinishPolicy::FinishNaturally;
    FAoEMediaEntry ActorVisual;
    ActorVisual.Kind = EAoEMediaKind::Actor;
    ActorVisual.ActorClass = AActor::StaticClass();
    ActorVisual.Lifetime = 2;
    Natural.Entries = {ActorVisual};
    auto Immediate = Natural;
    Immediate.FinishPolicy = EAoEPresentationFinishPolicy::DestroyImmediately;
    Presentation.PurposeGroups = {Natural, Immediate};
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Presentation"), Presentation));
    FAoESpawnRequest Request;
    Request.Definition = Definition;
    auto *Instance = Subsystem->Spawn(Request);
    TestEqual(TEXT("Both warning groups created"), Instance->Internal().OwnedMedia.Num(), 2);
    if (Instance->Internal().OwnedMedia.Num() != 2) return false;
    TWeakObjectPtr<AActor> NaturalActor = Instance->Internal().OwnedMedia[0].Actor;
    TWeakObjectPtr<AActor> ImmediateActor = Instance->Internal().OwnedMedia[1].Actor;
    Subsystem->Tick(1);
    TestEqual(TEXT("Warning transitions to active"), Instance->State, EAoEState::Active);
    TestTrue(TEXT("Natural warning survives activation"), NaturalActor.IsValid() && !NaturalActor->IsActorBeingDestroyed());
    TestTrue(TEXT("Immediate warning is destroyed"), !ImmediateActor.IsValid() || ImmediateActor->IsActorBeingDestroyed());
    TestTrue(TEXT("Released lingering actor has finite tail lifetime"), NaturalActor.IsValid() && NaturalActor->GetLifeSpan() > 0);
    TestTrue(TEXT("Released warning stops following AoE"), Instance->Internal().Media.IsEmpty());
    TestTrue(TEXT("No duplicate ownership after release"), Instance->Internal().OwnedMedia.IsEmpty());
    Instance->End();

    // Silent destruction remains an explicit immediate-cleanup contract.
    Instance = Subsystem->Spawn(Request);
    NaturalActor = Instance->Internal().OwnedMedia[0].Actor;
    Instance->End(EAoEEndReason::AttachmentLost, false, true);
    TestTrue(TEXT("Silent destruction overrides natural policy"), !NaturalActor.IsValid() || NaturalActor->IsActorBeingDestroyed());

    // Removing an entry at runtime also uses its captured policy, including one-shot media.
    Natural.bLingering = false;
    Natural.Purposes = int32(EAoEPresentationPurpose::Activation);
    Presentation.PurposeGroups = {Natural};
    Definition->Fragments.RemoveAll([](const auto &Entry) { return Entry.Id == TEXT("Warning"); });
    *GASC_AoE::FindMutable<FAoEPresentationFragment>(Definition->Fragments) = Presentation;
    Instance = Subsystem->Spawn(Request);
    NaturalActor = Instance->Internal().OwnedMedia[0].Actor;
    FAoEFragmentEntry RemovePresentation;
    RemovePresentation.Id = TEXT("Presentation");
    RemovePresentation.Operation = EAoEEditOperation::Remove;
    FString Error;
    TestTrue(TEXT("Presentation removal accepted"), Instance->ApplyEdits({RemovePresentation}, Error));
    TestTrue(TEXT("One-shot removal honors finish naturally"), NaturalActor.IsValid() && !NaturalActor->IsActorBeingDestroyed());
    TestTrue(TEXT("Removed one-shot released from ownership"), Instance->Internal().OwnedMedia.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEInitialScaleEnterTest, "DeckKnight.AoE.Runtime.InitialScaleAndEnter",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEInitialScaleEnterTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *TargetActor = TestWorld.World->SpawnActor<AActor>();
    auto *Collision = NewObject<USphereComponent>(TargetActor);
    TargetActor->SetRootComponent(Collision);
    Collision->SetSphereRadius(10);
    Collision->SetCollisionProfileName(TEXT("Mesh"));
    Collision->RegisterComponent();
    Collision->SetWorldLocation(FVector(100, 0, 0));
    auto *Definition = AoETests::Definition();
    Definition->Fragments[0].Data.GetMutable<FAoEShapeFragment>().Shapes[0].Radius = 200;
    FAoEMotionFragment Motion;
    Motion.bScaleCurve = true;
    Motion.bCustomScaleCurve = false;
    Motion.ScaleStart = .01f;
    Motion.ScaleEnd = 1;
    Motion.CurveDuration = 1;
    Motion.ScaleEasing = EEasingFunc::SinusoidalInOut;
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Motion"), Motion));
    FAoEDamageFragment Damage;
    Damage.Events = {EAoETrigger::Enter};
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Damage"), Damage));
    FAoESpawnRequest Request;
    Request.Definition = Definition;
    auto *Instance = Subsystem->Spawn(Request);
    TestEqual(TEXT("Activation uses age-zero scale"), Instance->GetSnapshot().Context.Targets.Num(), 0);
    TestTrue(TEXT("Initial scale evaluated before activation"),
             Instance->GetSnapshot().Transform.GetScale3D().Equals(FVector(.01f), .0001));
    Subsystem->Tick(.75f);
    TestEqual(TEXT("Enter triggers without explicit Occupancy fragment"), Instance->GetSnapshot().Context.Trigger,
              EAoETrigger::Enter);
    TestEqual(TEXT("Expanded shape selects entering target"), Instance->GetSnapshot().Context.MembershipTargets.Num(), 1);
    TestTrue(TEXT("Built-in scale interpolation"), FMath::IsNearlyEqual(Motion.EvaluateScale(.5f), .505f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEPerformanceHistoryTest, "DeckKnight.AoE.Runtime.PerformanceHistory",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEPerformanceHistoryTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    Subsystem->CPUBudgetMs = 2;
    Subsystem->AccumulateCPU(TEXT("/Game/AoE/Fire.Fire"), EAoECPUStage::Query, 1.5);
    Subsystem->AccumulateCPU(TEXT("custom"), EAoECPUStage::Payload, 0.75);
    Subsystem->AccumulateCPU(TEXT(""), EAoECPUStage::Scheduling, 0.25);
    Subsystem->FinishPerformanceFrame();
    TestEqual(TEXT("Combined exclusive CPU"), Subsystem->FrameCPUTimeMs, 2.5f);
    TestEqual(TEXT("Both contributors recorded; scheduler is not a preset"), Subsystem->PerformanceOverruns.Num(), 2);
    const auto *FireRecord = Subsystem->PerformanceOverruns.FindByPredicate(
        [](const auto &Record) { return Record.Preset == TEXT("/Game/AoE/Fire.Fire"); });
    TestNotNull(TEXT("Asset path retained"), FireRecord);
    if (FireRecord)
        TestEqual(TEXT("Contributor does not exceed budget alone"), FireRecord->IndividuallyOverBudgetFrames,
                  uint64(0));
    Subsystem->AccumulateCPU(TEXT("custom"), EAoECPUStage::Presentation, 3.0);
    Subsystem->FinishPerformanceFrame();
    const auto *CustomRecord = Subsystem->PerformanceOverruns.FindByPredicate(
        [](const auto &Record) { return Record.Preset == TEXT("custom"); });
    if (TestNotNull(TEXT("Custom record retained"), CustomRecord))
    {
        TestEqual(TEXT("Repeated overruns aggregate"), CustomRecord->OverBudgetFrames, uint64(2));
        TestEqual(TEXT("Individual overrun counted"), CustomRecord->IndividuallyOverBudgetFrames, uint64(1));
        TestEqual(TEXT("Peak preserves measured cause"),
                  CustomRecord->Peak.Stages[static_cast<int32>(EAoECPUStage::Presentation)], 3.0);
    }
    Subsystem->ClearHistory();
    Subsystem->FinishPerformanceFrame();
    TestEqual(TEXT("Idle frame resets timing"), Subsystem->FrameCPUTimeMs, 0.f);
    TestEqual(TEXT("Performance records survive target history clear"), Subsystem->PerformanceOverruns.Num(), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEPresentationPurposesTest, "DeckKnight.AoE.Runtime.PresentationPurposes",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEPresentationPurposesTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto CountActors = [&]() {
        int32 ActorCount = 0;
        for (TActorIterator<AActor> ActorIterator(TestWorld.World); ActorIterator; ++ActorIterator)
            ++ActorCount;
        return ActorCount;
    };
    auto MakeInstance = [&](bool bSharedArray) {
        auto *Definition = AoETests::Definition();
        FAoEPresentationFragment Presentation;
        Presentation.Events = {EAoETrigger::Activation, EAoETrigger::Ended};
        FAoEMediaEntry ActorVisual;
        ActorVisual.Kind = EAoEMediaKind::Actor;
        ActorVisual.ActorClass = AActor::StaticClass();
        Presentation.Entries.Add(ActorVisual);
        if (bSharedArray)
            Presentation.Events.Add(EAoETrigger::Pulse);
        Definition->Fragments.Add(GASC_AoE::Make(TEXT("SharedPresentation"), Presentation));
        if (!bSharedArray)
        {
            Presentation.Events = {EAoETrigger::Pulse};
            Definition->Fragments.Add(GASC_AoE::Make(TEXT("SeparatePulsePresentation"), Presentation));
        }
        FAoESpawnRequest SpawnRequest;
        SpawnRequest.Definition = Definition;
        auto *Instance = Subsystem->Prepare(SpawnRequest);
        Instance->State = EAoEState::Active;
        return Instance;
    };
    auto *Instance = MakeInstance(true);
    int32 Baseline = CountActors();
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    TestEqual(TEXT("Pulse playback waits until frame end"), CountActors(), Baseline);
    Instance->ResolveEvent(EAoETrigger::Activation, {});
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Later activation suppresses shared pulse array"), CountActors(), Baseline + 1);
    Instance = MakeInstance(true);
    Baseline = CountActors();
    Instance->ResolveEvent(EAoETrigger::Activation, {});
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Earlier activation suppresses shared pulse array"), CountActors(), Baseline + 1);
    Instance = MakeInstance(true);
    Baseline = CountActors();
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    Instance->End(EAoEEndReason::Expired, true);
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Ending replaces the shared pulse visual"), CountActors(), Baseline + 1);
    Instance = MakeInstance(true);
    Baseline = CountActors();
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Uncontested pulse still plays"), CountActors(), Baseline + 1);
    Instance = MakeInstance(false);
    Baseline = CountActors();
    Instance->ResolveEvent(EAoETrigger::Activation, {});
    Instance->ResolveEvent(EAoETrigger::Pulse, {});
    Subsystem->FlushPulsePresentations();
    TestEqual(TEXT("Separate event arrays remain independent"), CountActors(), Baseline + 2);
    auto *ImmediateDefinition = AoETests::Definition();
    FAoEPresentationFragment ImmediatePresentation;
    ImmediatePresentation.Events = {EAoETrigger::Ended};
    ImmediatePresentation.bAllowEndEffectsToFinish = false;
    FAoEMediaEntry EndingActor;
    EndingActor.Kind = EAoEMediaKind::Actor;
    EndingActor.ActorClass = AActor::StaticClass();
    ImmediatePresentation.Entries.Add(EndingActor);
    ImmediateDefinition->Fragments.Add(GASC_AoE::Make(TEXT("EndMedia"), ImmediatePresentation));
    FAoESpawnRequest ImmediateRequest;
    ImmediateRequest.Definition = ImmediateDefinition;
    auto *ImmediateInstance = Subsystem->Spawn(ImmediateRequest);
    Baseline = CountActors();
    ImmediateInstance->End(EAoEEndReason::Expired, true);
    TestEqual(TEXT("Destroy-immediately suppresses ending playback"), CountActors(), Baseline);

    ImmediatePresentation.bAllowEndEffectsToFinish = true;
    ImmediatePresentation.bLingering = true;
    ImmediateDefinition->Fragments.Last() = GASC_AoE::Make(TEXT("EndMedia"), ImmediatePresentation);
    auto *FinishingInstance = Subsystem->Spawn(ImmediateRequest);
    Baseline = CountActors();
    FinishingInstance->End(EAoEEndReason::Expired, true);
    TestEqual(TEXT("Ending effects can finish even from a lingering array"), CountActors(), Baseline + 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoERandomSectorsTest, "DeckKnight.AoE.Geometry.RandomSubdivisions",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoERandomSectorsTest::RunTest(const FString &)
{
    FAoEShapeData Shape;
    Shape.Kind = EAoEShape::Sector;
    Shape.AngleDegrees = 360;
    Shape.Subdivisions = 8;
    Shape.ActiveSectors = {1, 3};
    Shape.bRandomizeActiveSectors = true;
    Shape.RandomActiveSectorCount = 3;
    FRandomStream Random(42);
    GASC_AoE::ResolveRandomizedSubdivisions(Shape, Random);
    TestEqual(TEXT("Exact active count"), Shape.ResolvedActiveSectors.Num(), 3);
    TSet<int32> UniqueSectors;
    for (int32 SubdivisionIndex : Shape.ResolvedActiveSectors)
        UniqueSectors.Add(SubdivisionIndex);
    TestEqual(TEXT("Random choices are distinct"), UniqueSectors.Num(), 3);
    TestTrue(TEXT("Authored sectors preserved"), Shape.ActiveSectors == TArray<int32>({1, 3}));
    for (int32 SubdivisionIndex = 0; SubdivisionIndex < 8; ++SubdivisionIndex)
    {
        const float Angle = FMath::DegreesToRadians(-180.f + (SubdivisionIndex + 0.5f) * 45.f);
        const FVector SamplePoint(FMath::Cos(Angle) * 100, FMath::Sin(Angle) * 100, 0);
        TestEqual(TEXT("Geometry uses the resolved selection"), GASC_AoE::PointDistance(Shape, SamplePoint) < 0.001,
                  Shape.ResolvedActiveSectors.Contains(SubdivisionIndex));
    }
    Shape.RandomActiveSectorCount = 0;
    GASC_AoE::ResolveRandomizedSubdivisions(Shape, Random);
    TestTrue(TEXT("Zero active count produces empty coverage"),
             GASC_AoE::PointDistance(Shape, FVector(100, 0, 0)) > 0.001);
    Shape.RandomActiveSectorCount = 3;
    AoETests::FWorld TestWorld;
    auto *Definition = AoETests::Definition();
    Definition->Fragments[0].Data.GetMutablePtr<FAoEShapeFragment>()->Shapes[0] = Shape;
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = Definition;
    auto *Instance = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>()->Prepare(SpawnRequest);
    const auto InitialChoices =
        GASC_AoE::Find<FAoEShapeFragment>(Instance->GetFragments())->Shapes[0].ResolvedActiveSectors;
    TestEqual(TEXT("Preparation resolves choices once"), InitialChoices.Num(), 3);
    FAoEPulseFragment Pulse;
    FString Error;
    TestTrue(TEXT("Unrelated edit applies"), Instance->ApplyEdits({GASC_AoE::Make(TEXT("Pulse"), Pulse)}, Error));
    TestTrue(TEXT("Unrelated edits preserve sector choices"),
             GASC_AoE::Find<FAoEShapeFragment>(Instance->GetFragments())->Shapes[0].ResolvedActiveSectors ==
                 InitialChoices);
    TestTrue(TEXT("Definition remains free of runtime choices"),
             Definition->Fragments[0].Data.GetPtr<FAoEShapeFragment>()->Shapes[0].ResolvedActiveSectors.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEAbilityGrantsTest, "DeckKnight.AoE.Runtime.AbilityGrants",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEAbilityGrantsTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Target = TestWorld.World->SpawnActor<AActor>();
    auto *TargetAbilitySystem = NewObject<UAbilitySystemComponent>(Target);
    TargetAbilitySystem->RegisterComponent();
    TargetAbilitySystem->InitAbilityActorInfo(Target, Target);
    auto *Definition = AoETests::Definition();
    FAoEAbilitiesFragment Abilities;
    auto &AbilityEntry = Abilities.Abilities.AddDefaulted_GetRef();
    AbilityEntry.Ability = TSoftClassPtr<UGameplayAbility>(UGASC_AoETestAbility::StaticClass());
    AbilityEntry.Events = {EAoETrigger::Pulse};
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Abilities"), Abilities));
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = Definition;
    SpawnRequest.EvaluationLevel = 4;
    auto *Instance = Subsystem->Spawn(SpawnRequest);
    FAoETargetRecord Selected;
    Selected.Target = Target;
    Instance->ResolveEvent(EAoETrigger::Pulse, {Selected});
    auto *GrantedSpec = TargetAbilitySystem->FindAbilitySpecFromClass(UGASC_AoETestAbility::StaticClass());
    if (!TestNotNull(TEXT("Soft-referenced ability granted"), GrantedSpec))
        return false;
    TestEqual(TEXT("Captured spawn level"), GrantedSpec->Level, 4);
    TestTrue(TEXT("Default activates on grant"), GrantedSpec->IsActive());
    const auto OriginalGrantHandle = GrantedSpec->Handle;
    Instance->ResolveEvent(EAoETrigger::Pulse, {Selected});
    TestEqual(TEXT("Repeated pulses do not duplicate"), TargetAbilitySystem->GetActivatableAbilities().Num(), 1);
    TestEqual(TEXT("Repeated pulse preserves handle"),
              TargetAbilitySystem->FindAbilitySpecFromClass(UGASC_AoETestAbility::StaticClass())->Handle,
              OriginalGrantHandle);
    TestEqual(TEXT("Repeated pulse does not reactivate"),
              Cast<UGASC_AoETestAbility>(GrantedSpec->GetPrimaryInstance())->Activations, 1);
    Instance->Advance(0.1f); // No gameplay collision: target is outside, including before the first occupancy poll.
    TestNull(TEXT("Exit removes grant"), TargetAbilitySystem->FindAbilitySpecFromHandle(OriginalGrantHandle));
    Instance->ResolveEvent(EAoETrigger::Pulse, {Selected});
    Instance->End(EAoEEndReason::Cancelled);
    TestEqual(TEXT("Termination removes grant"), TargetAbilitySystem->GetActivatableAbilities().Num(), 0);

    Abilities.Abilities[0].bActivateWhenGranted = false;
    Definition->Fragments.Last() = GASC_AoE::Make(TEXT("Abilities"), Abilities);
    Instance = Subsystem->Spawn(SpawnRequest);
    Instance->ResolveEvent(EAoETrigger::Pulse, {Selected});
    GrantedSpec = TargetAbilitySystem->FindAbilitySpecFromClass(UGASC_AoETestAbility::StaticClass());
    if (!TestNotNull(TEXT("Grant-only ability exists"), GrantedSpec))
        return false;
    TestFalse(TEXT("Grant-only policy does not activate"), GrantedSpec->IsActive());
    FString Error;
    auto Removal = GASC_AoE::Make(TEXT("Abilities"), Abilities);
    Removal.Operation = EAoEEditOperation::Remove;
    TestTrue(TEXT("Remove grant fragment at runtime"), Instance->ApplyEdits({Removal}, Error));
    TestEqual(TEXT("Fragment removal cleans owned grants"), TargetAbilitySystem->GetActivatableAbilities().Num(), 0);
    Instance->End();

    const auto ExternalGrantHandle =
        TargetAbilitySystem->GiveAbility(FGameplayAbilitySpec(UGASC_AoETestAbility::StaticClass(), 7));
    Instance = Subsystem->Spawn(SpawnRequest);
    Instance->ResolveEvent(EAoETrigger::Pulse, {Selected});
    TestEqual(TEXT("External ability is not duplicated"), TargetAbilitySystem->GetActivatableAbilities().Num(), 1);
    Instance->End();
    TestNotNull(TEXT("External ability survives cleanup"),
                TargetAbilitySystem->FindAbilitySpecFromHandle(ExternalGrantHandle));
    TargetAbilitySystem->ClearAbility(ExternalGrantHandle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoECurvesTest, "DeckKnight.AoE.Geometry.ExactCurves",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoECurvesTest::RunTest(const FString &)
{
    FAoEShapeData Shape;
    Shape.Kind = EAoEShape::Ring;
    Shape.Radius = 100;
    Shape.InnerRadius = 50;
    Shape.Height = 40;
    Shape.AngleDegrees = 360;
    TestEqual(TEXT("Hole excluded"), GASC_AoE::PointDistance(Shape, FVector::ZeroVector), 50.);
    TestEqual(TEXT("Vertical separation"), GASC_AoE::PointDistance(Shape, FVector(75, 0, 30)), 10.);
    for (int32 SampleIndex = 0; SampleIndex < 100; ++SampleIndex)
    {
        const double AngleRadians = (SampleIndex + .371) * 2 * PI / 100;
        TestTrue(TEXT("Boundary independent of arc display resolution"),
                 GASC_AoE::PointDistance(Shape, FVector(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0) * 100) <
                     1.e-8);
        TestTrue(TEXT("Outside curved boundary"),
                 GASC_AoE::PointDistance(Shape, FVector(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0) *
                                                    100.01) > .009);
    }
    Shape.Subdivisions = 4;
    Shape.ActiveSectors = {0, 2};
    TestTrue(TEXT("Active sector"), GASC_AoE::PointDistance(Shape, FVector(60, 20, 0)) < 1.e-8);
    TestTrue(TEXT("Safe sector"), GASC_AoE::PointDistance(Shape, FVector(-20, 60, 0)) > 1);
    Shape.Subdivisions = 1;
    Shape.ActiveSectors.Reset();
    double Fraction = 0;
    TestTrue(
        TEXT("Segment crosses annulus"),
        GASC_AoE::SegmentIntersects(Shape, FTransform::Identity, FVector(-200, 0, 0), FVector(200, 0, 0), 0, Fraction));
    TestTrue(TEXT("Earliest curved crossing"), FMath::IsNearlyEqual(Fraction, .25, 1.e-4));
    TestFalse(
        TEXT("Segment wholly inside hole"),
        GASC_AoE::SegmentIntersects(Shape, FTransform::Identity, FVector(-10, 0, 0), FVector(10, 0, 0), 0, Fraction));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEDefinitionTest, "DeckKnight.AoE.Definition.InheritanceAndValidation",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEDefinitionTest::RunTest(const FString &)
{
    auto *Base = AoETests::Definition();
    auto *Child = NewObject<UGASC_AoEDefinition>();
    Child->Parent = Base;
    FAoELifetimeFragment Life;
    Life.Duration = 8;
    Child->Fragments.Add(GASC_AoE::Make(TEXT("Lifetime"), Life));
    TArray<FAoEFragmentEntry> Resolved;
    FString Error;
    TestTrue(TEXT("Resolve child"), Child->Resolve(Resolved, Error));
    TestEqual(TEXT("Override lifetime"), GASC_AoE::Find<FAoELifetimeFragment>(Resolved)->Duration, 8.f);
    TestEqual(TEXT("Parent remains immutable"), GASC_AoE::Find<FAoELifetimeFragment>(Base->Fragments)->Duration, 3.f);
    FAoEPulseFragment Pulse;
    Pulse.Interval = 0;
    Resolved.Add(GASC_AoE::Make(TEXT("Pulse"), Pulse));
    TestFalse(TEXT("Reject zero interval"), UGASC_AoEDefinition::Validate(Resolved, Error));
    Base->Parent = Child;
    TestFalse(TEXT("Reject inheritance cycle"), Child->Resolve(Resolved, Error));
    Base->Parent = nullptr;
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoELifecycleTest, "DeckKnight.AoE.Runtime.LifecycleAndBudget",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoELifecycleTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    if (!TestNotNull(TEXT("World subsystem"), Subsystem))
        return false;
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = AoETests::Definition(true);
    auto *Burst = Subsystem->Spawn(SpawnRequest);
    TestEqual(TEXT("Instant completes during spawn"), Burst->State, EAoEState::Ended);
    TestTrue(TEXT("Activation retained in history"),
             Subsystem->History.ContainsByPredicate([&](const auto &HistoryEntry) {
                 return HistoryEntry.Handle == Burst->Handle && HistoryEntry.Context.Trigger == EAoETrigger::Activation;
             }));
    FAoEGroupRequest GroupRequest;
    GroupRequest.Spawn = SpawnRequest;
    GroupRequest.Count = 40;
    GroupRequest.Delay = 0;
    const FGuid Group = Subsystem->SpawnGroup(GroupRequest, {});
    Subsystem->Tick(.01f);
    TestEqual(TEXT("Simultaneous group is not staggered"), Subsystem->GroupMembers(Group).Num(), 40);
    for (auto MemberHandle : Subsystem->GroupMembers(Group))
        TestEqual(TEXT("Grouped instant completes"), Subsystem->Find(MemberHandle)->State, EAoEState::Ended);
    SpawnRequest.Definition = AoETests::Definition();
    FAoEPulseFragment Pulse;
    Pulse.Interval = 1;
    SpawnRequest.Definition->Fragments.Add(GASC_AoE::Make(TEXT("Pulse"), Pulse));
    FAoEDamageFragment Damage;
    Damage.bTotalDuration = true;
    Damage.Amount = FScalableFloat(90);
    Damage.Events = {EAoETrigger::Activation, EAoETrigger::Pulse, EAoETrigger::Ended};
    SpawnRequest.Definition->Fragments.Add(GASC_AoE::Make(TEXT("Damage"), Damage));
    auto *Instance = Subsystem->Spawn(SpawnRequest);
    TestEqual(TEXT("Four scheduled portions"), Instance->Internal().Amounts.FindRef(TEXT("Damage")), 22.5f);
    Instance->SetPaused(true);
    Instance->Advance(1);
    TestEqual(TEXT("Pause freezes age"), Instance->Internal().Age, 0.f);
    Instance->SetPaused(false);
    const float Accounted = Instance->Internal().Accounted.FindRef(TEXT("Damage"));
    Instance->ManualPulse();
    TestEqual(TEXT("Manual pulse outside budget"), Instance->Internal().Accounted.FindRef(TEXT("Damage")), Accounted);
    Instance->Advance(2.1f);
    TestEqual(TEXT("Hitch skips and accounts portions"), Instance->Internal().Accounted.FindRef(TEXT("Damage")), 67.5f);
    Instance->Advance(1);
    TestEqual(TEXT("Expiry wins"), Instance->State, EAoEState::Ended);
    TestEqual(TEXT("Total budget"), Instance->Internal().Accounted.FindRef(TEXT("Damage")), 90.f);
    auto *ArmedDef = AoETests::Definition();
    FAoEArmedFragment Armed;
    FAoETelegraphFragment Warning;
    Warning.Duration = 1;
    ArmedDef->Fragments.Add(GASC_AoE::Make(TEXT("Armed"), Armed));
    ArmedDef->Fragments.Add(GASC_AoE::Make(TEXT("Warning"), Warning));
    SpawnRequest.Definition = ArmedDef;
    auto *Mine = Subsystem->Spawn(SpawnRequest);
    Mine->ForceActivate();
    Mine->End(EAoEEndReason::Cancelled, true);
    TestEqual(TEXT("Cancel preserves mandatory warning"), Mine->State, EAoEState::Telegraphing);
    Mine->Advance(1.1f);
    TestEqual(TEXT("Cancel resolves after warning"), Mine->State, EAoEState::Ended);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEQueryFiltersTest, "DeckKnight.AoE.Runtime.QueryFilters",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEQueryFiltersTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *HostActor = TestWorld.World->SpawnActor<AActor>();
    auto *FriendlyActor = TestWorld.World->SpawnActor<AAIController>();
    auto *HostileActor = TestWorld.World->SpawnActor<AAIController>();
    FriendlyActor->SetGenericTeamId(FGenericTeamId(1));
    HostileActor->SetGenericTeamId(FGenericTeamId(2));
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = AoETests::Definition();
    SpawnRequest.Owner = HostActor;
    SpawnRequest.Instigator = FriendlyActor;
    auto *ActiveInstance = Subsystem->Spawn(SpawnRequest);
    auto *PreparingInstance = Subsystem->Prepare(SpawnRequest);
    TestEqual(TEXT("Unfiltered query includes all live phases"), Subsystem->Query().Num(), 2);
    TestEqual(TEXT("Active-only excludes preparation"), Subsystem->Query(false, nullptr, nullptr, -1, true).Num(), 1);
    TestEqual(TEXT("Owner can differ from instigator"), Subsystem->Query(false, nullptr, HostActor, 1).Num(), 2);
    TestEqual(TEXT("Owner filter does not match instigator"), Subsystem->Query(false, nullptr, FriendlyActor).Num(), 0);
    TestEqual(TEXT("Combined filters must all match"), Subsystem->Query(false, HostileActor, HostActor, 1).Num(), 0);
    TestEqual(TEXT("Non-pulsing instances excluded"), Subsystem->Query(true).Num(), 0);
    TestEqual(TEXT("Invalid team is not a wildcard"), Subsystem->Query(false, nullptr, nullptr, 256).Num(), 0);
    const FGuid TransferToken = ActiveInstance->Transfer(HostileActor, HostileActor, 5);
    TestEqual(TEXT("Transfer changes queried owner and team"), Subsystem->Query(false, HostileActor, HostileActor, 2).Num(), 1);
    ActiveInstance->ReleaseTransfer(TransferToken);
    TestEqual(TEXT("Restoration restores query identity"), Subsystem->Query(false, FriendlyActor, HostActor, 1).Num(), 2);
    ActiveInstance->SetPaused(true);
    TestEqual(TEXT("Paused active instance remains queryable"), Subsystem->Query(false, nullptr, nullptr, -1, true).Num(), 1);
    ActiveInstance->End();
    PreparingInstance->End();
    TestEqual(TEXT("Ended history excluded"), Subsystem->Query().Num(), 0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEBatchTransfersTest, "DeckKnight.AoE.Runtime.BatchTransfers",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEBatchTransfersTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *OriginalOwner = TestWorld.World->SpawnActor<AActor>();
    auto *NewOwner = TestWorld.World->SpawnActor<AActor>();
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = AoETests::Definition();
    SpawnRequest.Owner = SpawnRequest.Instigator = OriginalOwner;
    auto *FirstInstance = Subsystem->Spawn(SpawnRequest);
    auto *SecondInstance = Subsystem->Spawn(SpawnRequest);
    auto *EndedInstance = Subsystem->Spawn(SpawnRequest);
    EndedInstance->End();
    FAoEHandle MissingHandle;
    MissingHandle.Id = FGuid::NewGuid();
    const auto Results = Subsystem->TransferAoEs(
        {FirstInstance->Handle, FirstInstance->Handle, MissingHandle, EndedInstance->Handle, SecondInstance->Handle},
        NewOwner, NewOwner, 5);
    TestEqual(TEXT("Duplicates create only one transfer"), Results.Num(), 4);
    if (Results.Num() != 4)
        return false;
    TestTrue(TEXT("First transfer succeeds"), Results[0].bSucceeded);
    TestFalse(TEXT("Missing handle reports failure"), Results[1].bSucceeded);
    TestFalse(TEXT("Ended handle reports failure"), Results[2].bSucceeded);
    TestTrue(TEXT("Failure does not prevent later transfer"), Results[3].bSucceeded);
    TestFalse(TEXT("Failures include an explanation"), Results[1].Error.IsEmpty());
    TestTrue(TEXT("Instance receives new owner"), FirstInstance->GetSnapshot().Context.Owner == NewOwner);
    Subsystem->ReleaseAoETransfers(Results);
    Subsystem->ReleaseAoETransfers(Results);
    TestTrue(TEXT("Release restores baseline without duplicate hidden transfers"),
             FirstInstance->GetSnapshot().Context.Owner == OriginalOwner);
    TestTrue(TEXT("Release restores other successful entry"), SecondInstance->GetSnapshot().Context.Owner == OriginalOwner);
    const auto IdResults = Subsystem->TransferAoEsByIds({SecondInstance->Handle.Id}, NewOwner, NewOwner, 5);
    TestTrue(TEXT("GUID API resolves instance identity"), IdResults.Num() == 1 && IdResults[0].bSucceeded);
    Subsystem->ReleaseAoETransfers(IdResults);
    const auto InvalidDuration = Subsystem->TransferAoEs({FirstInstance->Handle}, NewOwner, NewOwner, 0);
    TestTrue(TEXT("Invalid duration is rejected"), InvalidDuration.Num() == 1 && !InvalidDuration[0].bSucceeded);
    TestTrue(TEXT("Empty arrays are valid no-ops"), Subsystem->TransferAoEs({}, NewOwner, NewOwner, 5).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEStaticLibraryTest, "DeckKnight.AoE.Runtime.StaticBlueprintLibrary",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEStaticLibraryTest::RunTest(const FString &)
{
    AoETests::FWorld FirstWorld;
    AoETests::FWorld OtherWorld;
    auto *OwnerActor = FirstWorld.World->SpawnActor<AActor>();
    auto *NewOwner = FirstWorld.World->SpawnActor<AActor>();
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = AoETests::Definition();
    SpawnRequest.Owner = SpawnRequest.Instigator = OwnerActor;
    auto *Instance = UGASC_AoEBlueprint::Prepare(OwnerActor, SpawnRequest);
    TestNotNull(TEXT("Actor context resolves its world subsystem"), Instance);
    if (!Instance)
        return false;
    TestTrue(TEXT("Prepared instance can be started after binding"), Instance->Start());
    TestEqual(TEXT("Static query finds owned instance"), UGASC_AoEBlueprint::Query(OwnerActor, false, nullptr, OwnerActor).Num(), 1);
    TestTrue(TEXT("Queries do not leak into another world"), UGASC_AoEBlueprint::Query(OtherWorld.World).IsEmpty());
    TestTrue(TEXT("Static find resolves handle"), UGASC_AoEBlueprint::Find(OwnerActor, Instance->Handle) == Instance);
    const auto Transfers = UGASC_AoEBlueprint::TransferAoEs(OwnerActor, {Instance->Handle}, NewOwner, NewOwner, 5);
    TestTrue(TEXT("Static batch transfer forwards to correct subsystem"), Transfers.Num() == 1 && Transfers[0].bSucceeded);
    UGASC_AoEBlueprint::ReleaseAoETransfers(OwnerActor, Transfers);
    TestTrue(TEXT("Static release restores owner"), Instance->GetSnapshot().Context.Owner == OwnerActor);
    TestTrue(TEXT("Null world query safely returns empty"), UGASC_AoEBlueprint::Query(nullptr).IsEmpty());
    TestNull(TEXT("Null world spawn safely fails"), UGASC_AoEBlueprint::Spawn(nullptr, SpawnRequest));
    FAoEHandle Handle = Instance->Handle;
    UGASC_AoEBlueprint::ClearAndEnd(OwnerActor, Handle);
    TestFalse(TEXT("Static clear invalidates reference"), Handle.IsValid());
    TestEqual(TEXT("Static clear ends instance"), Instance->State, EAoEState::Ended);
    Handle.Id = FGuid::NewGuid();
    UGASC_AoEBlueprint::ClearAndEnd(nullptr, Handle);
    TestFalse(TEXT("Missing world still clears reference"), Handle.IsValid());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEGroupQueryFiltersTest, "DeckKnight.AoE.Runtime.GroupQueryFilters",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEGroupQueryFiltersTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *OriginalOwner = TestWorld.World->SpawnActor<AAIController>();
    auto *NewOwner = TestWorld.World->SpawnActor<AAIController>();
    OriginalOwner->SetGenericTeamId(FGenericTeamId(1));
    NewOwner->SetGenericTeamId(FGenericTeamId(2));
    FAoEGroupRequest Request;
    Request.Spawn.Definition = AoETests::Definition();
    Request.Spawn.Owner = Request.Spawn.Instigator = OriginalOwner;
    Request.Count = 2;
    Request.Delay = 10;
    const FGuid GroupId = Subsystem->SpawnGroup(Request, {});
    TestTrue(TEXT("Pending group matches source filters"), Subsystem->QueryGroups(false, OriginalOwner, OriginalOwner, 1).Contains(GroupId));
    TestTrue(TEXT("Pending-only group excluded when disabled"), Subsystem->QueryGroups(false, nullptr, nullptr, -1, false, false).IsEmpty());
    TestTrue(TEXT("Pending-only group is not active"), Subsystem->QueryGroups(false, nullptr, nullptr, -1, true).IsEmpty());
    const FGuid GroupTransfer = Subsystem->TransferGroup(GroupId, NewOwner, NewOwner, 5);
    TestTrue(TEXT("Pending group uses newest group transfer"), Subsystem->QueryGroups(false, NewOwner, NewOwner, 2).Contains(GroupId));
    Subsystem->ReleaseGroupTransfer(GroupId, GroupTransfer);
    Subsystem->Tick(.01f);
    const auto Members = Subsystem->GroupMembers(GroupId);
    if (!TestEqual(TEXT("First member spawned"), Members.Num(), 1))
        return false;
    auto *Member = Subsystem->Find(Members[0]);
    Member->Transfer(NewOwner, NewOwner, 5);
    TestTrue(TEXT("Live member filters use individual transfer"), Subsystem->QueryGroups(false, NewOwner, NewOwner, 2, true).Contains(GroupId));
    TestTrue(TEXT("Pending siblings retain original ownership"), Subsystem->QueryGroups(false, OriginalOwner, OriginalOwner, 1).Contains(GroupId));
    TestTrue(TEXT("Filters cannot match across different members or pending identities"), Subsystem->QueryGroups(false, NewOwner, OriginalOwner, -1).IsEmpty());
    TestTrue(TEXT("Non-pulsing active member is excluded"), Subsystem->QueryGroups(true).IsEmpty());
    TestTrue(TEXT("Invalid team is rejected"), Subsystem->QueryGroups(false, nullptr, nullptr, 256).IsEmpty());
    TestTrue(TEXT("Static library forwards filters"), UGASC_AoEBlueprint::QueryGroups(TestWorld.World, false, NewOwner, NewOwner, 2, true).Contains(GroupId));
    Subsystem->CancelGroup(GroupId);
    TestTrue(TEXT("Cancelled ended group excluded despite retained snapshot"), Subsystem->QueryGroups().IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEEventTextTest, "DeckKnight.AoE.Runtime.EventText",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEEventTextTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    TestTrue(TEXT("World event text defaults on"), Subsystem->bWorldEventText);
    Subsystem->bRecordHistory = false;
    FAoESpawnRequest Request;
    Request.Definition = AoETests::Definition(true);
    Subsystem->Spawn(Request);
    TestTrue(TEXT("Instant activation text survives ended instance"), Subsystem->DebugEventTexts.ContainsByPredicate(
        [](const FAoEDebugEventText &Entry) { return Entry.Trigger == EAoETrigger::Activation; }));
    TestTrue(TEXT("Instant end text recorded independently from history"), Subsystem->DebugEventTexts.ContainsByPredicate(
        [](const FAoEDebugEventText &Entry) { return Entry.Trigger == EAoETrigger::Ended; }));
    FAoEContext Context;
    Context.Handle.Id = FGuid::NewGuid();
    for (int32 EventIndex = 0; EventIndex < 140; ++EventIndex)
        Subsystem->CaptureDebugEvent(Context, TEXT("custom"));
    TestEqual(TEXT("Feed has bounded retention"), Subsystem->DebugEventTexts.Num(), 128);
    Subsystem->bWorldEventText = Subsystem->bShowEventFeed = false;
    Subsystem->DebugEventTexts.Reset();
    Subsystem->CaptureDebugEvent(Context, TEXT("custom"));
    TestTrue(TEXT("Both displays disabled avoids recording"), Subsystem->DebugEventTexts.IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEConsoleControlsTest, "DeckKnight.AoE.Runtime.ConsoleControls",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEConsoleControlsTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Owner = TestWorld.World->SpawnActor<AActor>();
    auto *NewOwner = TestWorld.World->SpawnActor<AActor>();
    FAoESpawnRequest Request;
    Request.Definition = AoETests::Definition();
    Request.Owner = Request.Instigator = Owner;
    FAoEPulseFragment Pulse;
    Request.Definition->Fragments.Add(GASC_AoE::Make(TEXT("Pulse"), Pulse));
    auto *Instance = Subsystem->Spawn(Request);
    const FString InstanceId = Instance->Handle.Id.ToString();
    auto ExecuteCommand = [this, &TestWorld](const FString &Command) {
        TestTrue(*Command, IConsoleManager::Get().ProcessUserConsoleInput(*Command, *GLog, TestWorld.World));
    };
    ExecuteCommand(TEXT("AoE.Pause ") + InstanceId + TEXT(" 1"));
    TestTrue(TEXT("Console pause affects instance"), Instance->GetSnapshot().bPaused);
    ExecuteCommand(TEXT("AoE.Pause ") + InstanceId + TEXT(" invalid"));
    TestTrue(TEXT("Malformed bool leaves state unchanged"), Instance->GetSnapshot().bPaused);
    ExecuteCommand(TEXT("AoE.Pulse ") + InstanceId);
    TestEqual(TEXT("Paused instance can step pulse"), Instance->GetSnapshot().Context.Trigger, EAoETrigger::Pulse);
    ExecuteCommand(TEXT("AoE.Transfer ") + InstanceId + TEXT(" ") + NewOwner->GetName() + TEXT(" 5"));
    TestTrue(TEXT("Console transfer changes owner"), Instance->GetSnapshot().Context.Owner == NewOwner);
    ExecuteCommand(TEXT("AoE.Perf.BudgetMs 3.5"));
    ExecuteCommand(TEXT("AoE.Perf.BudgetMs -1"));
    TestEqual(TEXT("Invalid budget cannot overwrite valid setting"), Subsystem->CPUBudgetMs, 3.5f);
    ExecuteCommand(TEXT("AoE.Shapes 0"));
    TestFalse(TEXT("Console toggles world shapes"), Subsystem->bDrawShapes);
    ExecuteCommand(TEXT("AoE.List owner=") + NewOwner->GetName());
    ExecuteCommand(TEXT("AoE.History.List"));
    ExecuteCommand(TEXT("AoE.Cancel ") + InstanceId + TEXT(" Cancelled"));
    TestEqual(TEXT("Console cancellation ends instance"), Instance->State, EAoEState::Ended);
    ExecuteCommand(TEXT("AoE.History.Clear"));
    TestTrue(TEXT("Console clears history"), Subsystem->History.IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoENotifyAuthoringTest, "DeckKnight.AoE.Runtime.NotifyInlineAuthoring",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoENotifyAuthoringTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *Owner = TestWorld.World->SpawnActor<AActor>();
    auto *Mesh = NewObject<USkeletalMeshComponent>(Owner);
    Owner->SetRootComponent(Mesh);
    Mesh->RegisterComponent();
    auto *Animation = NewObject<UAnimSequence>();
    auto *Notify = NewObject<UGASC_AoENotify>(Animation);
    TestNotNull(TEXT("Inline definition available immediately"), Notify->InlineDefinition.Get());
    TestTrue(TEXT("Inline definition belongs to notify"), Notify->InlineDefinition->GetOuter() == Notify);
    Notify->Definition = AoETests::Definition();
    TestTrue(TEXT("Shared definition remains default"), Notify->GetAoEDefinition() == Notify->Definition);
    Notify->CharacterSocket = TEXT("hand_r");
    Notify->Socket = TEXT("weapon_tip");
    TestEqual(TEXT("Character mode uses skeleton field"), Notify->GetAttachmentSocket(), FName(TEXT("hand_r")));
    Notify->bWeapon = true;
    TestEqual(TEXT("Weapon mode uses raw name field"), Notify->GetAttachmentSocket(), FName(TEXT("weapon_tip")));
    Notify->bUseInlineDefinition = true;
    auto *Duplicate = DuplicateObject<UGASC_AoENotify>(Notify, Animation);
    TestTrue(TEXT("Duplicated notify owns independent inline data"), Duplicate->InlineDefinition != Notify->InlineDefinition);
    TestTrue(TEXT("Duplicate retains shared asset reference"), Duplicate->Definition == Notify->Definition);
    Notify->bWeapon = false;
    Notify->CharacterSocket = NAME_None;
    Notify->Notify(Mesh, Animation, FAnimNotifyEventReference());
    auto Handles = Subsystem->Query();
    if (!TestEqual(TEXT("Instant notify invokes inline definition"), Handles.Num(), 1)) return false;
    TestTrue(TEXT("Spawn selected inline definition"), Subsystem->Find(Handles[0])->GetSnapshot().Spawn.Definition == Notify->InlineDefinition);
    Subsystem->Find(Handles[0])->End();
    auto *NotifyState = NewObject<UGASC_AoENotifyState>(Animation);
    NotifyState->bUseInlineDefinition = true;
    FAnimNotifyEvent Event;
    Event.NotifyStateClass = NotifyState;
    FAnimNotifyEventReference Reference(&Event, Animation);
    NotifyState->NotifyBegin(Mesh, Animation, 1.f, Reference);
    Handles = Subsystem->Query();
    if (!TestEqual(TEXT("Notify state invokes inline definition"), Handles.Num(), 1)) return false;
    auto *StateInstance = Subsystem->Find(Handles[0]);
    TestTrue(TEXT("State uses its own inline definition"), StateInstance->GetSnapshot().Spawn.Definition == NotifyState->InlineDefinition);
    NotifyState->NotifyEnd(Mesh, Animation, Reference);
    TestEqual(TEXT("State lifetime still ends the AoE"), StateInstance->State, EAoEState::Ended);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEDraftSoftReferencesTest, "DeckKnight.AoE.Authoring.DraftSoftReferences",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEDraftSoftReferencesTest::RunTest(const FString &)
{
    FAoEAbilitiesFragment Abilities;
    Abilities.Abilities.AddDefaulted_GetRef().Ability = UGASC_AoETestAbility::StaticClass();
    const auto DuplicateAbility = Abilities.Abilities[0];
    Abilities.Abilities.Add(DuplicateAbility);
    TArray<FAoEFragmentEntry> Fragments = {GASC_AoE::Make(TEXT("Abilities"), Abilities)};
    TestEqual(TEXT("Nested array references are collected and deduplicated"),
              GASC_AoEDebugAuthoring::CollectSoftReferences(Fragments).Num(), 1);
    FString Error;
    TestTrue(TEXT("Loaded compatible class passes"), GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Fragments, Error));
    auto &Entries = Fragments[0].Data.GetMutable<FAoEAbilitiesFragment>().Abilities;
    Entries[0].Ability = TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(TEXT("/Game/NotPresent/AoEMissing.AoEMissing_C")));
    TestFalse(TEXT("Unloaded/missing non-null reference blocks readiness"),
              GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Fragments, Error));
    TestTrue(TEXT("Failure identifies missing asset"), Error.Contains(TEXT("AoEMissing")));
    Entries[0].Ability = TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(AActor::StaticClass()));
    TestFalse(TEXT("Loaded wrong class is rejected"), GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Fragments, Error));
    Entries[0].Ability.Reset();
    TestTrue(TEXT("Null optional reference does not require a load"), GASC_AoEDebugAuthoring::ValidateLoadedSoftReferences(Fragments, Error));
    Fragments[0].Operation = EAoEEditOperation::Remove;
    TestTrue(TEXT("Removed fragments do not retain assets"), GASC_AoEDebugAuthoring::CollectSoftReferences(Fragments).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEDraftRenderPreparationTest, "DeckKnight.AoE.Authoring.DraftRenderPreparation",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEDraftRenderPreparationTest::RunTest(const FString &)
{
    FGASC_AoEDraftPreparation Preparation;
    Preparation.Start({});
    TestFalse(TEXT("Preparation does not claim ready before polling"), Preparation.IsReady());
    Preparation.Tick();
    TestTrue(TEXT("Asset-free drafts require no shader or PSO jobs"), Preparation.IsReady());
    TestEqual(TEXT("No shaders remaining"), Preparation.CompilationProgress, 1.f);
    TestEqual(TEXT("No PSOs remaining"), Preparation.PSOProgress, 1.f);
    FAoEAbilitiesFragment Abilities;
    Abilities.Abilities.AddDefaulted_GetRef().Ability = UGASC_AoETestAbility::StaticClass();
    Preparation.Start({GASC_AoE::Make(TEXT("Abilities"), Abilities)});
    TestFalse(TEXT("Starting a new draft resets readiness"), Preparation.IsReady());
    Preparation.Tick();
    TestTrue(TEXT("Gameplay classes do not force rendering jobs"), Preparation.IsReady());
    TestFalse(TEXT("Dynamic coverage limits remain explicit"), Preparation.Limitations.IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoETransfersTest, "DeckKnight.AoE.Runtime.TransfersAndEdits",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoETransfersTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    auto *OriginalOwner = TestWorld.World->SpawnActor<AActor>();
    auto *FirstOwner = TestWorld.World->SpawnActor<AActor>();
    auto *SecondOwner = TestWorld.World->SpawnActor<AActor>();
    FAoESpawnRequest SpawnRequest;
    SpawnRequest.Definition = AoETests::Definition();
    SpawnRequest.Owner = SpawnRequest.Instigator = OriginalOwner;
    auto *Instance = Subsystem->Spawn(SpawnRequest);
    const auto First = Instance->Transfer(FirstOwner, FirstOwner, 5);
    const auto Second = Instance->Transfer(SecondOwner, SecondOwner, 3);
    TestTrue(TEXT("Newest transfer wins"), Instance->GetSnapshot().Context.Owner == SecondOwner);
    Instance->ReleaseTransfer(Second);
    TestTrue(TEXT("Older active transfer resumes"), Instance->GetSnapshot().Context.Owner == FirstOwner);
    Instance->ReleaseTransfer(First);
    TestTrue(TEXT("Original restored"), Instance->GetSnapshot().Context.Owner == OriginalOwner);
    Instance->Advance(.5f);
    FAoELifetimeFragment Life;
    Life.Duration = 7;
    FString Error;
    TestTrue(TEXT("Valid edit"), Instance->ApplyEdits({GASC_AoE::Make(TEXT("Lifetime"), Life)}, Error));
    TestEqual(TEXT("Edit preserves age"), Instance->GetSnapshot().Age, .5f);
    FAoEPulseFragment Invalid;
    Invalid.Interval = 0;
    const auto Revision = Instance->GetSnapshot().Revision;
    TestFalse(TEXT("Reject invalid batch"), Instance->ApplyEdits({GASC_AoE::Make(TEXT("Pulse"), Invalid)}, Error));
    TestEqual(TEXT("Failed edit atomic"), Instance->GetSnapshot().Revision, Revision);
    FAoEGroupRequest GroupRequest;
    GroupRequest.Spawn = SpawnRequest;
    GroupRequest.Count = 3;
    GroupRequest.Delay = 1;
    const auto Id = Subsystem->SpawnGroup(GroupRequest, {});
    const auto Transfer = Subsystem->TransferGroup(Id, FirstOwner, FirstOwner, 5);
    Subsystem->Tick(.01f);
    const auto Members = Subsystem->GroupMembers(Id);
    TestEqual(TEXT("Only first delayed member"), Members.Num(), 1);
    if (Members.Num())
        TestTrue(TEXT("Pending member inherits transfer"),
                 Subsystem->Find(Members[0])->GetSnapshot().Context.Owner == FirstOwner);
    Subsystem->CancelGroup(Id);
    const auto Group = Subsystem->GetGroupSnapshot(Id);
    TestTrue(TEXT("Cancel stops pending and active"), Group.bSpawningComplete && Group.bEnded);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEBodyTest, "DeckKnight.AoE.Geometry.CollisionBodies",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEBodyTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Actor = TestWorld.World->SpawnActor<AActor>();
    auto *Sphere = NewObject<USphereComponent>(Actor);
    Actor->SetRootComponent(Sphere);
    Sphere->SetSphereRadius(10);
    Sphere->SetCollisionProfileName(TEXT("Mesh"));
    Sphere->RegisterComponent();
    Sphere->SetWorldLocation(FVector(105, 0, 0));
    FAoEShapeData Ring;
    Ring.Kind = EAoEShape::Ring;
    Ring.Radius = 100;
    Ring.InnerRadius = 50;
    Ring.Height = 40;
    FString Error;
    TestTrue(TEXT("Body intersects arc despite center outside"),
             GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Sphere, Error));
    Sphere->SetWorldLocation(FVector(120, 0, 0));
    TestFalse(TEXT("Body outside curved arc"),
              GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Sphere, Error));
    Sphere->SetWorldLocation(FVector(0, 0, 0));
    TestFalse(TEXT("Body fits in hole"), GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Sphere, Error));
    Sphere->SetWorldLocation(FVector(45, 0, 0));
    TestTrue(TEXT("Body intersects inner arc"),
             GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Sphere, Error));
    auto *BoxActor = TestWorld.World->SpawnActor<AActor>();
    auto *Box = NewObject<UBoxComponent>(BoxActor);
    BoxActor->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(15, 15, 15));
    Box->SetCollisionProfileName(TEXT("Mesh"));
    Box->RegisterComponent();
    Box->SetWorldLocation(FVector(110, 0, 0));
    TestTrue(TEXT("Box face crosses exact outer arc"),
             GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Box, Error));
    Box->SetWorldLocation(FVector::ZeroVector);
    TestFalse(TEXT("Box inside ring hole"), GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Box, Error));
    Box->SetBoxExtent(FVector(200));
    TestTrue(TEXT("Ring wholly contained in collision box"),
             GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Box, Error));
    Box->SetWorldLocation(FVector(0, 0, 500));
    TestFalse(TEXT("Vertical separation excludes box"),
              GASC_AoE::IntersectsComponent(Ring, FTransform::Identity, Box, Error));
    double Fraction = 0;
    TestTrue(TEXT("Swept capsule end intersects field"),
             GASC_AoE::SweptCapsuleIntersects(Ring, FTransform::Identity, FVector(200, 0, 35), FVector(0, 0, 35),
                                              FVector(0, 0, 20), 5, Fraction));
    TestTrue(TEXT("Swept capsule earliest fraction"), FMath::IsNearlyEqual(Fraction, .475, 1.e-3));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoESiblingTest, "DeckKnight.AoE.Runtime.SiblingAcquisition",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoESiblingTest::RunTest(const FString &)
{
    AoETests::FWorld TestWorld;
    auto *Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    for (int32 TargetIndex = 0; TargetIndex < 2; ++TargetIndex)
    {
        auto *TargetActor = TestWorld.World->SpawnActor<AActor>();
        auto *CollisionComponent = NewObject<USphereComponent>(TargetActor);
        TargetActor->SetRootComponent(CollisionComponent);
        CollisionComponent->SetSphereRadius(10);
        CollisionComponent->SetCollisionProfileName(TEXT("Mesh"));
        CollisionComponent->RegisterComponent();
        CollisionComponent->SetWorldLocation(FVector(20 + TargetIndex * 40, 0, 0));
    }
    auto *Definition = AoETests::Definition();
    FAoESelectionFragment Select;
    Select.TargetCap = 1;
    FAoEProtectionFragment Protection;
    Protection.Cooldown = 1;
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Selection"), Select));
    Definition->Fragments.Add(GASC_AoE::Make(TEXT("Protection"), Protection));
    FAoEGroupRequest GroupRequest;
    GroupRequest.Spawn.Definition = Definition;
    GroupRequest.Count = 2;
    GroupRequest.Radius = 0;
    const auto Id = Subsystem->SpawnGroup(GroupRequest, {});
    Subsystem->Tick(.01f);
    const auto Members = Subsystem->GroupMembers(Id);
    TestEqual(TEXT("Two sibling instances"), Members.Num(), 2);
    if (Members.Num() != 2)
        return false;
    const auto FirstTargets = Subsystem->Find(Members[0])->GetSnapshot().Context.Targets;
    const auto SecondTargets = Subsystem->Find(Members[1])->GetSnapshot().Context.Targets;
    TestEqual(TEXT("First sibling cap"), FirstTargets.Num(), 1);
    TestEqual(TEXT("Suppression before cap allows next recipient"), SecondTargets.Num(), 1);
    if (FirstTargets.Num() && SecondTargets.Num())
        TestTrue(TEXT("Successful acquisition reserves even without a resource payload"),
                 FirstTargets[0].Target != SecondTargets[0].Target);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEExamplesTest, "DeckKnight.AoE.Content.GeneratedExamples",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEExamplesTest::RunTest(const FString &)
{
    const TArray<FString> Names = {TEXT("BasePersistent"), TEXT("InstantBurst"),     TEXT("01_Telegraphed"),
                                   TEXT("02_Armed"),       TEXT("03_Occupancy"),     TEXT("04_Sustained"),
                                   TEXT("05_Wavefront"),   TEXT("06_Seeking"),       TEXT("07_Utility"),
                                   TEXT("08_Defensive"),   TEXT("09_Compound"),      TEXT("SegmentedRing"),
                                   TEXT("Healing"),        TEXT("InPlaceScaling"),   TEXT("AcquireDirection"),
                                   TEXT("Attached"),       TEXT("ProjectileEmitter")};
    const FString Root = TEXT("/Game/GASCourse/Game/Systems/AoE/Examples/");
    for (const auto &Name : Names)
    {
        const FString DefinitionName = TEXT("DA_AoE_") + Name;
        auto *Definition =
            LoadObject<UGASC_AoEDefinition>(nullptr, *(Root + DefinitionName + TEXT(".") + DefinitionName));
        if (!TestNotNull(DefinitionName, Definition))
            continue;
        TArray<FAoEFragmentEntry> Resolved;
        FString Error;
        TestTrue(DefinitionName + TEXT(" validates"), Definition->Resolve(Resolved, Error));
        for (const auto &FragmentEntry : Resolved)
            if (auto *Presentation = FragmentEntry.Data.GetPtr<FAoEPresentationFragment>())
                for (const auto *MediaArray : Presentation->GetMediaArrays())
                for (const auto &Media : *MediaArray)
                    TestTrue(TEXT("No presentation assets assigned"),
                             Media.Asset.IsNull() && Media.ActorClass.IsNull() && Media.ShakeClass.IsNull());
        const FString BlueprintName = TEXT("BP_AoE_") + Name;
        auto *Class =
            LoadClass<AGASC_AoEExampleActor>(nullptr, *(Root + BlueprintName + TEXT(".") + BlueprintName + TEXT("_C")));
        if (TestNotNull(BlueprintName, Class))
        {
            const auto *Defaults = Class->GetDefaultObject<AGASC_AoEExampleActor>();
            TestTrue(TEXT("Blueprint references matching definition"), Defaults->Definition == Definition);
            TestTrue(TEXT("Blueprint spawns example in PIE"), Defaults->bSpawnOnBeginPlay);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEOptionalOverridesTest, "DeckKnight.AoE.Authoring.OptionalOverrides",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEOptionalOverridesTest::RunTest(const FString&)
{
    AoETests::FWorld TestWorld;
    auto* Subsystem = TestWorld.World->GetSubsystem<UGASC_AoESubsystem>();
    FAoESpawnRequest Request;
    Request.Definition = AoETests::Definition();
    Request.Overrides.SetNum(3);
    auto* Unmodified = Subsystem->Prepare(Request);
    TestTrue(TEXT("Empty conditional slots prepare successfully"), Unmodified->LastError.IsEmpty());
    TestEqual(TEXT("Empty slots preserve base fragment count"), Unmodified->GetFragments().Num(), 2);
    TestNull(TEXT("Empty slot does not add pulse"), GASC_AoE::Find<FAoEPulseFragment>(Unmodified->GetFragments()));
    TestEqual(TEXT("Base lifetime preserved"), GASC_AoE::Find<FAoELifetimeFragment>(Unmodified->GetFragments())->Duration, 3.f);

    FAoEShapeFragment Shape;
    Shape.Shapes.AddDefaulted_GetRef().Radius = 450.f;
    FAoELifetimeFragment Lifetime;
    Lifetime.Duration = 8.f;
    FAoEPulseFragment Pulse;
    Pulse.Interval = .8f;
    Request.Overrides = {FAoEFragmentEntry(), GASC_AoE::Make(NAME_None, Shape),
        FAoEFragmentEntry(), GASC_AoE::Make(NAME_None, Pulse), GASC_AoE::Make(NAME_None, Lifetime), FAoEFragmentEntry()};
    auto* Modified = Subsystem->Prepare(Request);
    TestTrue(TEXT("Mixed optional and valid overrides prepare"), Modified->LastError.IsEmpty());
    TestEqual(TEXT("Pulse added while structural fragments replaced"), Modified->GetFragments().Num(), 3);
    TestEqual(TEXT("Shape override applied"), GASC_AoE::Find<FAoEShapeFragment>(Modified->GetFragments())->Shapes[0].Radius, 450.f);
    TestEqual(TEXT("Lifetime override applied"), GASC_AoE::Find<FAoELifetimeFragment>(Modified->GetFragments())->Duration, 8.f);
    TestNotNull(TEXT("Pulse override applied"), GASC_AoE::Find<FAoEPulseFragment>(Modified->GetFragments()));
    TestEqual(TEXT("Definition remains unchanged"), GASC_AoE::Find<FAoELifetimeFragment>(Request.Definition->Fragments)->Duration, 3.f);

    auto Entries = Modified->GetFragments();
    FString Error;
    FAoEFragmentEntry InvalidEntry;
    InvalidEntry.Id = TEXT("Lifetime");
    TestFalse(TEXT("Keyed entry missing data is still invalid"),
        UGASC_AoEDefinition::ApplyOverrides(Entries, {GASC_AoE::Make(NAME_None, FAoELifetimeFragment()), InvalidEntry}, Error));
    TestEqual(TEXT("Failed batch remains atomic"), GASC_AoE::Find<FAoELifetimeFragment>(Entries)->Duration, 8.f);
    FAoEFragmentEntry Removal;
    Removal.Id = FAoEPulseFragment::StaticStruct()->GetFName();
    Removal.Operation = EAoEEditOperation::Remove;
    TestTrue(TEXT("Explicit data-less removal still works"), UGASC_AoEDefinition::ApplyOverrides(Entries, {Removal}, Error));
    TestNull(TEXT("Explicit removal removes pulse"), GASC_AoE::Find<FAoEPulseFragment>(Entries));
    Removal.Id = NAME_None;
    TestFalse(TEXT("Empty removal is not silently skipped"), UGASC_AoEDefinition::ApplyOverrides(Entries, {Removal}, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEAuthoringTest, "DeckKnight.AoE.Authoring.DraftAndOverrides",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEAuthoringTest::RunTest(const FString &)
{
    FString Error;
    TStrongObjectPtr<UGASC_AoEDefinition> Draft(NewObject<UGASC_AoEDefinition>());
    TestTrue(TEXT("Add lifetime without manual ID"),
             GASC_AoEDebugAuthoring::AddFragment(Draft.Get(), FAoELifetimeFragment::StaticStruct(), Error));
    TestTrue(TEXT("Add shape"),
             GASC_AoEDebugAuthoring::AddFragment(Draft.Get(), FAoEShapeFragment::StaticStruct(), Error));
    GASC_AoE::FindMutable<FAoEShapeFragment>(Draft->Fragments)->Shapes.AddDefaulted();
    TestTrue(TEXT("Add damage layer"),
             GASC_AoEDebugAuthoring::AddFragment(Draft.Get(), FAoEDamageFragment::StaticStruct(), Error));
    TestTrue(TEXT("Add second damage layer"),
             GASC_AoEDebugAuthoring::AddFragment(Draft.Get(), FAoEDamageFragment::StaticStruct(), Error));
    TestNotEqual(TEXT("Repeated types have distinct internal IDs"), Draft->Fragments[2].Id, Draft->Fragments[3].Id);
    const FName StableId = Draft->Fragments[3].Id;
    Draft->Fragments.RemoveAt(2);
    Draft->EnsureFragmentIds();
    TestEqual(TEXT("Removing a sibling does not rename remaining entry"), Draft->Fragments[2].Id, StableId);
    TStrongObjectPtr<UGASC_AoEDefinition> Copy(GASC_AoEDebugAuthoring::CopyDefinition(Draft.Get(), Error));
    if (!TestTrue(TEXT("Validated draft copies"), Copy.IsValid()))
        return false;
    GASC_AoE::FindMutable<FAoELifetimeFragment>(Draft->Fragments)->Duration = 12;
    TestEqual(TEXT("Spawn copy independent of later draft edits"),
              GASC_AoE::Find<FAoELifetimeFragment>(Copy->Fragments)->Duration, 5.f);
    FAoEFragmentEntry Override;
    FAoELifetimeFragment Life;
    Life.Duration = 7;
    Override.Data.InitializeAs<FAoELifetimeFragment>(Life);
    TestTrue(TEXT("Runtime override infers key from fragment type"),
             UGASC_AoEDefinition::ApplyOverrides(Copy->Fragments, {Override}, Error));
    TestEqual(TEXT("Override replaced existing lifetime"),
              GASC_AoE::Find<FAoELifetimeFragment>(Copy->Fragments)->Duration, 7.f);
    TestEqual(TEXT("No duplicate structural fragment"), Copy->Fragments.Num(), 3);
    auto *Child = NewObject<UGASC_AoEDefinition>();
    Child->Parent = Draft.Get();
    auto Removal = Draft->Fragments[2];
    Removal.Operation = EAoEEditOperation::Remove;
    Child->Fragments.Add(Removal);
    TArray<FAoEFragmentEntry> Resolved;
    TestTrue(TEXT("Child removal resolves"), Child->Resolve(Resolved, Error));
    TestNull(TEXT("Inherited damage removed"), GASC_AoE::Find<FAoEDamageFragment>(Resolved));
    Child->Fragments.Reset();
    TestTrue(TEXT("Revert restores inheritance"), Child->Resolve(Resolved, Error));
    TestNotNull(TEXT("Inherited damage restored"), GASC_AoE::Find<FAoEDamageFragment>(Resolved));
    FAoEEventsFragment Events;
    TestEqual(TEXT("Native activation event default"), Events.ActivationTag.GetTagName(),
              FName("Event.Gameplay.AreaOfEffect.Activation"));
    TestEqual(TEXT("Native ownership event default"), Events.OwnershipChangedTag.GetTagName(),
              FName("Event.Gameplay.AreaOfEffect.OwnershipChanged"));
    TestFalse(TEXT("New selections leave alive filtering to presets"), FAoESelectionFragment().bIgnoreDead);
    auto *System = NewObject<UNiagaraSystem>();
    const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.TestSize"));
    System->GetExposedParameters().AddParameter(Variable, true);
    FAoEPresentationFragment Presentation;
    FAoEMediaEntry Media;
    Media.Asset = System;
    Presentation.Entries.Add(Media);
    Draft->Fragments.Add(GASC_AoE::Make(TEXT("Presentation"), Presentation));
    Draft->RefreshLoadedNiagaraParameters();
    auto &Params = GASC_AoE::FindMutable<FAoEPresentationFragment>(Draft->Fragments)->Entries[0].UserParameters;
    TestEqual(TEXT("Niagara exposed parameters discovered"), Params.Num(), 1);
    if (Params.Num())
    {
        Params[0].Source = EAoEParameterSource::Override;
        Params[0].FloatValue = 42;
        Draft->RefreshLoadedNiagaraParameters();
        TestEqual(TEXT("Compatible Niagara overrides survive refresh"), Params[0].FloatValue, 42.f);
        GASC_AoE::FindMutable<FAoEPresentationFragment>(Draft->Fragments)->Entries[0].Asset.Reset();
        Draft->RefreshLoadedNiagaraParameters();
        TestTrue(TEXT("Removing asset clears discovered parameters"), Params.IsEmpty());
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoEPresetFiltersTest, "DeckKnight.AoE.Targeting.SeededPresetProcessors",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoEPresetFiltersTest::RunTest(const FString &)
{
    TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
    GameInstance->InitializeStandalone();
    UWorld *World = GameInstance->GetWorld();
    ON_SCOPE_EXIT
    {
        GameInstance->Shutdown();
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
    };
    auto *Owner = World->SpawnActor<AAIController>();
    Owner->SetGenericTeamId(FGenericTeamId(1));
    auto *Friendly = World->SpawnActor<AAIController>();
    Friendly->SetGenericTeamId(FGenericTeamId(1));
    auto *Enemy = World->SpawnActor<AAIController>();
    Enemy->SetGenericTeamId(FGenericTeamId(2));
    auto MakeRecord = [](AActor *TargetActor) {
        FAoETargetRecord TargetRecord;
        TargetRecord.Target = TargetActor;
        TargetRecord.Hit = FHitResult(TargetActor, nullptr, FVector::ZeroVector, FVector::ZeroVector);
        return TargetRecord;
    };
    auto *Preset = NewObject<UTargetingPreset>();
    auto *Team = NewObject<UGASC_TargetFilter_Team>(Preset);
    Team->Rule = EAoETeamRule::Hostile;
    Preset->TargetingTaskSet.Tasks.Add(Team);
    FAoESelectionFragment Selection;
    Selection.TargetPreset = Preset;
    TArray<FAoETargetRecord> Candidates = {MakeRecord(Friendly), MakeRecord(Enemy)}, Rejected;
    GASC_AoETargeting::FilterCandidates(World, nullptr, Owner, Owner, FVector::ZeroVector, Selection, Candidates,
                                        Rejected);
    TestEqual(TEXT("Filter-only preset needs no extra selection query"), Candidates.Num(), 1);
    if (Candidates.Num())
        TestEqual(TEXT("Hostile remains"), Candidates[0].Target.Get(), static_cast<AActor *>(Enemy));
    TestEqual(TEXT("Team rejection recorded"), Rejected.Num(), 1);
    if (Rejected.Num())
        TestEqual(TEXT("Specific reason retained"), Rejected[0].Reason, FString("Team ID"));
    Team->Rule = EAoETeamRule::Explicit;
    Team->TeamIds = {1};
    Candidates = {MakeRecord(Friendly), MakeRecord(Enemy)};
    Rejected.Reset();
    GASC_AoETargeting::FilterCandidates(World, nullptr, Owner, Owner, FVector::ZeroVector, Selection, Candidates,
                                        Rejected);
    if (TestEqual(TEXT("Explicit team filtering"), Candidates.Num(), 1))
        TestEqual(TEXT("Friendly selected by ID"), Candidates[0].Target.Get(), static_cast<AActor *>(Friendly));
    auto *Tags = NewObject<UGASC_TargetFilter_TagQuery>(Preset);
    Tags->Query = FGameplayTagQuery::MakeQuery_MatchTag(Status_Death);
    Preset->TargetingTaskSet.Tasks.Add(Tags);
    Candidates = {MakeRecord(Friendly)};
    Rejected.Reset();
    GASC_AoETargeting::FilterCandidates(World, nullptr, Owner, Owner, FVector::ZeroVector, Selection, Candidates,
                                        Rejected);
    TestTrue(TEXT("Unmatched tag query rejects candidate"), Candidates.IsEmpty());
    if (Rejected.Num())
        TestEqual(TEXT("Tag rejection recorded"), Rejected[0].Reason, FString("Gameplay tag query"));
    // Legacy data continues through processors, without exposing those fields on new fragments.
    Selection.TargetPreset.Reset();
    Selection.TeamRule = EAoETeamRule::Friendly;
    Candidates = {MakeRecord(Friendly), MakeRecord(Enemy)};
    Rejected.Reset();
    GASC_AoETargeting::FilterCandidates(World, nullptr, Owner, Owner, FVector::ZeroVector, Selection, Candidates,
                                        Rejected);
    TestEqual(TEXT("Legacy compatibility preserves recipients"), Candidates.Num(), 1);
    return true;
}
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAoESaveDraftTest, "DeckKnight.AoE.Authoring.SaveAndReloadDraft",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAoESaveDraftTest::RunTest(const FString &)
{
    TStrongObjectPtr<UGASC_AoEDefinition> Draft(AoETests::Definition());
    FString Error;
    const FString PackageName =
        TEXT("/Game/Developers/AoEAutomation/DA_Test_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    TestFalse(TEXT("Invalid save folder rejected"),
              GASC_AoEDebugAuthoring::SaveAsset(Draft.Get(), TEXT("/Engine/Invalid"), Error));
    if (!TestTrue(TEXT("Save new data asset"), GASC_AoEDebugAuthoring::SaveAsset(Draft.Get(), PackageName, Error)))
        return false;
    const FString Filename =
        FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
    TestTrue(TEXT("File written"), IFileManager::Get().FileExists(*Filename));
    TestFalse(TEXT("Existing asset cannot be overwritten"),
              GASC_AoEDebugAuthoring::SaveAsset(Draft.Get(), PackageName, Error));
    const FString ObjectPath = PackageName + TEXT(".") + FPackageName::GetLongPackageAssetName(PackageName);
    UPackage *Package = FindPackage(nullptr, *PackageName);
    TestTrue(TEXT("Unload saved package before reading disk"), UPackageTools::UnloadPackages({Package}));
    auto *Reloaded = LoadObject<UGASC_AoEDefinition>(nullptr, *ObjectPath);
    if (TestNotNull(TEXT("Saved asset reloads"), Reloaded))
    {
        TArray<FAoEFragmentEntry> Resolved;
        TestTrue(TEXT("Reloaded definition resolves"), Reloaded->Resolve(Resolved, Error));
        TestEqual(TEXT("Value preserved on disk"), GASC_AoE::Find<FAoELifetimeFragment>(Resolved)->Duration, 3.f);
        TestNull(TEXT("Saved draft is standalone"), Reloaded->Parent.Get());
        FAssetRegistryModule::AssetDeleted(Reloaded);
        UPackageTools::UnloadPackages({Reloaded->GetPackage()});
    }
    // Only the unique test-created asset file is removed.
    TestTrue(TEXT("Remove temporary test asset"), IFileManager::Get().Delete(*Filename));
    return true;
}
#endif
#endif
