# Using the water and the wind in Niagara

English | [日本語](Usage.ja.md)

This page shows how Niagara particles read the water and the wind of Fudo: what to add to an actor and a system, how to sample them, and the pitfalls.
To set up the water and the wind themselves, see [Using the water](../water/Usage.md) and [Using the wind](../wind/Usage.md).

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*Leaves float down a river that winds between rocks, read from Fudo by a Niagara system.*

- [What you get](#what-you-get)
- [Quick start](#quick-start)
- [User parameters](#user-parameters)
- [Reading the water](#reading-the-water)
- [Floating on the water](#floating-on-the-water)
- [Under bridges and in tunnels](#under-bridges-and-in-tunnels)
- [Reading the wind](#reading-the-wind)
- [Sample systems](#sample-systems)
- [Limits and troubleshooting](#limits-and-troubleshooting)

## What you get

- A component that gives the water and the wind to the Niagara systems of its actor, as textures and the areas they cover.
- The water as a 2D texture (level, depth and velocity of each column), and the wind as a volume texture (velocity of each cell).
- Shader functions to keep floating particles on the water near the shore, under bridges and in tunnels.

Fudo does not move particles. The system reads the textures and decides what to do with them, for example to carry leaves with the flow or the wind.

## Quick start

```mermaid
flowchart LR
    Water["UFudoWater<br/>surface texture"] --> Component["UFudoNiagaraParametersComponent<br/>on your actor"]
    Wind["UFudoWind<br/>velocity texture"] --> Component
    Component -- "FudoWater…<br/>FudoWind…" --> System["Your Niagara system<br/>(GPU emitter)"]
```

1. Use a GPU emitter: the data interfaces read textures only in GPU simulations.
   Keep Local Space off (the default), since the UV below takes the position in world space.
2. Add a `UFudoNiagaraParametersComponent` (module FudoNiagara) to the actor with the Niagara components.
3. Add the user parameters below to the system. When play begins, the component sets them on each system that has `FudoWaterSurface` (the water) or `FudoWindVelocity` (the wind).
   If the actor adds Niagara components or changes their systems after that, call `UpdateNiagaraComponents()`.

A system can read the water, the wind, or both.
A system that reads one that the level does not have is not given it (logged, not as a warning), and keeps the values set in the system.

## User parameters

The water:

| User parameter | Type | Value |
|---|---|---|
| `FudoWaterSurface` | Texture | The surface texture (see [Drawing the water](../water/Usage.md#drawing-the-water) for its channels) |
| `FudoWaterBoundsMin` | Position | The corner of the area with the smallest X and Y (cm), with Z 0 |
| `FudoWaterBoundsSize` | Vector 2D | The size of the area along X and Y (cm) |
| `FudoWaterFullyWetDepth` | Float | The depth (cm) from which a column counts fully as wet near the shore |

The water under bridges, in tunnels and in caves, for systems that need it (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)).
They are set on systems that have both `FudoWaterSurface` and `FudoWaterLowerPixels`:

| User parameter | Type | Value |
|---|---|---|
| `FudoWaterLowerPixels` | Texture | Where to find the water under the ground of each column in the next two textures |
| `FudoWaterLowerSurface` | Texture | That water, with the same channels as `FudoWaterSurface` |
| `FudoWaterLowerHeights` | Texture | The heights that water is at |

The wind:

| User parameter | Type | Value |
|---|---|---|
| `FudoWindVelocity` | Texture | The volume texture of the wind: R, G and B are the wind along X, Y and Z (cm/s) at the center of each cell |
| `FudoWindBoundsMin` | Position | The corner of the area with the smallest X, Y and Z (cm) |
| `FudoWindBoundsSize` | Vector | The size of the area (cm) |

The corners are positions, so Niagara keeps them right far from the origin (Large World Coordinates).
The textures are updated while the water and the wind change, so the systems always read the latest ones.

## Reading the water

Sample `FudoWaterSurface` with a Texture Sample data interface at this UV:

```
(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize
```

That is enough for effects that only need to know about the water, for example to push particles under the water level up, or to carry them with its velocity.

## Floating on the water

One sample blends the columns around the particle, and near the shore that includes the ground of the dry columns,
so a particle put on that level rises along a bank.
To keep it on the water, read the four columns around the particle and blend them with `FudoWaterBlendOnSurface`.
It leaves the ground of dry columns out of the level while a column around is fully wet, and blends it back in only as the columns get shallow and dry.

In a Custom HLSL node, add `/Plugin/Fudo/FudoWaterColumns.ush` to its virtual include file paths:

```hlsl
// Inputs: Surface (Texture Sample data interface), BoundsMin, BoundsSize, Location, FullyWetDepth. Output: Water (Vector 4)
float2 columnCounts;
Surface.GetTextureDimensions(0, columnCounts);
const FFudoWaterColumnsAround around = FudoWaterGetColumnsAround((Location.xy - BoundsMin.xy) / BoundsSize, columnCounts);
float4 first, nextX, nextY, nextXY;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, nextX);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, nextY);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, nextXY);
const FFudoWaterColumn column = FudoWaterBlendOnSurface(first, nextX, nextY, nextXY, around.Fraction, FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

## Under bridges and in tunnels

`FudoWaterSurface` only holds the water on top of the highest solid cell. Under a bridge, that is the dry deck, so floating particles would sink there.
To carry them on, add the three `FudoWaterLower…` parameters to the system, and choose the water by the height of the particle.
How these textures fit together is in [Particles under the ground](../water/HowDrawingWorks.md#particles-under-the-ground).

This Custom HLSL node replaces the one in [Floating on the water](#floating-on-the-water), with the same include file:

```hlsl
// Inputs: Surface, LowerPixels, LowerSurface, LowerHeights (Texture Sample data interface), BoundsMin, BoundsSize, Location, FullyWetDepth. Output: Water (Vector 4)
float2 columnCounts, lowerSize;
Surface.GetTextureDimensions(0, columnCounts);
LowerSurface.GetTextureDimensions(0, lowerSize);
const float2 uv = (Location.xy - BoundsMin.xy) / BoundsSize;

// The water at the height of the particle: under the ground or on top of it
const int2 place = FudoWaterGetColumn(uv, columnCounts);
float4 pixels;
LowerPixels.LoadTexture2D(place.x, place.y, 0, pixels);
const int2 pixelG = FudoWaterGetLowerPixel(pixels.g, lowerSize);
const int2 pixelB = FudoWaterGetLowerPixel(pixels.b, lowerSize);
const int2 pixelA = FudoWaterGetLowerPixel(pixels.a, lowerSize);
float4 heightsG, heightsB, heightsA;
LowerHeights.LoadTexture2D(pixelG.x, pixelG.y, 0, heightsG);
LowerHeights.LoadTexture2D(pixelB.x, pixelB.y, 0, heightsB);
LowerHeights.LoadTexture2D(pixelA.x, pixelA.y, 0, heightsA);
const float pixel = FudoWaterChooseLowerPixel(pixels, heightsG, heightsB, heightsA, Location.z);

// The four columns around the particle, from both
const FFudoWaterColumnsAround around = FudoWaterGetColumnsAround(uv, columnCounts);
float4 first, nextX, nextY, nextXY;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, nextX);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, nextY);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, nextXY);
const int2 lower = FudoWaterGetFirstLowerPixel(pixel, lowerSize, uv, columnCounts);
float4 lowerFirst, lowerNextX, lowerNextY, lowerNextXY;
LowerSurface.LoadTexture2D(lower.x, lower.y, 0, lowerFirst);
LowerSurface.LoadTexture2D(lower.x + 1, lower.y, 0, lowerNextX);
LowerSurface.LoadTexture2D(lower.x, lower.y + 1, 0, lowerNextY);
LowerSurface.LoadTexture2D(lower.x + 1, lower.y + 1, 0, lowerNextXY);

const FFudoWaterColumn column = FudoWaterBlendOnSurface(
    FudoWaterChooseColumn(pixel, first, lowerFirst),
    FudoWaterChooseColumn(pixel, nextX, lowerNextX),
    FudoWaterChooseColumn(pixel, nextY, lowerNextY),
    FudoWaterChooseColumn(pixel, nextXY, lowerNextXY),
    around.Fraction,
    FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

- The water goes on smoothly at the entrances, so a particle can float from a river into a tunnel and out again.
- In a dry space under the ground, the depth is 0 and the level is far below everything.
- In a tunnel that is full of water, the level is the ceiling, so floating particles drift along it.
- A particle a little inside the wall of a tunnel still reads the water of the tunnel, so it does not lose the water when it touches the wall.
- The textures only tell where the water is. To keep the particles out of the walls and the bridge, use the collision of Niagara.

## Reading the wind

Sample `FudoWindVelocity` with a Volume Texture Sample data interface at this UVW:

```
(Particles.Position - FudoWindBoundsMin) / FudoWindBoundsSize
```

- The texture blends the centers of the cells, while `UFudoWind::FindVelocity` blends their faces, so the two can differ a little.
- Outside the area, the texture gives the cells at its nearest side, which are close to the ambient wind but not exactly it.
- The wind is calculated only every `WindStepSeconds`, so the texture changes in steps over time.

## Sample systems

In the [FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) project, `L_FudoNiagara` has two systems, both given the water and the wind by a `UFudoNiagaraParametersComponent`:

| System | What it does |
|---|---|
| `NS_FudoLeaves` | Leaves that float down the river with `FudoWaterBlendOnSurface`, also under the bridge. |
| `NS_FudoWindTracers` | White streaks that drift with the wind in the air, so the stalls and the flow over the obstacles can be seen. |

## Limits and troubleshooting

| Symptom | Cause | What to do |
|---|---|---|
| The particles read no water or no wind | The emitter runs on the CPU, where the data interfaces do not read textures | Use a GPU emitter. |
| The particles read the water or the wind of another place | Local Space is on, so the position is not in world space | Turn Local Space off, or transform the position into world space first. |
| A system gets nothing | Its user parameters are missing or misspelled, or the level has no water area or wind area | Check the names and types in the tables above, and the log. |
| A system added after play began gets nothing | The component sets the parameters when play begins | Call `UpdateNiagaraComponents()` after adding it. |
| Floating particles rise along a bank | One sample blends in the ground of the dry columns | Blend four columns with `FudoWaterBlendOnSurface` (see [Floating on the water](#floating-on-the-water)). |
| Floating particles sink under a bridge or in a tunnel | `FudoWaterSurface` only holds the water on top of the highest solid cell, so there is none under it | Read the `FudoWaterLower…` textures too (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)). |
| Floating particles sink in some passages, where many are on top of each other | Each column has at most three waters under the ground for Niagara | Keep the passages at one place to three. |
| The Custom HLSL node does not compile | It includes `FudoWater.ush`, whose functions read textures, and Niagara also compiles the node for the CPU | Include `FudoWaterColumns.ush` instead. |
| The particles hardly move in the game, but look right in the Niagara editor | The system sets `Particles.Velocity` or `Particles.Position` after `Solve Forces and Velocity`, and the optimized build does not keep what the solver wrote | Set them before the solver. To see the optimized build in the Niagara editor, turn on its Performance mode. |
