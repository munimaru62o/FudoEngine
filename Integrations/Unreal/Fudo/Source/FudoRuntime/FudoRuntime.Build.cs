using UnrealBuildTool;

// The adapter between UE and the core: owns the world, converts coordinates and units, shows and edits it.
public class FudoRuntime : ModuleRules
{
	public FudoRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "FudoEngine" });
	}
}
