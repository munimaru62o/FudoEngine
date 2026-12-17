// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Areas/FudoArea.h"
#include "CoreMinimal.h"

#include "FudoCaptureArea.generated.h"

/**
 * @class AFudoCaptureArea
 * @brief Where the collision of the level is turned into Fudo terrain when the game world begins play, so e.g. water flows along it.
 *
 * Place one or more in a level, then move and scale the box in the viewport. Only what is in the box is captured:
 * - Landscapes, filled from their surface down to the bottom of the box. Their holes are left open.
 * - Static meshes (also instanced ones and foliage) with simple collision: boxes, convex shapes, spheres and capsules.
 *   Every cell that a shape reaches into is filled, so thin walls have no holes.
 *
 * They are captured only if they are not movable and their collision blocks WorldDynamic.
 * Collision shapes that are turned off in their mesh are left out.
 * These are skipped with a warning in the log:
 * - Landscapes that are tilted (rotated around X or Y)
 * - Static meshes without simple collision, or set to use their complex collision as simple
 *
 * The highest cell of each column is filled only as high as the surface is at the center of the column
 * (see fudo::terrain::TerrainCell), so slopes do not become steps of whole cells. The lowest cell of a shape is filled completely.
 *
 * To capture the level in the editor instead of when the game begins play, bake it with an AFudoBakedTerrain.
 *
 * The terrain is a copy of the level at that time: digging it does not change the level, and moving a mesh later does not change the terrain.
 * If areas with different materials overlap, either material can end up in the cells they share.
 *
 * @note In a level with World Partition, only what is loaded when the game world begins play is captured.
 */
UCLASS()
class FUDORUNTIME_API AFudoCaptureArea : public AFudoArea
{
    GENERATED_BODY()

  public:
    AFudoCaptureArea();

  public:
    /** The material that everything in the area becomes: an ID in the materials table. */
    int32 GetMaterialId() const { return MaterialId; }

  private:
    /** The material that everything in the area becomes: an ID in the materials table. Water only flows along a solid one. */
    UPROPERTY(EditAnywhere, Category = "Fudo", meta = (ClampMin = "1", ClampMax = "65535"))
    int32 MaterialId = 1;
};
