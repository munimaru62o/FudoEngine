# How the water works

English | [日本語](HowItWorks.ja.md)

This page explains how Fudo calculates the water on the ground and under it.
How it is given to what draws it is on its own page: [How drawing the water works](HowDrawingWorks.md).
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
  - [Letting still water rest](#letting-still-water-rest)
- [Ground from the terrain](#ground-from-the-terrain)
  - [When the ground changes](#when-the-ground-changes)
- [The area and its edges](#the-area-and-its-edges)
- [The water at a position](#the-water-at-a-position)
- [Floating objects](#floating-objects)
- [What takes time](#what-takes-time)
- [What is simplified](#what-is-simplified)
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

<img src="images/layers.svg" alt="A side view of a river that flows under a bridge and through a tunnel, with the top layers and the lower layers in two colors" width="640">

On a bridge, the top layer is the water on the deck, and the river under it is a lower layer. In front of the bridge, the same river is the top layer.

Inside a layer, the water reaches from its floor up to its level without a gap. This keeps the calculation 2D and fast.

| Value of a lower layer | Unit | Meaning |
|---|---|---|
| Floor, ceiling | m | The heights that the space is open between. |
| Depth | m | How deep the water is on the floor. It can be more than the height of the space (see [Pipes between layers](#pipes-between-layers)). |

The top layers are kept in grids, with one value for each column. Most columns have no lower layer, so the lower ones are kept in a list for each chunk instead,
and a level without bridges and tunnels pays almost nothing for them.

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

For example, a column of 1 m × 1 m with 0.1 m of water has 0.1 m³. Its flows are 3 m³/s toward +X and 1.5 m³/s toward +Y, and a step is 1/30 s:

| | Toward +X | Toward +Y | Together in one step |
|---|---|---|---|
| The flows after stage 2 | 3 m³/s | 1.5 m³/s | 4.5 ÷ 30 = 0.15 m³, more than the column has |
| Stage 3: the share | | | 0.1 ÷ 0.15 = 2/3 |
| Stage 4: the flows × the share | 2 m³/s | 1 m³/s | 3 ÷ 30 = 0.1 m³, all that the column has |

So the column runs dry, but never below 0. Water that flows in during the same step does not count for the share.

### The top layers and the lower ones

Each stage (the first two together) runs for all top layers first, as if there were nothing under them, and then for the lower layers.
The second part also corrects the top layers that are joined to a lower one, for example the river in front of a bridge:
the pipe to the next top layer gets only its share of the width, and the water that flows to and from the lower layer is counted too.
So the grids of the top layers stay simple and fast, and only the few columns at the entrances need more work.

### Leaving out dry chunks

No water can leave a dry column. So a chunk is left out of the step if it and the chunks around it are dry, and the result is exactly the same.
This is decided at the start of each step, for the top layers and for the lower ones on their own.

### Letting still water rest

Water that has calmed down still has tiny flows, far too slow to see. With a `RestFlow` above 0, a chunk is left out like a dry one when **every** flow in it,
and every flow into it, stays below `RestFlow` (per meter of width) for a second. Its flows become 0, and its depths stay as they are, so no water is lost.

A chunk that rests is calculated again when:

- a flow of at least `RestFlow` reaches it from a chunk next to it
- water is added to it, or a source or a drain changes its water
- its ground or that of a chunk next to it changes

A chunk that rests next to one that does not can still get a little water from it, too slowly to wake it up.
So that this water does not pile up at its edge, such a chunk is also calculated for a second about every 10 seconds.

Unlike leaving out dry chunks, this changes the result a little: the small differences in the level that are left stay, and so does a very thin film of water on a slope.
For example, a pond of 192 m × 192 m with a `RestFlow` of 0.00001 m²/s came to rest after about five minutes.
A step then took about 0.1 ms instead of 2 ms, and no depth was more than 0.01 mm away from that of water that never rests.
Rivers, and water that a source keeps moving, do not rest. With a `RestFlow` of 0, no water does.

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
The same goes for writing the surface texture (see [When the textures are written](HowDrawingWorks.md#when-the-textures-are-written)).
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

## What takes time

- **Chunks with water, and the ones next to them.** Dry ones are [left out](#leaving-out-dry-chunks), so the size of the area matters far less than how much of it is wet.
  Water that stands still takes as long as water that flows, unless it [rests](#letting-still-water-rest).
- **The size of a column.** Columns of half the size are four times as many, and a wave crosses more of them in a step, so the steps may have to be shorter too (see [Stability](#stability)).
- **Lower layers**, only in the chunks that have them.
- **Changes of the ground**, only in the chunks over the terrain that changed, and only in the steps that change it.
- **The textures**, after the steps of a frame (see [When the textures are written](HowDrawingWorks.md#when-the-textures-are-written)).
- **Memory** is taken by every column of the area, wet or dry.

To measure these in a level, see [Measuring where the time goes](../profiling/Usage.md).

## What is simplified

| In Fudo | What follows |
|---|---|
| All water of a layer flows with one velocity, and only sideways. | There are no currents that differ with the depth, and no whirls that pull down. |
| Water reaches from the floor of a layer up to its level without a gap. | A waterfall is not calculated: water that flows over an edge is at once on the ground below. `FindWaterfalls` tells where, to draw it (see [Waterfalls](Usage.md#waterfalls)). |
| Waves travel at a speed set by `PipeDepth`, not by the real depth (see [Virtual pipes](#virtual-pipes)). | They do not slow down where the water gets shallow, as waves at a beach do. |
| A full tunnel keeps its pressure as extra depth (see [Pipes between layers](#pipes-between-layers)). | It holds more water than would really fit in it. |
| Air is not calculated. | Air that is trapped under a ceiling does not keep the water out. |
| The ground takes in no water, and none dries up. | A thin rest of water can stay where a flow has passed. |
| Floating bodies do not push the water. | They make no waves, and the water does not rise around them. |
| The edge of the area is a wall (see [The area and its edges](#the-area-and-its-edges)). | Water piles up there unless a drain takes it out. |

## In the code

The large parts, and what holds them:

```
UFudoWorldSubsystem
├─ World
│  ├─ WaterGroundUpdater         gives the water its ground
│  └─ Water
│     ├─ TopWater                the top layers, in grids
│     ├─ LowerWater              the lower layers and their pipes, in lists
│     └─ LowerWaterSurfaces      the surfaces of the lower layers, to draw them
└─ UFudoWater                    the water for the game, in cm
   ├─ UFudoTopWaterTextures      the textures of the top layers
   └─ UFudoLowerWaterTextures    the textures of the lower layers
```

In the order that is easiest to read:

| To see | Read |
|---|---|
| The formulas of the [pipes](#virtual-pipes) and of each [stage](#one-step) | [`WaterFlow.h`](../../Libraries/FudoWater/src/WaterFlow.h) |
| The stages for the top layers | [`TopWater.cpp`](../../Libraries/FudoWater/src/TopWater.cpp) |
| Which chunks are [left out](#leaving-out-dry-chunks) | [`WaterChunkActivity.h`](../../Libraries/FudoWater/src/WaterChunkActivity.h) |
| Which chunks [rest](#letting-still-water-rest) | [`WaterRest.h`](../../Libraries/FudoWater/src/WaterRest.h) |
| The whole step, and what the water offers to others | [`WaterMain.cpp`](../../Libraries/FudoWater/src/WaterMain.cpp) (`Water::Step`), [`Water.h`](../../Libraries/FudoWater/include/fudo/water/Water.h) |
| The [lower layers](#water-under-the-ground) and the [pipes between layers](#pipes-between-layers) | [`LowerWaterLayers.h`](../../Libraries/FudoWater/src/lower/LowerWaterLayers.h), [`LowerWaterLayers.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterLayers.cpp) |
| The stages for the lower layers | [`LowerWater.cpp`](../../Libraries/FudoWater/src/lower/LowerWater.cpp) |
| The [ground from the terrain](#ground-from-the-terrain) | [`WorldWaterGroundUpdater.cpp`](../../Libraries/FudoWorld/src/rules/WorldWaterGroundUpdater.cpp) |
| What happens to the water [when the ground changes](#when-the-ground-changes) | [`LowerWaterHandover.cpp`](../../Libraries/FudoWater/src/lower/LowerWaterHandover.cpp) (`ChangeGround`) |
| The [water at a position](#the-water-at-a-position) | [`WaterMain.cpp`](../../Libraries/FudoWater/src/WaterMain.cpp) (`Water::FindSurface`), [`WaterSurfaceBlend.h`](../../Libraries/FudoWater/src/WaterSurfaceBlend.h) |
| Where water [falls over an edge](#what-is-simplified) | [`WaterfallFinder.cpp`](../../Libraries/FudoWater/src/WaterfallFinder.cpp) |
| The [floating objects](#floating-objects) | [`FudoBuoyancyComponent.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/Physics/FudoBuoyancyComponent.cpp) |
| Everything about drawing | [How drawing the water works](HowDrawingWorks.md#in-the-code) |
