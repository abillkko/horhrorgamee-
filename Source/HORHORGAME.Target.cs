using UnrealBuildTool;

public class HORHORGAMETarget : TargetRules
{
	public HORHORGAMETarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("HORHORGAME");
	}
}
