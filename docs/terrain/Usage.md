# Using the terrain

English | [日本語](Usage.ja.md)

This page shows how to use the terrain of Fudo in Unreal Engine: the materials, how a level becomes terrain, baking it in the editor, and editing it at runtime.
The terrain is what the water flows on and what blocks the wind. See [Using the water](../water/Usage.md) and [Using the wind](../wind/Usage.md) for those.
How the terrain is kept and turned into cells is explained in [How the terrain works](HowItWorks.md).

- [What you get](#what-you-get)
- [Quick start](#quick-start)
- [Settings](#settings)
- [Materials](#materials)
- [Capturing the level](#capturing-the-level)
- [Baking in the editor](#baking-in-the-editor)
- [Reading and changing the terrain](#reading-and-changing-the-terrain)
- [Sample maps](#sample-maps)
- [Limits and troubleshooting](#limits-and-troubleshooting)

## What you get

- A 3D grid of cells, each with a material and how high it is filled from its bottom, so slopes are not steps of whole cells.
- The terrain made from the level itself: the collision of landscapes and static meshes in a box becomes cells.
- A bake in the editor, so the game does not capture the level when play begins.
- Edits at runtime from C++ and Blueprint: digging, placing, filling boxes, and picking the cell the player looks at.

The terrain is data for the simulation, not something to look at: the level keeps its own meshes, and Fudo does not draw the terrain for the game.
To see the cells, turn on the debug view (console: `Fudo.Debug.ShowTerrain 1`. See [Debug views](../debug/Usage.md)).

![A pool on a plateau and a river bed below it, drawn as terrain cells](images/sandbox-slope.jpg)

*The pool and the river of `L_FudoSandbox`, all Fudo terrain drawn by the debug view.
The river bed slopes down in small steps, since the top cell of each column is filled a little less than the one before it. The yellow square is the cell the player would edit.*

## Quick start

```mermaid
flowchart LR
    subgraph Level
        Meshes["Landscapes and static meshes<br/>with collision"]
        Capture["AFudoCaptureArea<br/>which part becomes terrain,<br/>and its material"]
        Baked["AFudoBakedTerrain<br/>(optional) the bake"]
    end
    Table["Materials DataTable<br/>(Project Settings)"]
    Subsystem["UFudoWorldSubsystem<br/>(created with the game world)"]
    Meshes --> Capture
    Capture --> Subsystem
    Baked --> Subsystem
    Table --> Subsystem
    Subsystem --> Terrain["UFudoTerrain"]
```

| Step | What to do |
|---|---|
| 1. Materials | Make a DataTable of `FFudoMaterialRow` with at least the empty material (Id 0) and one solid material (one that holds water and blocks the wind, with `bIsSolid` on), and set it as `MaterialsTable` in Project Settings > Plugins > Fudo (see [Materials](#materials)). |
| 2. Settings | Set the terrain settings in the same place (see [Settings](#settings)). |
| 3. Capture | Place one or more `AFudoCaptureArea`s over the landscapes and meshes that should become terrain, and give each a material (see [Capturing the level](#capturing-the-level)). |
| 4. Look at it | Play, and turn on the debug view (console: `Fudo.Debug.ShowTerrain 1`). |
| 5. Bake (optional) | Add an `AFudoBakedTerrain` and press Bake in its details, so the level is not captured when play begins (see [Baking in the editor](#baking-in-the-editor)). |

A level always has a terrain once the settings are valid, even without a capture area: it starts empty, and can be filled at runtime.

## Settings

The settings are in Project Settings > Plugins > Fudo. The values of the sample project can be used as a base.

| Setting | Sample | Meaning |
|---|---|---|
| `MaterialsTable` | `DT_FudoMaterials` | The materials (see [Materials](#materials)). |
| `TerrainCellSize` | 0.5 m | The edge of one cell. A power of two. The water and the wind use cells as large or larger. |
| `TerrainChunkShift` | 4 | The number of cells along each axis of a chunk, as a power of two. A chunk has 2^shift cells along each axis (4 → 16 × 16 × 16). Chunks are created only where something is placed. |
| `TerrainMaxTrackedChunks` | 1024 | How many changed chunks are at least remembered for readers such as the debug view. A reader that misses more than this may have to rebuild everything. |

The world is not created (and the error is logged) if the settings or the materials table are invalid.

## Materials

The materials are rows of `FFudoMaterialRow` in a DataTable:

| Column | Meaning |
|---|---|
| Row name | The name of the material. |
| `Id` | The persistent ID that the cells store. Give IDs from 1 up without gaps, and do not change one once terrain is baked or saved with it. |
| `bIsSolid` | Whether the material blocks things: the water flows on solid materials, and the wind stops at them. |
| `Color` | The color of its cells in the debug view. |

- The row with Id 0 is the empty material (for example air), which every cell has until something is placed in it. Digging sets it.
- `UFudoWorldSubsystem::FindMaterialRow` gives the row of an Id, for example to read its color in your own code.

## Capturing the level

When play begins, each `AFudoCaptureArea` turns the collision inside its box into cells of its material:

| What | How it is captured |
|---|---|
| Landscapes | Filled from their surface down to the bottom of the box. Their holes are left open. |
| Static meshes (also instanced ones and foliage) | Their simple collision (boxes, convex shapes, spheres, capsules). Shapes at least one cell thick keep their size to about half a cell on each side. Thinner ones fill every column that they touch, so upright thin walls have no holes, but can become up to one cell thicker on each side. |

- Only things that are not movable and whose collision blocks WorldDynamic are captured.
- The highest cell of each column is filled only as high as the surface at the center of the column, so slopes are not steps of whole cells.
- The terrain is a copy of the level at that time: digging the terrain does not change the level, and moving a mesh later does not change the terrain.
- If areas with different materials overlap, either material can end up in the cells they share.
- In a level with World Partition, only what is loaded when play begins is captured.

## Baking in the editor

Capturing a large level takes time when play begins. To do it once in the editor instead:

1. Place an `AFudoBakedTerrain` in the level with the capture areas.
2. Press **Bake** in its details. The terrain is stored in an asset next to the level (`<level>_FudoTerrain`).
3. Save the level and the asset.

The game then reads the bake instead of capturing. It captures the level as before (and logs a warning) if the capture areas were moved, added, removed or given another material since the bake,
or if the terrain settings or the materials table changed so that the bake cannot be read.
Changes to what is inside the areas (for example moving a mesh) are not noticed, so bake again after them.

## Reading and changing the terrain

Get the terrain from the subsystem. It is null if there is no Fudo world.

```cpp
UFudoTerrain* terrain = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetTerrain();
FIntVector hitCell;
FIntVector cellBefore;
if (terrain != nullptr && terrain->Trace(start, end, hitCell, cellBefore))
{
    terrain->EnqueueSetMaterial(hitCell, UFudoTerrain::EmptyMaterialId);   // Dig the cell, at the next step
}
```

| Function of `UFudoTerrain` | Use |
|---|---|
| `EnqueueSetMaterial(Cell, MaterialId, Fill)` | Sets the material of a cell at the next step. The empty material digs it. |
| `EnqueueFillBox(Min, Max, MaterialId, Fill)` | Sets the material of every cell in a box (both ends included) at the next step. |
| `GetMaterialId(Cell)` | The material of a cell. |
| `FindGround(Location, OutHeight, OutMaterialId)` | The height (cm) and the material of the ground at a location, seen from above: the top of the highest solid cell there. False if there is none. |
| `Trace(Start, End, OutHitCell, OutCellBefore)` | The first filled cell on a segment (cm), for example the cell the player looks at, and the cell before it (where to place something on its surface). |
| `GetSpace()` | The space of the cells, for the conversions of `UFudoGridLibrary`. |

All of them are also Blueprint nodes (category Fudo | Terrain).

- `Fill` is how high the material reaches from the bottom of each cell, as a share of its height from 0 to 1 (1 by default).
  A gentle slope is made by filling the top cell of each column a little higher than the one before it.
- The edits are queued and applied together at the next step, so the water and the wind see the new terrain in the same step.
- `UFudoGridLibrary` converts between locations (cm) and cells: `LocationToCell`, `CellToLocation` (the center of a cell), and `BoxToCells` (the cells whose centers are inside a box, for `EnqueueFillBox`).
- `FindGround` gives one flat height for each column of cells. It does not blend neighboring columns, and does not see the floor of a tunnel or what is under a bridge.

To read the ground of many columns from C++, for example to make a mesh of the surface, ask the terrain of the core for each column instead.
It takes about 0.1 ms for 5,000 columns, more where many empty cells are over the ground:

```cpp
const fudo::world::World* world = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetFudoWorld();
if (world != nullptr)
{
    const fudo::terrain::Terrain& terrain = *world->GetTerrain();
    fudo::core::ForEachColumnInBox(columns, [&](const fudo::core::ColumnCoord& column) {   // A fudo::core::ColumnBox of cells
        if (const auto ground = terrain.FindGround(column, world->GetMaterials()))
        {
            // ground->Height (m) and ground->Material
        }
    });
}
```

## Sample maps

In the [FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) project:

| Map | What it shows |
|---|---|
| `L_FudoSandbox` | A level whose ground is all Fudo terrain, drawn by the debug view, so every cell that is dug or placed can be seen. A sloped river, a pool and obstacles in the wind show how the edits change the water and the wind. |
| `L_FudoCapture` | An ordinary level captured into the terrain, with the capture baked in the editor. |

In play, the left mouse button digs or places stone on the cells outlined in view, and the right one switches between the two. The keys 1, 2 and 3 edit 1, 3 or 5 cells along each axis at once.

## Limits and troubleshooting

| Symptom | Cause | What to do |
|---|---|---|
| A mesh is not in the terrain | It is movable, its collision does not block WorldDynamic, it has no simple collision, or it is outside every capture area | Check these, and the log: meshes without simple collision are skipped with a warning. |
| A tilted landscape is not in the terrain | Landscapes rotated around X or Y are not captured | Keep landscapes level, or use meshes. |
| Digging a captured mesh changes nothing in the level | The terrain is a copy of the level, and Fudo does not change the level's meshes or collision | Look at the debug view to see the terrain. To dig what the player sees, the game has to change its own meshes too. |
| Physics bodies fall through terrain that was placed at runtime | The terrain is not a physics collider | Give the level real collision where bodies need it. |
| Changed meshes are not reflected | The terrain was baked, or captured when play began | Bake again, or edit the terrain at runtime. |
| The bake is not used | The capture areas, the terrain settings or the materials table changed since the bake | Bake again. The log says which. |
| An edit returns false | The material is not in the table, `Fill` is outside 0 to 1, or the box of `EnqueueFillBox` is empty or has more than 2^24 cells | The log says why. |
