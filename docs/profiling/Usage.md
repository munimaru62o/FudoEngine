# Measuring where the time goes

English | [日本語](Usage.ja.md)

Each step of a Fudo world is split into parts (the terrain edits, the water, the wind, and the parts of each),
and the world tells a profiler when each part begins and ends.
In Unreal, the plugin passes them to the stat system and to Unreal Insights, so the time of each part can be seen while the game runs.

## In Unreal

### stat Fudo

Type this in the console while playing:

```
stat Fudo
```

It lists each part with how long it took in the frame and how many times it ran.
A frame can run several steps of the world (up to `MaxStepsPerFrame` in the project settings), and their times add up.
The wind may advance only on some steps (see `WorldDesc::StepSeconds`), so `Fudo Wind Step` and the parts in it can come and go.
`Fudo Wind Obstacles` runs at every step.
`Fudo Water Textures` is not a part of a step: after the steps of a frame, the plugin writes the water that changed into the textures that show it.
`Fudo Wind Texture` is the same for the wind. It comes only in the frames in which the wind advanced, and only if something uses the texture (for example Niagara).

### Unreal Insights

The parts are also CPU events in the timeline of Unreal Insights, nested as they run:

```mermaid
flowchart LR
    A[Fudo World Step] --> B[Fudo Terrain Edits]
    A --> C[Fudo Water Ground]
    A --> D[Fudo Wind Obstacles]
    A --> E[Fudo Water Step]
    A --> F[Fudo Wind Step]
    E --> E1[Fudo Water Flows]
    E --> E2[Fudo Water Move]
    F --> F1[Fudo Wind Advect]
    F --> F2[Fudo Wind Divergences]
    F --> F3[Fudo Wind Pressure]
    F --> F4[Fudo Wind Velocities]
```

To record them, start the game or the editor with the CPU channel on (for example `-trace=default,cpu`),
or turn on the CPU channel in the Trace menu of the editor, then open the trace in Unreal Insights.
The timeline shows which frames are slow, for example the frames where the wind runs.

Both are left out of shipping builds.

## Outside Unreal

A host gives `fudo::world::WorldDesc::Profiler` two functions, one for the begin of a part and one for its end.
The functions and their context must stay valid while the world exists.
They are called on the thread that runs the part, so they have to be thread-safe if the world is ever stepped on more than one thread,
and keep the parts open on each thread apart: `EndScope` ends the part that began last on its own thread, not on any thread.
