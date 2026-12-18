using UnrealBuildTool;

// Maps the shader folder of the plugin (Shaders) to /Plugin/Fudo, so materials can include its files (e.g. FudoWater.ush).
// Loaded at PostConfigInit (Fudo.uplugin): a mapping has to be added before the first shader is compiled.
public class FudoShaders : ModuleRules
{
	public FudoShaders(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "Projects", "RenderCore" });
	}
}
