#pragma once
#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Async/TaskGraphInterfaces.h"
#include "PSOPrecache.h"
struct FAoEFragmentEntry;
class UMaterialInterface;
class UNiagaraSystem;

/** Non-blocking preparation of the rendering resources directly authored in a draft. */
class GASCOURSE_API FGASC_AoEDraftPreparation
{
public:
    void Start(const TArray<FAoEFragmentEntry> &Fragments);
    void Tick();
    bool IsReady() const { return bReady; }
    float CompilationProgress = 0;
    float PSOProgress = 0;
    bool bPSOSkipped = false;
    FString Error;
    FString Limitations;
private:
    bool bCollected = false;
    bool bPSORequested = false;
    bool bReady = false;
    double StartedAt = 0;
    TArray<TStrongObjectPtr<UObject>> Assets;
    TArray<TStrongObjectPtr<UObject>> Components;
    TArray<UMaterialInterface *> Materials;
    FMaterialInterfacePSOPrecacheParamsList PSOData;
    FGraphEventArray PSOEvents;
    void AddMaterial(UMaterialInterface *Material);
};
