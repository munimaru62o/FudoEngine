# How the water works

English | [日本語](HowItWorks.ja.md)

This page explains how Fudo calculates the water on the ground and under it.
To use the water in Unreal Engine, see [Using the water](Usage.md).

The details of each function are in the comments of the headers. This page gives the ideas and how the parts fit together,
and [In the code](#in-the-code) lists where each of them is.

- [Overview](#overview)
- [Columns and layers](#columns-and-layers)
  - [A column](#a-column)
  - [Water under the ground](#water-under-the-ground)
- [Virtual pipes](#virtual-pipes)
  - [Stability](#stability)
  - [Friction and rivers](#friction-and-rivers)
  - [Pipes between layers](#pipes-between-layers)
- [One step](#one-step)
  - [The top layers and the lower ones](#the-top-layers-and-the-lower-ones)
  - [Leaving out dry chunks](#leaving-out-dry-chunks)
- [Ground from the terrain](#ground-from-the-terrain)
  - [When the ground changes](#when-the-ground-changes)
- [The area and its edges](#the-area-and-its-edges)
- [The water at a position](#the-water-at-a-position)
- [Drawing the water](#drawing-the-water)
  - [On top of the ground](#on-top-of-the-ground)
  - [Under the ground](#under-the-ground)
  - [Where the surfaces meet](#where-the-surfaces-meet)
  - [Particles under the ground](#particles-under-the-ground)
  - [When the textures are written](#when-the-textures-are-written)
- [Floating objects](#floating-objects)
- [In the code](#in-the-code)

## Overview

Fudo calculates the state of the world and hands it to the game. How the water looks is up to the game, which draws it from what Fudo gives.

```mermaid
flowchart TB
    subgraph UE["Unreal Engine (the plugin)"]
        Subsystem["UFudoWorldSubsystem<br/>advances the world in fixed steps"]
        WaterObject["UFudoWater<br/>adds and reads water (cm)"]
        Parameters["UFudoWaterParametersComponent<br/>gives the water to materials"]
        LowerSurface["UFudoLowerWaterSurfaceComponent<br/>draws the water under the ground"]
        Niagara["UFudoNiagaraParametersComponent<br/>gives the water to particles"]
        Buoyancy["UFudoBuoyancyComponent<br/>floats physics bodies"]
    end
    subgraph Core["Fudo core (meters, no Unreal types)"]
        World["World (FudoWorld)<br/>builds the modules, orders the step"]
        Terrain["Terrain (FudoTerrain)<br/>cells of materials"]
        Water["Water (FudoWater)<br/>columns and layers of water"]
        Updater["WaterGroundUpdater<br/>terrain to ground and open spaces"]
    end
    Subsystem --> World
    WaterObject --> Water
    Parameters --> WaterObject
    LowerSurface --> WaterObject
    Niagara --> WaterObject
    Buoyancy --> WaterObject
    World --> Terrain
    World --> Water
    World --> Updater
    Updater -- reads --> Terrain
    Updater -- sets the ground and the spaces under it --> Water
```

- The core does not know Unreal Engine. The plugin converts between centimeters and meters, and the axes are the same (Z up).
- The water does not read the terrain. The world has a coupling rule (`WaterGroundUpdater`) that asks the terrain for the open spaces of each column
  and gives them to the water. The water only knows the ground height of each column and the spaces under it.

## Columns and layers

The water is made of columns, and each column of one or more layers. This section is about what is kept for them.

### A column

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

### Water under the ground

A column can have more than one open space, for example on a bridge and under it. Each space holds its own **layer** of water:

- The **top layer** stands on the ground, the highest solid cell of the column, and is open to the sky. Every column has one.
- Each open space under the ground is a **lower layer** with a floor and a ceiling, for example under a bridge, in a tunnel or in a cave.

Inside a layer, the water reaches from its floor up to its level without a gap. This keeps the calculation 2D and fast.

| Value of a lower layer | Unit | Meaning |
|---|---|---|
| Floor, ceiling | m | The heights that the space is open between. |
| Depth | m | How deep the water is on the floor. It can be more than the height of the space (see [Pipes between layers](#pipes-between-layers)). |

The top layers are kept in grids, with one value for each column. Most columns have no lower layer, so the lower ones are kept in a list for each chunk instead,
and a level without bridges and tunnels pays almost nothing for them.

Water that falls through the air (a waterfall) is not calculated, and neither is air that is trapped under a ceiling.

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
| `FlowDamping` (1/s) | How fast a flow that nothing drives loses its speed. With 0 and no friction, waves never settle. With 0.5, the water is about flat after a minute. |
| `BottomFriction` | How strongly the ground slows the water, without a unit. See [Friction and rivers](#friction-and-rivers). With 0 there is none. |
| Gravity | How strongly a difference of the water levels pushes the water. One value for the whole world (in Unreal Engine, the gravity of the level), so the water and the physics agree. |

### Stability

If a step is too long, the water overshoots the level it moves toward, by more at each step.
Creating the water fails if the settings allow that:

```
courant = √(gravity × PipeDepth) × StepSeconds ÷ CellSize      (how many columns a wave crosses in one step)
courant² < (1 + kept) ÷ 4      (with a small margin)
```

The limit depends only on the settings, not on the water, so water that passes the check stays stable.
With the gravity of the Earth, a column of 1 m, a `PipeDepth` of 1 m and a `FlowDamping` of 0.5, a step can be up to about 0.22 s.
A stronger damping lowers the limit. Friction does not change it, since it only weakens the flows.

### Friction and rivers

The pipes do not know how deep the water is, so without friction nothing slows shallow water more than deep water:
a river on a slope runs thin and fast. `BottomFriction` adds the friction of the ground.
For a flow of `q` (m³/s for each meter of width) through water of the depth `h`:

```
change of q per second = −BottomFriction × PipeDepth × q × |q| ÷ h³
```

`h` reaches from the higher ground of the two columns up to the higher water level.
A river settles where the friction is as strong as the slope, so its depth follows from its flow:

```
depth = ∛(BottomFriction × q² ÷ (gravity × slope))      (with little FlowDamping)
```

- For example, 0.5 m³/s for each meter of width down a slope of 1 % is about 0.32 m deep with a `BottomFriction` of 0.013.
  The flow is known, so the speed follows too: 0.5 ÷ 0.32, about 1.6 m/s. A different `PipeDepth` changes neither of them.
- `FlowDamping` slows deep and shallow water alike. On a slope it limits the flow for each meter of width:

  ```
  largest flow = gravity × PipeDepth × slope ÷ FlowDamping
  ```

  With a `PipeDepth` of 1 m, a slope of 1 % and a `FlowDamping` of 0.5, that is about 0.2 m³/s. More water than that piles up at the top of the river.
  So a river needs a low `FlowDamping`, but then waves in deep water take longer to calm down, since friction hardly slows deep water.
- The friction is calculated from the flow that is left after the step, so it can stop a flow but never turn it around, however shallow the water is.

### Pipes between layers

Water flows between two layers of neighboring columns if they are open to each other at some height.
So the river on the open ground flows into the layer under a bridge, and out again on the other side.

Where there are lower layers, a side between two columns can have several pipes, one for each pair of layers that are open to each other:

```mermaid
flowchart LR
    River["River, 3 m deep<br/>(top layer)"] -- "0.5 m of water passes:<br/>1/5 of the width" --- Deck["On the bridge, 2.5 m high<br/>(top layer)"]
    River -- "2 m of water pass:<br/>4/5 of the width" --- Under["Under the bridge, open up to 2 m<br/>(lower layer)"]
```

- The pipes of a layer on one side divide the width of that side between them, by how deep the water is where it passes through each of them.
  If these depths add up to more at the layer at the other end, its sum counts.
  So the pipes of a layer are never wider together than the side, and the limit of the step above holds for any shape of the terrain.
- A pipe that no water reaches gets no width. So a bridge above the water does not slow the river under it.
- The widths are found again at each step. A pipe that gets narrower loses the part of its flow that went through the width it lost, so its water does not get faster.
- Each pipe works like the one between two columns, with its share of the width.
  For the friction, `h` is at most the height at which the two layers are open to each other.

**Under pressure.** Water in a full tunnel presses against its ceiling. A layer keeps this pressure as extra depth, more than its height:
floor + depth is the level that the water would rise to if the ceiling were not there.
So water rises on the other side of a tunnel that goes down and up again.
The price is that a full tunnel holds more water than would really fit in it. If its ceiling is dug away, the surface rises there for a moment and then spreads.

## One step

The world advances in fixed steps (for example 30 per second). In each step:

```mermaid
flowchart LR
    A["Terrain edits<br/>are applied"] --> B["The ground and the spaces<br/>under it are updated"] --> C["Water is added<br/>(queued commands)"] --> S["Sources add water,<br/>drains empty columns"] --> D["Water flows"]
```

The water flows in five stages. They are the same for all layers. Each stage reads only what the stages before it wrote, so the result does not depend on the order in which the chunks are visited.

| Stage | Reads | Writes | What it does |
|---|---|---|---|
| 1. Update the flows | levels at the two ends of each pipe, the flow | the flow | A higher level on one side pushes the flow toward the other side. The old flow keeps part of its speed. |
| 2. Friction | floors and depths at the two ends of each pipe, the flow | the flow | The ground slows the flow, far more where the water is shallow. Skipped if `BottomFriction` is 0. |
| 3. How much can leave | depth, flows on the four sides | a share for each layer (0 to 1) | If the flows would take more water out of a layer than it has, they are scaled down to what it has. |
| 4. Limit the flows | flows, shares | flows | Each flow is scaled by the share of the layer it comes from. |
| 5. Move the water | depth, flows on the four sides | depth | The water that the flows bring in minus what they take out. |

Stages 3 and 4 keep every depth at 0 or more, and the total amount of water does not change (apart from rounding).

### The top layers and the lower ones

Each stage runs for all top layers first, as if there were nothing under them, and then for the lower layers.
The second part also corrects the top layers that are joined to a lower one, for example the river in front of a bridge:
the pipe to the next top layer gets only its share of the width, and the water that flows to and from the lower layer is counted too.
So the grids of the top layers stay simple and fast, and only the few columns at the entrances need more work.

### Leaving out dry chunks

No water can leave a dry column. So a chunk is left out of the step if it and the chunks around it are dry, and the result is exactly the same.
This is decided at the start of each step, for the top layers and for the lower ones on their own.
Chunks where the water stands still are calculated like all others.

## Ground from the terrain

The terrain is a 3D grid of cells, each with a material and how much of it is filled from its bottom.
The ground of a water column is the top of the highest **solid** cell under it,
and the open spaces between the solid cells below that are its lower layers.

```mermaid
flowchart LR
    Edit["A terrain edit<br/>changes some chunks"] --> Changed["The world finds the<br/>changed terrain chunks"]
    Changed --> Over["The water chunks<br/>over them"]
    Over --> Heights["Ground height of each column:<br/>the highest solid top in it,<br/>or the floor of the area.<br/>And the open spaces under it"]
    Heights --> Set["Given to the water"]
```

- The terrain finds the open spaces. The coupling rule only decides which columns need them again and gives them the result.
- A space needs at least one cell of height that is completely open. Its ceiling is always at the boundary of a cell.
- The space under the lowest solid cell is not a layer, since it has no floor in the terrain. Otherwise a hole dug through the ground would let the water spread under all of it.
  So a river under a bridge needs some terrain as its bed: without any, the bridge is a wall down to the floor of the area.
- Nothing below the floor of the area has water, also not a cave or a tunnel.
- A column may be larger than the terrain cells. Then it covers several of them, and a height is open only if it is open in **all** of them.
  So water never leaks through a wall thinner than a column, but a ditch or a tunnel narrower than a column may carry no water.
  The same size for both is best.
- Only the water chunks over terrain chunks that changed are calculated again (the terrain keeps a revision number for each change).

### When the ground changes

No water is lost when the terrain changes:

| Change | What happens to the water |
|---|---|
| The ground under the water rises or sinks (no lower layers) | The depth stays the same, so the water rises or falls with the ground. Terrain placed in a lake lifts the water around it. |
| A bridge is placed in the water | The space under it is filled first, and the rest stays on top. |
| A bridge is removed | The water on it and under it add up. |
| A tunnel is filled in | Its water is pushed out into the spaces it was joined to. |

Where there are lower layers in the chunk or next to it, the water is handed over in these steps:

1. The flows of the pipes are taken out, with the heights that each pipe was open at.
2. A space that is filled in pushes its water out into the layers it was joined to. Spaces that are filled in together do this together,
   so the water leaves a long tunnel at its ends. A space that is closed in on all sides gives its water to the layer above it.
3. The water of the other layers goes to the new layers that are open at some of the same heights. The lowest is filled first.
4. The pipes are made again, and each flow goes on in the lowest pipe on its side that is open at some of the same heights.
   Where there is none, the flow stops, but its water stays.

## The area and its edges

The water exists only in an **area**: a rectangle of chunks, all created with the world.
Dry chunks cost almost nothing in a step (see [Leaving out dry chunks](#leaving-out-dry-chunks)).
The same goes for writing the surface texture (see [When the textures are written](#when-the-textures-are-written)).
But every column takes up memory, so the area should still be only as large as needed.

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

## The water at a position

Things that float, or effects on the water, need the water at any position, not only at the centers of the columns.
If they took the value of the column they are in, it would jump when they cross from one column to the next.
So the water at a position is blended from the four columns whose centers are around it.

Where a column has several [layers](#water-under-the-ground), the height of the position chooses one: the lowest layer whose ceiling is above it.
A position on a bridge gives the water there, and one under it the water under it. A position in the ground belongs to the layer above it.
From the columns around it, only the water in layers that are open to that layer at some height is blended.
A column without such a layer (the wall of a tunnel) counts as dry, like a cliff next to open water.
So the water goes on smoothly from a river to under a bridge, and does not mix with the water on the bridge.

<img src="images/surface-blend.svg" alt="Blending the four columns around a position" width="468">

| Value | How it is blended |
|---|---|
| Depth, velocity | From all four columns, by how near their centers are (bilinear). They fall to 0 toward dry columns. |
| Water level | Only from the wet columns, weighted by nearness × wetness. **Wetness** is the depth divided by `FullyWetDepth` (5 mm), from 0 to 1. |

- The level comes only from wet columns, so it stays flat up to the shore instead of rising toward the ground of a dry column (for example a cliff next to the water).
  When almost none of the four columns is wet, it moves smoothly toward the levels of all of them. Every weight changes smoothly, so the level does not jump.
- The values can still jump in two places: at the entrance of a tunnel with water on the hill right next to it (that water is open to the river outside, but not to the tunnel),
  and near a ceiling where its height changes.
- A column that does not exist (past the edge of the area) has no weight, and the others are blended without it.
- Outside the area there is no water at all, which is different from a dry place.

## Drawing the water

Fudo gives the water to the game as textures. The water on top of the ground and the water under it have their own,
since a texture seen from above has only one place for each column.

### On top of the ground

The surface texture has one pixel for each column of the area. It holds the top layer:

| Channel | Value |
|---|---|
| R | Water level (cm). Where it is dry, the height of the ground. |
| G | Depth (cm) |
| B, A | Velocity along X and Y (cm/s) |

The shader file `FudoWater.ush` has functions for materials that read it, for example to lift a mesh to the water level and hide it where it is dry.
It counts a column as wet from the same `FullyWetDepth` as the blending above, so the shore that is drawn and the shore that things float on agree.
The way it finds the level near the shore is different (it looks at the column of the vertex and the eight around it), so the two can differ a little there.

### Under the ground

The water of the lower layers is put together into **surfaces**, and each surface gets a flat mesh and a square part (a **tile**) of a second texture.
They are found for each chunk:

1. Start at a lower layer that is in no surface yet, and go on from column to column through the lower layers that water can pass between.
2. Add the open water in front of the entrances, 3 columns far (see [Where the surfaces meet](#where-the-surfaces-meet)).
3. Leave the surface out if there is no water in it or right next to it.
4. In the walls around it, go on flat with the level of the columns next to them, so the surface ends inside the wall.
   The hill beside the entrance of a tunnel counts as a wall too. The water on it, for example from rain, is drawn by the surface of the top layer.

The first two depend only on the ground, so what they find is kept until the ground there changes.
The other two are done again after the steps of a frame, for the chunks where the water in or near the surfaces can have changed.

- A surface has one layer for each column. Where a passage goes over itself, like a spiral, it is divided into several, and a line can be seen where they meet.
- A tile has some columns around the chunk too, so the surfaces of neighboring chunks meet at the same level.
- In a full tunnel, the surface is drawn at the ceiling.
- At most 1024 surfaces are drawn.

### Where the surfaces meet

The surface of the top layer and that of the lower layers meet in the open water, 3 columns in front of an entrance, and not at the entrance itself.
Under a bridge, the top layer is the dry deck, so a surface drawn from it would fade out toward the entrance. A little in front of it, both have the same values.

For each column, Fudo also gives the heights that the other surface draws at, and the material hides itself there. Otherwise the two would cover each other.

### Particles under the ground

A particle knows only its position, so it has to find the surface that has the water there.
Another texture tells, for each column of the area, which pixels of the tiles have its water (up to three, at different heights),
and each of these pixels has the heights that belong to it. A place in the ground belongs to the nearest water over or under it,
so a particle that is a little inside a wall or a ceiling does not lose the water.

### When the textures are written

A texture is made when something first asks for it. After that, it is written after the steps of a frame:

| Texture | Has | Written |
|---|---|---|
| Surface texture | The top layer of each column | Around the chunks whose water can have changed |
| Heights for the surface texture | Where the lower surfaces draw in each column | When the ground changes, or when something starts or stops drawing the lower surfaces |
| Tiles: water, heights | The lower surfaces | All tiles, when the water in or near one of the surfaces can have changed |
| Pixels of each column | Where to find a column in the tiles | When a surface comes, goes or changes its columns, or the ground changes |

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

## In the code

In the order that is easiest to read:

| To see | Read |
|---|---|
| The formulas of the [pipes](#virtual-pipes) and of each [stage](#one-step) | [`WaterFlow.h`](../../Libraries/FudoWater/src/WaterFlow.h) |
| The stages for the top layers | [`TopWater.cpp`](../../Libraries/FudoWater/src/TopWater.cpp) |
| Which chunks are [left out](#leaving-out-dry-chunks) | [`WaterChunkActivity.h`](../../Libraries/FudoWater/src/WaterChunkActivity.h) |
| The whole step, and what the water offers to others | [`WaterMain.cpp`](../../Libraries/FudoWater/src/WaterMain.cpp) (`Water::Step`), [`Water.h`](../../Libraries/FudoWater/include/fudo/water/Water.h) |
| The [lower layers](#water-under-the-ground) and the [pipes between layers](#pipes-between-layers) | [`LowerWaterLayers.h`](../../Libraries/FudoWater/src/lower/LowerWaterLayers.h), [`LowerWaterLayers.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterLayers.cpp) |
| The stages for the lower layers | [`LowerWater.cpp`](../../Libraries/FudoWater/src/lower/LowerWater.cpp) |
| The [ground from the terrain](#ground-from-the-terrain) | [`WorldWaterGroundUpdater.cpp`](../../Libraries/FudoWorld/src/rules/WorldWaterGroundUpdater.cpp) |
| What happens to the water [when the ground changes](#when-the-ground-changes) | [`LowerWaterHandover.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterHandover.cpp) (`ChangeGround`) |
| The [water at a position](#the-water-at-a-position) | [`WaterMain.cpp`](../../Libraries/FudoWater/src/WaterMain.cpp) (`Water::FindSurface`), [`WaterSurfaceBlend.h`](../../Libraries/FudoWater/src/WaterSurfaceBlend.h) |
| How the [lower surfaces](#under-the-ground) are found | [`LowerWaterSurfaceFinder.h`](../../Libraries/FudoWater/src/lower/LowerWaterSurfaceFinder.h), [`LowerWaterSurfaces.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterSurfaces.cpp) |
| The [textures](#when-the-textures-are-written) | [`FudoTopWaterTextures.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoTopWaterTextures.cpp), [`FudoLowerWaterTextures.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoLowerWaterTextures.cpp) |
| The meshes of the lower surfaces | [`FudoLowerWaterSurfaceComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Rendering/FudoLowerWaterSurfaceComponent.cpp) |
| The shader functions | [`FudoWater.ush`](../../Integrations/Unreal/Fudo/Shaders/FudoWater.ush), [`FudoWaterColumns.ush`](../../Integrations/Unreal/Fudo/Shaders/FudoWaterColumns.ush) |
| The [floating objects](#floating-objects) | [`FudoBuoyancyComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Physics/FudoBuoyancyComponent.cpp) |
