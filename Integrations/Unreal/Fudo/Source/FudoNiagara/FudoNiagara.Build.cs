using UnrealBuildTool;

// Gives the Fudo world to Niagara. Apart from FudoRuntime, so only the games that use it depend on Niagara.
public class FudoNiagara : ModuleRules
{
	public FudoNiagara(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// For the inline functions of the core's headers, see FudoEngine.Build.cs
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "FudoEngine", "FudoRuntime", "Niagara" });
	}
}
