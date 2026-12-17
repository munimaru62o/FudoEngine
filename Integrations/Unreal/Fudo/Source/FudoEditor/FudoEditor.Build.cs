using UnrealBuildTool;

// Editor tools of Fudo: the Bake button of AFudoBakedTerrain. Only loaded in the editor (Fudo.uplugin).
public class FudoEditor : ModuleRules
{
	public FudoEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[] { "Core", "CoreUObject", "Engine", "AssetRegistry", "PropertyEditor", "Slate", "SlateCore", "UnrealEd", "FudoRuntime" });
	}
}
