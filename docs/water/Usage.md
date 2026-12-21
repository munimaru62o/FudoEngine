# Using the water

English | [日本語](Usage.ja.md)

This page shows how to use the water of Fudo in Unreal Engine: what to place in a level, the settings, and how to read, draw and float things on the water.
To see how the water is calculated, read [How the water works](HowItWorks.md).

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*The dam of a pool opens, and the water carries floating boxes and a log out with it. The pool, the walls and the rocks are ordinary meshes.*

- [What you get](#what-you-get)
- [Quick start](#quick-start)
- [Settings](#settings)
- [Reading and changing the water](#reading-and-changing-the-water)
- [Drawing the water](#drawing-the-water)
- [Floating objects](#floating-objects)
- [Particles (Niagara)](#particles-niagara)
- [Units and axes](#units-and-axes)
- [Sample maps](#sample-maps)
- [Limits and troubleshooting](#limits-and-troubleshooting)
- [Work in progress](#work-in-progress)

## What you get

- Water that flows over the ground of a level, collects in hollows, and evens out its level.
- The ground comes from the level itself: the collision of landscapes and static meshes is turned into Fudo terrain.
- Digging or building up the terrain at runtime changes where the water flows: it flows into a hole that is dug, or stops at a wall that is built.
- The water at any location (level, depth, velocity), from C++ and Blueprint.
- The water as a texture for materials, to draw it the way the game wants.
- A component that makes physics bodies float and drift with the flow.

## Quick start

```mermaid
flowchart LR
    subgraph Level
        WaterArea["AFudoWaterArea<br/>where the water is"]
        Capture["AFudoCaptureArea<br/>which part of the level<br/>becomes terrain"]
        Surface["Your water surface actor<br/>+ UFudoWaterParametersComponent"]
        Body["Physics actor<br/>+ UFudoBuoyancyComponent"]
    end
    Subsystem["UFudoWorldSubsystem<br/>(created with the game world)"]
    WaterArea --> Subsystem
    Capture --> Subsystem
    Subsystem --> Water["UFudoWater"]
    Water --> Surface
    Water --> Body
```

| Step | What to do |
|---|---|
| 1. Settings | Set the Fudo settings in Project Settings > Plugins > Fudo (see [Settings](#settings)), including a materials DataTable with at least the empty material (Id 0) and one solid material. |
| 2. Water area | Place an `AFudoWaterArea` and scale its box over the place where water can be. The bottom of the box is the lowest ground. |
| 3. Terrain | Place one or more `AFudoCaptureArea`s over the landscapes and meshes the water should flow along, and give them a solid material. To skip capturing when play begins, add an `AFudoBakedTerrain` and press Bake in its details. |
| 4. Water | Add water from C++ or Blueprint with `UFudoWater::EnqueueAdd` (see [Reading and changing the water](#reading-and-changing-the-water)). |
| 5. Look at it | Turn on the debug views (console: `Fudo.Debug.ShowWater 1` for the water colored by depth, orange where it is too thin for floating things, and `Fudo.Debug.ShowWaterFlow 1` for arrows of its flow. See [Debug views](../debug/Usage.md)), or draw it with your own material (see [Drawing the water](#drawing-the-water)). |
| 6. Float things | Add a `UFudoBuoyancyComponent` to an actor whose root simulates physics (see [Floating objects](#floating-objects)). |

Floating bodies collide with the level through Chaos, not with Fudo terrain, so keep the real collision of the level (for example, a pool needs walls with collision, not only Fudo terrain).

## Settings

Project Settings > Plugins > Fudo. The values of the sample project are a good start.

| Setting | Sample | Meaning |
|---|---|---|
| `WaterCellSize` | 0.5 m | The edge of one column. A power of two, not smaller than `TerrainCellSize`. The same as the terrain is best: with larger columns, a ditch narrower than a column may carry no water. |
| `WaterChunkShift` | 4 | A chunk has 2^shift columns along X and Y (4 → 16 × 16). The area is made of whole chunks. |
| `WaterPipeDepth` | 1.0 m | The typical depth of the water. Waves travel at about √(gravity × depth), about 3 m/s for 1 m. Larger values need more steps per second or larger columns. |
| `WaterFlowDamping` | 0.5 /s | How fast the water calms down. With 0, waves never settle. |
| `StepsPerSecond` | 30 | Fixed steps per second of game time. |
| `MaxStepsPerFrame` | 4 | The most steps in one frame. When a frame is slower, the world runs slower instead of making the next frames slower still. |
| `TerrainCellSize`, `TerrainChunkShift`, `TerrainMaxTrackedChunks` | 0.5 m, 4, 1024 | The terrain grid. |
| `MaterialsTable` | `DT_FudoMaterials` | Rows of `FFudoMaterialRow`. Water flows along materials marked solid. |

The world is not created (and the error is logged) if the settings are invalid, for example a step too long for the water to stay stable.
Gravity is the gravity of the level (World Settings, or Project Settings > Physics), which Chaos uses too.

`AFudoWaterArea`:

| Part | Meaning |
|---|---|
| Box seen from above | The area is every water chunk that the box touches, so it can reach past the box by up to one chunk. Water does not flow out of it. |
| Bottom of the box | The ground where the terrain has nothing solid above it. Terrain below it is not seen by the water. |
| Top of the box | Not used. |

Every column of the area is calculated at each step, whether it has water or not, so make the area only as large as needed.

## Reading and changing the water

Get the water from the subsystem. It is null if the level has no `AFudoWaterArea`.

```cpp
UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater();
if (water != nullptr && water->IsInArea(location))
{
    water->EnqueueAdd(location, 2.0f);   // 2 cubic meters, applied at the next step
}
```

| Function of `UFudoWater` | Use |
|---|---|
| `EnqueueAdd(Location, CubicMeters)` | Adds water at a location at the next step. It goes on top of the ground there. |
| `AddSource(Owner, Box, CubicMetersPerSecond)`, `RemoveSource(SourceId)` | Places a source that adds water at every step, spread over the columns in a box (e.g. a spring), and removes it. |
| `AddDrain(Owner, Box)`, `RemoveDrain(DrainId)` | Places a drain that removes all the water on the columns in a box at every step (e.g. the foot of a river), and removes it. |
| `IsInArea(Location)` | Whether water can be at a location (inside the area, seen from above). |
| `GetDepth(Location)` | The depth at a location (cm). |
| `IsUnderwater(Location)` | Whether a location is between the ground and the water level. |
| `FindSurface(Location, OutSurface)` | The level, depth and velocity at a location, blended smoothly from the columns around it. False outside the area. |
| `GetSurfaceTexture()`, `GetSurfaceBounds()` | The water as a texture, and the area it covers (see [Drawing the water](#drawing-the-water)). |

All of them are also Blueprint nodes (category Fudo | Water). The terrain is edited with `UFudoTerrain` (from `UFudoWorldSubsystem::GetTerrain`): setting the material of cells, filling boxes, and picking cells along a line.

The functions are safe to call at any time: after the game world ends, they do nothing and return the values they return on failure.
The exception is the surface texture: once it is made, it is kept with the last water, and `GetSurfaceTexture` and `GetSurfaceBounds` still return it and its area.

### Sources and drains

A source or a drain stays until it is removed, so the water keeps coming in or going out at the same rate whatever the frame rate is.
Each one has an **owner**: when the owner is destroyed, it is removed for you, so an actor can place one in `BeginPlay` and forget it.

```cpp
void AMySpring::BeginPlay()
{
    Super::BeginPlay();
    if (UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater(); water != nullptr)
    {
        // A spring of half a cubic meter per second over the box of this actor, until this actor is destroyed
        water->AddSource(this, GetComponentsBoundingBox(), 0.5f);
    }
}
```

- The columns of a box are the ones whose centers are inside it, seen from above. Its height is not used.
  Every column must be inside the area, and at least one must be inside the box.
- Where a drain overlaps a source, the drain wins.
- To remove one early, keep the Id that `AddSource` or `AddDrain` returns and call `RemoveSource` or `RemoveDrain`.
  An owner that is destroyed is noticed after the next frame that advances the world, so its source or drain works for one more frame at most.

## Drawing the water

Fudo gives the water, and the game decides how it looks.

```mermaid
flowchart LR
    Water["UFudoWater<br/>surface texture"] --> Component["UFudoWaterParametersComponent<br/>on your actor"]
    Component -- "FudoWaterSurface<br/>FudoWaterBounds<br/>FudoWaterFullyWetDepth" --> Material["Your material<br/>(Custom node with FudoWater.ush)"]
    Material --> Mesh["Your mesh<br/>lifted to the water level"]
```

1. Make an actor with a mesh over the water area, for example a grid with one vertex per column.
2. Give it a material with the parameters `FudoWaterSurface` (Texture Object), `FudoWaterBounds` (Vector) and `FudoWaterFullyWetDepth` (Scalar).
3. In the material, read the water with the functions of `/Plugin/Fudo/FudoWater.ush` in a Custom node, for example to move the vertices to the water level (World Position Offset) and hide the mesh where it is dry.
   For something on the water at any place (not at the centers of columns), use `FudoWaterSampleOnSurface`.
   Its level leaves out the ground of dry columns while a column around the place is fully wet, so it does not rise toward the shore.
   Where all the columns around are shallow, it blends the ground back in as they dry, so the level does not jump when the last of them dries.
4. Add a `UFudoWaterParametersComponent` to the actor. When play begins, it gives the parameters to every material slot that has `FudoWaterSurface`.
   If the actor makes its mesh in its own `BeginPlay`, call `UpdateMaterials()` after that.

| Texture channel | Value |
|---|---|
| R | Water level (cm). Where it is dry, the height of the ground. |
| G | Depth (cm) |
| B, A | Velocity along X and Y (cm/s) |

`AFudoSampleWaterSurface` and `M_FudoSampleWater` in the sample project are a complete example.

## Floating objects

Add a `UFudoBuoyancyComponent` to an actor whose root component simulates physics (for example a Static Mesh Actor with Simulate Physics on).

| Property | Default | Meaning |
|---|---|---|
| `Buoyancy` | 2 | How many times its weight the water lifts when the whole box is under the water. Below 1 it sinks, 1 floats just under the surface, 2 floats half under. |
| `WaterDrag` | 1 /s | How fast the body takes the speed of the water. Larger values carry it with the flow sooner and calm its bobbing sooner. Keep it well below the frame rate (for example under 10). |
| `PointCounts` | 2 × 2 × 2 | How many points along X, Y and Z of the box around the mesh (1 to 8 each). More points follow the water more closely, and cost more. |

| To get | Change |
|---|---|
| Floats lower or higher | `Buoyancy` (lower or higher) |
| Drifts with the flow sooner, settles sooner | `WaterDrag` higher |
| Tilts with the waves more smoothly | `PointCounts` higher |

A round body (a log, a ball) floats a little higher than its shape would, since the corners of its box count as part of it.
The forces scale with the mass, so changing the mass does not change how the body floats.

Particles (for example Niagara) are not handled by this component. See [Particles (Niagara)](#particles-niagara).

## Particles (Niagara)

### Setting it up

1. Use a GPU emitter: the data interfaces read textures only in GPU simulations.
   Keep Local Space off (the default), since the UV below takes the position in world space.
2. Add a `UFudoNiagaraParametersComponent` (module FudoNiagara) to the actor with the Niagara components.
3. Add the user parameters below to the system. When play begins, the component sets them on each system that has `FudoWaterSurface`.
   If the actor adds Niagara components or changes their systems after that, call `UpdateNiagaraComponents()`.

| User parameter | Type | Value |
|---|---|---|
| `FudoWaterSurface` | Texture | The surface texture (see [Drawing the water](#drawing-the-water) for its channels) |
| `FudoWaterBoundsMin` | Position | The corner of the area with the smallest X and Y (cm), with Z 0 |
| `FudoWaterBoundsSize` | Vector 2D | The size of the area along X and Y (cm) |
| `FudoWaterFullyWetDepth` | Float | The depth (cm) from which a column counts fully as wet near the shore |

The same component gives the wind too, to systems that have `FudoWindVelocity` (see [Particles (Niagara)](../wind/Usage.md#particles-niagara) of the wind).

### Reading the water

Sample `FudoWaterSurface` with a Texture Sample data interface at this UV:

```
(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize
```

That is enough for effects that only need to know about the water, for example to push particles under the water level up, or to carry them with its velocity.

### Floating on the water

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
float4 first, next, above, diagonal;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, next);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, above);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, diagonal);
const FFudoWaterColumn column = FudoWaterBlendOnSurface(first, next, above, diagonal, around.Fraction, FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

### Pitfalls

| Symptom | Cause | What to do |
|---|---|---|
| The particles read no water | The emitter runs on the CPU, where the data interfaces do not read textures | Use a GPU emitter. |
| The particles read the water of another place | Local Space is on, so the position is not in world space | Turn Local Space off, or transform the position into world space first. |
| Floating particles rise along a bank | One sample blends in the ground of the dry columns | Blend four columns with `FudoWaterBlendOnSurface` (see [Floating on the water](#floating-on-the-water)). |
| The Custom HLSL node does not compile | It includes `FudoWater.ush`, whose functions read textures, and Niagara also compiles the node for the CPU | Include `FudoWaterColumns.ush` instead. |
| The particles hardly move in the game, but look right in the Niagara editor | The system sets `Particles.Velocity` or `Particles.Position` after `Solve Forces and Velocity`, and the optimized build does not keep what the solver wrote | Set them before the solver. To see the optimized build in the Niagara editor, turn on its Performance mode. |

## Units and axes

| | Unreal Engine (this page, the plugin) | Fudo core |
|---|---|---|
| Length | cm | m |
| Velocity | cm/s | m/s |
| Volume of added water | m³ (`CubicMeters`) | m³ |
| Axes | Z up, X forward, Y right | the same |

Settings in Project Settings are in meters, like the core, and say so in their names or units.

## Sample maps

In the [FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) project:

| Map | What it shows |
|---|---|
| `L_FudoWater` | A pool and a dam built from Fudo terrain. The dam opens after a few seconds and the water flows downhill. |
| `L_FudoCapture` | Water flowing along an ordinary level captured into the terrain, with the capture baked in the editor. |
| `L_FudoBuoyancy` | Logs and boxes floating in a pool and carried through a dam. The pool, walls and rocks are meshes with collision. |
| `L_FudoNiagara` | A river fed by a source, winding between rocks to a drain, with Niagara leaves floating down it. |

In play, the left mouse button digs, the right one places a material, and F adds water where the camera looks.

## Limits and troubleshooting

| Symptom | Cause | What to do |
|---|---|---|
| No water at all (`GetWater` is null) | The level has no `AFudoWaterArea`, or the settings are invalid | Place a water area. Check the log for the settings error. |
| Water added at a location does not appear | The location is outside the area, or the volume is not more than 0 | `EnqueueAdd` returns false and logs why. Check with `IsInArea`. |
| A source or a drain is not placed | Its box reaches outside the area, or is thinner than a column | `AddSource` and `AddDrain` return 0 and log why. Keep the box inside the area and at least a column across. |
| Water flows through the level as if it were not there | The level was not captured into the terrain | Cover it with `AFudoCaptureArea`s with a solid material. Meshes need simple collision, must not be movable, and must block WorldDynamic. |
| Water flows through a thin wall | The wall is thinner than a column and was missed | Captured walls fill every cell they reach into, so check that the wall has simple collision and is inside a capture area. |
| Water stops at an invisible wall | It reached the edge of the water area | Make the area larger. |
| No water under a bridge or in a tunnel | One ground per column: the water is on top of the highest solid cell | Not supported yet. |
| Floating bodies fall through the floor | The floor exists only as Fudo terrain | Give the level real collision. Fudo terrain is not a physics collider. |
| Changed meshes are not reflected | The terrain was baked, or captured when play began | Bake again (`AFudoBakedTerrain`), or edit the terrain at runtime with `UFudoTerrain`. |
| The world runs slower than real time | Frames take longer than `MaxStepsPerFrame` steps | Make the area smaller, the columns larger, or `StepsPerSecond` lower. |

## Work in progress

- **Ripples**: telling where something touched the water, and drawing ripples there.
