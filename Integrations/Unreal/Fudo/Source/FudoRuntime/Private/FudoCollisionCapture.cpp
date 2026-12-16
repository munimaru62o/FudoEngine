// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoCollisionCapture.h"

#include <span>

#include "BodySetupEnums.h"
#include "Chaos/HeightField.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "PhysicsEngine/BodySetup.h"

#include "fudo/core/Coord.h"
#include "fudo/core/Result.h"
#include "fudo/core/ShapeCells.h"

namespace
{
/** Whether a component stays in its place and stops what moves. */
bool IsFixedAndBlocking(const UPrimitiveComponent& component)
{
    return component.IsRegistered()
        && component.GetMobility() != EComponentMobility::Movable
        && component.GetCollisionEnabled() != ECollisionEnabled::NoCollision
        && component.GetCollisionResponseToChannel(ECC_WorldDynamic) == ECR_Block;
}

/** The box in the world (cm) that the cells fill, from the lowest corner of the first one to the highest corner of the last one. */
FBox GetWorldBounds(const fudo::core::GridSpace& space, const fudo::core::CellBox& cells)
{
    const fudo::core::WorldPos cellSize{ space.CellSize, space.CellSize, space.CellSize };
    const fudo::core::WorldPos min = fudo::core::CellToWorld(space, cells.Min);
    const fudo::core::WorldPos max = fudo::core::CellToWorld(space, cells.Max) + cellSize;
    return FBox(FudoConversion::FromFudo(min), FudoConversion::FromFudo(max));
}

/** Converts a capsule with its center, its axis (a unit vector) and the length between the centers of its ends, in centimeters. */
fudo::core::CapsuleShape MakeCapsule(const FVector& center, const FVector& axis, double length, double radius)
{
    const FVector halfAxis = axis * (length * 0.5);
    return fudo::core::CapsuleShape{
        FudoConversion::ToFudo(center - halfAxis),
        FudoConversion::ToFudo(center + halfAxis),
        FudoConversion::ToFudoLength(radius),
    };
}

/**
 * The height of a landscape component (cm) at a location seen from above, or unset where it has no ground:
 * outside the component, or in a hole.
 */
TOptional<double> FindLandscapeHeight(
    const Chaos::FHeightField& heightField, const FTransform& toWorld, double collisionScale, double worldX, double worldY)
{
    // ALandscapeProxy::GetHeightAtLocation is not used: it ignores CollisionScale and holes

    // The components of a landscape share their edges. A location on one must not be missed by both because of rounding errors
    constexpr double EdgeTolerance = 1.0e-3;

    const FVector local = toWorld.InverseTransformPosition(FVector(worldX, worldY, toWorld.GetLocation().Z));
    const double quadX = local.X / collisionScale;
    const double quadY = local.Y / collisionScale;
    const int32 quadCountX = heightField.GetNumCols() - 1;
    const int32 quadCountY = heightField.GetNumRows() - 1;
    if (quadX < -EdgeTolerance || quadX > quadCountX + EdgeTolerance || quadY < -EdgeTolerance || quadY > quadCountY + EdgeTolerance)
    {
        return {};
    }

    // Kept just inside the far edges, where GetHeightAt returns the height of the other side of the last quad
    constexpr double EdgeMargin = 1.0e-6;
    const double insideX = FMath::Clamp(quadX, 0.0, quadCountX - EdgeMargin);
    const double insideY = FMath::Clamp(quadY, 0.0, quadCountY - EdgeMargin);
    if (heightField.IsHole(FMath::FloorToInt32(insideX), FMath::FloorToInt32(insideY)))
    {
        return {};
    }
    // The height field already has the scale of the component in its heights
    const double localHeight = heightField.GetHeightAt(Chaos::FVec2(insideX, insideY));
    return toWorld.TransformPositionNoScale(FVector(0.0, 0.0, localHeight)).Z;
}

/**
 * @class FCollisionCapture
 * @brief Turns the collision of components into cells, for one area.
 */
class FCollisionCapture
{
  public:
    FCollisionCapture(const fudo::core::GridSpace& space, const fudo::core::CellBox& area, TFunctionRef<void(const fudo::core::CellBox&)> addCells)
        : Space(space)
        , Area(area)
        , AreaBounds(GetWorldBounds(space, area))
        , AddCells(addCells)
    {
    }

