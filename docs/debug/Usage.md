# Debug views

English | [日本語](Usage.ja.md)

The Unreal plugin draws the state of the Fudo world in the level: the terrain cells, the water, its flow, and the wind.
Fudo has no drawing of its own for the game. These views are for seeing what it computed, while making a level or a feature.

They are in the module FudoDebug, which is left out of shipping builds.

## What you get

| Console variable | What it shows |
|---|---|
| `Fudo.Debug.ShowTerrain` | Every filled terrain cell as a cube, colored by its material (the `Color` of the materials table) |
| `Fudo.Debug.ShowWater` | The water on each column as a box from the ground to the water level, colored by depth |
| `Fudo.Debug.ShowWaterFlow` | The flow of the water on each wet column as an arrow just above the water level, colored by speed |
| `Fudo.Debug.ShowWind` | The wind in each cell as an arrow that points where the air goes, colored by speed |

Each can be turned on alone or together with the others.

### Water

![The water of a pool and the flow after its dam opened, as boxes colored by depth](images/water-depth.jpg)

`Fudo.Debug.ShowWater`: the deeper, the darker the blue.
Orange is water thinner than the depth from which a column counts as fully wet (`fudo::water::FullyWetDepth`, 5 mm).
It shows where floating things will stop.

![The same water with arrows of its flow](images/water-flow.jpg)

`Fudo.Debug.ShowWaterFlow`: the arrows point where the water flows.
Columns too thin to see get no arrow.

Both also show the water under the ground, e.g. under a bridge or in a tunnel (see [Water under the ground](../water/HowItWorks.md#water-under-the-ground)).
Its boxes are hidden by the ground, so its surface is also outlined, one square for each column in the same color as its box.
The outlines and the arrows there are drawn over everything, so they can be seen through the ground.
In a full tunnel, the boxes end at the ceiling, but their color is that of the whole depth, with the pressure.

### Wind

![The wind over a hill and a wall, as arrows in every cell](images/wind-arrows.jpg)

`Fudo.Debug.ShowWind`: one arrow in each cell of the wind's grid, also in the air above the ground.
The wind slows down and turns in front of the wall and behind the hill.
To set up the wind, see [Using the wind](../wind/Usage.md).

### Colors of the arrows

The arrows of the flow and the wind are colored and sized by their speed:

| Speed | Color |
|---|---|
| Slow | Light blue |
| The reference speed | White |
| Twice the reference speed or faster | Red |

The reference speed of the wind is the speed of the ambient wind of its area, so white is the wind as it blows in, and the colors show where it speeds up or stalls.
When the ambient wind is slower than 1 cm/s, or there is none, it is 100 cm/s, like the reference speed of the water.
The arrows get longer up to twice the reference speed, and are never longer than a cell, so they do not overlap.
Air or water that barely moves gets no arrow.

## Quick start

1. Play a level with a Fudo world (for example a level of FudoSampleUnreal).
2. Open the console (`~` by default) and type:

   ```
   Fudo.Debug.ShowWater 1
   ```

3. Type `Fudo.Debug.ShowWater 0` to hide it again.

## Reading and changing

From C++ or Blueprints, `UFudoDebugSubsystem` sets the same console variables:

| Function | Console variable |
|---|---|
| `SetShowTerrain(bool)` | `Fudo.Debug.ShowTerrain` |
| `SetShowWater(bool)` | `Fudo.Debug.ShowWater` |
| `SetShowWaterFlow(bool)` | `Fudo.Debug.ShowWaterFlow` |
| `SetShowWind(bool)` | `Fudo.Debug.ShowWind` |

A value typed in the console takes priority: after a variable is set there, these functions no longer change it.
For example, an actor in a level can turn on the views it needs when play begins, and the console can still override them.

A module that calls them has to depend on FudoDebug only outside shipping builds
(in its `Build.cs`, when `Target.Configuration` is not `Shipping`), and leave out the calls with `#if !UE_BUILD_SHIPPING`.

## Limits

- A view shows the current state as soon as it is turned on. After that, it is updated after each frame in which the Fudo world stepped, not between steps.
- The cubes and boxes are instanced meshes, and the arrows and outlines are lines. A large area with small cells has many of them, and can slow the editor down.
- The arrows and outlines of the water under the ground look paler than those on top of it at the same speed or depth, so do not compare the colors of the two.
- The cubes and boxes do not cast shadows or affect distance fields, so particles that collide with distance fields pass through them.
- Shipping builds have no debug views and no console.
