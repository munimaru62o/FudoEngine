// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Bake/FudoBakedTerrain.h"
#include "FudoBakedTerrainDetails.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"

/**
 * @class FFudoEditorModule
 * @brief The FudoEditor module: adds the editor tools of Fudo to the details panel while it is loaded.
 */
class FFudoEditorModule : public IModuleInterface
{
  public:
    virtual void StartupModule() override
    {
        FPropertyEditorModule& propertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
        RegisterDetails<AFudoBakedTerrain, FFudoBakedTerrainDetails>(propertyEditor);
    }

    virtual void ShutdownModule() override
    {
        // The property editor may already be unloaded when the editor shuts down
        if (FPropertyEditorModule* propertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor"));
            propertyEditor != nullptr)
        {
            for (const FName className : CustomizedClassNames)
            {
                propertyEditor->UnregisterCustomClassLayout(className);
            }
        }
        CustomizedClassNames.Reset();
    }

  private:
    /**
     * Makes the details panel of TClass with TDetails, and keeps the name of the class for ShutdownModule.
     *
     * @tparam TDetails An IDetailCustomization with a static MakeInstance().
     */
    template <class TClass, class TDetails>
    void RegisterDetails(FPropertyEditorModule& propertyEditor)
    {
        const FName className = TClass::StaticClass()->GetFName();
        propertyEditor.RegisterCustomClassLayout(className, FOnGetDetailCustomizationInstance::CreateStatic(&TDetails::MakeInstance));
        CustomizedClassNames.Add(className);
    }

  private:
    /**
     * The classes whose details panel this module makes, to undo it in ShutdownModule.
     * Names are kept instead of the classes, which may already be destroyed when the module shuts down.
     */
    TArray<FName> CustomizedClassNames;
};

IMPLEMENT_MODULE(FFudoEditorModule, FudoEditor);
