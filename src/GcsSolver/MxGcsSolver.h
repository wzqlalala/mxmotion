#pragma once

#include "Foundation/MxGcsTypes.h"

#include <QString>
#include <QVector2D>
#include <QVector3D>

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace MxGcs
{
    struct GcsEntity
    {
        EntityId id = 0;
        SketchEntityKind kind = SketchEntityKind::Point2D;
        bool isConstruction = false;

        // 参数索引引用：
        // Point2D  : params = [x, y]
        // Point3D  : params = [x, y, z]
        // Circle2D : subEntities = [centerPoint2D], params = [radius]
        // Arc2D    : subEntities = [centerPoint2D, startPoint2D, endPoint2D], params = [radius]
        // Line2D/3D: subEntities = [p1, p2]
        // Spline3D : subEntities = [ctrlPt0, ctrlPt1, ...]
        std::vector<ParamId> params;
        std::vector<EntityId> subEntities;
    };

    struct GcsConstraint
    {
        ConstraintId id = 0;
        ConstraintKind kind = ConstraintKind::Coincident;
        EntityId entityA = 0;
        EntityId entityB = 0;
        EntityId entityC = 0;      // 对称轴线等三元约束使用的第三图元
        double value = 0.0;        // 距离(mm) / 半径(mm) / 角度(deg) / 3D平行基准轴(0=X,1=Y,2=Z)
        double auxValueX = 0.0;    // Fixed 锚点坐标 X / 尺寸标签偏移 U
        double auxValueY = 0.0;    // Fixed 锚点坐标 Y / 尺寸标签偏移 V
        double auxValueZ = 0.0;    // Fixed 锚点坐标 Z
        bool isDiameter = false;   // DiameterOrRadius 中 true=直径，false=半径
        bool isAutoPreview = false;// true=创建图元时自动生成的连续预览尺寸（拖拽自动松弛跟随，改参后锁定为硬驱动尺寸）
    };

    // 自研 2D/3D 统一几何约束求解器（基于 Eigen3 Levenberg-Marquardt + ColPivHouseholderQR 秩与零空间诊断）
    class MxGcsSolver
    {
    public:
        MxGcsSolver() = default;

        void clear();

        // 参数与二维图元构造
        ParamId addParameter(double initialValue, bool fixed = false, const QString& expression = QString());
        double parameterValue(ParamId id) const;
        bool setParameterValue(ParamId id, double val);
        bool setParameterFixed(ParamId id, bool fixed);

        EntityId addPoint2D(double x, double y, bool fixed = false);
        EntityId addLine2D(EntityId p1, EntityId p2, bool construction = false);
        EntityId addCircle2D(EntityId centerPt, double radius, bool construction = false);
        EntityId addArc2D(EntityId centerPt, EntityId startPt, EntityId endPt, double radius, bool construction = false);
        EntityId addEllipse2D(EntityId centerPt, double majorRadius, double minorRadius, double angleRad = 0.0, bool construction = false);

        bool setEntityConstruction(EntityId id, bool construction);
        bool toggleEntityConstruction(EntityId id);
        bool removeEntity(EntityId id);

        // 三维空间草图图元构造
        EntityId addPoint3D(double x, double y, double z, bool fixed = false);
        EntityId addLine3D(EntityId p1, EntityId p2, bool construction = false);
        EntityId addSpline3D(const std::vector<EntityId>& controlPoints);

        // 几何与尺寸约束构造
        ConstraintId addConstraint(const GcsConstraint& c);
        ConstraintId addCoincident(EntityId ptA, EntityId ptB);
        ConstraintId addPointOnCurve(EntityId pt, EntityId curve);
        ConstraintId addMidpoint(EntityId pt, EntityId line);
        ConstraintId addHorizontal2D(EntityId lineOrPtA, EntityId optionalPtB = 0);
        ConstraintId addVertical2D(EntityId lineOrPtA, EntityId optionalPtB = 0);
        ConstraintId addParallelAxis3D(EntityId line3D, int axisIndex /*0=X, 1=Y, 2=Z*/);
        ConstraintId addParallel(EntityId lineA, EntityId lineB);
        ConstraintId addPerpendicular(EntityId lineA, EntityId lineB);
        ConstraintId addCollinear2D(EntityId lineA, EntityId lineB);
        ConstraintId addTangent(EntityId curveA, EntityId curveB);
        ConstraintId addConcentric(EntityId circleA, EntityId circleB);
        ConstraintId addEqual(EntityId entA, EntityId entB);
        ConstraintId addSymmetric2D(EntityId ptA, EntityId ptB, EntityId symmetryLine);
        ConstraintId addFixed(EntityId pointEntity);
        // axisMode: 0=欧氏距离, 1=水平距离 |dx|, 2=竖直距离 |dy|
        ConstraintId addDistance(EntityId entA, EntityId entB, double distanceMm, int axisMode = 0, bool isAutoPreview = false);
        ConstraintId addRadius(EntityId circleOrArc, double radiusMm, bool asDiameter = false, bool isAutoPreview = false);
        ConstraintId addAngleDegrees(EntityId lineA, EntityId lineB, double angleDeg, bool isAutoPreview = false);

        bool updateConstraintValue(ConstraintId cid, double newValue);
        bool setConstraintAutoPreview(ConstraintId cid, bool autoPreview);
        bool setConstraintLabelOffset(ConstraintId cid, double offU, double offV);
        bool removeConstraint(ConstraintId cid);

        // 执行非线性约束求解 + QR 雅可比秩自由度分析 + 冗余/冲突过约束定位
        SolveDiagnosis solve(int maxIterations = 80, double tolerance = 1.0e-9);

        // 交互式零空间流形拖拽：在严格满足硬约束的前提下将目标点或圆周半径平滑拉向期望值
        SolveDiagnosis solveWithDrag2D(EntityId draggedPoint2D, const QVector2D& targetPos);
        SolveDiagnosis solveWithCircleRadiusDrag2D(EntityId circleOrArcId, double targetRadiusMm);
        SolveDiagnosis solveWithDrag3D(EntityId draggedPoint3D, const QVector3D& targetPos);

        // 坐标读取辅助
        QVector2D getPoint2D(EntityId ptId) const;
        QVector3D getPoint3D(EntityId ptId) const;
        double getCircleRadius(EntityId circleOrArcId) const;
        double getEllipseMajorRadius(EntityId ellipseId) const;
        double getEllipseMinorRadius(EntityId ellipseId) const;
        double getEllipseAngleRad(EntityId ellipseId) const;

        const std::vector<GcsParameter>& parameters() const { return m_params; }
        const std::vector<GcsEntity>& entities() const { return m_entities; }
        const std::vector<GcsConstraint>& constraints() const { return m_constraints; }
        const GcsEntity* entity(EntityId id) const;
        const GcsConstraint* constraint(ConstraintId id) const;

    private:
        struct EquationOwner
        {
            ConstraintId constraintId = 0; // 0 表示圆弧端点半径一致性等图元内禀方程
        };

        void evaluateResiduals(std::vector<double>& outResiduals,
                               std::vector<EquationOwner>* outOwners = nullptr) const;
        void collectEntityParamIds(EntityId eid, std::vector<ParamId>& outPids) const;
        void syncAutoPreviewValues();

        SolveDiagnosis solveInternal(int maxIterations,
                                     double tolerance,
                                     const std::vector<std::pair<ParamId, double>>& dragTargets);

        std::vector<GcsParameter> m_params;
        std::vector<GcsEntity> m_entities;
        std::vector<GcsConstraint> m_constraints;
        uint32_t m_nextParamId = 1;
        uint32_t m_nextEntityId = 1;
        uint32_t m_nextConstraintId = 1;
        bool m_relaxAutoPreviewConstraints = false;
    };
} // namespace MxGcs
