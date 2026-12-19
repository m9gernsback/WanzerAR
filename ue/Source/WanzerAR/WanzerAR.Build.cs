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
			"RHI"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
		});
	}
}
