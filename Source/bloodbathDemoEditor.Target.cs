using UnrealBuildTool;

public class bloodbathDemoEditorTarget : TargetRules
{
	public bloodbathDemoEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Bloodbath");
	}
}
