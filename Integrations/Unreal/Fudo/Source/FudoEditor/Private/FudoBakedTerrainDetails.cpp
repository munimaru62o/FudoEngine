// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoBakedTerrainDetails.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Bake/FudoBakedTerrain.h"
#include "Bake/FudoTerrainData.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "FudoBakedTerrainDetails"

namespace
{
/** Added to the name of the level for the name of its asset, like the _BuiltData of the lighting. */
const TCHAR* const AssetSuffix = TEXT("_FudoTerrain");

/** How long the notification after a bake stays (seconds). */
constexpr float NotificationSeconds = 5.0f;

void ShowBakeError(const FText& message)
{
    FMessageDialog::Open(EAppMsgType::Ok, message, LOCTEXT("BakeErrorTitle", "Fudo Bake"));
}

/**
 * Bakes the terrain of the actor's level into its asset, or into a new asset next to the level if it has none.
 * Shows why if it fails.
 */
void Bake(AFudoBakedTerrain& actor)
{
    UWorld* level = actor.GetWorld();
    if (level == nullptr || level->IsGameWorld())
    {
        ShowBakeError(LOCTEXT("BakeInGame", "Bake the terrain in the editor's level, not while playing."));
        return;
    }

    // --- Asset ---
    UFudoTerrainData* data = actor.GetData();
    FString packageName;
    FString assetName;
    if (data == nullptr)
    {
        const FString levelPackageName = actor.GetLevel()->GetPackage()->GetName();
        if (FPackageName::IsTempPackage(levelPackageName))
        {
            ShowBakeError(LOCTEXT("SaveLevelFirst", "Save the level first, so the terrain can be stored next to it."));
            return;
        }
        packageName = levelPackageName + AssetSuffix;
        assetName = FPackageName::GetShortName(packageName);
        // An asset made before (e.g. for an actor that was deleted) is reused.
        // Looked for in memory first, and loaded only if its file exists:
        // LoadObject creates an empty package in memory for a path that has no file.
        const FString objectPath = packageName + TEXT(".") + assetName;
        UObject* existing = StaticFindObject(UObject::StaticClass(), nullptr, *objectPath);
        if (existing == nullptr && FPackageName::DoesPackageExist(packageName))
        {
            existing = LoadObject<UObject>(nullptr, *objectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        data = Cast<UFudoTerrainData>(existing);
        const bool isPathTaken = data == nullptr && (existing != nullptr || FPackageName::DoesPackageExist(packageName));
        if (isPathTaken)
        {
            ShowBakeError(FText::Format(
                LOCTEXT("PathTaken", "{0} is already used by something else. Set the Data of the actor instead."), FText::FromString(packageName)));
            return;
        }
    }
    // A new asset is baked before it is created, so a failed bake leaves no empty asset behind
    const bool isNewAsset = data == nullptr;
    if (isNewAsset)
    {
        data = NewObject<UFudoTerrainData>(GetTransientPackage());
    }

    // --- Bake ---
    if (!data->Bake(*level))
    {
        ShowBakeError(LOCTEXT("BakeFailed", "Could not bake the terrain. See LogFudo in the Output Log."));
        return;
    }
    if (isNewAsset)
    {
        UPackage* package = CreatePackage(*packageName);
        data->Rename(*assetName, package, REN_DontCreateRedirectors | REN_NonTransactional);
        data->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
        FAssetRegistryModule::AssetCreated(data);
    }
    // Not Modify: the undo buffer would get a copy of all the bytes
    data->MarkPackageDirty();
    if (actor.GetData() != data)
    {
        const FScopedTransaction transaction(LOCTEXT("SetData", "Set Fudo Baked Terrain"));
        actor.Modify();
        actor.SetData(data);
    }

    FNotificationInfo info(FText::Format(LOCTEXT("Baked", "Baked the terrain into {0} ({1} KB). Save the level and the asset."),
        FText::FromString(data->GetName()),
        FText::AsNumber(data->GetBytes().Num() / 1024)));
    info.ExpireDuration = NotificationSeconds;
    FSlateNotificationManager::Get().AddNotification(info);
}
} // namespace

TSharedRef<IDetailCustomization> FFudoBakedTerrainDetails::MakeInstance()
{
    return MakeShared<FFudoBakedTerrainDetails>();
}

void FFudoBakedTerrainDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
    TArray<TWeakObjectPtr<UObject>> objects;
    DetailBuilder.GetObjectsBeingCustomized(objects);
    // Each level has one, so baking several at once is not needed
    if (objects.Num() != 1)
    {
        return;
    }
    const TWeakObjectPtr<AFudoBakedTerrain> actor = Cast<AFudoBakedTerrain>(objects[0].Get());

    const auto bake = [actor]() {
        if (AFudoBakedTerrain* bakedTerrain = actor.Get(); bakedTerrain != nullptr)
        {
            Bake(*bakedTerrain);
        }
        return FReply::Handled();
    };
    const TSharedRef<SButton> button =
        SNew(SButton)
            .Text(LOCTEXT("BakeButton", "Bake"))
            .ToolTipText(LOCTEXT("BakeTooltip", "Captures the collision in the capture areas of the level into the terrain asset"))
            .OnClicked_Lambda(bake);
    DetailBuilder.EditCategory(TEXT("Fudo")).AddCustomRow(LOCTEXT("BakeRow", "Bake")).WholeRowContent()[button];
}

#undef LOCTEXT_NAMESPACE
