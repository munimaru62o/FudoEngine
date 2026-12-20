# How the water works

English | [日本語](HowItWorks.ja.md)

This page explains how Fudo calculates the water on the ground, without reading the code.
To use the water in Unreal Engine, see [Using the water](Usage.md).

The details of each function are in the comments of the headers. This page gives the ideas and how the parts fit together.

- [Overview](#overview)
- [Columns](#columns)
- [One step](#one-step)
- [Virtual pipes](#virtual-pipes)
- [The area and its edges](#the-area-and-its-edges)
- [Ground from the terrain](#ground-from-the-terrain)
- [The water at a position](#the-water-at-a-position)
- [Drawing the water](#drawing-the-water)
- [Floating objects](#floating-objects)
- [Limits](#limits)

## Overview

Fudo calculates the state of the world and hands it to the game. It does not draw the water: the game draws it from what Fudo gives.

```mermaid
flowchart TB
    subgraph UE["Unreal Engine (FudoRuntime)"]
        Subsystem["UFudoWorldSubsystem<br/>advances the world in fixed steps"]
        WaterObject["UFudoWater<br/>adds and reads water (cm)"]
        Parameters["UFudoWaterParametersComponent<br/>gives the water to materials"]
        Buoyancy["UFudoBuoyancyComponent<br/>floats physics bodies"]
    end
    subgraph Core["Fudo core (meters, no Unreal types)"]
        World["World (FudoWorld)<br/>builds the modules, orders the step"]
        Terrain["Terrain (FudoTerrain)<br/>cells of materials"]
        Water["Water (FudoSim)<br/>columns of water"]
        Updater["WaterGroundUpdater<br/>terrain to ground heights"]
    end
    Subsystem --> World
    WaterObject --> Water
    Parameters --> WaterObject
    Buoyancy --> WaterObject
    World --> Terrain
    World --> Water
    World --> Updater
    Updater -- reads --> Terrain
    Updater -- sets ground heights --> Water
```

- The core does not know Unreal Engine. The plugin converts between centimeters and meters, and the axes are the same (Z up).
- The water does not read the terrain. The world has a coupling rule (`WaterGroundUpdater`) that asks the terrain for the height of the ground
  and gives it to the water. The water only knows the ground height of each column.

## Columns

The water is a 2D grid seen from above. Each cell of it is a **column**, from the ground up to the water level.

<img src="images/columns.svg" alt="Columns of water" width="576">

| Value | Unit | Meaning |
|---|---|---|
| Ground height | m | The top of the ground under the column. |
| Depth | m | How deep the water is on the column. The water level is the ground height plus the depth. |
| Flow along X | m³/s | The water that flows through the side of the column toward +X, into the next column. Negative if it flows back. |
| Flow along Y | m³/s | The same toward +Y. |

- A column keeps only the flows on its + sides. The flow on its − side belongs to the column before it, so each side between two columns has one flow,
  and the water that leaves one column is exactly the water that enters the other.
- The velocity of the water in a column (m/s) is not kept. It is calculated when it is read:
  the average of the flows on both sides along each axis, divided by the area they pass through (depth × column width).
  It is 0 in columns shallower than 1 mm, where dividing by the depth would give huge speeds.
- Columns are grouped into square chunks (for example 16 × 16 columns). The size of a column and of a chunk are settings.

**One ground per column.** The water in a column reaches from its ground up to its level without a gap.
This keeps the calculation 2D and fast, but water cannot flow under a bridge or into a tunnel below the ground.

## One step

The world advances in fixed steps (for example 30 per second). In each step:

```mermaid
flowchart LR
    A["Terrain edits<br/>are applied"] --> B["Ground heights<br/>of the water are updated"] --> C["Water is added<br/>(queued commands)"] --> S["Sources add water,<br/>drains empty columns"] --> D["Water flows"]
```

The water flows in four stages. Each stage reads only what the stages before it wrote, so the result does not depend on the order in which the chunks are visited.

| Stage | Reads | Writes | What it does |
|---|---|---|---|
| 1. Update the flows | levels of the two columns of each side, the flow | the flow | A higher level on one side pushes the flow toward the other side. The old flow keeps part of its speed. |
| 2. How much can leave | depth, flows on the four sides | a share for each column (0 to 1) | If the flows would take more water out of a column than it has, they are scaled down to what it has. |
| 3. Limit the flows | flows, shares | flows | Each flow is scaled by the share of the column it comes from. |
| 4. Move the water | depth, flows on the four sides | depth | The water that the flows bring in minus what they take out. |

Stages 2 and 3 keep every depth at 0 or more, and the total amount of water does not change (apart from rounding).

## Virtual pipes

The flow between two columns works like water in a pipe that joins them.
The difference of the water levels pushes the water through the pipe, and the water keeps flowing for a while after the levels are equal, so waves can form.

For one side between columns A and B, one step does:

```
flow = flow × kept + (level of A − level of B) × gravity × PipeDepth × StepSeconds
kept = exp(−FlowDamping × StepSeconds)
```

| Setting | Effect |
|---|---|
| `PipeDepth` (m) | How deep the pipe is. Waves travel at √(gravity × `PipeDepth`), whatever the real depth of the water is. Use the typical depth of the water in the game. |
| `FlowDamping` (1/s) | How fast a flow that nothing drives loses its speed. With 0, waves never settle. With 0.5, the water is about flat after a minute. |
| Gravity | One value for the whole world (in Unreal Engine, the gravity of the level), so the water and the physics agree. |

**Stability.** If a step is too long, the water overshoots the level it moves toward, by more at each step.
Creating the water fails if the settings allow that:

```
courant = √(gravity × PipeDepth) × StepSeconds ÷ CellSize      (how many columns a wave crosses in one step)
courant² < (1 + kept) ÷ 4      (with a small margin)
```

The limit depends only on the settings, not on the water, so water that passes the check stays stable.
With the gravity of the Earth, a column of 1 m and a `PipeDepth` of 1 m, a step can be up to about 0.22 s.

## The area and its edges

The water exists only in an **area**: a rectangle of chunks, all created with the world.
Every column of the area is calculated at each step, whether it has water or not, so the area should be only as large as needed.

```mermaid
flowchart LR
    subgraph Area["Area of the water (whole chunks)"]
        C1["chunk"] --- C2["chunk"] --- C3["chunk"]
    end
    Outside["Outside: no water"]
    Area -. "no flow across the edge (a wall)" .- Outside
```

- Water does not flow out of the area, as if there were a wall around it. So the total amount of water only changes when water is added,
  or when sources and drains add and remove it. A drain at the foot of a slope is how a river can keep flowing without filling the area.
- The **floor** of the area is the ground where the terrain has nothing solid above it, for example where nothing was placed or everything was dug away.

## Ground from the terrain

The terrain is a 3D grid of cells, each with a material and how much of it is filled from its bottom.
The ground of a water column is the top of the highest **solid** cell under it.

```mermaid
flowchart LR
    Edit["A terrain edit<br/>changes some chunks"] --> Changed["The world finds the<br/>changed terrain chunks"]
    Changed --> Over["The water chunks<br/>over them"]
    Over --> Heights["Ground height of each column:<br/>the highest solid top in it,<br/>or the floor of the area"]
    Heights --> Set["Given to the water"]
```

- The terrain answers the height of the ground. The coupling rule only decides which columns need it again and gives them the result.
- A column may be larger than the terrain cells. Then it covers several of them, and the **highest** counts.
  So water never leaks through a wall thinner than a column, but a ditch narrower than a column may carry no water.
  The same size for both is best.
- Only the water chunks over terrain chunks that changed are calculated again (the terrain keeps a revision number for each change).
- When the ground of a column changes, its **depth stays the same**: the water rises or falls with the ground.
  This keeps the total amount of water, so terrain placed in a lake lifts the water around it.

## The water at a position

Things that float, or effects on the water, need the water at any position, not only at the centers of the columns.
If they took the value of the column they are in, it would jump when they cross from one column to the next.
So the water at a position is blended from the four columns whose centers are around it.

<img src="images/surface-blend.svg" alt="Blending the four columns around a position" width="468">

| Value | How it is blended |
|---|---|
| Depth, velocity | From all four columns, by how near their centers are (bilinear). They fall to 0 toward dry columns. |
| Water level | Only from the wet columns, weighted by nearness × wetness. **Wetness** is the depth divided by `FullyWetDepth` (5 mm), from 0 to 1. |

- The level comes only from wet columns, so it stays flat up to the shore instead of rising toward the ground of a dry column (for example a cliff next to the water).
  When almost none of the four columns is wet, it moves smoothly toward the levels of all of them. Every weight changes smoothly, so the level never jumps.
- A column that does not exist (past the edge of the area) has no weight, and the others are blended without it.
- Outside the area there is no water at all, which is different from a dry place.

## Drawing the water

The water is given to materials as a texture with one pixel for each column of the area:

| Channel | Value |
|---|---|
| R | Water level (cm). Where it is dry, the height of the ground. |
| G | Depth (cm) |
| B, A | Velocity along X and Y (cm/s) |

The shader file `FudoWater.ush` has functions for materials that read it, for example to lift a mesh to the water level and hide it where it is dry.
It counts a column as wet from the same `FullyWetDepth` as the blending above, so the shore that is drawn and the shore that things float on agree.
The way it finds the level near the shore is different (it looks at the column of the vertex and the eight around it), so the two can differ a little there.

## Floating objects

`UFudoBuoyancyComponent` makes a physics body float and drift with the flow.
The box around the mesh is divided into parts (2 × 2 × 2 by default), and each part has a point at its center.

<img src="images/buoyancy-points.svg" alt="Points of a floating body" width="504">

Every frame, before physics, each point asks the water at its position, and the body gets two forces at that point:

| Force | Size | Effect |
|---|---|---|
| Lift | `Buoyancy` × (weight of the body ÷ number of points) × the part of the point's height under the water | Floats the body. A body that leans rights itself, since the lower side is lifted more. |
| Drag | `WaterDrag` × (mass ÷ number of points) × (velocity of the water − velocity of the point) × the same part | Carries the body with the flow, and calms its bobbing and turning. |

- `Buoyancy` is how many times its weight the water lifts when the whole box is under the water: 1 floats just under the surface, 2 floats half under.
- Both forces scale with the mass, so a heavier body floats and moves the same way.
- A round body floats a little higher than its shape would, since the corners of its box count as part of it.

## Limits

| Limit | Why |
|---|---|
| One ground per column: no water under bridges or in tunnels | Keeps the calculation 2D. Other ways to add later: pipes between distant columns, several grounds per column, or 3D water in small places. |
| Every column of the area is calculated at each step | Simple and predictable. Skipping dry or still chunks, and running chunks in parallel, are possible later. |
| Values are `float` | Half the memory of `double`, and the same type that Unreal Engine and the GPU use. The total amount of water drifts by rounding errors only. |
| Inputs have generous limits (for example ground heights within ±10⁶ m) | Far beyond any real use. Huge values are mistakes, and an error finds them sooner than an overflow does. |
| The same build with the same inputs gives the same result | No randomness, and nothing depends on the order of the chunks. Different compilers or CPUs may round differently. |
| Waves do not come from the wind | The pipes only even out the water levels. Large waves of an open sea are better left to a wave model. |
