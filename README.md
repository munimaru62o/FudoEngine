# FudoEngine

Fudo is a real-time simulation engine that handles water, wind, heat and terrain on a common grid of cells.
The goal is a world where simple systems affect each other and produce results nobody scripted:
a forest fire makes an updraft that turns the wind and the fire with it,
or rain wears down the terrain until a river changes its course.

The name is the Japanese word *fūdo* (風土), the climate and land of a place, written with the characters for wind and earth.

https://github.com/user-attachments/assets/71e9f6d7-0292-4c00-9a93-dab9349f017a

*Leaves float down a river that Fudo computes on terrain captured from ordinary meshes in Unreal Engine.
Fudo gives the water and the wind to Niagara, and Unreal Engine draws everything.*

> **Status: early development.** This is a personal project for learning and for working out the design.
> Terrain, surface water and wind work so far, in the core and in the Unreal plugin, and reach Niagara particles.
> The API changes without notice, and there are no releases.

## What it is

Fudo computes the state of the world and hands it to the game. Drawing that state is up to the game.
The only drawing Fudo has itself is a set of debug views.

- **The core** is plain C++20 that does not depend on any game engine. It is built and tested with CMake.
- **The Unreal plugin** adapts the core to Unreal Engine: units, settings, materials from a DataTable, and debug views.

## What works today

- Terrain made of material cells, stored in chunks that are created only where something is placed.
  Each cell also holds how high it is filled, so the ground can rise in small steps instead of whole cells
- Edits queued as commands (one cell or a box of cells) and applied at fixed time steps
- Tracking of changed chunks, so a reader updates only what changed
- Picking cells along a line segment
- Water that flows on the surface, and follows the terrain as it is dug or built up, with sources and drains that stay until removed
- Wind in a 3D grid that keeps the air even, with an ambient wind that blows in from the edges,
  the terrain blocking it face by face (so a thin wall stops it), and forces that pull it toward a velocity in a box
- Unreal: capturing the collision of landscapes and static meshes into the terrain, so water flows along an ordinary level.
  The highest cell of each column is filled as high as the surface, so slopes do not become steps of whole cells
- Unreal: baking that terrain in the editor, so the game does not capture the level when it starts
- Unreal: the water as a texture (level, depth and velocity of each column), for materials that draw it:
  a component that gives it to the materials of an actor (`UFudoWaterParametersComponent`),
  and shader functions that read it in a Custom node (`/Plugin/Fudo/FudoWater.ush`)
- Unreal: a component that makes a physics body float on the water and be carried by its flow (`UFudoBuoyancyComponent`)
- Unreal: wind in an area placed in the level (`AFudoWindArea`), read at any location from C++ and Blueprint (`UFudoWind`)
- Unreal: the water and the wind for Niagara systems, as user parameters (`UFudoNiagaraParametersComponent`), for example for leaves carried by the river and blown by the wind
- Unreal: a world subsystem usable from C++ and Blueprint, and debug views that show the cells and the water as boxes colored by depth, and the flow of the water and the wind as arrows
- Unreal: the time of each part of a step, in `stat Fudo` and in Unreal Insights

## Planned

1. Heat, updrafts and fire
2. Rain and erosion

## Documentation

| Topic | For users | How it works |
|---|---|---|
| Water | [Using the water](docs/water/Usage.md) | [How the water works](docs/water/HowItWorks.md) |
| Debug views | [Seeing the terrain, the water and the wind](docs/debug/Usage.md) | |
| Profiling | [Measuring where the time goes](docs/profiling/Usage.md) | |

## Layout

| Folder | Contents |
|---|---|
| `Libraries/FudoCore` | Coordinates, chunked grids, change tracking, command queue, materials |
| `Libraries/FudoSim` | The simulations: water flowing on the surface, and wind |
| `Libraries/FudoTerrain` | The terrain, its edit commands, and storing it as bytes |
| `Libraries/FudoWorld` | The entry point for a host: creates the modules, advances them step by step, and passes changes between them |
| `Integrations/Unreal/Fudo` | The Unreal Engine plugin |
| `tests` | Tests of the core (Catch2) |
| `docs` | Documentation: how to use each part, and how it works |

Dependencies only go down: `FudoWorld` uses `FudoSim` and `FudoTerrain`, and all of them use `FudoCore`. `FudoSim` and `FudoTerrain` do not know each other.

## Using it in Unreal Engine

The plugin needs the core's sources inside its folder, so it does not build straight from this repository.
[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) is an Unreal Engine 5.9 project with a script that puts the two together.
It is the easiest way to try Fudo. Only Windows (Win64) is supported for now.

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

## License

[MIT](LICENSE). Third-party software is listed in [THIRD_PARTY_LICENSE](THIRD_PARTY_LICENSE).
