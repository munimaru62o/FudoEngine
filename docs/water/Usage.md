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
- Water also flows under bridges and through tunnels and caves of the terrain. One actor draws it there with the material of the game (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)).
- The water at any location (level, depth, velocity), from C++ and Blueprint.
- Sources and drains, for springs and rivers that keep flowing.
- The water as a texture for materials, to draw it the way the game wants. Niagara particles can read it too, also under the ground.
- A component that makes physics bodies float and drift with the flow.

## Quick start

```mermaid
flowchart LR
    subgraph Level
        WaterArea["AFudoWaterArea<br/>where the water is"]
        Capture["AFudoCaptureArea<br/>which part of the level<br/>becomes terrain"]
        Surface["Your water surface actor<br/>+ UFudoWaterParametersComponent<br/>+ UFudoLowerWaterSurfaceComponent<br/>(under bridges and in tunnels)"]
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
| 1. Settings | Set the Fudo settings in Project Settings > Plugins > Fudo (see [Settings](#settings)), including a materials DataTable with at least the empty material (Id 0) and one solid material (one that holds water, with `bIsSolid` on). |
| 2. Water area | Place an `AFudoWaterArea` and scale its box over the place where water can be. The bottom of the box is the lowest ground. |
| 3. Terrain | Place one or more `AFudoCaptureArea`s over the landscapes and meshes the water should flow along, and give them a solid material. To skip capturing when play begins, add an `AFudoBakedTerrain` and press Bake in its details. See [Using the terrain](../terrain/Usage.md). |
| 4. Water | Add a Fudo Water Source component to an actor inside the area for a spring (see [Sources and drains](#sources-and-drains)), or add water from C++ or Blueprint with `UFudoWater::EnqueueAdd` (see [Reading and changing the water](#reading-and-changing-the-water)). |
| 5. Look at it | Turn on the debug views (console: `Fudo.Debug.ShowWater 1` for the water colored by depth, orange where it is too thin for floating things, and `Fudo.Debug.ShowWaterFlow 1` for arrows of its flow. See [Debug views](../debug/Usage.md)), or draw it with your own material (see [Drawing the water](#drawing-the-water)). |
| 6. Float things | Add a `UFudoBuoyancyComponent` to an actor whose root simulates physics (see [Floating objects](#floating-objects)). |

Floating bodies collide with the level through Chaos, not with Fudo terrain, so keep the real collision of the level (for example, a pool needs walls with collision, not only Fudo terrain).

## Settings

The settings are in Project Settings > Plugins > Fudo. The values of the sample project can be used as a base.

| Setting | Sample | Meaning |
|---|---|---|
| `WaterCellSize` | 0.5 m | The edge of one column. A power of two, not smaller than `TerrainCellSize`. The same as the terrain is best: with larger columns, a ditch narrower than a column may carry no water. |
| `WaterChunkShift` | 4 | The number of columns along X and Y of a chunk, as a power of two. A chunk has 2^shift columns along X and Y (4 → 16 × 16). The area is made of whole chunks. |
| `WaterPipeDepth` | 1.0 m | The typical depth of the water. Waves travel at about √(gravity × depth), about 3 m/s for 1 m. Larger values need more steps per second or larger columns. |
| `WaterFlowDamping` | 0.1 /s | How fast the water calms down. With 0 and no friction, waves never settle. It also limits how much water can flow down a slope (see [How the water works](HowItWorks.md#friction-and-rivers)). |
| `WaterBottomFriction` | 0.013 | How strongly the ground slows the water, without a unit. It slows shallow water far more than deep water, which gives a river on a slope its depth. About 0.013 is typical for a river, and 0 is no friction (the default). |
| `WaterRestFlow` | 0.00001 m²/s | How slow the water has to be to come to rest (the flow for each meter of its width). Still water then costs almost nothing until something moves it again. Larger values let it rest sooner, but leave larger differences in its level. With 0 it never rests (the default). See [Letting still water rest](HowItWorks.md#letting-still-water-rest). |
| `StepsPerSecond` | 30 | Fixed steps per second of game time. |
| `MaxStepsPerFrame` | 4 | The most steps in one frame. When a frame is slower, the world runs slower instead of making the next frames slower still. |
| `TerrainCellSize`, `TerrainChunkShift`, `TerrainMaxTrackedChunks` | 0.5 m, 4, 1024 | The terrain grid. |
| `MaterialsTable` | `DT_FudoMaterials` | Rows of `FFudoMaterialRow`. Water flows along materials marked solid. |

The world is not created (and the error is logged) if the settings are invalid, for example a step too long for the water to stay stable.
Gravity is the gravity of the level (World Settings, or Project Settings > Physics), which Chaos uses too.

`AFudoWaterArea`:

| Part | Meaning |
|---|---|
| Box seen from above | Where water can be. The area is every water chunk that the box touches, so it can reach past the box by up to one chunk. Water does not flow out of it. |
| Bottom of the box | The ground where the terrain has nothing solid above it. Terrain below it is not seen by the water. |
| Top of the box | Not used. |

Dry parts of the area cost little time, but they take up memory, so make the area only as large as needed.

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
| `EnqueueAdd(Location, CubicMeters)` | Adds water at a location at the next step. It goes on top of the ground, or into the open space under it that the height of the location chooses. |
| `AddSource(Owner, Box, CubicMetersPerSecond)`, `RemoveSource(SourceId)` | Places a source that adds water at every step, spread over the columns in a box (e.g. a spring), and removes it. |
| `AddDrain(Owner, Box)`, `RemoveDrain(DrainId)` | Places a drain that removes all the water on the columns in a box at every step (e.g. the foot of a river), and removes it. |
| `IsInArea(Location)` | Whether water can be at a location (inside the area, seen from above). |
| `GetDepth(Location)` | The depth at a location (cm). More than the height of the space in a tunnel that is full of water under pressure. |
| `IsUnderwater(Location)` | Whether a location is between the floor and the water level. |
| `FindSurface(Location, OutSurface)` | The level, depth and velocity at a location, blended smoothly from the columns around it. False outside the area. |
| `FindWaterfalls(MinDrop, OutWaterfalls)` | The places where water falls over an edge (see [Waterfalls](#waterfalls)). |
| `GetSurfaceTexture()`, `GetSurfaceBounds()` | The water as a texture, and the area it covers (see [Drawing the water](#drawing-the-water)). |
| `GetOtherHeightsTexture()` | The heights where the surface on top of the ground must not be drawn (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)). |
| `GetFullyWetDepth()` | The depth (cm) from which a column counts fully as wet near the shore, for the functions of `FudoWater.ush`. |

Where there are open spaces under the ground, for example under a bridge or in a tunnel, the height of the location chooses the water:
it is that of the lowest space whose ceiling is above the location. So a location on a bridge is about the water there, and one under it about the water under it.
Elsewhere the height changes nothing, except for `IsUnderwater`. For sources and drains, see [below](#sources-and-drains).

All of them are also Blueprint nodes (category Fudo | Water). The terrain is edited with `UFudoTerrain` (see [Reading and changing the terrain](../terrain/Usage.md#reading-and-changing-the-terrain)): digging into it or building it up changes where the water flows.

The functions are safe to call at any time: after the game world ends, they do nothing and return the values they return on failure.
The textures are null then. Only `GetSurfaceBounds` still returns the area that the water had.

### Sources and drains

A source or a drain stays until it is removed, so the water keeps coming in or going out at the same rate whatever the frame rate is.

**With a component.** Add a `UFudoWaterSourceComponent` (Fudo Water Source) or a `UFudoWaterDrainComponent` (Fudo Water Drain) to an actor,
and scale its box over the columns. No code is needed: it works from when play begins until it is destroyed.

- `CubicMetersPerSecond` is how much water a source adds in all. Change it during play with `SetCubicMetersPerSecond`.
- `Deactivate` stops it, and `Activate` starts it again. Turn off **Auto Activate** to begin play without it.
- After moving or resizing the box during play, call `UpdatePlacement`.

**From code.** Use `AddSource` and `AddDrain` to place one without a component.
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

- The columns of a box are the ones whose centers are inside it, seen from above.
  Every column must be inside the area, and at least one must be inside the box.
- The height of a box is only used where there are open spaces under the ground, for example under a bridge or in a tunnel:
  - A source adds to one space in each column: the lowest one whose ceiling is above the **middle** of its box.
  - A drain empties **every** space from the bottom to the top of its box. To drain a river and not the bridge over it, or the other way around, keep the box on one side of the ceiling.
  - The spaces are chosen again at every step, so sources and drains follow the ground as it is dug.
- Where a drain overlaps a source, the drain wins.
- To remove one early, keep the Id that `AddSource` or `AddDrain` returns and call `RemoveSource` or `RemoveDrain`.
  An owner that is destroyed is noticed after the next frame that advances the world, so its source or drain works for one more frame at most. A component removes its own right away.

## Drawing the water

Fudo gives the water, and the game decides how it looks.
This section shows how to set it up. How the textures are made is in [How drawing the water works](HowDrawingWorks.md).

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

### Under bridges and in tunnels

The surface texture only holds the water on top of the highest solid cell. The water under it, for example under a bridge or in a cave, is drawn by a component of the plugin:

1. Add a `UFudoLowerWaterSurfaceComponent` to the actor that draws the water, next to the `UFudoWaterParametersComponent`.
2. Set its `Material` to the material of the water. It gets the same parameters as above, so both surfaces look the same.
3. Add the parameter `FudoWaterOtherHeights` (Texture Object) to the material, and multiply the opacity by the result of a Custom node with the code below.
   Give the node these three inputs, with the names that the code uses:
   - `OtherHeights`: the parameter `FudoWaterOtherHeights`
   - `Location`: Absolute World Position, with the material offsets (the default)
   - `Bounds`: the RGBA output of the parameter `FudoWaterBounds`, since all four values are needed

```hlsl
return FudoWaterIsDrawnByOther(OtherHeights, Location, Bounds) ? 0.0 : 1.0;
```

Once this is set up, every level with the actor draws both surfaces.
The component adds and removes flat meshes as the water flows and the terrain is dug, so nothing has to be changed when a tunnel gets longer.
Without step 3, the surface of the river and the one under the bridge cover each other at the entrance, and a seam is seen there.
The material has to lift each vertex from the height it is at, not from 0, since the meshes are placed near the height of their water.

### Waterfalls

Fudo does not calculate water in the air: water that flows over an edge is at once on the ground below.
`FindWaterfalls` tells where that happens, so the game can draw the falling water there, for example with a mesh or Niagara particles.
It also finds the waterfalls that appear when the terrain is dug.

```cpp
TArray<FFudoWaterfall> waterfalls;
water->FindWaterfalls(100.0, waterfalls);   // Where the water falls 1 m or more
```

Each element is one column wide, and has the middle of the edge, the direction, the speed and the amount of the water, and the height that it falls to.
A wide waterfall has several next to each other. Three things to take care of:

- Thin water that runs down a steep slope counts too, at each step of the ground. Leave out the elements with a small `CubicMetersPerSecond`.
- `Speed` is often higher than that of real water, since the whole drop drives the flow over the edge. Limit it (e.g. to 2 m/s), or the water shoots out far from the edge.
- The water level below goes up and down, so a fall close to `MinDrop` can come and go. Fade it in and out instead of switching it.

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

Niagara systems read the water with `UFudoNiagaraParametersComponent`: the surface texture, the area it covers, and the water under bridges and in tunnels.
To keep floating particles on the water near the shore, blend the four columns around them with `FudoWaterBlendOnSurface`.
See [Using the water and the wind in Niagara](../niagara/Usage.md) for the setup, the shader code and the pitfalls.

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
| `L_FudoNiagara` | A river fed by a source, winding between rocks and under a bridge to a drain, with Niagara leaves floating down it. |
| `L_FudoTunnels` | Water under two bridges, through a channel under a wall into a second pool, and into a tunnel that you dig. |

In play, the left mouse button digs or places stone (the right one switches between the two), and F adds water where the camera looks.

## Limits and troubleshooting

### No water

| Symptom | Cause | What to do |
|---|---|---|
| No water at all (`GetWater` is null) | The level has no `AFudoWaterArea`, or the settings are invalid | Place a water area. Check the log for the settings error. |
| Water added at a location does not appear | The location is outside the area, or the volume is not more than 0 | `EnqueueAdd` returns false and logs why. Check with `IsInArea`. |
| A source or a drain is not placed | Its box reaches outside the area, or is thinner than a column | `AddSource` and `AddDrain` return 0 and log why. Keep the box inside the area and at least a column across. |
| Water added at a location disappears into the ground | The location is below the ground, and there is an open space (e.g. a cave) there | Use a location on the ground or above it. |

### Where the water flows

| Symptom | Cause | What to do |
|---|---|---|
| Water flows through the level as if it were not there | The level was not captured into the terrain | Cover it with `AFudoCaptureArea`s with a solid material. Meshes need simple collision, must not be movable, and must block WorldDynamic (see [Capturing the level](../terrain/Usage.md#capturing-the-level)). |
| Water flows through a thin wall | The wall is thinner than a column and was missed | Captured walls thinner than a cell fill every column they touch, so check that the wall has simple collision and is inside a capture area. A thin wall that leans can still have openings: make its collision at least one cell thick. |
| A river on a slope is thin and fast | Nothing slows shallow water more than deep water without friction | Set `WaterBottomFriction` to about 0.013. |
| Water piles up at the top of a river | `WaterFlowDamping` limits how much water can flow down a slope | Lower `WaterFlowDamping`, for example to 0.1. Waves in deep water then take longer to calm down. |
| Water stops at an invisible wall | It reached the edge of the water area | Make the area larger. |
| Water does not flow under a bridge or through a tunnel | It is less than one open cell high, narrower than a column, or below the bottom of the water area, or there is no terrain below it | Make it larger, make the area deeper, or put terrain below it: the bed of the river has to be captured or placed too. |
| Changed meshes are not reflected | The terrain was baked, or captured when play began | Bake again (`AFudoBakedTerrain`), or edit the terrain at runtime with `UFudoTerrain`. |

### How the water looks

| Symptom | Cause | What to do |
|---|---|---|
| Water flows under a bridge or through a tunnel, but is not seen there | The surface texture only holds the water on top of the highest solid cell | Add a `UFudoLowerWaterSurfaceComponent` to the actor that draws the water (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)). |
| A seam is seen at the entrance of a tunnel | The material does not hide the surface where the other one is drawn | Use `FudoWaterIsDrawnByOther` in the material (see [Under bridges and in tunnels](#under-bridges-and-in-tunnels)). |
| The water under the ground is missing in some places, with holes at the entrances | There are more than 1024 surfaces (about one for each water chunk with water under the ground), which the log reports | Make the wet passages fewer, or the columns larger. |

### Floating and speed

| Symptom | Cause | What to do |
|---|---|---|
| Floating bodies fall through the floor | The floor exists only as Fudo terrain | Give the level real collision. Fudo terrain is not a physics collider. |
| The world runs slower than real time | Frames take longer than `MaxStepsPerFrame` steps | Make the area smaller, the columns larger, or `StepsPerSecond` lower. |

## Work in progress

- **Ripples**: telling where something touched the water, and drawing ripples there.
