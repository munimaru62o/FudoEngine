using UnrealBuildTool;

// Debug views of the Fudo world. Left out of shipping builds (Fudo.uplugin), so nothing that ships may depend on it.
public class FudoDebug : ModuleRules
{
	public FudoDebug(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// For the inline functions of the core's headers, see FudoEngine.Build.cs
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "FudoEngine", "FudoRuntime" });
	}
}