  public:
    /** Returns false if nothing of the component was captured. */
    bool CaptureStaticMesh(UStaticMeshComponent& component)
    {
        const UBodySetup* bodySetup = component.GetBodySetup();
        if (bodySetup == nullptr)
        {
            return false;
        }
        const FKAggregateGeom& shapes = bodySetup->AggGeom;
        const bool hasShapes =
            !shapes.BoxElems.IsEmpty() || !shapes.ConvexElems.IsEmpty() || !shapes.SphereElems.IsEmpty() || !shapes.SphylElems.IsEmpty();
        if (!hasShapes || bodySetup->GetCollisionTraceFlag() == CTF_UseComplexAsSimple)
        {
            if (component.Bounds.GetBox().Intersect(AreaBounds))
            {
                WarnOnce(component, TEXT("it has no simple collision, or uses its complex collision as simple"));
            }
            return false;
        }

        const UInstancedStaticMeshComponent* instances = Cast<UInstancedStaticMeshComponent>(&component);
        if (instances == nullptr)
        {
            return CaptureShapes(component, shapes, component.GetComponentTransform());
        }
        bool isCaptured = false;
        for (int32 i = 0; i < instances->GetInstanceCount(); ++i)
        {
            constexpr bool IsWorldSpace = true;
            FTransform toWorld;
            if (instances->GetInstanceTransform(i, toWorld, IsWorldSpace) && CaptureShapes(component, shapes, toWorld))
            {
                isCaptured = true;
            }
        }
        return isCaptured;
    }

    /** Returns false if nothing of the component was captured. */
    bool CaptureLandscape(const ULandscapeHeightfieldCollisionComponent& component)
    {
        const FBox bounds = component.Bounds.GetBox();
        // Seen from above only: ground above the area fills it to the top
        if (!bounds.IntersectXY(AreaBounds))
        {
            return false;
        }
        if (!component.HeightfieldRef.IsValid() || !component.HeightfieldRef->HeightfieldGeometry.IsValid())
        {
            UE_LOG(LogFudo, Warning, TEXT("%s is not captured: its collision is not loaded"), *component.GetPathName());
            return false;
        }

        // --- The columns of the area that the component is over ---
        const FVector min(FMath::Max(bounds.Min.X, AreaBounds.Min.X), FMath::Max(bounds.Min.Y, AreaBounds.Min.Y), AreaBounds.Min.Z);
        const FVector max(FMath::Min(bounds.Max.X, AreaBounds.Max.X), FMath::Min(bounds.Max.Y, AreaBounds.Max.Y), AreaBounds.Max.Z);
        const fudo::core::Result<fudo::core::CellBox> cells =
            fudo::core::WorldBoxToCells(Space, FudoConversion::ToFudo(min), FudoConversion::ToFudo(max));
        if (cells.HasError() || fudo::core::IsEmpty(*cells))
        {
            return false;
        }
        const fudo::core::CellBox columns{
            fudo::core::CellCoord{ cells->Min.X, cells->Min.Y, Area.Min.Z },
            fudo::core::CellCoord{ cells->Max.X, cells->Max.Y, Area.Max.Z },
        };

        // --- Their heights, with X changing fastest ---
        const Chaos::FHeightField& heightField = *component.HeightfieldRef->HeightfieldGeometry;
        const FTransform& toWorld = component.GetComponentTransform();
        TArray<double> heights;
        heights.Reserve((columns.Max.X - columns.Min.X + 1) * (columns.Max.Y - columns.Min.Y + 1));
        for (int32 y = columns.Min.Y; y <= columns.Max.Y; ++y)
        {
            for (int32 x = columns.Min.X; x <= columns.Max.X; ++x)
            {
                const FVector center = FudoConversion::FromFudo(fudo::core::CellToWorldCenter(Space, fudo::core::CellCoord{ x, y, columns.Min.Z }));
                const TOptional<double> height = FindLandscapeHeight(heightField, toWorld, component.CollisionScale, center.X, center.Y);
                heights.Add(height.IsSet() ? FudoConversion::ToFudoLength(*height) : fudo::core::NoGroundHeight);
            }
        }

        bool isCaptured = false;
        const auto addColumn = [this, &isCaptured](const fudo::core::CellBox& column) {
            isCaptured = true;
            AddCells(column);
        };
        const std::span<const double> heightSpan(heights.GetData(), static_cast<std::size_t>(heights.Num()));
        const fudo::core::ValidationResult result = fudo::core::ForEachCellColumnInGround(Space, columns, heightSpan, addColumn);
        if (result.HasError())
        {
            LogFudoError(*component.GetPathName(), result.GetError());
        }
        return isCaptured;
    }

