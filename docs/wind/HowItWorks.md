# How the wind works

English | [日本語](HowItWorks.ja.md)

This page explains how Fudo calculates the wind.
To use the wind in Unreal Engine, see [Using the wind](Usage.md).

The details of each function are in the comments of the headers. This page gives the ideas and how the parts fit together.

- [Overview](#overview)
- [Cells and faces](#cells-and-faces)
- [One step](#one-step)
- [Carrying the wind along](#carrying-the-wind-along)
- [Keeping the air even](#keeping-the-air-even)
- [The area and its edges](#the-area-and-its-edges)
- [Obstacles from the terrain](#obstacles-from-the-terrain)
- [Forces](#forces)
- [The wind at a position](#the-wind-at-a-position)
- [In the code](#in-the-code)

## Overview

Fudo calculates the state of the world and hands it to the game. The wind moves nothing by itself: the game reads it, for example to move particles.

```mermaid
flowchart TB
    subgraph UE["Unreal Engine (FudoRuntime)"]
        Subsystem["UFudoWorldSubsystem<br/>advances the world in fixed steps"]
        WindObject["UFudoWind<br/>changes and reads the wind (cm/s)"]
        Niagara["UFudoNiagaraParametersComponent<br/>gives the wind to Niagara"]
    end
    subgraph Core["Fudo core (meters, no Unreal types)"]
        World["World (FudoWorld)<br/>builds the modules, orders the step"]
        Terrain["Terrain (FudoTerrain)<br/>cells of materials"]
        Wind["Wind (FudoWind)<br/>3D grid of air"]
        Updater["WindObstacleUpdater<br/>terrain to obstacles"]
    end
    Subsystem --> World
    WindObject --> Wind
    Niagara --> WindObject
    World --> Terrain
    World --> Wind
    World --> Updater
    Updater -- reads --> Terrain
    Updater -- sets obstacles --> Wind
```

- The core does not know Unreal Engine. The plugin converts between centimeters and meters, and the axes are the same (Z up).
- The wind does not read the terrain. The world has a coupling rule (`WindObstacleUpdater`) that asks the terrain how much of each wind cell is solid
  and how open each of its faces is, and gives that to the wind. The wind only knows these shares.

## Cells and faces

The wind is a 3D grid of cells. The velocities are kept on the **faces** between the cells, not at their centers.

| Value | Unit | Where | Meaning |
|---|---|---|---|
| Velocity along X | m/s | the face toward +X | How fast the air goes through the face. Negative if it goes toward −X. |
| Velocity along Y, Z | m/s | the faces toward +Y, +Z | The same along Y and Z. |
| Solid share | 0 to 1 | the cell | How much of the cell the terrain fills. |
| Open share | 0 to 1 | each face toward +X, +Y, +Z | How much of the face the terrain leaves open. |
| Pressure | | the cell | Used to keep the air even (see [Keeping the air even](#keeping-the-air-even)). Kept between steps. |

- A cell keeps only the faces on its + sides. The face on its − side belongs to the cell before it,
  so each face between two cells has one velocity, and the air that leaves one cell is exactly the air that enters the other.
- With the velocities on the faces, how much air goes in and out of a cell is read directly from its six faces,
  which makes keeping the air even simple and exact.
- The cells fill one box, with no chunks: every cell of it is calculated each time, and a cell finds its neighbors fastest this way (see [One box](../grid/HowItWorks.md#one-box)).

## One step

The world advances in fixed steps (for example 30 per second). The wind costs far more than the water, so it may advance only once every few steps
(`WindStepSeconds`, for example 0.5 s, so once every 15 steps at 30 per second). In between, the wind of the last calculation is kept.

```mermaid
flowchart LR
    A["Terrain edits<br/>are applied"] --> B["Obstacles of the wind<br/>are updated<br/>(every step)"] --> C["The water flows"] --> D["The wind advances<br/>(once every few steps)"]
```

When the wind advances:

| Part | What it does | In the profiler |
|---|---|---|
| 1. Apply the commands | A new ambient wind, and forces placed or removed. | |
| 2. Find the fixed faces | Closed faces get no wind, and the faces at the edge get the ambient wind (see [The area and its edges](#the-area-and-its-edges)). The parts after this leave them as they are. | `Fudo Wind Advect` |
| 3. Carry the wind along | Each face takes the wind from where its air came from (see [Carrying the wind along](#carrying-the-wind-along)). | ″ |
| 4. Pull toward the forces | The faces in the box of each force move toward its velocity (see [Forces](#forces)). | `Fudo Wind Divergences` |
| 5. Measure the imbalance | How much more air flows out of each cell than into it. | ″ |
| 6. Find the pressure | The pressure that would remove the imbalance (see [Keeping the air even](#keeping-the-air-even)). | `Fudo Wind Pressure` |
| 7. Correct the velocities | The difference of the pressure between two cells pushes the air on their face. | `Fudo Wind Velocities` |

Each part reads only what the parts before it wrote, so the result does not depend on the order in which the cells are visited.

## Carrying the wind along

The wind carries itself: the air at a face now is the air that was somewhere upwind a moment ago.
Instead of pushing the air forward, each face looks back:

```mermaid
flowchart LR
    Face["A face"] --> Back["Go back along the wind at the face,<br/>by the wind × StepSeconds"] --> Take["Take the wind there,<br/>blended from the faces around it"] --> New["The new wind of the face"]
```

This is called **semi-Lagrangian advection**. It stays stable however long the step is, since a face only ever takes a wind that already exists somewhere,
so it never grows by itself. The price is that each step blends the faces around, so the small changes in the wind are gradually smoothed out.
And the longer the step, the more roughly the path of the air is followed.

## Keeping the air even

Air does not pile up in one place or thin out in another. After the wind is carried and pulled, it no longer obeys that,
so each step corrects it, in the way of the *stable fluids* of Jos Stam:

1. **The imbalance** of each cell: the air that goes out through its six faces minus the air that comes in,
   each face counted by how open it is.
2. **The pressure** of each cell: higher where air piles up, lower where it thins out.
   It is found by refining every cell from its neighbors, `WindPressureIterations` times.
   The cells are split like a checkerboard, and each half is refined from the other (red-black Gauss–Seidel).
3. **The correction**: the air on each face is pushed from the higher pressure to the lower, which takes away the imbalance.

- Each refinement reaches a cell or two further. With few iterations, the air is kept even near each cell, but a large region takes several steps to respond as a whole,
  for example to go around a new obstacle or to follow a new ambient wind.
- The pressure is kept between steps, and the next step starts from it, so a wind that changes slowly needs few iterations.
- A face that is more open lets the pressure of its neighbor count for more, so the air goes around a wall rather than through it.

## The area and its edges

The wind exists only in an **area**: a box of cells, created with the world.
Its size does not change, and each cell takes memory and time, so the area should be only as large as needed.
Cells in solid ground cost much less than those in open air: no air goes through a closed face, so there is nothing to calculate for it.

```mermaid
flowchart LR
    Outside["Outside:<br/>the ambient wind"] -- "blows in" --> Edge1["Cells at the edge<br/>hold the ambient wind"] --> Inside["Inside:<br/>kept even by the pressure"] --> Edge2["Cells at the edge<br/>(no pressure)"] -- "flows out freely" --> Outside2["Outside"]
```

- The cells with a missing neighbor on any side are the **edge** of the area. Their faces hold the ambient wind.
- Where the ambient wind blows into the area, the faces from the edge into the inside hold it too, so it pushes the air in.
- Where it blows out, the edge has no pressure, so the air flows out freely.
- The wind right next to the edge is less real, so the area should be a little larger than the place to watch.

## Obstacles from the terrain

The terrain is a 3D grid of cells, each with a material and how much of it is filled from its bottom.
A wind cell is a few meters, and covers many terrain cells. It sees them in two ways:

<img src="images/obstacles.svg" alt="Solid shares and open shares of wind cells over the terrain" width="640">

| Share | From the terrain | Used for |
|---|---|---|
| Solid share of a cell | How much of the terrain cells in it are solid. | A cell that is completely solid has no wind when it is read. |
| Open share of a face | The face is seen through, along its axis, across half of the cell on each side of it. It is open as much as nothing solid blocks it. | The air goes through only that much of the face. |

The faces are set apart from the cells, since the two can differ:

- A wall thinner than a wind cell fills little of the cell, but blocks every line through it, so it closes the face next to it.
  The wind stops at it, as at a thick wall.
- A cell filled less than halfway from below leaves its top face open, so the air above the ground is not blocked by a low step.
- A face less open than 0.1% is closed, so a tiny gap in a large wall does not let a jet of air through.

As for the water, the terrain answers the shares (it knows how its cells are filled), and the coupling rule only decides which wind cells need them again.
Only the wind cells over terrain chunks that changed are calculated again, so digging a hole through a wall opens its faces at the next step.

## Forces

A force pulls the wind in a box toward a velocity, at every step until it is removed.
Each face of the cells in the box closes part of the gap to the velocity:

```
share of the gap closed in one step = 1 − exp(−Rate × StepSeconds)
```

So the pull does not depend on how long a step is: with a `Rate` of 2, the gap shrinks to about 37% in 0.5 seconds, in one step or in many.

The pull comes before the air is kept even. So the force does not just set the wind in its box:

- The air around the box is drawn in on one side and blown out on the other, like a fan.
- Where the air cannot flow freely (for example in a closed room), the wind in the box stays slower than the velocity.
- Closed faces and the faces at the edge of the area are not changed by a force.
- Where forces overlap, each pulls in turn, in the order of their Ids, so the same forces give the same result every time.
  In Unreal Engine, the Ids are given in the order the forces are placed, so placing them in another order can change the result.

## The wind at a position

Things in the wind need it at any position, not only on the faces.
If they took the wind of the cell they are in, it would jump when they cross from one cell to the next.

| Reading | How it is blended |
|---|---|
| `FindVelocity` | Each component from the faces of its own axis around the position (trilinear), each face counted by how open it is. So the wind across a closed face weakens smoothly toward it, and is 0 on it, while the wind along it can still blow. Zero in a cell that is completely solid. The ambient wind outside the area. |
| Velocity texture | One texel per cell, with the wind at its center: the average of its two faces along each axis, each counted by how open it is, as for `FindVelocity`. The GPU blends the eight texels around the position, and clamps at the sides of the area. |

The two blend different points (faces or centers), so they can differ a little. Outside the area, the texture gives the cells at its nearest side,
which are close to the ambient wind but not exactly it.

## In the code

In the order that is easiest to read:

| To see | Read |
|---|---|
| The formulas of the [pressure](#keeping-the-air-even) | [`WindMath.h`](../../Libraries/FudoWind/src/WindMath.h) |
| The whole [step](#one-step), and what the wind offers to others | [`WindMain.cpp`](../../Libraries/FudoWind/src/WindMain.cpp) (`Wind::Step`), [`Wind.h`](../../Libraries/FudoWind/include/fudo/wind/Wind.h) |
| The values of the cells, and each part of the step | [`WindField.h`](../../Libraries/FudoWind/src/WindField.h), [`WindField.cpp`](../../Libraries/FudoWind/src/WindField.cpp) |
| The [obstacles from the terrain](#obstacles-from-the-terrain) | [`WorldWindObstacleUpdater.cpp`](../../Libraries/FudoWorld/src/rules/WorldWindObstacleUpdater.cpp) |
| The [wind at a position](#the-wind-at-a-position) | [`WindField.cpp`](../../Libraries/FudoWind/src/WindField.cpp) (`WindField::FindVelocity`), [`WindFaceBlend.h`](../../Libraries/FudoWind/src/WindFaceBlend.h) |
| The velocity texture | [`FudoWind.cpp`](../../Integrations/Unreal/Fudo/Source/FudoRuntime/Private/World/FudoWind.cpp) |
