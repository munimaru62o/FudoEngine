# How the grid works

English | [日本語](HowItWorks.ja.md)

This page explains the grid that the terrain, the water and the wind of Fudo share: how the world is split into cells and chunks,
how a position finds its cell, how the values are kept in memory, and how grids of different sizes fit together.
For what the fields do with it, see [How Fudo works](../HowItWorks.md), [How the terrain works](../terrain/HowItWorks.md), [How the water works](../water/HowItWorks.md)
and [How the wind works](../wind/HowItWorks.md).

The code is in FudoCore (see [In the code](#in-the-code)). The details of each function are in the comments of the headers.

- [Overview](#overview)
- [The size of a grid](#the-size-of-a-grid)
- [From a position to a value](#from-a-position-to-a-value)
- [The values in memory](#the-values-in-memory)
- [Reading neighbors](#reading-neighbors)
- [Grids of columns](#grids-of-columns)
- [Between two grids](#between-two-grids)
- [Following changes](#following-changes)
- [From shapes to cells](#from-shapes-to-cells)
- [Range and precision](#range-and-precision)
- [In the code](#in-the-code)

## Overview

There is one grid in the code, and each field makes its own from it, with its own size of cells.

| Part | What it is |
|---|---|
| **Cell** | A cube of space, the smallest unit. A grid has one value for each cell, for example a material or a pressure. |
| **Chunk** | A cube of cells, for example 16 × 16 × 16. Memory is allocated, and changes are followed, chunk by chunk. |
| **Space** (`GridSpace`) | The size of the cells and of the chunks. Every conversion between positions, cells and chunks takes it. |
| **Grid** (`DenseChunkedGrid`) | The values, for the chunks that were created. |

Cells and chunks are named by whole numbers along X, Y and Z (`CellCoord`, `ChunkCoord`), which can be negative.
The two are different types, so passing a chunk where a cell is expected does not compile.
Which grid a coordinate belongs to is not part of its type: cell (10, 0, 0) of the terrain and cell (10, 0, 0) of the wind are different places.

## The size of a grid

A space has two values, and three rules make every grid line up with every other:

1. **All grids share one origin**, the origin of the world.
2. **The size of a cell is a power of two**, in meters (0.25, 0.5, 1, 2, 4, ...).
3. **A chunk has a power of two of cells along each axis.** The setting is the exponent (`ChunkShift`): 4 means 2⁴ = 16 cells.

So the size of a chunk in meters is a power of two as well, and every boundary of a larger cell or chunk is also a boundary of the smaller ones.
With the settings of the sample:

<img src="images/grid-sizes.svg" alt="The cells and chunks of the terrain, the water and the wind along 32 m" width="640">

A wind cell covers exactly 8 × 8 × 8 terrain cells, and no terrain cell is ever split between two wind cells.

Powers of two also make the arithmetic exact. Dividing a position by the size of a cell only changes the exponent of the floating-point number,
so a position exactly on a boundary is never pushed into the wrong cell by rounding.
Finding the chunk of a cell needs only a bit shift.

The sizes come from the settings, not from the code. The core checks that they follow the rules, and leaves it to the host which sizes make sense for a game.

## From a position to a value

A cell includes its min corner, and its max corner belongs to the next cell. So every position is in exactly one cell.

```mermaid
flowchart LR
    Position["Position (m)"] -- "÷ CellSize,<br/>round down" --> Cell["Cell"]
    Cell -- "shift right<br/>by ChunkShift" --> Chunk["Chunk"]
    Cell -- "keep the low<br/>ChunkShift bits" --> Local["Position<br/>in the chunk"]
    Local --> Index["Index in the<br/>chunk's array"]
```

For example, with cells of 0.5 m and chunks of 4 × 4 × 4 cells (`ChunkShift` 2), the position (−0.9, 0.6, 0.2) goes through these steps:

| Step | X | Y | Z | Function |
|---|---|---|---|---|
| Position (m) | −0.9 | 0.6 | 0.2 | |
| Cell | −2 | 1 | 0 | `WorldToCell` |
| Chunk | −1 | 0 | 0 | `CellToChunk` |
| Position in the chunk | 2 | 1 | 0 | `CellToLocal` |
| Index | | 6 | | `LocalToIndex` |

<img src="images/chunk-order.svg" alt="Two chunks seen from above, with the index of each cell. The cell of the example is red, with a dot at the position" width="640">

**Negative coordinates** are rounded down, not toward 0: −0.1 m is in cell −1, and cell −1 is in chunk −1.
Rounding toward 0 would make the cells around the origin twice as wide.
The bit operations do the same, so the position in a chunk always counts up from the min corner of the chunk, on both sides of the origin.

**The order in a chunk.** X changes fastest, then Y, then Z:

```
index = x + y × 2^ChunkShift + z × 2^(2 × ChunkShift)
```

Every chunk of every grid uses this order. It is written in one place, next to the conversions, and other code goes through those functions.

**Positions from outside.** `WorldToCell` expects a position within the range of the cells, and catches any other as a bug with an assert.
For a position that comes from the game, for example from Blueprint, `TryWorldToCell` returns an error instead, also for NaN and infinity.

## The values in memory

`DenseChunkedGrid<T>` keeps one value of type `T` for each cell.

- **Dense inside a chunk:** a chunk is one array with the values of all its cells. Reading a cell is one access to the array, whatever is in the cells around it.
- **Sparse across the world:** only the chunks that were created exist. A chunk that does not exist takes no memory, and each field decides what it means.

| Field | Its grids | Its chunks |
|---|---|---|
| Terrain | One: the material of a cell and how much of it is filled | Created when something is placed there. A missing chunk is empty space |
| Water | One for each value: the ground height, the depth, the flow along X, ... | All created with the world, over the area of the water |

The water has several grids with the same chunks, created in the same order.
So the first chunk of the depths is at the same place as the first chunk of the flows, and a loop over all chunks does not have to look them up.

**The order of the chunks** depends only on the order in which they were created and removed. A hash table finds a chunk by its coordinate,
but it is never used to visit the chunks, because its order could differ from one standard library to another.
This is part of what makes the results [deterministic](../HowItWorks.md#determinism).

**Reading** from outside goes through views (`ChunkView`): the coordinate of a chunk and its values, read-only.
A view does not copy the values, so it is meant to be used right away and not to be kept.

### One box

The wind keeps its values in another way: each value is one array over the whole area, with no chunks.
`CellBoxLayout` tells where a cell of the area is in the arrays: along X first, then Y, then Z, like inside a chunk.

| | Chunks (`DenseChunkedGrid`) | One box (`CellBoxLayout`) |
|---|---|---|
| Good for | Values only in some places, or that can rest in some of them | Values that are all calculated, each from its neighbors, over an area of a fixed size |
| Used by | The terrain, the water | The wind |
| The next cell | May be in another chunk, which has to be found | Always at the same distance in the array |

Every cell of the wind reads its neighbors many times in each step, so the box makes a step several times faster than chunks.

## Reading neighbors

A simulation reads the neighbors of every cell, so this is where most of its time goes.
Inside a chunk, the neighbor along an axis is a fixed distance away in the array:

| Neighbor toward | Distance in the array |
|---|---|
| +X | 1 |
| +Y | 2^ChunkShift |
| +Z | 2^(2 × ChunkShift) |

At the side of a chunk, the neighbor is in the next chunk, which first has to be found.
`ChunkNeighborReader` looks up the chunks next to a chunk once, before the loop over its cells, and then reads across the side like inside the chunk.
It can also copy the neighbors of all cells into an array at once. A simple loop over such arrays lets the CPU calculate several cells at the same time.
Where there is no next chunk, it says so, and the field decides what is there: for the water, for example, a closed wall.

## Grids of columns

The water has one value for each **column** seen from above, not for each cell in 3D. Its space is a `ColumnSpace`: the same as a `GridSpace`, without Z.

- The same container, views and neighbor reader work with both. The space is a template argument (`DenseChunkedGrid<float, ColumnSpace>`).
- The rules for the sizes are the same too, so columns line up with cells in the same way.
- The coordinates are types of their own (`ColumnCoord`, `ColumnChunkCoord`), so a 3D cell cannot be passed to a grid of columns by mistake.

## Between two grids

The [coupling rules](../HowItWorks.md#coupling-rules) pass the shape of the terrain to the water and to the wind, whose grids can have other sizes.
Because the grids line up, the questions they ask have exact answers in whole cells:

| Question | Used for |
|---|---|
| Which terrain cells does this column of water cover? | The height of the ground under the column |
| Which terrain cells does this wind cell cover? | How much of the wind cell is solid |
| Which water chunks, or which wind cells, are over this terrain chunk? | What to calculate again when the terrain chunk changed |

These work from a fine grid to one that is as coarse or coarser. That is why the cells of the water and of the wind must not be smaller than the terrain's.

## Following changes

A `ChangeTracker` records which chunks of a grid changed, so a reader only has to look at those. The terrain has one.
Each change gets the next **revision** number, and a reader asks for the chunks that changed after the revision it saw last:

```mermaid
sequenceDiagram
    participant T as Terrain
    participant C as ChangeTracker
    participant R as A reader
    T->>C: chunk A changed (revision 1)
    T->>C: chunk B changed (revision 2)
    R->>C: what changed after 0?
    C-->>R: A and B. The latest revision is 2
    T->>C: chunk A changed (revision 3)
    R->>C: what changed after 2?
    C-->>R: A. The latest revision is 3
```

- The tracker does not know its readers, and reading clears nothing. So any number of readers can follow the same grid, each at its own pace.
- A chunk that changed many times since then is given only once.
- The record has a limited length, set by `TerrainMaxTrackedChunks` in the settings. When it holds more than twice that many changes,
  it is shortened: repeated changes of the same chunk are merged first, and if more chunks than the setting still remain, the oldest are dropped.
- A reader that has not seen the dropped changes yet is told to rebuild everything.
  This never happens to a reader that missed no more chunks than the setting.
- The grid does not record changes by itself. The code that writes the cells tells the tracker.

## From shapes to cells

These parts know only the grid, not what is in the cells, so any field can use them.

| From | Which cells | Used for |
|---|---|---|
| A box | The cells whose **centers** are inside | Water sources and drains, wind forces |
| A line | Every cell that it passes through, in order, each sharing a face with the one before | Picking a cell of the terrain |
| A convex shape, a sphere or a capsule | Columns of cells, each with the height of the top of the shape | Capturing the collision of static meshes |
| Heights of the ground | Columns of cells, from the bottom of the area up to the ground | Capturing landscapes |

- A box that is thinner than a cell can lie between two centers, and then has no cells.
- Where a line passes exactly through an edge or a corner of cells, it also gives cells beside it that the line only touches,
  so that each cell still shares a face with the one before. Picking can therefore select such a cell.
- For a shape, there is a choice of which columns count, seen from above: those whose centers it covers, every column it touches, or one of the two by how thick the shape is.
  The capture uses the last one: shapes at least one cell thick keep their size, and thinner ones take every column they touch, so thin walls have no holes.
- The height of the top decides how much of the highest cell is filled, so slopes rise in steps smaller than a cell.

## Range and precision

| Value | Type | Why |
|---|---|---|
| Positions in the world | `double` | Far from the origin, a `float` cannot tell nearby positions apart. Unreal Engine uses `double` for positions too. |
| Cell and chunk coordinates | `int32_t` | The range is about 2³¹ cells from the origin in each direction: about 1,000,000 km with cells of 0.5 m. |
| Values of the simulations | `float` | Half the memory of a `double`, and a size that GPUs work with. They do not hold positions, which come from the coordinate of the cell. |

- The core counts in meters, and its axes are those of Unreal Engine (Z up, X forward, Y right). The plugin converts between centimeters and meters.
- A chunk can have up to 1024 cells along each axis (`ChunkShift` 10), so that the index of a cell still fits in `int32_t`.

## In the code

| To see | Read |
|---|---|
| The [sizes](#the-size-of-a-grid), and [from a position to a value](#from-a-position-to-a-value) | [`GridSpace.h`](../../Libraries/FudoCore/include/fudo/core/space/GridSpace.h) |
| The [values in memory](#the-values-in-memory) | [`DenseChunkedGrid.h`](../../Libraries/FudoCore/include/fudo/core/grid/DenseChunkedGrid.h), [`ChunkView.h`](../../Libraries/FudoCore/include/fudo/core/grid/ChunkView.h) |
| A field kept as [one box](#one-box) | [`CellBoxLayout.h`](../../Libraries/FudoCore/include/fudo/core/grid/CellBoxLayout.h) |
| [Reading neighbors](#reading-neighbors) | [`ChunkNeighborReader.h`](../../Libraries/FudoCore/include/fudo/core/grid/ChunkNeighborReader.h) |
| [Grids of columns](#grids-of-columns) | [`ColumnSpace.h`](../../Libraries/FudoCore/include/fudo/core/space/ColumnSpace.h) |
| [Between two grids](#between-two-grids) | [`GridOverlap.h`](../../Libraries/FudoCore/include/fudo/core/space/GridOverlap.h) |
| [Following changes](#following-changes) | [`ChangeTracker.h`](../../Libraries/FudoCore/include/fudo/core/grid/ChangeTracker.h) |
| [From shapes to cells](#from-shapes-to-cells): a box, a line, and the other shapes | [`GridSpace.h`](../../Libraries/FudoCore/include/fudo/core/space/GridSpace.h), [`CellTraversal.h`](../../Libraries/FudoCore/include/fudo/core/geometry/CellTraversal.h), [`ShapeCells.h`](../../Libraries/FudoCore/include/fudo/core/geometry/ShapeCells.h) |