  private:
    /**
     * Captures the simple collision of a mesh at one place.
     *
     * @param component The component of the mesh, for the log.
     */
    bool CaptureShapes(const UStaticMeshComponent& component, const FKAggregateGeom& shapes, const FTransform& toWorld)
    {
        bool isCaptured = false;

        // --- Boxes ---
        for (const FKBoxElem& box : shapes.BoxElems)
        {
            constexpr int32 CornerCount = 8;
            // Formatted by hand, with two triangles of a side next to each other
            // clang-format off
            static constexpr int32 Triangles[] = {
                0, 2, 6,  0, 6, 4, // -X
                1, 3, 7,  1, 7, 5, // +X
                0, 1, 5,  0, 5, 4, // -Y
                2, 3, 7,  2, 7, 6, // +Y
                0, 1, 3,  0, 3, 2, // -Z
                4, 5, 7,  4, 7, 6, // +Z
            };
            // clang-format on
            TArray<FVector, TInlineAllocator<CornerCount>> corners;
            for (int32 i = 0; i < CornerCount; ++i)
            {
                // Bit 0 of a corner's index is its side along X, bit 1 along Y and bit 2 along Z
                const FVector side((i & 1) != 0 ? 0.5 : -0.5, (i & 2) != 0 ? 0.5 : -0.5, (i & 4) != 0 ? 0.5 : -0.5);
                corners.Add(side * FVector(box.X, box.Y, box.Z));
            }
            isCaptured |= CaptureConvex(component, corners, Triangles, box.GetTransform(), toWorld);
        }

        // --- Convex shapes ---
        for (const FKConvexElem& convex : shapes.ConvexElems)
        {
            // UE normally has the indices ready
            const TArray<int32> missingTriangles = convex.IndexData.IsEmpty() ? convex.GetChaosConvexIndices() : TArray<int32>();
            const TArray<int32>& triangles = convex.IndexData.IsEmpty() ? missingTriangles : convex.IndexData;
            isCaptured |= CaptureConvex(component, convex.VertexData, triangles, convex.GetTransform(), toWorld);
        }

        // --- Spheres and capsules ---
        // They stay round with any scale, so UE decides their size
        const FVector scale = toWorld.GetScale3D();
        for (const FKSphereElem& sphere : shapes.SphereElems)
        {
            const FKSphereElem scaled = sphere.GetFinalScaled(scale, FTransform::Identity);
            const FVector center = toWorld.TransformPositionNoScale(scaled.Center);
            isCaptured |= CaptureShape(component, MakeCapsule(center, FVector::UpVector, 0.0, scaled.Radius));
        }
        for (const FKSphylElem& capsule : shapes.SphylElems)
        {
            const FKSphylElem scaled = capsule.GetFinalScaled(scale, FTransform::Identity);
            const FVector center = toWorld.TransformPositionNoScale(scaled.Center);
            const FVector axis = toWorld.TransformVectorNoScale(scaled.Rotation.RotateVector(FVector::UpVector));
            isCaptured |= CaptureShape(component, MakeCapsule(center, axis, scaled.Length, scaled.Radius));
        }
        return isCaptured;
    }

