using UnrealBuildTool;

public class HORHORGAMEEditorTarget : TargetRules
{
	public HORHORGAMEEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("HORHORGAME");
	}
}
