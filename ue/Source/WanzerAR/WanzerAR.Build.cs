using UnrealBuildTool;

public class WanzerAR : ModuleRules
{
	public WanzerAR(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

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
			"Niagara"
		});
	}
}
