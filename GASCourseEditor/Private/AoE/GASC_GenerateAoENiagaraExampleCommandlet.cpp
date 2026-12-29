#include "AoE/GASC_GenerateAoENiagaraExampleCommandlet.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraDataSetAccessor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "ShaderCompiler.h"
#include "AssetCompilingManager.h"
#include "NiagaraFunctionLibrary.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"
#include "FXSystem.h"
#include "HAL/IConsoleManager.h"
#include "PipelineStateCache.h"
#include "Misc/Parse.h"
#include "NiagaraEmitter.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraDataInterfaceArrayInt.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraEditorUtilities.h"
#include "EdGraphSchema_Niagara.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
const FString ExampleRoot = TEXT("/Game/GASCourse/Game/Systems/AoE/Examples/Niagara/");
bool SaveExample(UObject *Asset)
{
    const FString Filename = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
    FSavePackageArgs Arguments;
    Arguments.TopLevelFlags = RF_Public | RF_Standalone;
    return UPackage::SavePackage(Asset->GetOutermost(), Asset, *Filename, Arguments);
}
template<class AssetType> AssetType *NewExample(const TCHAR *Name)
{
    auto *Package = CreatePackage(*(ExampleRoot + Name));
    Package->FullyLoad();
    return NewObject<AssetType>(Package, Name, RF_Public | RF_Standalone);
}
UEdGraphPin *TypedPin(UEdGraphNode *Node, EEdGraphPinDirection Direction, FNiagaraTypeDefinition Type, FName Name)
{
    auto *Pin = Node->CreatePin(Direction, UEdGraphSchema_Niagara::TypeDefinitionToPinType(Type), Name);
    Pin->PersistentGuid = FGuid::NewGuid();
    return Pin;
}
// Private Niagara map-node implementations are instantiated through reflection, while editing uses
// public graph APIs. No engine patches or dependencies on NiagaraEditor's private headers are needed.
UEdGraphNode *MapNode(UNiagaraGraph *Graph, const TCHAR *ClassPath)
{
    auto *Node = NewObject<UEdGraphNode>(Graph, LoadClass<UEdGraphNode>(nullptr, ClassPath));
    Graph->AddNode(Node, false, false);
    Node->CreateNewGuid();
    Node->AllocateDefaultPins();
    return Node;
}
int32 RenderPreview()
{
    // AllocateScene otherwise supplies a no-op scene to non-client commandlets.
    TGuardValue<bool> RenderingClient(GIsClient, true);
    // Preview commandlets have no normal render-proxy retry loop. Allow synchronous first-use PSOs.
    if (auto *DelayProxy = IConsoleManager::Get().FindConsoleVariable(TEXT("r.PSOPrecache.ProxyCreationWhenPSOReady"))) DelayProxy->Set(0, ECVF_SetByCode);
    auto *System = LoadObject<UNiagaraSystem>(nullptr, *(ExampleRoot + TEXT("NS_AoE_ActiveSectors.NS_AoE_ActiveSectors")));
    if (!System) return 1;
    System->RequestCompile(false);
    System->WaitForCompilationComplete(true, false);
    FAssetCompilingManager::Get().FinishAllCompilation();
    if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
    FlushRenderingCommands();
    auto *World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
    auto &Context = GEngine->CreateNewWorldContext(EWorldType::EditorPreview);
    Context.SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    // Commandlet worlds normally skip FX initialization, even with rendering allowed.
    // This isolated preview explicitly creates the interface that Niagara activation requires.
    if (!World->FXSystem) World->FXSystem = FFXSystemInterface::Create(World->GetFeatureLevel(), World->Scene);
    FlushRenderingCommands();
    // SpawnSystemAtLocation owns its component on WorldSettings, which is hidden in editor
    // preview worlds. A visible preview actor avoids that editor-only visibility inheritance.
    auto *ParticleActor = World->SpawnActor<AActor>();
    auto *Particles = NewObject<UNiagaraComponent>(ParticleActor);
    ParticleActor->SetRootComponent(Particles);
    Particles->bAutoActivate = false;
    Particles->SetAsset(System);
    Particles->RegisterComponent();
    Particles->Activate(true);
    if (!Particles) { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return 1; }
    if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
    Particles->AdvanceSimulation(180, 1.f / 60.f);
    if (auto Controller = Particles->GetSystemInstanceController())
        if (auto *Instance = Controller->GetSystemInstance_Unsafe())
            for (const auto &EmitterInstance : Instance->GetEmitters())
            {
                UE_LOG(LogTemp, Display, TEXT("Sector preview: %d particles"), EmitterInstance->GetNumParticles());
                const auto Positions = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(EmitterInstance->GetParticleData(), TEXT("Position"));
                const auto Colors = FNiagaraDataSetAccessor<FLinearColor>::CreateReader(EmitterInstance->GetParticleData(), TEXT("Color"));
                if (EmitterInstance->GetNumParticles() > 0 && Positions.IsValid() && Colors.IsValid())
                    UE_LOG(LogTemp, Display, TEXT("Sector preview first particle: %s / %s"), *Positions.Get(0).ToString(), *Colors.Get(0).ToString());
            }
    PipelineStateCache::WaitForAllTasks();
    Particles->MarkRenderStateDirty();
    // A commandlet has no regular frame loop. Tick one frame to finalize component proxies.
    ++GFrameCounter;
    World->Tick(LEVELTICK_All, 1.f / 60.f);
    Particles->MarkRenderDynamicDataDirty();
    UE_LOG(LogTemp, Display, TEXT("Sector preview bounds: %s"), *Particles->Bounds.ToString());
    auto *CaptureActor = World->SpawnActor<AActor>();
    auto *Capture = NewObject<USceneCaptureComponent2D>(CaptureActor);
    CaptureActor->SetRootComponent(Capture);
    Capture->RegisterComponent();
    Capture->SetWorldLocationAndRotation(FVector(0, 0, 1200), FRotator(-90, 0, 0));
    Capture->ProjectionType = ECameraProjectionMode::Perspective;
    Capture->FOVAngle = 50;
    Capture->OrthoWidth = 1000;
    Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
    Capture->bCaptureEveryFrame = false;
    Capture->ShowFlags.SetMaterials(true);
    Capture->ShowFlags.SetLighting(true);
    Capture->PostProcessSettings.bOverride_AutoExposureMethod = true;
    Capture->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
    Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
    auto *Target = NewObject<UTextureRenderTarget2D>();
    Target->ClearColor = FLinearColor::Black;
    Target->InitAutoFormat(1024, 1024);
    Target->UpdateResourceImmediate(true);
    Capture->TextureTarget = Target;
    UE_LOG(LogTemp, Display, TEXT("Sector capture: visible=%d registered=%d position=%s rotation=%s proxy=%d"),
        Capture->IsVisible(), Capture->IsRegistered(), *Capture->GetComponentLocation().ToString(), *Capture->GetComponentRotation().ToString(), Particles->GetSceneProxy() != nullptr);
    for (const auto &Handle : System->GetEmitterHandles())
        if (auto *Data = Handle.GetInstance().GetEmitterData())
            for (auto *Renderer : Data->GetRenderers())
                if (auto *Sprites = Cast<UNiagaraSpriteRendererProperties>(Renderer))
                    UE_LOG(LogTemp, Display, TEXT("Sector renderer material=%s enabled=%d position=%s color=%s size=%s unlit=%d"), *GetNameSafe(Sprites->Material), Sprites->GetIsEnabled(),
                        *Sprites->PositionBinding.GetDataSetBindableVariable().GetName().ToString(), *Sprites->ColorBinding.GetDataSetBindableVariable().GetName().ToString(), *Sprites->SpriteSizeBinding.GetDataSetBindableVariable().GetName().ToString(),
                        Sprites->Material->GetMaterial()->GetShadingModels().HasShadingModel(MSM_Unlit));
    World->SendAllEndOfFrameUpdates();
    Particles->RecreateRenderState_Concurrent();
    Particles->MarkRenderDynamicDataDirty();
    World->SendAllEndOfFrameUpdates();
    UE_LOG(LogTemp, Display, TEXT("Sector final proxy=%d should-render=%d visible=%d"), Particles->GetSceneProxy() != nullptr, Particles->ShouldRender(), Particles->IsVisible());
    FlushRenderingCommands();
    for (int32 CaptureFrame = 0; CaptureFrame < 3; ++CaptureFrame)
    {
        ++GFrameCounter;
        ++GFrameNumber;
        ENQUEUE_RENDER_COMMAND(AoEPreviewFrame)([](FRHICommandListImmediate &) { ++GFrameNumberRenderThread; });
        World->Tick(LEVELTICK_All, 1.f / 60.f);
        Capture->CaptureScene();
        FlushRenderingCommands();
    }
    TArray<FColor> Pixels;
    Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
    TArray64<uint8> Png;
    FImageUtils::PNGCompressImageArray(1024, 1024, Pixels, Png);
    const bool bSaved = FFileHelper::SaveArrayToFile(Png, *(FPaths::ProjectSavedDir() / TEXT("AoENiagaraSectorPreview.png")));
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return bSaved ? 0 : 1;
}
UNiagaraScript *CreateSectorModule()
{
    auto *Script = NewExample<UNiagaraScript>(TEXT("NM_AoE_SectorPoints"));
    Script->SetUsage(ENiagaraScriptUsage::Module);
    Script->CheckVersionDataAvailable();
    Script->GetLatestScriptData()->ModuleUsageBitmask = (1 << int32(ENiagaraScriptUsage::ParticleSpawnScript)) | (1 << int32(ENiagaraScriptUsage::ParticleUpdateScript));
    auto *Source = NewObject<UNiagaraScriptSource>(Script);
    auto *Graph = NewObject<UNiagaraGraph>(Source);
    Source->NodeGraph = Graph;
    Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
    Script->SetLatestSource(Source);
    auto *Input = NewObject<UNiagaraNodeInput>(Graph);
    Input->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("InputMap"));
    Input->Usage = ENiagaraInputNodeUsage::Parameter;
    Graph->AddNode(Input, false, false);
    Input->CreateNewGuid();
    static_cast<UEdGraphNode *>(Input)->AllocateDefaultPins();
    auto *Output = NewObject<UNiagaraNodeOutput>(Graph);
    Output->SetUsage(ENiagaraScriptUsage::Module);
    Output->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("OutputMap")));
    Graph->AddNode(Output, false, false);
    Output->CreateNewGuid();
    static_cast<UEdGraphNode *>(Output)->AllocateDefaultPins();
    auto *Read = MapNode(Graph, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
    auto *Write = MapNode(Graph, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
    Input->GetOutputPin(0)->MakeLinkTo(Read->FindPinChecked(TEXT("Source")));
    Input->GetOutputPin(0)->MakeLinkTo(Write->FindPinChecked(TEXT("Source")));
    Write->FindPinChecked(TEXT("Dest"))->MakeLinkTo(Output->GetInputPin(0));
    auto *Expression = NewObject<UNiagaraNodeCustomHlsl>(Graph);
    Graph->AddNode(Expression, false, false);
    Expression->CreateNewGuid();
    Expression->ScriptUsage = ENiagaraScriptUsage::Function;
    Expression->Signature.Name = TEXT("AoESectorPoints");
    // Custom HLSL expects its normal trailing add pins, even for a generated fixed signature.
    auto AddInput = [&](FNiagaraTypeDefinition Type, const TCHAR *VariableName, const TCHAR *PinName) {
        auto *Value = TypedPin(Read, EGPD_Output, Type, VariableName);
        Value->PinType.PinSubCategory = TEXT("ParameterPin");
        auto *Default = TypedPin(Read, EGPD_Input, Type, *(FString(VariableName) + TEXT("_Default")));
        Default->bHidden = true;
        auto *PairProperty = FindFProperty<FMapProperty>(Read->GetClass(), TEXT("PinOutputToPinDefaultPersistentId"));
        PairProperty->ContainerPtrToValuePtr<TMap<FGuid, FGuid>>(Read)->Add(Value->PersistentGuid, Default->PersistentGuid);
        Value->MakeLinkTo(TypedPin(Expression, EGPD_Input, Type, PinName));
        Expression->Signature.Inputs.Add(FNiagaraVariable(Type, PinName));
    };
    Expression->Signature.Inputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")));
    TypedPin(Expression, EGPD_Input, FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
    Input->GetOutputPin(0)->MakeLinkTo(Expression->FindPinChecked(TEXT("Map")));
    AddInput(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.InnerRadius"), TEXT("InnerRadius"));
    AddInput(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.OuterRadius"), TEXT("OuterRadius"));
    AddInput(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.AngleDegrees"), TEXT("Coverage"));
    AddInput(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Height"), TEXT("Height"));
    AddInput(FNiagaraTypeDefinition::GetIntDef(), TEXT("User.SubdivisionCount"), TEXT("SubdivisionCount"));
    AddInput(FNiagaraTypeDefinition(UNiagaraDataInterfaceArrayInt32::StaticClass()), TEXT("User.ActiveSectors"), TEXT("ActiveSectors"));
    AddInput(FNiagaraTypeDefinition::GetIntDef(), TEXT("Particles.UniqueID"), TEXT("ParticleIdentity"));
    auto AddOutput = [&](FNiagaraTypeDefinition Type, const TCHAR *PinName, const TCHAR *VariableName) {
        Expression->Signature.Outputs.Add(FNiagaraVariable(Type, PinName));
        auto *Destination = TypedPin(Write, EGPD_Input, Type, VariableName);
        Destination->PinType.PinSubCategory = TEXT("ParameterPin");
        TypedPin(Expression, EGPD_Output, Type, PinName)->MakeLinkTo(Destination);
    };
    AddOutput(FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position"), TEXT("Particles.Position"));
    AddOutput(FNiagaraTypeDefinition::GetVec2Def(), TEXT("SpriteSize"), TEXT("Particles.SpriteSize"));
    AddOutput(FNiagaraTypeDefinition::GetColorDef(), TEXT("Color"), TEXT("Particles.Color"));
    // Add-pin category used by Niagara dynamic nodes. It is excluded from the function signature.
    Expression->CreatePin(EGPD_Input, TEXT("Misc"), TEXT("DynamicAddPin"), TEXT("Add"));
    Expression->CreatePin(EGPD_Output, TEXT("Misc"), TEXT("DynamicAddPin"), TEXT("Add"));
    const FString Hlsl = TEXT(R"HLSL(
int ActiveCount;
ActiveSectors.Length(ActiveCount);
int SectorIndex;
// Vector VM supports floating remainder, not integer modulo.
int ActiveSlot = int(fmod(float(ParticleIdentity), float(max(1, ActiveCount))));
ActiveSectors.Get(ActiveSlot, SectorIndex);
float RadialFraction = frac(abs(sin((ParticleIdentity + 1) * 12.9898)) * 43758.5453);
float AngularFraction = frac(abs(sin((ParticleIdentity + 1) * 78.233)) * 23421.631);
float SectorWidth = Coverage / max(1, SubdivisionCount);
float Angle = radians(-Coverage * 0.5 + (SectorIndex + AngularFraction) * SectorWidth);
float Radius = sqrt(lerp(InnerRadius * InnerRadius, OuterRadius * OuterRadius, RadialFraction));
Position = float3(cos(Angle) * Radius, sin(Angle) * Radius, min(4.0, Height * 0.5));
SpriteSize = ActiveCount > 0 ? float2(7.0, 7.0) : float2(0.0, 0.0);
Color = float4(0.1, 0.8, 1.0, ActiveCount > 0 ? 1.0 : 0.0);
)HLSL");
    FindFProperty<FStrProperty>(Expression->GetClass(), TEXT("CustomHlsl"))->SetPropertyValue_InContainer(Expression, Hlsl);
    Input->NodePosX = -800; Read->NodePosX = -550; Expression->NodePosX = -250; Write->NodePosX = 150; Output->NodePosX = 450;
    return Script;
}
}
UGASC_GenerateAoENiagaraExampleCommandlet::UGASC_GenerateAoENiagaraExampleCommandlet()
{ IsClient = false; IsServer = false; IsEditor = true; LogToConsole = true; }
int32 UGASC_GenerateAoENiagaraExampleCommandlet::Main(const FString &Params)
{
    if (FParse::Param(*Params, TEXT("Preview"))) return RenderPreview();
    if (FPackageName::DoesPackageExist(ExampleRoot + TEXT("NS_AoE_ActiveSectors")) && !FParse::Param(*Params, TEXT("Regenerate")))
    { UE_LOG(LogTemp, Error, TEXT("Sector example already exists; generation will not overwrite authored assets.")); return 1; }
    auto *PointMaterial = NewExample<UMaterial>(TEXT("M_AoE_SectorPoint"));
    PointMaterial->SetShadingModel(MSM_Unlit);
    PointMaterial->BlendMode = BLEND_Additive;
    PointMaterial->TwoSided = true;
    auto *ParticleColor = NewObject<UMaterialExpressionParticleColor>(PointMaterial);
    PointMaterial->GetExpressionCollection().AddExpression(ParticleColor);
    PointMaterial->GetEditorOnlyData()->EmissiveColor.Connect(0, ParticleColor);
    PointMaterial->GetEditorOnlyData()->Opacity.Connect(4, ParticleColor);
    bool bRecompile = false;
    PointMaterial->SetMaterialUsage(bRecompile, MATUSAGE_NiagaraSprites);
    PointMaterial->PostEditChange();
    auto *Module = CreateSectorModule();
    auto *System = NewExample<UNiagaraSystem>(TEXT("NS_AoE_ActiveSectors"));
    UNiagaraSystemFactoryNew::InitializeSystem(System, true);
    // A persistent source emitter is essential: duplicating a transient emitter produces a
    // transient embedded handle, which disappears when the system asset is reloaded.
    auto *Emitter = NewExample<UNiagaraEmitter>(TEXT("NE_AoE_SectorPoints"));
    UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, true);
    auto *EmitterData = Emitter->GetLatestEmitterData();
    EmitterData->bLocalSpace = true;
    for (auto *Renderer : EmitterData->GetRenderers())
        if (auto *Sprites = Cast<UNiagaraSpriteRendererProperties>(Renderer))
            Sprites->Material = PointMaterial;
    TArray<FNiagaraVariable> RapidParameters;
    EmitterData->EmitterUpdateScriptProps.Script->RapidIterationParameters.GetParameters(RapidParameters);
    for (const auto &Parameter : RapidParameters)
        if (Parameter.GetName().ToString().EndsWith(TEXT(".SpawnRate")))
            EmitterData->EmitterUpdateScriptProps.Script->RapidIterationParameters.SetParameterValue(200.f, Parameter);

    auto *EmitterGraph = CastChecked<UNiagaraScriptSource>(EmitterData->GraphSource)->NodeGraph.Get();
    const auto OriginalNodes = EmitterGraph->Nodes;
    for (const auto &Node : OriginalNodes)
        if (auto *Output = Cast<UNiagaraNodeOutput>(Node.Get()))
            if (Output->GetUsage() == ENiagaraScriptUsage::ParticleSpawnScript || Output->GetUsage() == ENiagaraScriptUsage::ParticleUpdateScript)
                FNiagaraStackGraphUtilities::AddScriptModuleToStack(Module, *Output);
    auto &Parameters = System->GetExposedParameters();
    Parameters.SetParameterValue(100.f, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.InnerRadius")), true);
    Parameters.SetParameterValue(400.f, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.OuterRadius")), true);
    Parameters.SetParameterValue(360.f, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.AngleDegrees")), true);
    Parameters.SetParameterValue(200.f, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Height")), true);
    Parameters.SetParameterValue(8, FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), TEXT("User.SubdivisionCount")), true);
    FNiagaraVariable ActiveArray(FNiagaraTypeDefinition(UNiagaraDataInterfaceArrayInt32::StaticClass()), TEXT("User.ActiveSectors"));
    Parameters.AddParameter(ActiveArray);
    auto *Array = NewObject<UNiagaraDataInterfaceArrayInt32>(System);
    Array->IntData = {0, 2, 4, 6};
    Parameters.SetDataInterface(Array, ActiveArray);
    FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, EmitterData->Version.VersionGuid);
    System->RequestCompile(true);
    System->WaitForCompilationComplete(true, false);
    bool bCompileFailed = false;
    TArray<UNiagaraScript *> CompiledScripts = {System->GetSystemSpawnScript(), System->GetSystemUpdateScript()};
    for (const auto &Handle : System->GetEmitterHandles())
        if (auto *Data = Handle.GetInstance().GetEmitterData()) Data->GetScripts(CompiledScripts);
    for (const auto *Compiled : CompiledScripts)
    {
        UE_LOG(LogTemp, Display, TEXT("Sector script %s status=%d %s"), *Compiled->GetName(), int32(Compiled->GetLastCompileStatus()), *Compiled->GetVMExecutableData().ErrorMsg);
        for (const auto &Event : Compiled->GetVMExecutableData().LastCompileEvents)
            UE_LOG(LogTemp, Display, TEXT("Niagara compile: %s"), *Event.Message);
        bCompileFailed |= Compiled->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error;
    }
    if (bCompileFailed || !System->IsValid()) { UE_LOG(LogTemp, Error, TEXT("Sector Niagara did not compile.")); return 1; }

    auto *Definition = NewExample<UGASC_AoEDefinition>(TEXT("DA_AoE_NiagaraActiveSectors"));
    FAoEShapeFragment Shapes;
    FAoEShapeData Shape;
    Shape.Kind = EAoEShape::Ring; Shape.Radius = 400; Shape.InnerRadius = 100; Shape.Subdivisions = 8; Shape.ActiveSectors = {0, 2, 4, 6};
    Shapes.Shapes.Add(Shape);
    FAoELifetimeFragment Lifetime; Lifetime.Duration = 6;
    FAoETelegraphFragment Telegraph; Telegraph.Duration = 2;
    FAoEMediaEntry Media; Media.Asset = System; Media.NiagaraPlacement = EAoENiagaraPlacement::SelectedShape;
    auto AddBinding = [&](const TCHAR *Name, EAoEParameterType Type, EAoEFragmentBinding Binding) {
        FAoENiagaraParameter Parameter; Parameter.Name = Name; Parameter.Type = Type; Parameter.Source = EAoEParameterSource::FragmentBinding; Parameter.FragmentBinding = Binding; Media.UserParameters.Add(Parameter);
    };
    AddBinding(TEXT("User.InnerRadius"), EAoEParameterType::Float, EAoEFragmentBinding::ShapeInnerRadius);
    AddBinding(TEXT("User.OuterRadius"), EAoEParameterType::Float, EAoEFragmentBinding::ShapeOuterRadius);
    AddBinding(TEXT("User.AngleDegrees"), EAoEParameterType::Float, EAoEFragmentBinding::ShapeAngleDegrees);
    AddBinding(TEXT("User.Height"), EAoEParameterType::Float, EAoEFragmentBinding::ShapeHeight);
    AddBinding(TEXT("User.SubdivisionCount"), EAoEParameterType::Integer, EAoEFragmentBinding::ShapeSubdivisionCount);
    AddBinding(TEXT("User.ActiveSectors"), EAoEParameterType::IntegerArray, EAoEFragmentBinding::ShapeActiveSectors);
    FAoEPresentationPurposeGroup Purpose; Purpose.Purposes = int32(EAoEPresentationPurpose::Telegraph) | int32(EAoEPresentationPurpose::Activation); Purpose.bLingering = true; Purpose.Entries = {Media};
    FAoEPresentationFragment Presentation; Presentation.PurposeGroups = {Purpose};
    Definition->Fragments = {GASC_AoE::Make(TEXT("Shape"), Shapes), GASC_AoE::Make(TEXT("Lifetime"), Lifetime), GASC_AoE::Make(TEXT("Telegraph"), Telegraph), GASC_AoE::Make(TEXT("Presentation"), Presentation)};
    FString Error;
    TArray<FAoEFragmentEntry> Resolved;
    if (!Definition->Resolve(Resolved, Error)) { UE_LOG(LogTemp, Error, TEXT("Example invalid: %s"), *Error); return 1; }
    auto *Repeated = NewExample<UGASC_AoEDefinition>(TEXT("DA_AoE_NiagaraPerSector"));
    Repeated->Parent = Definition;
    Presentation.PurposeGroups[0].Entries[0].NiagaraPlacement = EAoENiagaraPlacement::ActiveSectors;
    Repeated->Fragments = {GASC_AoE::Make(TEXT("Presentation"), Presentation)};
    auto *Randomized = NewExample<UGASC_AoEDefinition>(TEXT("DA_AoE_NiagaraRandomSectors"));
    Randomized->Parent = Definition;
    Shapes.Shapes[0].bRandomizeActiveSectors = true;
    Shapes.Shapes[0].RandomActiveSectorCount = 4;
    Randomized->Fragments = {GASC_AoE::Make(TEXT("Shape"), Shapes)};
    if (!SaveExample(PointMaterial) || !SaveExample(Module) || !SaveExample(Emitter) || !SaveExample(System) || !SaveExample(Definition) || !SaveExample(Repeated) || !SaveExample(Randomized)) return 1;
    UE_LOG(LogTemp, Display, TEXT("Generated Niagara sector example: %s"), *ExampleRoot);
    return 0;
}
