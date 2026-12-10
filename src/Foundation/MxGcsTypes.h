#pragma once

#include <QString>
#include <QVector3D>
#include <cstdint>
#include <vector>

namespace MxGcs
{
    // =========================================================================
    // 自研 2D/3D 统一几何约束求解器（MxGcsSolver，基于 Eigen3 图分解 + DogLeg/LM）
    // M0 基础数据契约：使几何拓扑持久引用与后续 2D 平面草图、3D 空间草图同源对齐
    // =========================================================================

    using ParamId = uint32_t;
    using EntityId = uint32_t;
    using ConstraintId = uint32_t;

    struct PersistentTopoRef
    {
        uint32_t assemblyNodeId = 0;
        uint32_t prototypeId = 0;
        uint8_t  topoKind = 0;     // 1=Vertex, 2=Edge, 4=Face
        uint32_t subShapeIndex = 0;
    };

    struct GcsParameter
    {
        ParamId id = 0;
        double value = 0.0;
        bool fixed = false;
        QString expression;        // 支持全局参数表达式驱动，如 "2 * R_sun + 5.0"
    };

    enum class SketchEntityKind : uint8_t
    {
        Point2D,
        Line2D,
        Circle2D,
        Arc2D,
        Ellipse2D,
        Spline2D,
        Point3D,
        Line3D,
        Arc3D,
        Spline3D,
        Helix3D,
        ProjectedExternalEdge
    };

    enum class ConstraintKind : uint8_t
    {
        Coincident,
        PointOnCurve,
        PointOnSurface,
        Midpoint,
        Horizontal2D,
        Vertical2D,
        ParallelAxis3D,
        Parallel,
        Perpendicular,
        Tangent,
        Concentric,
        Collinear,
        Coplanar3D,
        EqualLengthOrRadius,
        Symmetric,
        Fixed,
        Distance,
        DiameterOrRadius,
        Angle
    };

    enum class SolveStatus : uint8_t
    {
        FullyConstrained = 0,
        UnderConstrained = 1,
        OverConstrained  = 2,
        FailedToConverge = 3
    };

    struct SolveDiagnosis
    {
        SolveStatus status = SolveStatus::UnderConstrained;
        int remainingDofs = 0;
        int iterations = 0;
        double maxResidualNorm = 0.0;
        std::vector<ConstraintId> conflictingConstraints;
        std::vector<EntityId> fullyLockedEntities;
    };
} // namespace MxGcs
