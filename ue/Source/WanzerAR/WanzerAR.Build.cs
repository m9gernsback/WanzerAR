using System.IO;
using UnrealBuildTool;

public class WanzerAR : ModuleRules
{
	public WanzerAR(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// UE 5.9 Experimental GaussianSplat plugin currently houses its runtime/Niagara headers under Internal/
		PrivateIncludePaths.AddRange(new string[]
		{
			Path.Combine(EngineDirectory, "Plugins/GaussianSplat/Source/GaussianSplat/Internal"),
			Path.Combine(EngineDirectory, "Plugins/GaussianSplat/Source/GaussianSplatNiagara/Internal")
		});

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"Json",
			"JsonUtilities",
			"WebSockets",
			"NavigationSystem",
			"AIModule",
			"MediaAssets",
			"GeometryCore",
			"GeometryFramework",
			"NNE",
			"RenderCore",
			"RHI",
			"ImageWrapper",
			"Slate",
			"SlateCore",
			"UMG"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Niagara",
			"NiagaraCore",
			"GaussianSplat",
			"GaussianSplatNiagara"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"UnrealEd",
				"NiagaraEditor",
				"AssetTools"
			});
		}
	}
}
