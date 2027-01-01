# FudoEngine

English | [日本語](README.ja.md)

Fudo is a real-time simulation engine that handles natural phenomena such as water, wind, heat and terrain on a common grid of cells.
The goal is a world where simple systems affect each other and produce results nobody expected:
a forest fire makes an updraft that turns the wind and the fire with it,
or rain wears down the terrain until a river changes its course.

The name is the Japanese word *fūdo* (風土), the climate and land of a place, written with the characters for wind and earth.

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*A dam opens, and the water carries floating boxes and a log out of the pool.
The pool, the walls and the rocks are ordinary meshes in Unreal Engine, turned into Fudo terrain.
The water is not a precomputed animation: Fudo computes where it flows, so it flows another way if the terrain is dug or built up while the game runs.*

> **Status: early development.**
> Terrain, surface water and wind work so far, in the core and in the Unreal plugin, and reach Niagara particles.
> The first release, [0.1.0](https://github.com/munimaru62o/FudoEngine/releases/tag/v0.1.0), is for Unreal Engine 5.9 on Windows (Win64). The API still changes without notice between releases.

## What it is

Fudo computes the state of the world and hands it to the game. Drawing that state is up to the game.
The only drawing Fudo has itself is a set of debug views.

- **One grid for everything.** The terrain, the water and the wind are cells on grids with a common origin,
  so each part can read the others: the water flows on the terrain, and the terrain blocks the wind.
- **It reacts.** Digging, building, opening a dam or adding a source changes the result while the game runs. Nothing is baked into a flow map.
- **The core** is plain C++20 that does not depend on any game engine. It is built and tested with CMake.
- **The Unreal plugin** adapts the core to Unreal Engine: units, settings, capturing the level, materials, physics, Niagara, and debug views.

## What works today

| | Core | Unreal plugin |
|---|---|---|
| **Terrain** | Material cells in chunks, created only where something is placed<br>Cells filled partly, so the ground rises in small steps<br>Edits as commands, applied at fixed steps<br>Picking cells along a line | Capturing landscapes and static meshes into the terrain (`AFudoCaptureArea`)<br>Baking it in the editor (`AFudoBakedTerrain`)<br>Materials from a DataTable |
| **Water** | Flows on the surface and follows the terrain as it is dug or built<br>Sources and drains that stay until removed | Water area (`AFudoWaterArea`), read and changed from C++ and Blueprint (`UFudoWater`)<br>A texture for materials (`UFudoWaterParametersComponent`, `FudoWater.ush`)<br>Sources and drains as components (`UFudoWaterSourceComponent`, `UFudoWaterDrainComponent`)<br>Floating physics bodies (`UFudoBuoyancyComponent`) |
| **Wind** | A 3D grid that keeps the air even, with an ambient wind<br>Blocked by the terrain face by face, so a thin wall stops it<br>Forces that pull it toward a velocity in a box | Wind area (`AFudoWindArea`), read and changed from C++ and Blueprint (`UFudoWind`)<br>Forces such as a fan as a component (`UFudoWindForceComponent`) |
| **Particles** | | The water and the wind for Niagara systems (`UFudoNiagaraParametersComponent`) |
| **Tools** | Tracking of changed chunks, so a reader updates only what changed | Debug views of the terrain, the water and its flow, and the wind<br>The time of each part of a step in `stat Fudo` and Unreal Insights |

## Trying it in Unreal Engine

The plugin needs the core's sources inside its folder, so it does not build straight from this repository.
The plugin zip on the [Releases](https://github.com/munimaru62o/FudoEngine/releases) page, `Fudo-<version>.zip`, has the two put together: extract it into the `Plugins` folder of a C++ project.
The "Source code" archives that GitHub adds to every release cannot be used as the plugin directly.
[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) is an Unreal Engine 5.9 project with levels that show each part of Fudo.
It is the easiest way to see what Fudo does. Only Windows (Win64) is supported for now.
See [Getting started](docs/GettingStarted.md) for trying the sample and adding Fudo to a project of your own.

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*The default level of the sample: leaves float down a river that winds between rocks, read from Fudo by a Niagara system.*

## Documentation

| Topic | For users | How it works |
|---|---|---|
| Start here | [Getting started](docs/GettingStarted.md) | [How Fudo works](docs/HowItWorks.md) |
| Grid | | [How the grid works](docs/grid/HowItWorks.md) |
| Terrain | [Using the terrain](docs/terrain/Usage.md) | [How the terrain works](docs/terrain/HowItWorks.md) |
| Water | [Using the water](docs/water/Usage.md) | [How the water works](docs/water/HowItWorks.md) |
| Wind | [Using the wind](docs/wind/Usage.md) | [How the wind works](docs/wind/HowItWorks.md) |
| Drawing | [Drawing the water with a material](docs/water/Usage.md#drawing-the-water)<br>[Using the water and the wind in Niagara](docs/niagara/Usage.md) | [How drawing the water works](docs/drawing/HowItWorks.md) |
| Debug views | [Seeing the terrain, the water and the wind](docs/debug/Usage.md) | |
| Profiling | [Measuring where the time goes](docs/profiling/Usage.md) | |

## Planned

1. Heat, updrafts and fire
2. Rain and erosion

## Building the core

Requires CMake 3.25 or later, a C++20 compiler, and Ninja (Windows) or Make (Linux). Catch2 is downloaded while configuring.

```
cmake --preset msvc-dev
cmake --build --preset msvc-dev
ctest --preset msvc-dev
```

| Preset | Use |
|---|---|
| `msvc-dev` | Development on Windows |
| `msvc-ue-compat` | MSVC with compiler settings close to Unreal's |
| `clang-ue-compat` | Clang on Linux with compiler settings close to Unreal's |
| `clang-asan-ubsan` | Clang on Linux with the address and undefined behavior sanitizers |

Run the MSVC presets from a Developer PowerShell, or open the folder in Visual Studio.

## Layout

| Folder | Contents |
|---|---|
| `Libraries/FudoCore` | Coordinates, chunked grids, change tracking, command queue, materials |
| `Libraries/FudoTerrain` | The terrain, its edit commands, and storing it as bytes |
| `Libraries/FudoWater` | The water: how it flows on the ground, under bridges and in tunnels |
| `Libraries/FudoWind` | The wind: how the air moves in a 3D grid |
| `Libraries/FudoWorld` | The entry point for a host: creates the modules, advances them step by step, and passes changes between them |
| `Integrations/Unreal/Fudo` | The Unreal Engine plugin |
| `tests` | Tests of the core (Catch2) |
| `docs` | Documentation: how to use each part, and how it works |

Dependencies only go down: `FudoWorld` uses `FudoTerrain`, `FudoWater` and `FudoWind`, and all of them use `FudoCore`. `FudoTerrain`, `FudoWater` and `FudoWind` do not know each other.

## Use of AI

Fudo is developed with an AI coding tool, [Claude Code](https://claude.com/claude-code).
The author decides the design and its boundaries (the layers, what each module owns, how they are coupled) and the coding rules,
and most of the code and the documentation is written with the AI, following those decisions.

How closely the author has reviewed each part so far:

| Part | Review |
|---|---|
| The core (`Libraries/`) and the plugin, except its debug views | Reviewed |
| The debug views of the plugin (`FudoDebug`) | Roughly reviewed |
| The tests (`tests/`) | Roughly reviewed. They run in CI on every change of the code (MSVC and Clang, with sanitizers) |
| The build, CI and scripts | Roughly reviewed |
| The documentation | Reviewed. The Japanese pages are translated with the AI, then reviewed and edited by the author |

The changes to the plugin are built and tried in Unreal Engine by the author.

## License

Released under the [MIT](LICENSE) license. Third-party software is listed in [THIRD_PARTY_LICENSE](THIRD_PARTY_LICENSE).
