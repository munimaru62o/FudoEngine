# Using the wind

English | [日本語](Usage.ja.md)

This page shows how to use the wind of Fudo in Unreal Engine: what to place in a level, the settings, and how to read and change the wind.
To see how the wind is calculated, read [How the wind works](HowItWorks.md).

https://github.com/user-attachments/assets/239e52dd-3de1-4790-9468-8956da7f4522

*The wind blows over a wall, a hill and a pocket, and white streaks read it from Fudo. The wall, the hill and the pocket are ordinary meshes.*

- [What you get](#what-you-get)
- [Quick start](#quick-start)
- [Settings](#settings)
- [Reading and changing the wind](#reading-and-changing-the-wind)
- [Particles (Niagara)](#particles-niagara)
- [Units and axes](#units-and-axes)
- [Sample maps](#sample-maps)
- [Limits and troubleshooting](#limits-and-troubleshooting)

## What you get

- Wind in the air of a box in the level: an ambient wind blows in from its sides, and goes over and around the ground.
- The ground comes from the level itself, through the same Fudo terrain as the water: the wind slows down in front of a wall, stalls behind a hill, and stops at a wall thinner than a wind cell.
- Digging or building up the terrain at runtime changes the wind: a hole dug through a wall lets it through.
- The wind at any location, from C++ and Blueprint.
- Forces that pull the wind toward a velocity in a box, for example the air blown out of a vent, and stay until they are removed.
- The wind as a volume texture for Niagara and materials.

## Quick start

```mermaid
flowchart LR
    subgraph Level
        WindArea["AFudoWindArea<br/>where the wind is,<br/>and the ambient wind"]
        Capture["AFudoCaptureArea<br/>which part of the level<br/>becomes terrain"]
        Effects["Your actor with Niagara<br/>+ UFudoNiagaraParametersComponent"]
    end
    Subsystem["UFudoWorldSubsystem<br/>(created with the game world)"]
    WindArea --> Subsystem
    Capture --> Subsystem
    Subsystem --> Wind["UFudoWind"]
    Wind --> Effects
```

| Step | What to do |
|---|---|
| 1. Settings | Set the wind settings in Project Settings > Plugins > Fudo (see [Settings](#settings)). The terrain settings and a materials DataTable are needed too, as for the water. |
| 2. Wind area | Place an `AFudoWindArea` and scale its box over the air where the wind should be, a little larger than the place to watch. Set its `AmbientWind`, the wind that blows in from its sides. |
| 3. Terrain | Place one or more `AFudoCaptureArea`s over the landscapes and meshes the wind should go around, and give them a solid material. |
| 4. Look at it | Turn on the debug view (console: `Fudo.Debug.ShowWind 1` for an arrow in each wind cell. See [Debug views](../debug/Usage.md)). |
| 5. Use it | Read the wind with `UFudoWind::FindVelocity`, or give it to Niagara (see [Particles (Niagara)](#particles-niagara)). |

The wind does not push physics bodies by itself. To push something, read the wind where it is and add a force in your own code.

## Settings

Project Settings > Plugins > Fudo. The values of the sample project are a good start.

| Setting | Sample | Meaning |
|---|---|---|
| `WindCellSize` | 4 m | The edge of one wind cell. A power of two, not smaller than `TerrainCellSize`. The wind is calculated in 3D, so each cell costs far more than a column of water: a few meters is typical. |
| `WindChunkShift` | 3 | A chunk has 2^shift cells along each axis (3 → 8 × 8 × 8). The area is made of whole chunks. |
| `WindPressureIterations` | 20 | How many times each calculation evens out the air (1 to 1000). More let the wind go around obstacles and follow a new ambient wind across more cells, and cost more. |
| `WindStepSeconds` | 0.5 s | How often the wind is calculated. It is rounded to a whole number of steps (`StepsPerSecond`), and the wind of the last calculation is kept in between. Longer times cost less, and respond more slowly to a new ambient wind or to digging. |

The level has no wind (and the error is logged) if the settings are invalid. The terrain and the water still work.

`AFudoWindArea`:

| Part | Meaning |
|---|---|
| Box | The area is every wind chunk with a cell whose center is inside the box, so it can reach past the box by up to one chunk. It must be at least one cell thick along each axis, and have at most 2^18 cells (for example 64 × 64 × 64). |
| `AmbientWind` | The wind that blows in from the sides when play begins (cm/s), until `UFudoWind::EnqueueSetAmbientWind` changes it. |

- The cells at the sides of the area hold the ambient wind, and the wind right next to them is less real, so make the box a little larger than the place to watch.
- Every cell of the area is calculated each time, whether it is in open air or in the ground, so make the area only as large as needed.
- A level has at most one wind area.

## Reading and changing the wind

Get the wind from the subsystem. It is null if the level has no `AFudoWindArea`.

```cpp
UFudoWind* wind = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWind();
if (wind != nullptr)
{
    const FVector velocity = wind->FindVelocity(GetActorLocation());   // cm/s
}
```

| Function of `UFudoWind` | Use |
|---|---|
| `FindVelocity(Location)` | The wind at a location (cm/s), blended smoothly from the cells around it. The ambient wind outside the area, and zero inside a wind cell that the terrain fills completely. |
| `IsInArea(Location)` | Whether a location is inside the area. |
| `EnqueueSetAmbientWind(Velocity)` | Changes the ambient wind, for example when the weather changes. It blows in from the sides from the next calculation. |
| `GetAmbientWind()` | The ambient wind of the last calculation. |
| `AddForce(Owner, Box, Velocity, Rate)`, `RemoveForce(ForceId)` | Places a force that pulls the wind in a box toward a velocity, and removes it. |
| `GetVelocityTexture()`, `GetVelocityBounds()` | The wind as a volume texture, and the area it covers (see [Particles (Niagara)](#particles-niagara)). |

All of them are also Blueprint nodes (category Fudo | Wind), and are safe to call at any time: after the game world ends, they do nothing and return the values they return on failure.
The exception is the velocity texture: once it is made, it is kept with the last wind, and `GetVelocityTexture` and `GetVelocityBounds` still return it and its area.

The wind is calculated only every `WindStepSeconds`, so what `FindVelocity` returns changes in steps over time.
Smooth it in your own code if something needs a wind that changes smoothly.

### Forces

A force pulls the wind in a box toward a velocity at every calculation, until it is removed.
Like the sources of the water, each force has an **owner**, and it is removed when the owner is destroyed.

```cpp
void AMyVent::BeginPlay()
{
    Super::BeginPlay();
    if (UFudoWind* wind = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWind(); wind != nullptr)
    {
        // Blow the air in the box of this actor upward at 5 m/s, until this actor is destroyed
        wind->AddForce(this, GetComponentsBoundingBox(), FVector(0.0, 0.0, 500.0), 2.0f);
    }
}
```

- The cells of a force are the ones whose centers are inside its box. Every cell must be inside the area, and at least one must be inside the box,
  so make the box at least one wind cell across.
- `Rate` (1/s) is how fast the wind is pulled. At 2, the gap to the velocity shrinks to about 37% in 0.5 seconds without anything else in the way.
- The air keeps even, so the air around the box is drawn in on one side and blown out on the other.
  Where the air cannot flow freely (for example in a closed room), the wind in the box stays slower than the velocity.
- Where forces overlap, both pull, and the wind ends up between their velocities.
- An owner that is destroyed is noticed after the next frame that advances the world.

`AFudoSampleFan` in the sample project is a complete example.

## Particles (Niagara)

`UFudoNiagaraParametersComponent` (module FudoNiagara) gives the wind to the Niagara systems of its actor that have these user parameters:

| User parameter | Type | Value |
|---|---|---|
| `FudoWindVelocity` | Texture | The volume texture of the wind: R, G and B are the wind along X, Y and Z (cm/s) at the center of each cell |
| `FudoWindBoundsMin` | Position | The corner of the area with the smallest X, Y and Z (cm) |
| `FudoWindBoundsSize` | Vector | The size of the area (cm) |

Sample `FudoWindVelocity` with a Volume Texture Sample data interface in a GPU emitter at this UVW:

```
(Particles.Position - FudoWindBoundsMin) / FudoWindBoundsSize
```

The texture blends the centers of the cells, while `FindVelocity` blends their faces, so the two can differ a little.
Outside the area, the texture gives the cells at its nearest side, which are close to the ambient wind but not exactly it.
The setup of the component, and the pitfalls of reading textures in Niagara, are the same as for the water (see [Particles (Niagara)](../water/Usage.md#particles-niagara) of the water).

## Units and axes

| | Unreal Engine (this page, the plugin) | Fudo core |
|---|---|---|
| Length | cm | m |
| Velocity | cm/s | m/s |
| Rate of a force | 1/s | 1/s |
| Axes | Z up, X forward, Y right | the same |

Settings in Project Settings are in meters, like the core, and say so in their names or units.

## Sample maps

In the [FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) project:

| Map | What it shows |
|---|---|
| `L_FudoWind` | The wind over a hill and a wall, drawn as arrows by the debug view. |
| `L_FudoNiagara` | In the north, the ambient wind blows over a long wall, a hill and a pocket open to the wind, and a fan adds a gust near the ground. Leaves and white streaks drift with it. |

In play, the left mouse button digs and the right one places a material, so a hole can be dug through a wall to let the wind through.

## Limits and troubleshooting

| Symptom | Cause | What to do |
|---|---|---|
| No wind at all (`GetWind` is null) | The level has no `AFudoWindArea`, it has more than one, or the area or the settings cannot be used | Check the log for the reason. |
| The wind passes through a mesh | The mesh was not captured into the terrain | Cover it with an `AFudoCaptureArea` with a solid material. Meshes need simple collision, must not be movable, and must block WorldDynamic. |
| A narrow gap in a wall lets through only a weak wind | A face of a wind cell is open only as much as the terrain leaves it, and the wind is spread over the whole cell | Use smaller wind cells, at a higher cost. |
| A force is not placed | Its box reaches outside the area, or has no wind cell center inside | `AddForce` returns 0 and logs why. Keep the box inside the area and at least a cell across. |
| The wind near the sides of the area looks wrong | The cells at the sides hold the ambient wind | Make the area larger than the place to watch. |
| The wind takes long to go around a new obstacle | Each calculation evens out the air only a few cells away | Raise `WindPressureIterations`, or shorten `WindStepSeconds`. |
| The frames where the wind is calculated are slow | Every cell of the area is calculated at once | Make the area smaller, the cells larger, or `WindPressureIterations` lower. See [Profiling](../profiling/Usage.md) to measure it. |
