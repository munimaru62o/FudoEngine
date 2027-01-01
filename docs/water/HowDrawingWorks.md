# How drawing the water works

English | [日本語](HowDrawingWorks.ja.md)

This page explains how Fudo gives the water to what draws it: the textures, the surfaces under bridges and in tunnels, and when they are written.
To draw the water, see [Drawing the water](Usage.md#drawing-the-water), and for particles [Using the water and the wind in Niagara](../niagara/Usage.md).
How the water itself is calculated is in [How the water works](HowItWorks.md).

- [Overview](#overview)
- [On top of the ground](#on-top-of-the-ground)
- [Under the ground](#under-the-ground)
  - [Tiles](#tiles)
- [Where the surfaces meet](#where-the-surfaces-meet)
- [Particles under the ground](#particles-under-the-ground)
- [When the textures are written](#when-the-textures-are-written)
- [In the code](#in-the-code)

## Overview

Fudo gives the water to the game as textures. The water on top of the ground and the water under it have their own,
since a texture seen from above has only one place for each column.

```mermaid
flowchart LR
    Other["Heights for the surface texture<br/>where the lower surfaces draw"]
    Surface["Surface texture<br/>the water on top of the ground"]
    Pixels["Pixels of each column<br/>where to find a column in the tiles"]
    Tiles["Tiles<br/>the water under the ground, and its heights"]
    Other --> Top["The mesh of the game<br/>draws the water on top of the ground"]
    Surface --> Top
    Surface --> Niagara["Niagara systems"]
    Pixels --> Niagara
    Tiles --> Niagara
    Tiles --> Lower["UFudoLowerWaterSurfaceComponent<br/>draws the water under the ground"]
```

A texture is made only when something asks for it. So a level without water under bridges pays for the surface texture alone, as long as nothing there is set up to draw or read the lower ones.

## On top of the ground

The surface texture has one pixel for each column of the area. It holds the top layer:

| Channel | Value |
|---|---|
| R | Water level (cm). Where it is dry, the height of the ground. |
| G | Depth (cm) |
| B, A | Velocity along X and Y (cm/s) |

The shader file `FudoWater.ush` has functions for materials that read it, for example to lift a mesh to the water level and hide it where it is dry.
It counts a column as wet from the same `FullyWetDepth` as [the water at a position](HowItWorks.md#the-water-at-a-position), so the shore that is drawn and the shore that things float on agree.
The way it finds the level near the shore is different (it looks at the column of the vertex and the eight around it), so the two can differ a little there.

## Under the ground

The water of the [lower layers](HowItWorks.md#water-under-the-ground) is put together into **surfaces**, and each surface gets a flat mesh and a square part (a **tile**) of a second texture (see [Tiles](#tiles)).
They are found for each chunk:

1. Start at the lowest lower layer that is in no surface yet, and go on from column to column through the lower layers that water can pass between.
2. Add the open water in front of the entrances, 3 columns far (see [Where the surfaces meet](#where-the-surfaces-meet)).
3. Leave the surface out if there is no water in it or right next to it.
4. In the walls around it, go on flat with the level of the columns next to them, so the surface ends inside the wall.
   The hill beside the entrance of a tunnel counts as a wall too. The water on it, for example from rain, is drawn by the surface of the top layer.

The first two depend only on the ground, so what they find is kept until the ground there changes.
The other two are done again after the steps of a frame, for the chunks where the water in or near the surfaces can have changed.

- A surface has one layer for each column. Where a passage goes over itself, like a spiral, it is divided into several, and a line can be seen where they meet.
- In a full tunnel, the surface is drawn at the ceiling.
- At most 1024 surfaces are drawn. The others are left out (logged).

### Tiles

The tiles of all surfaces are in one texture, next to each other:

<img src="images/tiles.svg" alt="Four chunks with a tunnel through three of them, the texture with a tile for each surface, and the size of one tile" width="650">

- **Size:** a tile has the columns of the chunk and 4 more on each side, 24 × 24 pixels for a chunk of 16 × 16 columns.
  The mesh reads the water a little past the chunk, and with these columns, the surfaces of neighboring chunks meet at the same level.
- **Order:** up to 16 tiles are in a row. A new surface takes the first free tile, or a new one at the end.
  When a surface goes away, its tile is free for the next one. So the place of a tile in the texture says nothing about the place of its surface in the world.
- **Growing:** when the rows are not enough, a new texture with twice as many rows as needed takes the place of the old one, so this happens only now and then while a tunnel is dug.
  The tiles stay where they are in it.

A second texture with the same tiles has the heights that belong to each column.

The material of the game does not know about tiles. The mesh of each surface tells it an area as if the whole texture lay over the world, moved so that its own tile is right over its chunk.
So one material draws the water on top of the ground and the water under it.

## Where the surfaces meet

The surface of the top layer and that of the lower layers meet in the open water, 3 columns in front of an entrance, and not at the entrance itself.
Under a bridge, the top layer is the dry deck, so a surface drawn from it would fade out toward the entrance. A little in front of it, both have the same values.

For each column, Fudo also gives the heights that the other surface draws at, and the material hides itself there. Otherwise the two would cover each other.
It is the same in the walls around the water, which several surfaces can go on into, for example those of two chunks: only the one with the nearest water is drawn there.

## Particles under the ground

A particle knows only its position, so it has to find the surface that has the water there.
Another texture tells, for each column of the area, which pixels of the tiles have its water (up to three, at different heights),
and each of these pixels has the heights that belong to it. A place in the ground belongs to the nearest water over or under it,
so a particle that is a little inside a wall or a ceiling does not lose the water.

## When the textures are written

A texture is made when something first asks for it. After that, it is written after the steps of a frame:

| Texture | Has | Written |
|---|---|---|
| Surface texture | The top layer of each column | Around the chunks whose water can have changed |
| Heights for the surface texture | Where the lower surfaces draw in each column | When the ground changes, or when something starts or stops drawing the lower surfaces |
| Tiles: water, heights | The lower surfaces | All tiles, when the water in or near one of the surfaces can have changed |
| Pixels of each column | Where to find a column in the tiles | When a surface comes, goes or changes its columns, or the ground changes |

## In the code

| To see | Read |
|---|---|
| How the [surfaces](#under-the-ground) are found | [`LowerWaterSurfaceFinder.h`](../../Libraries/FudoWater/src/lower/LowerWaterSurfaceFinder.h), [`LowerWaterSurfaces.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterSurfaces.cpp) |
| The textures of the water [on top of the ground](#on-top-of-the-ground) | [`FudoTopWaterTextures.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoTopWaterTextures.cpp) |
| The [tiles](#tiles), and the pixels for particles | [`FudoLowerWaterTextures.h`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Public/World/FudoLowerWaterTextures.h), [`FudoLowerWaterTextures.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoLowerWaterTextures.cpp) |
| How materials get the textures | [`FudoWaterParametersComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Rendering/FudoWaterParametersComponent.cpp) |
| The meshes of the water under the ground | [`FudoLowerWaterSurfaceComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Rendering/FudoLowerWaterSurfaceComponent.cpp) |
| How Niagara gets the textures | [`FudoNiagaraParametersComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoNiagara/Private/FudoNiagaraParametersComponent.cpp) |
| The shader functions | [`FudoWater.ush`](../../Integrations/Unreal/Fudo/Shaders/FudoWater.ush) for materials, [`FudoWaterColumns.ush`](../../Integrations/Unreal/Fudo/Shaders/FudoWaterColumns.ush) for both materials and Niagara |
