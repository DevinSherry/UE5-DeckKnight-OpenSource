using UnrealBuildTool;

public class GASCourse : ModuleRules
{
	public GASCourse(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		SetupGameplayDebuggerSupport(Target);
		SetupIrisSupport(Target);
		
		PublicIncludePaths.Add("GASCourse/Public");
		PrivateIncludePaths.Add("GASCourse/Private");

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"MontageRetiming",
			"InputCore",
			"PhysicsCore",
			"EnhancedInput",
			"GameplayAbilities",
			"GameplayTasks",
			"GameplayTags",
			"UMG",
			"Niagara",
			"NavigationSystem",
			"TargetingSystem",
			"ModelViewViewModel",
			"NiagaraUIRenderer",
			"MassCommon",
			"MassMovement",
			"MassEntity",
			"MassSpawner",
			"MassRepresentation",
			"GameplayMessageRuntime", 
			"StateTreeModule",
			"DirectiveUtilitiesRuntime"	,
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"AssetRegistry",
            "DataRegistry",
            "RenderCore",
            "RHI",
			"AIModule",
			"NetCore",
			"MotionWarping",
			"StateTreeModule",
			"GameplayStateTreeModule", 
			"Slate",
			"SlateCore",
			"PropertyBindingUtils",
		});

		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.AddRange(new[] { "Ole32.lib", "Shell32.lib", "Uuid.lib" });
			PublicDependencyModuleNames.Add("ImGui");
			PrivateDependencyModuleNames.AddRange(new[] { "TraceServices", "TraceAnalysis" });
			if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Type != TargetType.Editor)
			{
				RuntimeDependencies.Add(System.IO.Path.Combine(EngineDirectory, "Binaries/Win64/UnrealTraceServer.exe"), StagedFileType.NonUFS);
			}
		}

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.AddRange(new[]
			{
				"UnrealEd",
				"RenderCore",
				"StructUtilsEditor",
				"BlueprintGraph",
				"AssetTools",
                "ContentBrowser",
				"Kismet",
				"StateTreeEditorModule" 
			});
		}
	}
}
