# How the terrain works

English | [日本語](HowItWorks.ja.md)

This page explains how Fudo keeps the terrain: what a cell holds, how edits are applied, how the water and the wind ask about it,
how a level is turned into cells, and how the cells are stored in a bake.
To use the terrain in Unreal Engine, see [Using the terrain](Usage.md). For the cells and chunks themselves, see [How the grid works](../grid/HowItWorks.md).

The details of each function are in the comments of the headers. This page gives the ideas and how the parts fit together.

- [Overview](#overview)
- [What a cell holds](#what-a-cell-holds)
- [Chunks](#chunks)
- [Materials](#materials)
- [Edits](#edits)
- [Questions to the terrain](#questions-to-the-terrain)
- [From a level to cells](#from-a-level-to-cells)
- [The terrain as bytes](#the-terrain-as-bytes)
- [In the code](#in-the-code)

## Overview

The terrain is data: which material is where. It does not move by itself, and Fudo does not draw it for the game.
It changes only through edits, and other parts read it.

```mermaid
flowchart TB
    subgraph UE["Unreal Engine plugin"]
        Capture["Capture<br/>collision of the level to cells"]
        Bake["AFudoBakedTerrain<br/>the terrain as bytes"]
        TerrainObject["UFudoTerrain<br/>edits and reads for the game"]
        Debug["Debug view"]
    end
    subgraph Core["Fudo core (meters, no Unreal types)"]
        World["World (FudoWorld)<br/>checks the edits, orders the step"]
        Terrain["Terrain (FudoTerrain)<br/>cells of materials"]
        Rules["Coupling rules (FudoWorld)<br/>for the water and the wind"]
    end
    Capture -- edits --> World
    TerrainObject -- edits --> World
    Bake -- "when the world is created" --> World
    World --> Terrain
    Rules -- ask --> Terrain
    TerrainObject -- reads --> Terrain
    Debug -- reads --> Terrain
```

- The terrain knows neither the water nor the wind. The coupling rules ask it, and pass the answers on (see [Coupling rules](../HowItWorks.md#coupling-rules)).
- The terrain is a copy of the level, not the level itself. Digging it does not change the meshes, and moving a mesh does not change the terrain.

## What a cell holds

A cell (`TerrainCell`) holds two values:

| Value | Type | Meaning |
|---|---|---|
| `Material` | `uint16_t` | The ID of the material. 0 is the empty material |
| `Fill` | `uint8_t` | How high the material reaches from the bottom of the cell: 0 is nothing, 255 is up to the top |

With only a material, the ground could only rise in steps of whole cells, and water would run down a gentle slope as down a staircase.
The fill makes the steps 255 times smaller: about 2 mm with cells of 0.5 m.

- **The fill always starts at the bottom.** So the ground can be at any height in a cell, but the underside of a bridge or a ceiling is always at the boundary of a cell.
- **A cell has a flat top**, not a slope. A slope is a row of cells, each filled a little more than the one before it.
- **A cell is empty in both values or in neither.** A cell with the empty material has a fill of 0, and a cell with another material has a fill of 1 or more.
  The edits keep this true, so a reader can check either value: setting a fill of 0 also makes the material empty.

## Chunks

A chunk is created when something is first placed in it. A cell without a chunk reads as empty.

- The terrain needs no area and has no height limit. Empty space takes no memory, for example the sky, or the inside of a cave that spans whole chunks.
- Digging where there is no chunk changes nothing, and creates nothing.
- A chunk is kept once it was created, even after everything in it was dug away.
- Ground that is filled takes memory all the way down. A cell takes 4 bytes, so a chunk of 16 × 16 × 16 cells takes 16 KB, whether it is all stone or has one stone.

For each column of chunks seen from above, the terrain also keeps the heights at which chunks exist, from the highest to the lowest.
Without a height limit, this is how it knows where to start looking for the ground.

## Materials

The cells store only the ID of a material. What the material is like is in a `MaterialRegistry`, which the world fills from the materials table when it is created.

- The terrain does not own the registry. A question that depends on it, such as which cells are solid, takes it as an argument.
- The IDs are stored in bakes, so an ID keeps its meaning only as long as the table does not give it to another material.
- **Filled and solid are two things.** A cell with any material but the empty one is filled, and picking a cell stops at it.
  Only a cell with a **solid** material holds water up and blocks the wind.

## Edits

There are two kinds of edits: one cell (`SetMaterialCommand`), and every cell in a box (`FillBoxCommand`).
Both set a material and a fill, so digging and placing are the same operation: digging sets the empty material.

```mermaid
flowchart LR
    Game["The game<br/>digs or places"] --> Check["The world checks<br/>the edit"] --> Queue["Queue"]
    Queue -- "at the start<br/>of the next step" --> Apply["Applied in the order<br/>they were queued"]
    Apply --> Record["The changed chunks<br/>are recorded"]
```

- **Checked before it is queued.** An edit with a material that is not registered, or with an empty box, returns an error at once instead of failing later.
- **Applied together.** The terrain never changes in the middle of a step, so the water and the wind of one step see the same terrain.
- **A box is one edit.** It is written into the arrays of the chunks directly, which is much faster than one edit for each cell.
- **Only real changes are recorded.** Setting a cell to what it already has records nothing.
  A chunk is recorded once for each step, however many of its cells changed.

The readers then look only at the chunks that changed: see [Following changes](../grid/HowItWorks.md#following-changes).

## Questions to the terrain

Others do not go through the cells to find what they need. The terrain knows how its cells are filled, so it gives the answer:

| Question | Function | Asked by |
|---|---|---|
| Where are the open spaces between the solid cells of this column? | `ForEachGap` | The water, for its ground and the spaces under it |
| How high is the ground in this column, and what is it made of? | `FindGround` | The game, e.g. to place something on it or to make a mesh of the surface |
| How much of this box is solid? | `GetSolidShare` | The wind, for its cells |
| How much of this box is blocked, seen through along an axis? | `GetBlockedShare` | The wind, for the faces of its cells |
| Which filled cell does this line hit first? | `Trace` | The game, to pick a cell |

**The ground** is the top of the filled part of the highest solid cell:

```
height = (Z of the cell + Fill / 255) × CellSize
```

For example, with cells of 0.5 m, a highest solid cell at Z = 3 with a fill of 102 has its top at (3 + 0.4) × 0.5 = 1.7 m.
Only the highest one counts, so a tunnel below it makes no difference, and the deck of a bridge is the ground of the column.

**The open spaces** of a column are given from the highest to the lowest, each with its floor and its ceiling. The highest one stands on the ground and is open to the sky.
The space under the lowest solid cell is not one of them, since it has no floor.
How the water uses them is in [Water under the ground](../water/HowItWorks.md#water-under-the-ground).

**The two shares** differ in what they are for. A thin wall fills little of a box, but blocks every line through it.
Seen from the side, a partly filled cell blocks only as high as it is filled. Seen from above or below, it blocks completely, because its bottom is covered.
How the wind uses them is in [Obstacles from the terrain](../wind/HowItWorks.md#obstacles-from-the-terrain).

**Picking** goes through the cells along the line, and stops at the first one that is filled. It also gives the cell before it, which shares a face with it:
that is where a new cell is placed on the surface. A partly filled cell is hit as a whole, also where the line passes above its filled part.

## From a level to cells

The plugin reads the collision of the level, and the core turns it into cells.
Each landscape and each shape of a mesh becomes **columns of cells with a height at the top**. In each column, only the cells that it reaches into are filled:
the highest of them up to that height, and the others completely. Cells below a shape are left as they are.

<img src="images/capture.svg" alt="A side view of a landscape, a thin wall and a slab, and the cells they fill" width="640">

- **Landscapes** (left) give their height at the center of each column, and are filled from there down to the bottom of the capture area.
- **Static meshes** (the wall and the slab) are turned into cells shape by shape, from their simple collision.
  A shape at least one cell thick takes the columns whose centers are in it, so it keeps its size to about half a cell on each side.
  A thinner one takes every column that it touches. So a thin wall has no holes, but can become up to one cell thicker on each side.
  The thickness is measured horizontally: the slab counts as thick, and a thin wall that leans as thin.
- **Openings** can remain in a thin wall that leans, and where a thick shape gets thinner than a cell, such as at the tip of a wedge.
- **Undersides** are at the boundary of a cell, since the fill starts at the bottom: the cells of the slab in the picture are filled from their bottom, a little below the slab.
  The empty cells under it stay empty.

**Where shapes overlap**, a cell keeps the highest fill that any of them gives it, so the order of the meshes in the level does not matter.
The capture collects the partly filled cells first, edits them, and then edits the full ones, which overwrite them.
This holds within one capture area. The areas are captured one after another, in no set order, and a later one overwrites the cells it shares with an earlier one.

The capture is made of ordinary edits, so it needs no way of its own to write the terrain.

## The terrain as bytes

A bake is the terrain written as bytes (`Serialize`) into an asset. When the world is created, the bytes become the terrain again (`Deserialize`).

| Part | Content |
|---|---|
| Header | A mark that the data is a terrain, the version of the format, the size of the cells and of the chunks, the number of chunks |
| Each chunk | Its coordinate, then runs of the same cell: a material, a fill, and how many cells in a row have them |

- **Runs make it small.** Most chunks are all ground, or ground below and air above. A chunk of one kind of cell is a single run.
- **The same cells give the same bytes**, whatever edits made them: the chunks are sorted by their coordinates, and chunks with nothing in them are left out.
- **Only the cells are stored**, not the edits that are still queued or the record of changes. To its readers, every chunk of a terrain that was read has changed.
- **Data that does not fit is refused** instead of being read wrongly: another version of the format, another size of cells or chunks,
  a material that is not registered, or data that is cut off. The plugin then captures the level instead.
  A value that was damaged but is still possible, for example a wrong material that is registered, is not noticed.

The core only makes and reads the bytes. Where they are kept is up to the host, so a saved game could use the same functions. The plugin only uses them for bakes today.

## In the code

In the order that is easiest to read:

| To see | Read |
|---|---|
| What a [cell](#what-a-cell-holds) holds | [`TerrainCell.h`](../../Libraries/FudoTerrain/include/fudo/terrain/TerrainCell.h) |
| The [materials](#materials) | [`Material.h`](../../Libraries/FudoCore/include/fudo/core/material/Material.h) |
| The [edits](#edits) | [`EditCommand.h`](../../Libraries/FudoTerrain/include/fudo/terrain/EditCommand.h), [`TerrainMain.cpp`](../../Libraries/FudoTerrain/src/TerrainMain.cpp) |
| The [questions](#questions-to-the-terrain), and what the terrain offers to others | [`Terrain.h`](../../Libraries/FudoTerrain/include/fudo/terrain/Terrain.h), [`TerrainMain.cpp`](../../Libraries/FudoTerrain/src/TerrainMain.cpp) |
| How a [level](#from-a-level-to-cells) is captured | [`FudoLevelCapture.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Capture/FudoLevelCapture.cpp), [`FudoCollisionCapture.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Capture/FudoCollisionCapture.cpp), [`ShapeCells.h`](../../Libraries/FudoCore/include/fudo/core/geometry/ShapeCells.h) |
| The [bytes](#the-terrain-as-bytes) | [`Serialization.h`](../../Libraries/FudoTerrain/include/fudo/terrain/Serialization.h), [`TerrainSerialization.cpp`](../../Libraries/FudoTerrain/src/TerrainSerialization.cpp) |
| What the game uses in Unreal Engine | [`FudoTerrain.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoTerrain.cpp) |
