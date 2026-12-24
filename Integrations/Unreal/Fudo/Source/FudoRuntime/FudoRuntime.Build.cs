using UnrealBuildTool;

// The adapter between UE and the core: owns the world, converts coordinates and units, shows and edits it.
public class FudoRuntime : ModuleRules
{
	public FudoRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// For the inline functions of the core's headers, see FudoEngine.Build.cs
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(
			new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "FudoEngine" });

		// Only to read the collision of a level (FudoCollisionCapture.cpp)
		PrivateDependencyModuleNames.AddRange(
			new string[] { "Chaos", "Landscape", "PhysicsCore" });

		// Only to make the mesh that the water under bridges is drawn with (FudoLowerWaterSurfaceComponent.cpp)
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription" });

		// Only for the textures of the water and the wind (FudoWater.cpp, FudoWind.cpp): their largest sizes, and writing a volume texture
		PrivateDependencyModuleNames.AddRange(new string[] { "RHI", "RenderCore" });
	}
}
