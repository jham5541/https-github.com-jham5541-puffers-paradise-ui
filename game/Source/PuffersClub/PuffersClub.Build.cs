using UnrealBuildTool;

public class PuffersClub : ModuleRules
{
	public PuffersClub(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"ChaosVehicles",
			"AIModule",
			"NavigationSystem",
			"NetCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"Json",
			"JsonUtilities",
			"UMG",
			"HTTP",
			"RHI",
			"RenderCore",
			"ImageCore",
			"ZoneGraph",
			"Landscape",
			// NPC daily lives (State Tree tasks) and rig-rail cutscene shots.
			"StateTreeModule",
			"CinematicCamera"
		});
	}
}
