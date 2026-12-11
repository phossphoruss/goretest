using UnrealBuildTool;

public class Bloodbath : ModuleRules
{
	public Bloodbath(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"HeadMountedDisplay", "NetCore", "PhysicsCore", "ProceduralMeshComponent"
		});
	}
}
