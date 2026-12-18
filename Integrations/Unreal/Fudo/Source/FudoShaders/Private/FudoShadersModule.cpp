// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

/**
 * @class FFudoShadersModule
 * @brief The FudoShaders module: lets materials include the shader files of the plugin as /Plugin/Fudo/<file>.
 *
 * Its own module, since the mapping has to be added before the first shader is compiled (PostConfigInit),
 * which is too early for the modules with UObject classes.
 */
class FFudoShadersModule : public IModuleInterface
{
  public:
    virtual void StartupModule() override
    {
        const FString shaderDirectory = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("Fudo"))->GetBaseDir(), TEXT("Shaders"));
        // Does nothing where shaders are not compiled (e.g. a packaged game, which has them cooked)
        AddShaderSourceDirectoryMapping(TEXT("/Plugin/Fudo"), shaderDirectory);
    }
};

IMPLEMENT_MODULE(FFudoShadersModule, FudoShaders);
