using UnrealBuildTool;
using System.Collections.Generic;

public class WanzerARTarget : TargetRules
{
	public WanzerARTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("WanzerAR");
	}
}
