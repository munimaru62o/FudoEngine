using System.IO;
using UnrealBuildTool;

// The host-independent core libraries (FudoCore / FudoTerrain / FudoWater / FudoWind / FudoWorld) as one module.
// The sync script puts each library's include/ and src/ under this folder (<Library>/include, <Library>/src),
// and UBT compiles every .cpp file under it.
// The dependencies between the libraries are checked by the CMake build of the core, so they are not repeated here.
public class FudoEngine : ModuleRules
{
	static readonly string[] Libraries = { "FudoCore", "FudoTerrain", "FudoWater", "FudoWind", "FudoWorld" };

	// The export macro of each library (FUDO_CORE_API, ...), mapped to this module's macro below
	static readonly string[] ApiMacros = { "FUDO_CORE_API", "FUDO_TERRAIN_API", "FUDO_WATER_API", "FUDO_WIND_API", "FUDO_WORLD_API" };

	public FudoEngine(ReadOnlyTargetRules Target) : base(Target)
	{
		// The core does not include any UE header, so it must not get UE's shared precompiled header either
		PCHUsage = PCHUsageMode.NoPCHs;

		CppStandard = CppStandardVersion.Cpp20;
		bEnableExceptions = false;
		bUseRTTI = false;

		// UE's default is /fp:fast in game builds, which lets the compiler assume that there is no NaN,
		// and the core's checks that reject NaN positions then stop working.
		// Precise is also what the editor and the tests of the core use, so a packaged game calculates the same way.
		// Every module that includes the core's headers needs it too, since their inline functions are compiled there.
		FPSemantics = FPSemanticsMode.Precise;

		// Every .cpp file is compiled on its own, the same as the CMake build of the core,
		// so a missing #include is not hidden by another file of the same unity file
		bUseUnity = false;

		// The simulation runs every frame, so it is optimized even in DebugGame
		OptimizeCode = CodeOptimization.Always;

		PublicDependencyModuleNames.Add("Core");

		foreach (string library in Libraries)
		{
			string includeDirectory = Path.Combine(ModuleDirectory, library, "include");
			if (Directory.Exists(includeDirectory))
			{
				PublicIncludePaths.Add(includeDirectory);
			}

			// The core includes its internal headers by their path from src/.
			// With all libraries in one module, a name that two of them had would find the first one, so the names are unique in the core
			string sourceDirectory = Path.Combine(ModuleDirectory, library, "src");
			if (Directory.Exists(sourceDirectory))
			{
				PrivateIncludePaths.Add(sourceDirectory);
			}
		}

		foreach (string apiMacro in ApiMacros)
		{
			PublicDefinitions.Add(apiMacro + "=FUDOENGINE_API");
		}

		// In a modular build, UBT defines FUDOENGINE_API as DLLEXPORT inside this module,
		// but DLLEXPORT itself comes from UE's platform header, which the core's files never include.
		// It is defined here for this module only, with the same tokens as UE's Windows definition,
		// so the files that do include UE's headers (FudoEngineModule.cpp) see an identical, allowed redefinition.
		// The modules that use this one include UE's headers, so DLLIMPORT is defined for them.
		PrivateDefinitions.Add("DLLEXPORT=__declspec(dllexport)");

		// Public, so every module that uses the core sees the same value
		// (the core's inline functions and templates differ with it, and mixing the two breaks the one definition rule).
		// Asserts stay in Development, like UE's check(), and are removed in Test and Shipping.
		bool assertsEnabled =
			Target.Configuration != UnrealTargetConfiguration.Test && Target.Configuration != UnrealTargetConfiguration.Shipping;
		PublicDefinitions.Add("FUDO_ENABLE_ASSERTS=" + (assertsEnabled ? "1" : "0"));
	}
}
