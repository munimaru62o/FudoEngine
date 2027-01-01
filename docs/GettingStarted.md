# Getting started

English | [日本語](GettingStarted.ja.md)

This page goes from opening the sample project to putting terrain, water and wind into a level of your own.
Each step links to the page of its topic for the details.

- [Requirements](#requirements)
- [Trying the sample](#trying-the-sample)
- [Adding Fudo to your project](#adding-fudo-to-your-project)
- [Settings and materials](#settings-and-materials)
- [Terrain, water and wind in your level](#terrain-water-and-wind-in-your-level)
- [Next steps](#next-steps)

## Requirements

- Unreal Engine 5.9 on Windows (Win64). Other versions and platforms are not supported yet.
- Visual Studio with the C++ game development workload. The plugin is C++ source code, so it is built with your project.

## Trying the sample

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) is an Unreal Engine project with levels that show each part of Fudo.
It is the quickest way to see what Fudo does before adding it to a project of your own.

1. Clone FudoSampleUnreal. Its assets are stored with Git LFS, so Git LFS is needed too.
2. Run `python Tools/sync_deps.py` in it (Python 3.8 or later and git). This puts the Fudo plugin into `Plugins/Fudo/`.
3. Generate the project files from `FudoSample.uproject`, build, and open the project.
4. Press Play in the default level, `L_FudoNiagara`.

In play, fly with WASD and the mouse. The left mouse button digs the terrain or places stone, and the right one switches between the two.
F adds water where you look. The README of the sample lists every level and control, and `L_FudoSandbox` is the level to try editing in.

## Adding Fudo to your project

1. Download `Fudo-<version>.zip` from the [Releases](https://github.com/munimaru62o/FudoEngine/releases) page of FudoEngine.
   The "Source code" archives that GitHub adds to every release cannot be used as the plugin directly.
2. Extract it into the `Plugins` folder of your project, so that the plugin is at `Plugins/Fudo/Fudo.uplugin`.
3. Generate the project files and build. The plugin is enabled once it is in `Plugins`, and it enables Niagara, which it uses.

The plugin is source code, so the project has to be a C++ project.
A Blueprint-only project becomes one when a C++ class is added to it (Tools > New C++ Class).

To use Fudo from C++, add `FudoRuntime` to the dependencies of your module in its `Build.cs`.
The debug views (`FudoDebug`) are left out of shipping builds, so depend on that module only outside them:

```csharp
PrivateDependencyModuleNames.Add("FudoRuntime");
if (Target.Configuration != UnrealTargetConfiguration.Shipping)
{
    PrivateDependencyModuleNames.Add("FudoDebug");
}
```

Blueprints need none of this: the Fudo nodes are under the `Fudo` category.

To use the latest commit of FudoEngine instead of a release, use the script of the sample:
copy `Tools/sync_deps.py` and `fudo-deps.json` from FudoSampleUnreal into your project, and run `python Tools/sync_deps.py`.
It assembles the plugin from FudoEngine into `Plugins/Fudo/`, and pins the commit in `fudo-deps.lock.json`.
To move to a newer commit later, run `python Tools/sync_deps.py --update`.
See the README of the sample for its commands.

## Settings and materials

Fudo is set up in Project Settings > Plugins > Fudo.
They are saved in `Config/DefaultFudo.ini`. The values of the sample can be used as a base: copy [the sample's file](https://github.com/munimaru62o/FudoSampleUnreal/blob/main/Config/DefaultFudo.ini), or set them by hand.
Its `MaterialsTable` points to the sample's table, so set it to yours afterwards.

1. Make a DataTable of `FFudoMaterialRow`, with the empty material (Id 0, for example air) and at least one solid material (one that holds water and blocks the wind, for example stone, with `bIsSolid` on).
   Set it as `MaterialsTable`. See [Materials](terrain/Usage.md#materials).
   The table of the sample, `DT_FudoMaterials`, can be brought over with Migrate (right-click it in the Content Browser > Asset Actions > Migrate).
2. Set the size of the cells of the terrain, the water and the wind.
   See the settings of the [terrain](terrain/Usage.md#settings), the [water](water/Usage.md#settings) and the [wind](wind/Usage.md#settings).

Fudo starts with the game world when the settings are valid.
When a setting is not valid, the reason is logged, and either Fudo or the part that the setting is for (for example the wind) does not start.

## Terrain, water and wind in your level

**Terrain.** Place an `AFudoCaptureArea` over the landscapes and static meshes that should become terrain, and give it a solid material.
When play begins, it turns what is in its box into cells. The meshes need simple collision.
See [Using the terrain](terrain/Usage.md).

**Water.** Place an `AFudoWaterArea` and scale its box over the place where water can be. Then add a Fudo Water Source component to an actor inside the area, and water comes out of its box while playing.
To add water once instead, for example in the level Blueprint, get the Fudo World Subsystem, get its water, and call Enqueue Add
with a location in the area and a volume in cubic meters. See [Using the water](water/Usage.md).

**Wind.** Place an `AFudoWindArea` over the air where the wind should be, a little larger than the place to watch, and set its `AmbientWind`.
See [Using the wind](wind/Usage.md).

**Look at it.** Press Play and turn on the debug views from the console:
`Fudo.Debug.ShowTerrain 1`, `Fudo.Debug.ShowWater 1` and `Fudo.Debug.ShowWind 1`. See [Debug views](debug/Usage.md).

Fudo does not draw anything for the game by itself: it computes the state of the world, and the game draws it.
The water can be drawn with your own material, and the water and the wind can be given to Niagara particles.
See [Drawing the water](water/Usage.md#drawing-the-water) and [Using the water and the wind in Niagara](niagara/Usage.md).

## Next steps

| Topic | For users | How it works |
|---|---|---|
| Overall | | [How Fudo works](HowItWorks.md) |
| Grid | | [How the grid works](grid/HowItWorks.md) |
| Terrain | [Using the terrain](terrain/Usage.md) | [How the terrain works](terrain/HowItWorks.md) |
| Water | [Using the water](water/Usage.md) | [How the water works](water/HowItWorks.md) |
| Wind | [Using the wind](wind/Usage.md) | [How the wind works](wind/HowItWorks.md) |
| Drawing | [Drawing the water with a material](water/Usage.md#drawing-the-water)<br>[Using the water and the wind in Niagara](niagara/Usage.md) | [How drawing the water works](drawing/HowItWorks.md) |
| Debug views | [Seeing the terrain, the water and the wind](debug/Usage.md) | |
| Profiling | [Measuring where the time goes](profiling/Usage.md) | |
