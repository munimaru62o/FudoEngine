# How Fudo works

English | [日本語](HowItWorks.ja.md)

This page explains how the parts of Fudo fit together: the layers, one step of the world, and how the terrain, the water and the wind affect each other.
How each of them works is on the page of its topic: [the terrain](terrain/HowItWorks.md), [the water](water/HowItWorks.md) and [the wind](wind/HowItWorks.md).
They all stand on the same [grid](grid/HowItWorks.md).
To start using Fudo, see [Getting started](GettingStarted.md).

- [Overview](#overview)
- [Layers](#layers)
- [One grid, many fields](#one-grid-many-fields)
- [One step](#one-step)
- [Edits and reads](#edits-and-reads)
- [Coupling rules](#coupling-rules)
- [In Unreal Engine](#in-unreal-engine)
- [Determinism](#determinism)

## Overview

Fudo computes the state of the world and hands it to the game. It does not draw anything for the game: the game draws the state the way it wants.
The only drawing Fudo has itself is a set of debug views.

```mermaid
flowchart LR
    Scene["The level<br/>(landscapes, static meshes)"] -- "captured or baked" --> Terrain
    Game["The game<br/>(C++, Blueprint)"] -- "edits" --> World
    subgraph Fudo["Fudo world"]
        World["World<br/>orders the step"]
        Terrain["Terrain"]
        Water["Water"]
        Wind["Wind"]
        World --> Terrain
        World --> Water
        World --> Wind
    end
    Water -- "reads" --> Uses["Materials, Niagara,<br/>physics bodies"]
    Wind -- "reads" --> Uses
```

- The terrain comes from the level: the collision of landscapes and static meshes is turned into cells when play begins, or baked in the editor.
- The game changes the world (digs, builds, adds water or wind) and reads it at any location.
- The plugin hands the water and the wind to materials, Niagara systems and physics bodies, so the scene of the game shows them.

## Layers

Fudo is split into a core, which does not depend on any game engine, and a plugin that adapts it to Unreal Engine.

```mermaid
flowchart TB
    subgraph Plugin["Unreal Engine plugin"]
        Runtime["FudoRuntime<br/>subsystem, settings, capture, water and wind objects"]
        Others["FudoDebug, FudoEditor,<br/>FudoNiagara, FudoShaders"]
    end
    subgraph Core["Core (C++20, no Unreal types)"]
        World["FudoWorld<br/>builds the world, orders the step, couples the modules"]
        Terrain["FudoTerrain<br/>cells of materials, edits, saving"]
        Water["FudoWater<br/>water"]
        Wind["FudoWind<br/>wind"]
        Base["FudoCore<br/>coordinates, grids, change tracking, commands, materials"]
    end
    Others --> Runtime
    Runtime --> World
    World --> Terrain
    World --> Water
    World --> Wind
    Terrain --> Base
    Water --> Base
    Wind --> Base
```

- Every dependency points down, one way. **FudoTerrain, FudoWater and FudoWind do not know each other**: only FudoWorld, above them, connects them.
  So each of them can be built and tested alone, and a new field can be added without changing the others.
- The core works in meters, with the axes of Unreal Engine (Z up, X forward, Y right). The plugin converts centimeters to meters and back,
  so no Unreal types or units get into the core.
- The core is built and tested with CMake, apart from Unreal Engine. In the plugin, its sources are compiled as one module, `FudoEngine`.
- The modules of the plugin:

| Module | What it does |
|---|---|
| FudoRuntime | The subsystem that runs the world, the settings, capturing the level, the water and wind objects for C++ and Blueprint, the water texture for materials, drawing the water under bridges and in tunnels, floating bodies |
| FudoNiagara | The water and the wind for Niagara systems |
| FudoShaders | The shader functions for materials (`FudoWater.ush`) and for Niagara (`FudoWaterColumns.ush`) |
| FudoDebug | The debug views. Left out of shipping builds |
| FudoEditor | Baking the terrain, and adding the materials table to the cook |

## One grid, many fields

The terrain, the water and the wind are **fields on grids of cells with a common origin**.
Each field chooses the size of its cells, and the grids of the terrain and the water are split into chunks of cells.
Because the origin is the same, a cell of one field can always find the cells of another field at the same place.

| Field | Grid | Each cell holds |
|---|---|---|
| Terrain | 3D cells | A material, and how much of the cell it fills from its bottom. Chunks are created only where something is placed |
| Water | 2D columns, seen from above | The ground height, the depth, and the flows to the next columns. Also for each open space under the ground, e.g. under a bridge |
| Wind | 3D cells | The velocities on its faces, and how much of it the terrain fills and how open its faces are |

- The size of the cells and of the chunks are settings, and they are powers of two, so a position finds its cell and chunk with simple arithmetic.
- The water and the wind cells must not be smaller than the terrain cells. The same size as the terrain gives the most detail to the water.
- The water and the wind exist only in an area (a box) that is created with the world. The terrain has no such limit.

How a position finds its cell, how the values are kept, and how grids of different sizes line up is on its own page: [How the grid works](grid/HowItWorks.md).

## One step

The world advances in **fixed steps** (for example 30 per second), not in the time of each frame.
One step does these, in this order:

```mermaid
flowchart LR
    A["1. Apply the edits<br/>to the terrain"] --> B["2. Pass the terrain's changes<br/>to the water and the wind"] --> C["3. Advance<br/>the water"] --> D["4. Advance the wind<br/>(once every few steps)"]
```

1. **The edits** that were queued since the last step are applied to the terrain.
2. **The coupling rules** pass what changed in the terrain to the water (the height of the ground and the open spaces under it) and to the wind (what blocks it). See [Coupling rules](#coupling-rules).
3. **The water** flows for one step.
4. **The wind** advances, but only once every few steps (`WindStepSeconds`), as it costs far more than the water. The obstacles are updated at every step anyway,
   so the wind sees the latest terrain when it advances.

The water and the wind see the terrain of this step, after its edits. So a hole dug in this step is already a hole for the water that flows in it.

The time of each of these parts can be measured: see [Profiling](profiling/Usage.md).

## Edits and reads

**Edits are commands.** Digging, placing, adding water or setting the wind does not change the world right away:
the command is checked and queued, and applied in the next step:
the terrain's at the start of the step, the water's when the water flows, and the wind's when the wind next advances.

- Whatever calls the edits, and in whatever order during a frame, the world changes only at step boundaries,
  so a module never sees another module halfway through a change.
- The edits go through the world, which checks them in one place (for example that a material is registered) before they are queued.

**Reads are read-only.** The game reads the modules through the world, which gives them out read-only,
for example the water at a location, or the cells of a terrain chunk.

**Changes are tracked with revision numbers.** Each change of the terrain gets the next revision number of the terrain.
A reader keeps the last revision it saw, and asks for the chunks that changed since then.

- Each reader keeps its own revision, so any number of readers can follow the same terrain, and reading never changes anything for the others.
  (A "dirty flag" that is cleared when read would work for only one reader.)
- If too many chunks changed since a reader's last look, it is told to rebuild everything instead of getting the list.
- The coupling rules and the terrain debug view both read the terrain this way, so an edit costs only the chunks it touched.
- The water works in a similar way: it keeps the revision at which each of its chunks last changed, so what draws it reads only the chunks whose water can have changed.

## Coupling rules

The modules do not read each other. The connections are **coupling rules** in FudoWorld, each with one job:

| Rule | From | To |
|---|---|---|
| `WaterGroundUpdater` | The terrain | The ground height of each water column (the top of the solid terrain under it), and the open spaces under the ground |
| `WindObstacleUpdater` | The terrain | How much of each wind cell is solid, and how open each of its faces is |

- A rule asks the module that owns the answer, and hands the result to the other module.
  For example, the ground height comes from the terrain, which knows its own cells. The water only knows the ground height of each column and the spaces under it.
- A rule updates only what is over the terrain chunks that changed (see [Edits and reads](#edits-and-reads)).
- The world creates a rule only when it has both of its modules. A world can have any of the modules: a world without terrain has water on a flat floor,
  and a world without water has no ground rule.

This is how fields are meant to be added: a new field (for example heat) is a new library next to FudoWater and FudoWind, which does not know the others,
and its effects on them (warm air rises, fire burns the terrain) are new rules in FudoWorld.

## In Unreal Engine

The plugin runs one Fudo world for each game world, in a world subsystem (`UFudoWorldSubsystem`).

```mermaid
flowchart TB
    Begin["Play begins"] --> Settings["Read the settings<br/>and the materials table"] --> Areas["Find the areas in the level<br/>(capture, water, wind)"] --> Create["Create the Fudo world"]
    Create --> Tick["Each frame: run the steps<br/>that fit in the frame's time"] --> Update["Refresh the water and wind objects,<br/>then tell that the world stepped"]
    Update --> Tick
```

- **Creating the world:** when play begins, the subsystem converts the settings (Project Settings > Plugins > Fudo) and the materials table into the desc of the world.
  It finds the areas in the level: `AFudoCaptureArea` for the terrain (or its baked terrain), `AFudoWaterArea` and `AFudoWindArea`.
  If the settings are not valid, the reason is logged, and either the world or the part that the setting is for is not created.
- **Each frame:** the time of the frame is added up, and the world runs as many fixed steps as fit in it, up to `MaxStepsPerFrame`.
  A remainder shorter than one step is kept for the next frame.
  If the frame reaches `MaxStepsPerFrame` with a step or more still left, that time is dropped, so a slow frame does not make the next frames slower too.
  After the steps, the water and wind objects (`UFudoWater`, `UFudoWind`) refresh what they give out, and the subsystem broadcasts `OnStepped`.
- **Reading:** the components that hand Fudo to the scene (the water texture, Niagara, floating bodies) read the water and wind objects,
  which convert centimeters and meters.

See [Using the terrain](terrain/Usage.md), [Using the water](water/Usage.md), [Using the wind](wind/Usage.md)
and [Using the water and the wind in Niagara](niagara/Usage.md) for each part.

## Determinism

The same build, starting from the same world (the same settings, terrain and areas) and given the same edits at the same steps, gives the same results.

- The world advances in fixed steps, and the edits are applied only at step boundaries, in the order they were queued.
- The calculation of a step does not depend on the order in which chunks are visited: each part reads only what the parts before it wrote.
- No result depends on the order of a hash container. Where an order matters, it is kept in an array.
- The speed of the machine does not change what a step computes, only how many steps fit in a frame.
  In a game, though, a slow machine drops time (see [In Unreal Engine](#in-unreal-engine)), and an edit made by a player goes into whichever step comes next,
  which can differ from machine to machine. Two plays give the same world only if their edits go into the same steps,
  for example when the edits are recorded with their steps and played back.

Different builds (for example the editor and a packaged game, or different compilers) may give slightly different floating-point results.
