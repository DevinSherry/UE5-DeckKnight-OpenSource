#include "Game/Systems/AoE/GASC_AoEDraftPreparation.h"
#include "Game/Systems/AoE/GASC_AoEDebugAuthoring.h"
#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShaderPrecompileMode.h"
#include "NiagaraSystem.h"
#include "NiagaraRendererProperties.h"
#include "PSOPrecacheMaterial.h"
#include "LocalVertexFactory.h"
#include "PipelineStateCache.h"
#include "RHI.h"
#include "Misc/App.h"

void FGASC_AoEDraftPreparation::Start(const TArray<FAoEFragmentEntry> &Fragments)
{
    Assets.Reset();
    Components.Reset();
    Materials.Reset();
    PSOData.Reset();
    PSOEvents.Reset();
    bCollected = bPSORequested = bReady = false;
    bPSOSkipped = false;
    CompilationProgress = PSOProgress = 0;
    Error.Reset();
    StartedAt = FPlatformTime::Seconds();
    // The asset-loading stage has already resolved all authored soft paths. Hold strong references
    // through compilation and PSO completion; no callback retains addresses in mutable fragment data.
    for (const FSoftObjectPath &Path : GASC_AoEDebugAuthoring::CollectSoftReferences(Fragments))
        if (UObject *Asset = Path.ResolveObject())
        {
            Assets.Emplace(Asset);
#if WITH_EDITORONLY_DATA
            if (auto *System = Cast<UNiagaraSystem>(Asset)) System->RequestCompile(false);
#endif
        }
    Limitations = TEXT("Prepares known mesh/decal/Niagara renderers only. Blueprint actors, Gameplay Cues, child emissions and runtime material overrides may require additional work when used.");
}
void FGASC_AoEDraftPreparation::AddMaterial(UMaterialInterface *Material)
{
    if (Material && !Materials.Contains(Material))
    {
        Materials.Add(Material);
        // Submit missing shaders only for these materials, never a global shader compilation flush.
        Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
    }
}
void FGASC_AoEDraftPreparation::Tick()
{
    if (bReady || !Error.IsEmpty()) return;
    if (FPlatformTime::Seconds() - StartedAt > 300)
    {
        Error = TEXT("Render preparation exceeded five minutes. Check the shader/Niagara logs and Validate again.");
        return;
    }
    if (!bCollected)
    {
        int32 PendingAssets = 0;
        for (const auto &Asset : Assets)
        {
            if (const auto *Mesh = Cast<UStaticMesh>(Asset.Get()); Mesh && Mesh->IsCompiling()) ++PendingAssets;
            if (const auto *Mesh = Cast<USkeletalMesh>(Asset.Get()); Mesh && Mesh->IsCompiling()) ++PendingAssets;
#if WITH_EDITORONLY_DATA
            if (auto *System = Cast<UNiagaraSystem>(Asset.Get()))
            {
                System->PollForCompilationComplete();
                if (System->HasOutstandingCompilationRequests(true)) ++PendingAssets;
            }
#endif
        }
        if (PendingAssets > 0) return; // Mesh getters can block while compiling; inspect them only afterward.
        for (const auto &Asset : Assets)
        {
            UPrimitiveComponent *Component = nullptr;
            if (auto *StaticMesh = Cast<UStaticMesh>(Asset.Get()))
            {
                auto *MeshComponent = NewObject<UStaticMeshComponent>(GetTransientPackage());
                Components.Emplace(MeshComponent);
                MeshComponent->SetStaticMesh(StaticMesh);
                Component = MeshComponent;
                for (const FStaticMaterial &Material : StaticMesh->GetStaticMaterials()) AddMaterial(Material.MaterialInterface);
            }
            else if (auto *SkeletalMesh = Cast<USkeletalMesh>(Asset.Get()))
            {
                auto *MeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage());
                Components.Emplace(MeshComponent);
                MeshComponent->SetSkeletalMeshAsset(SkeletalMesh);
                Component = MeshComponent;
                for (const FSkeletalMaterial &Material : SkeletalMesh->GetMaterials()) AddMaterial(Material.MaterialInterface);
            }
            else if (auto *Material = Cast<UMaterialInterface>(Asset.Get()))
            {
                // Same local vertex factory used by UDecalComponent's precache path.
                AddMaterial(Material);
                FMaterialInterfacePSOPrecacheParams Data;
                Data.MaterialInterface = Material;
                Data.VertexFactoryDataList.Add(FPSOPrecacheVertexFactoryData(&FLocalVertexFactory::StaticType));
                PSOData.Add(MoveTemp(Data));
            }
            else if (auto *System = Cast<UNiagaraSystem>(Asset.Get()))
            {
                if (!FApp::CanEverRender() || GUsingNullRHI)
                { Error = TEXT("Niagara render preparation requires a rendering RHI (not NullRHI)."); return; }
                if (!System->IsReadyToRun())
                { Error = TEXT("Niagara is not ready after compilation: ") + System->GetPathName(); return; }
                for (const FNiagaraEmitterHandle &Emitter : System->GetEmitterHandles())
                    if (Emitter.GetIsEnabled())
                        Emitter.ForEachEnabledRendererWithIndex([this](const UNiagaraRendererProperties *Renderer, int32) {
                            TArray<UMaterialInterface *> UsedMaterials;
                            Renderer->GetUsedMaterials(nullptr, UsedMaterials);
                            for (UMaterialInterface *Material : UsedMaterials) AddMaterial(Material);
                            Renderer->CollectPSOPrecacheData(nullptr, PSOData);
                        });
            }
            if (Component)
            {
                // Unregistered components collect the same default render configuration as direct AoE
                // mesh presentation, but never create actors, collision, render proxies or BeginPlay.
                Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                FPSOPrecacheParams Parameters;
                Component->SetupPrecachePSOParams(Parameters);
                Component->CollectPSOPrecacheData(Parameters, PSOData);
            }
        }
        for (const auto &Data : PSOData) AddMaterial(Data.MaterialInterface);
        bCollected = true;
    }
    int32 CompletedMaterials = 0;
    for (UMaterialInterface *Material : Materials)
    {
        if (Material->IsCompiling()) continue;
        if (!Material->IsComplete())
        { Error = TEXT("Material shaders are incomplete: ") + Material->GetPathName(); return; }
        ++CompletedMaterials;
    }
    CompilationProgress = Materials.IsEmpty() ? 1.f : float(CompletedMaterials) / Materials.Num();
    if (CompletedMaterials != Materials.Num()) return;
    if (!bPSORequested)
    {
        if (!PSOData.IsEmpty() && (!FApp::CanEverRender() || GUsingNullRHI || !PipelineStateCache::IsPSOPrecachingEnabled()))
        {
            // This engine disables PSO precaching in WITH_EDITOR regardless of the console setting.
            // Treat unavailable optimization as a warning, not an invalid gameplay definition.
            Limitations += TEXT(" PSO precaching is unavailable in this session (disabled in this engine's Editor builds). Skipped PSO preparation; first-use rendering may hitch.");
            bPSORequested = bReady = true;
            bPSOSkipped = true;
            PSOProgress = 1.f;
            return;
        }
        TArray<FMaterialPSOPrecacheRequestID> RequestIds;
        PrecacheMaterialPSOs(PSOData, RequestIds, PSOEvents);
        bPSORequested = true;
    }
    int32 CompletedPSOs = 0;
    for (const FGraphEventRef &Event : PSOEvents)
        if (!Event || Event->IsComplete()) ++CompletedPSOs;
    PSOProgress = PSOEvents.IsEmpty() ? 1.f : float(CompletedPSOs) / PSOEvents.Num();
    bReady = CompletedPSOs == PSOEvents.Num();
}
