using UnrealBuildTool;

public class HORHORGAME : ModuleRules
{
	public HORHORGAME(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AudioExtensions",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"NavigationSystem",
			"GameplayTasks",
			"Slate",
			"SlateCore",
			"Sockets",
			"Voice"
		});
	}
}
