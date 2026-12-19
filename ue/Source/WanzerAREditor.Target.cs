using UnrealBuildTool;
using System.Collections.Generic;

public class WanzerAREditorTarget : TargetRules
{
	public WanzerAREditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("WanzerAR");
	}
}