    /** Moves the vertices of a convex shape to the world, then captures it. */
    bool CaptureConvex(const UStaticMeshComponent& component, TConstArrayView<FVector> vertices, TConstArrayView<int32> triangles,
        const FTransform& toMesh, const FTransform& toWorld)
    {
        TArray<fudo::core::WorldPos> worldVertices;
        worldVertices.Reserve(vertices.Num());
        FBox bounds(ForceInit);
        for (const FVector& vertex : vertices)
        {
            // One after the other: a combined FTransform cannot hold a rotation followed by a different scale for each axis
            const FVector worldVertex = toWorld.TransformPosition(toMesh.TransformPosition(vertex));
            bounds += worldVertex;
            worldVertices.Add(FudoConversion::ToFudo(worldVertex));
        }
        // Saves the time to prepare the shape, since most instances of a large component can be outside the area.
        // FKAggregateGeom::CalcAABB is not used: it gives a wrong box if the scale differs between the axes
        if (!bounds.Intersect(AreaBounds))
        {
            return false;
        }
        return CaptureShape(component,
            fudo::core::ConvexShape{
                std::span<const fudo::core::WorldPos>(worldVertices.GetData(), static_cast<std::size_t>(worldVertices.Num())),
                std::span<const int32_t>(triangles.GetData(), static_cast<std::size_t>(triangles.Num())),
            });
    }

    /** Captures a fudo::core::ConvexShape or CapsuleShape. */
    template <class Shape>
    bool CaptureShape(const UStaticMeshComponent& component, const Shape& shape)
    {
        bool isCaptured = false;
        const auto addRow = [this, &isCaptured](const fudo::core::CellBox& row) {
            isCaptured = true;
            AddCells(row);
        };
        const fudo::core::ValidationResult result =
            fudo::core::ForEachCellRowInShape(Space, shape, fudo::core::ShapeCoverage::TouchedCells, Area, addRow);
        if (result.HasError())
        {
            WarnOnce(component, UTF8_TO_TCHAR(result.GetError().Message));
        }
        return isCaptured;
    }

    /** Logs that a mesh, or a part of it, is not captured. Only the first time for each mesh, since a level can use one many times. */
    void WarnOnce(const UStaticMeshComponent& component, const TCHAR* reason)
    {
        const UStaticMesh* mesh = component.GetStaticMesh();
        bool isAlreadyWarned = false;
        WarnedMeshes.Add(mesh, &isAlreadyWarned);
        UE_CLOG(!isAlreadyWarned,
            LogFudo,
            Warning,
            TEXT("%s (%s) is not captured completely: %s"),
            *GetPathNameSafe(mesh),
            *component.GetPathName(),
            reason);
    }

  private:
    fudo::core::GridSpace Space;
    fudo::core::CellBox Area;

    /** Area in the world (cm). */
    FBox AreaBounds;

    TFunctionRef<void(const fudo::core::CellBox&)> AddCells;

    /** The meshes that WarnOnce already logged. */
    TSet<const UStaticMesh*> WarnedMeshes;
};
} // namespace

int32 FudoCollisionCapture::ForEachCellBox(
    const UWorld& level, const fudo::core::GridSpace& space, const fudo::core::CellBox& area, TFunctionRef<void(const fudo::core::CellBox&)> fn)
{
    FCollisionCapture capture(space, area, fn);
    int32 capturedCount = 0;
    for (TActorIterator<AActor> it(&level); it; ++it)
    {
        constexpr bool IncludeFromChildActors = false;
        it->ForEachComponent<UPrimitiveComponent>(IncludeFromChildActors, [&capture, &capturedCount](UPrimitiveComponent* component) {
            if (!IsFixedAndBlocking(*component))
            {
                return;
            }
            bool isCaptured = false;
            if (UStaticMeshComponent* mesh = Cast<UStaticMeshComponent>(component); mesh != nullptr)
            {
                isCaptured = capture.CaptureStaticMesh(*mesh);
            }
            else if (const ULandscapeHeightfieldCollisionComponent* landscape = Cast<ULandscapeHeightfieldCollisionComponent>(component);
                landscape != nullptr)
            {
                isCaptured = capture.CaptureLandscape(*landscape);
            }
            capturedCount += isCaptured ? 1 : 0;
        });
    }
    return capturedCount;
}
