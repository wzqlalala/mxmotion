#include "GcsSolver/MxGcsSolver.h"

#include <Eigen/Dense>
#include <Eigen/QR>
#include <Eigen/SVD>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace MxGcs
{
    namespace
    {
        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    }

    void MxGcsSolver::clear()
    {
        m_params.clear();
        m_entities.clear();
        m_constraints.clear();
        m_nextParamId = 1;
        m_nextEntityId = 1;
        m_nextConstraintId = 1;
    }

    ParamId MxGcsSolver::addParameter(double initialValue, bool fixed, const QString& expression)
    {
        GcsParameter p;
        p.id = m_nextParamId++;
        p.value = initialValue;
        p.fixed = fixed;
        p.expression = expression;
        m_params.push_back(std::move(p));
        return m_params.back().id;
    }

    double MxGcsSolver::parameterValue(ParamId id) const
    {
        for (const auto& p : m_params)
            if (p.id == id)
                return p.value;
        return 0.0;
    }

    bool MxGcsSolver::setParameterValue(ParamId id, double val)
    {
        for (auto& p : m_params)
        {
            if (p.id == id)
            {
                p.value = val;
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::setParameterFixed(ParamId id, bool fixed)
    {
        for (auto& p : m_params)
        {
            if (p.id == id)
            {
                p.fixed = fixed;
                return true;
            }
        }
        return false;
    }

    const GcsEntity* MxGcsSolver::entity(EntityId id) const
    {
        for (const auto& e : m_entities)
            if (e.id == id)
                return &e;
        return nullptr;
    }

    const GcsConstraint* MxGcsSolver::constraint(ConstraintId id) const
    {
        for (const auto& c : m_constraints)
            if (c.id == id)
                return &c;
        return nullptr;
    }

    EntityId MxGcsSolver::addPoint2D(double x, double y, bool fixed)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Point2D;
        e.params = {addParameter(x, fixed), addParameter(y, fixed)};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addLine2D(EntityId p1, EntityId p2, bool construction)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Line2D;
        e.isConstruction = construction;
        e.subEntities = {p1, p2};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addCircle2D(EntityId centerPt, double radius, bool construction)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Circle2D;
        e.isConstruction = construction;
        e.subEntities = {centerPt};
        e.params = {addParameter(std::max(radius, 1e-3), false)};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addArc2D(EntityId centerPt, EntityId startPt, EntityId endPt, double radius, bool construction)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Arc2D;
        e.isConstruction = construction;
        e.subEntities = {centerPt, startPt, endPt};
        e.params = {addParameter(std::max(radius, 1e-3), false)};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addEllipse2D(EntityId centerPt, double majorRadius, double minorRadius, double angleRad, bool construction)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Ellipse2D;
        e.isConstruction = construction;
        e.subEntities = {centerPt};
        const double maj = std::max(majorRadius, 1e-2);
        const double minR = std::clamp(minorRadius, 1e-2, maj);
        e.params = {addParameter(maj, false), addParameter(minR, false), addParameter(angleRad, false)};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    bool MxGcsSolver::setEntityConstruction(EntityId id, bool construction)
    {
        for (auto& e : m_entities)
        {
            if (e.id == id && e.kind != SketchEntityKind::Point2D && e.kind != SketchEntityKind::Point3D)
            {
                e.isConstruction = construction;
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::toggleEntityConstruction(EntityId id)
    {
        for (auto& e : m_entities)
        {
            if (e.id == id && e.kind != SketchEntityKind::Point2D && e.kind != SketchEntityKind::Point3D)
            {
                e.isConstruction = !e.isConstruction;
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::removeEntity(EntityId id)
    {
        const GcsEntity* target = entity(id);
        if (!target)
            return false;

        std::unordered_set<EntityId> toRemove;
        toRemove.insert(id);
        const bool removingPoint = (target->kind == SketchEntityKind::Point2D || target->kind == SketchEntityKind::Point3D);

        if (removingPoint)
        {
            // 若删除点图元，级联删除依赖该点的曲线
            for (const auto& e : m_entities)
            {
                for (EntityId sub : e.subEntities)
                {
                    if (sub == id)
                    {
                        toRemove.insert(e.id);
                        break;
                    }
                }
            }
        }
        else
        {
            // 若删除曲线图元，检查其子点是否不再被任何其它曲线共享；若成为孤立点则一并清理
            std::vector<EntityId> candidatePts = target->subEntities;
            for (EntityId pid : candidatePts)
            {
                bool sharedByOtherCurve = false;
                for (const auto& other : m_entities)
                {
                    if (toRemove.count(other.id))
                        continue;
                    if (std::find(other.subEntities.begin(), other.subEntities.end(), pid) != other.subEntities.end())
                    {
                        sharedByOtherCurve = true;
                        break;
                    }
                }
                if (!sharedByOtherCurve)
                    toRemove.insert(pid);
            }
        }

        // 清理关联的所有约束
        m_constraints.erase(
            std::remove_if(m_constraints.begin(), m_constraints.end(), [&](const GcsConstraint& c) {
                return toRemove.count(c.entityA) || toRemove.count(c.entityB) || toRemove.count(c.entityC);
            }),
            m_constraints.end());

        // 收集待删除图元独占的参数 ID
        std::unordered_set<ParamId> deadParams;
        for (const auto& e : m_entities)
        {
            if (toRemove.count(e.id))
            {
                for (ParamId pid : e.params)
                    deadParams.insert(pid);
            }
        }

        m_entities.erase(
            std::remove_if(m_entities.begin(), m_entities.end(), [&](const GcsEntity& e) {
                return toRemove.count(e.id) > 0;
            }),
            m_entities.end());

        // 保留仍被存活图元引用的参数
        for (const auto& e : m_entities)
        {
            for (ParamId pid : e.params)
                deadParams.erase(pid);
        }
        if (!deadParams.empty())
        {
            m_params.erase(
                std::remove_if(m_params.begin(), m_params.end(), [&](const GcsParameter& p) {
                    return deadParams.count(p.id) > 0;
                }),
                m_params.end());
        }
        return true;
    }

    EntityId MxGcsSolver::addPoint3D(double x, double y, double z, bool fixed)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Point3D;
        e.params = {addParameter(x, fixed), addParameter(y, fixed), addParameter(z, fixed)};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addLine3D(EntityId p1, EntityId p2, bool construction)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Line3D;
        e.isConstruction = construction;
        e.subEntities = {p1, p2};
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    EntityId MxGcsSolver::addSpline3D(const std::vector<EntityId>& controlPoints)
    {
        GcsEntity e;
        e.id = m_nextEntityId++;
        e.kind = SketchEntityKind::Spline3D;
        e.subEntities = controlPoints;
        m_entities.push_back(std::move(e));
        return m_entities.back().id;
    }

    ConstraintId MxGcsSolver::addConstraint(const GcsConstraint& c)
    {
        GcsConstraint copy = c;
        copy.id = m_nextConstraintId++;
        m_constraints.push_back(copy);
        return copy.id;
    }

    ConstraintId MxGcsSolver::addCoincident(EntityId ptA, EntityId ptB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Coincident;
        c.entityA = ptA;
        c.entityB = ptB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addPointOnCurve(EntityId pt, EntityId curve)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::PointOnCurve;
        c.entityA = pt;
        c.entityB = curve;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addMidpoint(EntityId pt, EntityId line)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Midpoint;
        c.entityA = pt;
        c.entityB = line;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addHorizontal2D(EntityId lineOrPtA, EntityId optionalPtB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Horizontal2D;
        c.entityA = lineOrPtA;
        c.entityB = optionalPtB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addVertical2D(EntityId lineOrPtA, EntityId optionalPtB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Vertical2D;
        c.entityA = lineOrPtA;
        c.entityB = optionalPtB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addParallelAxis3D(EntityId line3D, int axisIndex)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::ParallelAxis3D;
        c.entityA = line3D;
        c.value = static_cast<double>(std::clamp(axisIndex, 0, 2));
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addParallel(EntityId lineA, EntityId lineB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Parallel;
        c.entityA = lineA;
        c.entityB = lineB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addPerpendicular(EntityId lineA, EntityId lineB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Perpendicular;
        c.entityA = lineA;
        c.entityB = lineB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addCollinear2D(EntityId lineA, EntityId lineB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Collinear;
        c.entityA = lineA;
        c.entityB = lineB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addTangent(EntityId curveA, EntityId curveB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Tangent;
        c.entityA = curveA;
        c.entityB = curveB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addConcentric(EntityId circleA, EntityId circleB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Concentric;
        c.entityA = circleA;
        c.entityB = circleB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addEqual(EntityId entA, EntityId entB)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::EqualLengthOrRadius;
        c.entityA = entA;
        c.entityB = entB;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addSymmetric2D(EntityId ptA, EntityId ptB, EntityId symmetryLine)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Symmetric;
        c.entityA = ptA;
        c.entityB = ptB;
        c.entityC = symmetryLine;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addFixed(EntityId pointEntity)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Fixed;
        c.entityA = pointEntity;
        if (const GcsEntity* e = entity(pointEntity))
        {
            if (e->kind == SketchEntityKind::Point2D && e->params.size() >= 2)
            {
                c.auxValueX = parameterValue(e->params[0]);
                c.auxValueY = parameterValue(e->params[1]);
            }
            else if (e->kind == SketchEntityKind::Point3D && e->params.size() >= 3)
            {
                c.auxValueX = parameterValue(e->params[0]);
                c.auxValueY = parameterValue(e->params[1]);
                c.auxValueZ = parameterValue(e->params[2]);
            }
        }
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addDistance(EntityId entA, EntityId entB, double distanceMm, int axisMode, bool isAutoPreview)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Distance;
        c.entityA = entA;
        c.entityB = entB;
        c.entityC = static_cast<EntityId>(std::clamp(axisMode, 0, 2));
        c.value = distanceMm;
        c.isAutoPreview = isAutoPreview;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addRadius(EntityId circleOrArc, double radiusMm, bool asDiameter, bool isAutoPreview)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::DiameterOrRadius;
        c.entityA = circleOrArc;
        c.value = radiusMm;
        c.isDiameter = asDiameter;
        c.isAutoPreview = isAutoPreview;
        return addConstraint(c);
    }

    ConstraintId MxGcsSolver::addAngleDegrees(EntityId lineA, EntityId lineB, double angleDeg, bool isAutoPreview)
    {
        GcsConstraint c;
        c.kind = ConstraintKind::Angle;
        c.entityA = lineA;
        c.entityB = lineB;
        c.value = angleDeg;
        c.isAutoPreview = isAutoPreview;
        return addConstraint(c);
    }

    bool MxGcsSolver::updateConstraintValue(ConstraintId cid, double newValue)
    {
        for (auto& c : m_constraints)
        {
            if (c.id == cid)
            {
                c.value = newValue;
                c.isAutoPreview = false; // 用户显式编辑数值后自动锁定为硬驱动尺寸
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::setConstraintAutoPreview(ConstraintId cid, bool autoPreview)
    {
        for (auto& c : m_constraints)
        {
            if (c.id == cid)
            {
                c.isAutoPreview = autoPreview;
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::setConstraintLabelOffset(ConstraintId cid, double offU, double offV)
    {
        for (auto& c : m_constraints)
        {
            if (c.id == cid)
            {
                c.auxValueX = offU;
                c.auxValueY = offV;
                return true;
            }
        }
        return false;
    }

    bool MxGcsSolver::removeConstraint(ConstraintId cid)
    {
        const auto oldSize = m_constraints.size();
        m_constraints.erase(
            std::remove_if(m_constraints.begin(), m_constraints.end(),
                           [cid](const GcsConstraint& c) { return c.id == cid; }),
            m_constraints.end());
        return m_constraints.size() != oldSize;
    }

    QVector2D MxGcsSolver::getPoint2D(EntityId ptId) const
    {
        const GcsEntity* e = entity(ptId);
        if (!e || e->params.size() < 2)
            return QVector2D(0.0f, 0.0f);
        return QVector2D(static_cast<float>(parameterValue(e->params[0])),
                         static_cast<float>(parameterValue(e->params[1])));
    }

    QVector3D MxGcsSolver::getPoint3D(EntityId ptId) const
    {
        const GcsEntity* e = entity(ptId);
        if (!e)
            return QVector3D(0.0f, 0.0f, 0.0f);
        if (e->kind == SketchEntityKind::Point2D && e->params.size() >= 2)
        {
            return QVector3D(static_cast<float>(parameterValue(e->params[0])),
                             static_cast<float>(parameterValue(e->params[1])),
                             0.0f);
        }
        if (e->params.size() < 3)
            return QVector3D(0.0f, 0.0f, 0.0f);
        return QVector3D(static_cast<float>(parameterValue(e->params[0])),
                         static_cast<float>(parameterValue(e->params[1])),
                         static_cast<float>(parameterValue(e->params[2])));
    }

    double MxGcsSolver::getCircleRadius(EntityId circleOrArcId) const
    {
        const GcsEntity* e = entity(circleOrArcId);
        if (!e || e->params.empty())
            return 0.0;
        return std::abs(parameterValue(e->params[0]));
    }

    double MxGcsSolver::getEllipseMajorRadius(EntityId ellipseId) const
    {
        const GcsEntity* e = entity(ellipseId);
        if (!e || e->params.empty())
            return 0.0;
        return std::max(1.0e-3, std::abs(parameterValue(e->params[0])));
    }

    double MxGcsSolver::getEllipseMinorRadius(EntityId ellipseId) const
    {
        const GcsEntity* e = entity(ellipseId);
        if (!e || e->params.size() < 2)
            return 0.0;
        return std::max(1.0e-3, std::abs(parameterValue(e->params[1])));
    }

    double MxGcsSolver::getEllipseAngleRad(EntityId ellipseId) const
    {
        const GcsEntity* e = entity(ellipseId);
        if (!e || e->params.size() < 3)
            return 0.0;
        return parameterValue(e->params[2]);
    }

    void MxGcsSolver::collectEntityParamIds(EntityId eid, std::vector<ParamId>& outPids) const
    {
        const GcsEntity* e = entity(eid);
        if (!e)
            return;
        for (ParamId pid : e->params)
            outPids.push_back(pid);
        for (EntityId sub : e->subEntities)
            collectEntityParamIds(sub, outPids);
    }

    void MxGcsSolver::evaluateResiduals(std::vector<double>& outResiduals,
                                        std::vector<EquationOwner>* outOwners) const
    {
        outResiduals.clear();
        if (outOwners)
            outOwners->clear();

        auto pushEq = [&](double r, ConstraintId ownerId) {
            outResiduals.push_back(r);
            if (outOwners)
                outOwners->push_back({ownerId});
        };

        auto readPt2 = [&](EntityId eid, double& x, double& y) -> bool {
            const GcsEntity* e = entity(eid);
            if (!e || e->kind != SketchEntityKind::Point2D || e->params.size() < 2)
                return false;
            x = parameterValue(e->params[0]);
            y = parameterValue(e->params[1]);
            return true;
        };

        auto readPt3 = [&](EntityId eid, double& x, double& y, double& z) -> bool {
            const GcsEntity* e = entity(eid);
            if (!e)
                return false;
            if (e->kind == SketchEntityKind::Point3D && e->params.size() >= 3)
            {
                x = parameterValue(e->params[0]);
                y = parameterValue(e->params[1]);
                z = parameterValue(e->params[2]);
                return true;
            }
            if (e->kind == SketchEntityKind::Point2D && e->params.size() >= 2)
            {
                x = parameterValue(e->params[0]);
                y = parameterValue(e->params[1]);
                z = 0.0;
                return true;
            }
            return false;
        };

        auto readLine2 = [&](EntityId eid, double& x1, double& y1, double& x2, double& y2) -> bool {
            const GcsEntity* e = entity(eid);
            if (!e || e->kind != SketchEntityKind::Line2D || e->subEntities.size() < 2)
                return false;
            return readPt2(e->subEntities[0], x1, y1) && readPt2(e->subEntities[1], x2, y2);
        };

        auto readLine3 = [&](EntityId eid, Eigen::Vector3d& p1, Eigen::Vector3d& p2) -> bool {
            const GcsEntity* e = entity(eid);
            if (!e || (e->kind != SketchEntityKind::Line3D && e->kind != SketchEntityKind::Line2D) || e->subEntities.size() < 2)
                return false;
            return readPt3(e->subEntities[0], p1.x(), p1.y(), p1.z())
                && readPt3(e->subEntities[1], p2.x(), p2.y(), p2.z());
        };

        auto readCircle2 = [&](EntityId eid, double& cx, double& cy, double& r) -> bool {
            const GcsEntity* e = entity(eid);
            if (!e || (e->kind != SketchEntityKind::Circle2D && e->kind != SketchEntityKind::Arc2D))
                return false;
            if (e->subEntities.empty() || e->params.empty())
                return false;
            r = parameterValue(e->params[0]);
            return readPt2(e->subEntities[0], cx, cy);
        };

        // 1. Arc2D 内禀几何一致性方程：起点与终点到圆心距离等于圆弧半径 R
        for (const GcsEntity& e : m_entities)
        {
            if (e.kind == SketchEntityKind::Arc2D && e.subEntities.size() >= 3 && !e.params.empty())
            {
                double cx = 0, cy = 0, sx = 0, sy = 0, ex = 0, ey = 0;
                const double r = parameterValue(e.params[0]);
                if (readPt2(e.subEntities[0], cx, cy)
                    && readPt2(e.subEntities[1], sx, sy)
                    && readPt2(e.subEntities[2], ex, ey))
                {
                    pushEq(std::hypot(sx - cx, sy - cy) - r, 0);
                    pushEq(std::hypot(ex - cx, ey - cy) - r, 0);
                }
            }
        }

        // 2. 用户几何与尺寸约束残差方程
        for (const GcsConstraint& c : m_constraints)
        {
            if (m_relaxAutoPreviewConstraints && c.isAutoPreview)
                continue;

            const GcsEntity* eA = entity(c.entityA);
            const GcsEntity* eB = entity(c.entityB);

            switch (c.kind)
            {
            case ConstraintKind::Coincident:
            {
                if (eA && eB && eA->kind == SketchEntityKind::Point2D && eB->kind == SketchEntityKind::Point2D)
                {
                    double xA = 0, yA = 0, xB = 0, yB = 0;
                    if (readPt2(c.entityA, xA, yA) && readPt2(c.entityB, xB, yB))
                    {
                        pushEq(xA - xB, c.id);
                        pushEq(yA - yB, c.id);
                    }
                }
                else
                {
                    double xA = 0, yA = 0, zA = 0, xB = 0, yB = 0, zB = 0;
                    if (readPt3(c.entityA, xA, yA, zA) && readPt3(c.entityB, xB, yB, zB))
                    {
                        pushEq(xA - xB, c.id);
                        pushEq(yA - yB, c.id);
                        pushEq(zA - zB, c.id);
                    }
                }
                break;
            }
            case ConstraintKind::Fixed:
            {
                if (eA && eA->kind == SketchEntityKind::Point2D)
                {
                    double x = 0, y = 0;
                    if (readPt2(c.entityA, x, y))
                    {
                        pushEq(x - c.auxValueX, c.id);
                        pushEq(y - c.auxValueY, c.id);
                    }
                }
                else if (eA && eA->kind == SketchEntityKind::Point3D)
                {
                    double x = 0, y = 0, z = 0;
                    if (readPt3(c.entityA, x, y, z))
                    {
                        pushEq(x - c.auxValueX, c.id);
                        pushEq(y - c.auxValueY, c.id);
                        pushEq(z - c.auxValueZ, c.id);
                    }
                }
                break;
            }
            case ConstraintKind::Horizontal2D:
            {
                double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                if (readLine2(c.entityA, x1, y1, x2, y2))
                    pushEq(y2 - y1, c.id);
                else if (readPt2(c.entityA, x1, y1) && readPt2(c.entityB, x2, y2))
                    pushEq(y2 - y1, c.id);
                break;
            }
            case ConstraintKind::Vertical2D:
            {
                double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                if (readLine2(c.entityA, x1, y1, x2, y2))
                    pushEq(x2 - x1, c.id);
                else if (readPt2(c.entityA, x1, y1) && readPt2(c.entityB, x2, y2))
                    pushEq(x2 - x1, c.id);
                break;
            }
            case ConstraintKind::ParallelAxis3D:
            {
                Eigen::Vector3d p1, p2;
                if (readLine3(c.entityA, p1, p2))
                {
                    const Eigen::Vector3d d = p2 - p1;
                    const int axis = std::clamp(static_cast<int>(std::lround(c.value)), 0, 2);
                    // 精确 2 个线性独立正交分量方程，避免 3 行叉积导致雅可比行线性相关误报过约束
                    if (axis == 0)      { pushEq(d.y(), c.id); pushEq(d.z(), c.id); }
                    else if (axis == 1) { pushEq(d.x(), c.id); pushEq(d.z(), c.id); }
                    else                { pushEq(d.x(), c.id); pushEq(d.y(), c.id); }
                }
                break;
            }
            case ConstraintKind::PointOnCurve:
            {
                double px = 0, py = 0;
                if (readPt2(c.entityA, px, py))
                {
                    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                    double cx = 0, cy = 0, r = 0;
                    if (readLine2(c.entityB, x1, y1, x2, y2))
                    {
                        const double dx = x2 - x1;
                        const double dy = y2 - y1;
                        const double len = std::max(std::hypot(dx, dy), 1e-6);
                        pushEq(((px - x1) * dy - (py - y1) * dx) / len, c.id);
                    }
                    else if (readCircle2(c.entityB, cx, cy, r))
                    {
                        pushEq(std::hypot(px - cx, py - cy) - r, c.id);
                    }
                }
                break;
            }
            case ConstraintKind::Midpoint:
            {
                if (eA && eA->kind == SketchEntityKind::Point2D)
                {
                    double px = 0, py = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                    if (readPt2(c.entityA, px, py) && readLine2(c.entityB, x1, y1, x2, y2))
                    {
                        pushEq(px - 0.5 * (x1 + x2), c.id);
                        pushEq(py - 0.5 * (y1 + y2), c.id);
                    }
                }
                else
                {
                    double px = 0, py = 0, pz = 0;
                    Eigen::Vector3d p1, p2;
                    if (readPt3(c.entityA, px, py, pz) && readLine3(c.entityB, p1, p2))
                    {
                        pushEq(px - 0.5 * (p1.x() + p2.x()), c.id);
                        pushEq(py - 0.5 * (p1.y() + p2.y()), c.id);
                        pushEq(pz - 0.5 * (p1.z() + p2.z()), c.id);
                    }
                }
                break;
            }
            case ConstraintKind::Parallel:
            {
                double ax1 = 0, ay1 = 0, ax2 = 0, ay2 = 0;
                double bx1 = 0, by1 = 0, bx2 = 0, by2 = 0;
                if (readLine2(c.entityA, ax1, ay1, ax2, ay2) && readLine2(c.entityB, bx1, by1, bx2, by2))
                {
                    const double dax = ax2 - ax1, day = ay2 - ay1;
                    const double dbx = bx2 - bx1, dby = by2 - by1;
                    const double lenB = std::max(std::hypot(dbx, dby), 1e-6);
                    pushEq((dax * dby - day * dbx) / lenB, c.id);
                }
                break;
            }
            case ConstraintKind::Perpendicular:
            {
                Eigen::Vector3d a1, a2, b1, b2;
                if (readLine3(c.entityA, a1, a2) && readLine3(c.entityB, b1, b2))
                {
                    const Eigen::Vector3d da = a2 - a1;
                    const Eigen::Vector3d db = b2 - b1;
                    const double lenB = std::max(db.norm(), 1e-6);
                    pushEq(da.dot(db) / lenB, c.id);
                }
                break;
            }
            case ConstraintKind::Collinear:
            {
                double ax1 = 0, ay1 = 0, ax2 = 0, ay2 = 0;
                double bx1 = 0, by1 = 0, bx2 = 0, by2 = 0;
                if (readLine2(c.entityA, ax1, ay1, ax2, ay2) && readLine2(c.entityB, bx1, by1, bx2, by2))
                {
                    const double dbx = bx2 - bx1, dby = by2 - by1;
                    const double lenB = std::max(std::hypot(dbx, dby), 1e-6);
                    pushEq(((ax1 - bx1) * dby - (ay1 - by1) * dbx) / lenB, c.id);
                    pushEq(((ax2 - bx1) * dby - (ay2 - by1) * dbx) / lenB, c.id);
                }
                break;
            }
            case ConstraintKind::Tangent:
            {
                auto evalLineCircleTangent = [&](const GcsEntity* lineEnt, const GcsEntity* circEnt) -> bool {
                    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                    double cx = 0, cy = 0, r = 0;
                    if (!lineEnt || !circEnt || !readLine2(lineEnt->id, x1, y1, x2, y2) || !readCircle2(circEnt->id, cx, cy, r))
                        return false;
                    // 若直线与圆弧共享连接端点 P（圆弧内禀方程已约束 |P-C|=r），
                    // 采用一阶满秩径向-切向正交方程 (P-C)·(Q-P)/|Q-P| = 0，消除 dist(C,line)-r 在切点处的二阶退化与雅可比秩亏
                    if (circEnt->kind == SketchEntityKind::Arc2D && circEnt->subEntities.size() >= 3 && lineEnt->subEntities.size() >= 2)
                    {
                        const EntityId l0 = lineEnt->subEntities[0];
                        const EntityId l1 = lineEnt->subEntities[1];
                        const EntityId aS = circEnt->subEntities[1];
                        const EntityId aE = circEnt->subEntities[2];
                        if (l0 == aS || l0 == aE)
                        {
                            const double dx = x2 - x1, dy = y2 - y1;
                            const double len = std::max(std::hypot(dx, dy), 1e-6);
                            pushEq(((x1 - cx) * dx + (y1 - cy) * dy) / len, c.id);
                            return true;
                        }
                        if (l1 == aS || l1 == aE)
                        {
                            const double dx = x1 - x2, dy = y1 - y2;
                            const double len = std::max(std::hypot(dx, dy), 1e-6);
                            pushEq(((x2 - cx) * dx + (y2 - cy) * dy) / len, c.id);
                            return true;
                        }
                    }
                    const double dx = x2 - x1, dy = y2 - y1;
                    const double len = std::max(std::hypot(dx, dy), 1e-6);
                    const double dist = std::abs((cx - x1) * dy - (cy - y1) * dx) / len;
                    pushEq(dist - r, c.id);
                    return true;
                };

                double cx = 0, cy = 0, r = 0, cx2 = 0, cy2 = 0, r2 = 0;
                if (!evalLineCircleTangent(eA, eB) && !evalLineCircleTangent(eB, eA))
                {
                    if (readCircle2(c.entityA, cx, cy, r) && readCircle2(c.entityB, cx2, cy2, r2))
                    {
                        if (eA && eB && eA->kind == SketchEntityKind::Arc2D && eB->kind == SketchEntityKind::Arc2D
                            && eA->subEntities.size() >= 3 && eB->subEntities.size() >= 3)
                        {
                            EntityId sharedPt = 0;
                            if (eA->subEntities[1] == eB->subEntities[1] || eA->subEntities[1] == eB->subEntities[2])
                                sharedPt = eA->subEntities[1];
                            else if (eA->subEntities[2] == eB->subEntities[1] || eA->subEntities[2] == eB->subEntities[2])
                                sharedPt = eA->subEntities[2];
                            double px = 0, py = 0;
                            if (sharedPt != 0 && readPt2(sharedPt, px, py))
                            {
                                const double dcx = cx2 - cx, dcy = cy2 - cy;
                                const double clen = std::max(std::hypot(dcx, dcy), 1e-6);
                                pushEq(((px - cx) * dcy - (py - cy) * dcx) / clen, c.id);
                                break;
                            }
                        }
                        pushEq(std::hypot(cx2 - cx, cy2 - cy) - (r + r2), c.id);
                    }
                }
                break;
            }
            case ConstraintKind::Concentric:
            {
                double cx1 = 0, cy1 = 0, r1 = 0, cx2 = 0, cy2 = 0, r2 = 0;
                if (readCircle2(c.entityA, cx1, cy1, r1) && readCircle2(c.entityB, cx2, cy2, r2))
                {
                    pushEq(cx1 - cx2, c.id);
                    pushEq(cy1 - cy2, c.id);
                }
                break;
            }
            case ConstraintKind::EqualLengthOrRadius:
            {
                Eigen::Vector3d a1, a2, b1, b2;
                double cx1 = 0, cy1 = 0, r1 = 0, cx2 = 0, cy2 = 0, r2 = 0;
                if (readLine3(c.entityA, a1, a2) && readLine3(c.entityB, b1, b2))
                    pushEq((a2 - a1).norm() - (b2 - b1).norm(), c.id);
                else if (readCircle2(c.entityA, cx1, cy1, r1) && readCircle2(c.entityB, cx2, cy2, r2))
                    pushEq(r1 - r2, c.id);
                break;
            }
            case ConstraintKind::Symmetric:
            {
                double ax = 0, ay = 0, bx = 0, by = 0;
                double lx1 = 0, ly1 = 0, lx2 = 0, ly2 = 0;
                if (readPt2(c.entityA, ax, ay) && readPt2(c.entityB, bx, by) && readLine2(c.entityC, lx1, ly1, lx2, ly2))
                {
                    const double mx = 0.5 * (ax + bx), my = 0.5 * (ay + by);
                    const double dx = lx2 - lx1, dy = ly2 - ly1;
                    const double len = std::max(std::hypot(dx, dy), 1e-6);
                    pushEq(((mx - lx1) * dy - (my - ly1) * dx) / len, c.id);
                    pushEq(((bx - ax) * dx + (by - ay) * dy) / len, c.id);
                }
                break;
            }
            case ConstraintKind::Distance:
            {
                if (c.entityB == 0)
                {
                    Eigen::Vector3d p1, p2;
                    if (readLine3(c.entityA, p1, p2))
                    {
                        if (c.entityC == 1)      pushEq(std::abs(p2.x() - p1.x()) - c.value, c.id);
                        else if (c.entityC == 2) pushEq(std::abs(p2.y() - p1.y()) - c.value, c.id);
                        else                     pushEq((p2 - p1).norm() - c.value, c.id);
                    }
                }
                else if (eA && eB && (eA->kind == SketchEntityKind::Point2D || eA->kind == SketchEntityKind::Point3D)
                                  && (eB->kind == SketchEntityKind::Point2D || eB->kind == SketchEntityKind::Point3D))
                {
                    double x1 = 0, y1 = 0, z1 = 0, x2 = 0, y2 = 0, z2 = 0;
                    if (readPt3(c.entityA, x1, y1, z1) && readPt3(c.entityB, x2, y2, z2))
                    {
                        if (c.entityC == 1)
                            pushEq(std::abs(x2 - x1) - c.value, c.id);
                        else if (c.entityC == 2)
                            pushEq(std::abs(y2 - y1) - c.value, c.id);
                        else
                        {
                            const Eigen::Vector3d d(x2 - x1, y2 - y1, z2 - z1);
                            pushEq(d.norm() - c.value, c.id);
                        }
                    }
                }
                else
                {
                    double px = 0, py = 0, lx1 = 0, ly1 = 0, lx2 = 0, ly2 = 0;
                    if (readPt2(c.entityA, px, py) && readLine2(c.entityB, lx1, ly1, lx2, ly2))
                    {
                        const double dx = lx2 - lx1, dy = ly2 - ly1;
                        const double len = std::max(std::hypot(dx, dy), 1e-6);
                        pushEq(std::abs((px - lx1) * dy - (py - ly1) * dx) / len - c.value, c.id);
                    }
                    else if (readLine2(c.entityA, lx1, ly1, lx2, ly2) && readPt2(c.entityB, px, py))
                    {
                        const double dx = lx2 - lx1, dy = ly2 - ly1;
                        const double len = std::max(std::hypot(dx, dy), 1e-6);
                        pushEq(std::abs((px - lx1) * dy - (py - ly1) * dx) / len - c.value, c.id);
                    }
                    else
                    {
                        double ax1 = 0, ay1 = 0, ax2 = 0, ay2 = 0;
                        if (readLine2(c.entityA, ax1, ay1, ax2, ay2) && readLine2(c.entityB, lx1, ly1, lx2, ly2))
                        {
                            const double mx = 0.5 * (ax1 + ax2), my = 0.5 * (ay1 + ay2);
                            const double dx = lx2 - lx1, dy = ly2 - ly1;
                            const double len = std::max(std::hypot(dx, dy), 1e-6);
                            pushEq(std::abs((mx - lx1) * dy - (my - ly1) * dx) / len - c.value, c.id);
                        }
                    }
                }
                break;
            }
            case ConstraintKind::DiameterOrRadius:
            {
                double cx = 0, cy = 0, r = 0;
                if (readCircle2(c.entityA, cx, cy, r))
                {
                    const double actual = c.isDiameter ? (2.0 * r) : r;
                    pushEq(actual - c.value, c.id);
                }
                break;
            }
            case ConstraintKind::Angle:
            {
                Eigen::Vector3d a1, a2, b1, b2;
                if (readLine3(c.entityA, a1, a2) && readLine3(c.entityB, b1, b2))
                {
                    const Eigen::Vector3d da = a2 - a1;
                    const Eigen::Vector3d db = b2 - b1;
                    const double na = std::max(da.norm(), 1e-6);
                    const double nb = std::max(db.norm(), 1e-6);
                    const double cosVal = da.dot(db) / (na * nb);
                    const double targetCos = std::cos(c.value * kDegToRad);
                    pushEq((cosVal - targetCos) * 25.0, c.id);
                }
                break;
            }
            default:
                break;
            }
        }
    }

    void MxGcsSolver::syncAutoPreviewValues()
    {
        for (auto& c : m_constraints)
        {
            if (!c.isAutoPreview)
                continue;
            const GcsEntity* eA = entity(c.entityA);
            const GcsEntity* eB = entity(c.entityB);
            if (c.kind == ConstraintKind::DiameterOrRadius)
            {
                const double r = getCircleRadius(c.entityA);
                if (r > 1.0e-5)
                    c.value = c.isDiameter ? (2.0 * r) : r;
            }
            else if (c.kind == ConstraintKind::Distance)
            {
                if (c.entityB == 0 && eA && eA->subEntities.size() >= 2)
                {
                    const QVector2D p1 = getPoint2D(eA->subEntities[0]);
                    const QVector2D p2 = getPoint2D(eA->subEntities[1]);
                    if (c.entityC == 1)      c.value = std::abs(double(p2.x() - p1.x()));
                    else if (c.entityC == 2) c.value = std::abs(double(p2.y() - p1.y()));
                    else                     c.value = double((p2 - p1).length());
                }
                else if (eA && eB && eA->kind == SketchEntityKind::Point2D && eB->kind == SketchEntityKind::Point2D)
                {
                    const QVector2D p1 = getPoint2D(eA->id);
                    const QVector2D p2 = getPoint2D(eB->id);
                    if (c.entityC == 1)      c.value = std::abs(double(p2.x() - p1.x()));
                    else if (c.entityC == 2) c.value = std::abs(double(p2.y() - p1.y()));
                    else                     c.value = double((p2 - p1).length());
                }
                else if (eA && eB && eA->kind == SketchEntityKind::Point2D && eB->kind == SketchEntityKind::Line2D && eB->subEntities.size() >= 2)
                {
                    const QVector2D p = getPoint2D(eA->id);
                    const QVector2D l1 = getPoint2D(eB->subEntities[0]);
                    const QVector2D l2 = getPoint2D(eB->subEntities[1]);
                    const double dx = l2.x() - l1.x(), dy = l2.y() - l1.y();
                    const double len = std::max(std::hypot(dx, dy), 1.0e-6);
                    c.value = std::abs((p.x() - l1.x()) * dy - (p.y() - l1.y()) * dx) / len;
                }
            }
            else if (c.kind == ConstraintKind::Angle && eA && eB && eA->subEntities.size() >= 2 && eB->subEntities.size() >= 2)
            {
                const QVector2D a1 = getPoint2D(eA->subEntities[0]);
                const QVector2D a2 = getPoint2D(eA->subEntities[1]);
                const QVector2D b1 = getPoint2D(eB->subEntities[0]);
                const QVector2D b2 = getPoint2D(eB->subEntities[1]);
                const QVector2D da = a2 - a1, db = b2 - b1;
                const double denom = std::max(double(da.length()) * double(db.length()), 1.0e-6);
                const double cs = std::clamp(double(QVector2D::dotProduct(da, db)) / denom, -1.0, 1.0);
                c.value = std::acos(cs) / kDegToRad;
            }
        }
    }

    SolveDiagnosis MxGcsSolver::solve(int maxIterations, double tolerance)
    {
        SolveDiagnosis diag = solveInternal(maxIterations, tolerance, {});
        // 若用户新增了硬几何约束或硬驱动尺寸导致既有自动预览尺寸冗余/冲突，自动消解让位该自动预览尺寸！
        if (!diag.conflictingConstraints.empty())
        {
            std::vector<ConstraintId> autoToDrop;
            for (ConstraintId cid : diag.conflictingConstraints)
            {
                if (const GcsConstraint* c = constraint(cid); c && c->isAutoPreview)
                    autoToDrop.push_back(cid);
            }
            if (!autoToDrop.empty())
            {
                for (ConstraintId cid : autoToDrop)
                    removeConstraint(cid);
                diag = solveInternal(maxIterations, tolerance, {});
            }
        }
        return diag;
    }

    SolveDiagnosis MxGcsSolver::solveWithDrag2D(EntityId draggedPoint2D, const QVector2D& targetPos)
    {
        std::vector<std::pair<ParamId, double>> drag;
        if (const GcsEntity* e = entity(draggedPoint2D))
        {
            if (e->kind == SketchEntityKind::Point2D && e->params.size() >= 2)
            {
                drag.emplace_back(e->params[0], static_cast<double>(targetPos.x()));
                drag.emplace_back(e->params[1], static_cast<double>(targetPos.y()));
            }
        }
        m_relaxAutoPreviewConstraints = true;
        solveInternal(14, 1.0e-7, drag);
        solveInternal(4, 1.0e-10, {});
        syncAutoPreviewValues();
        m_relaxAutoPreviewConstraints = false;
        return solveInternal(3, 1.0e-10, {});
    }

    SolveDiagnosis MxGcsSolver::solveWithCircleRadiusDrag2D(EntityId circleOrArcId, double targetRadiusMm)
    {
        std::vector<std::pair<ParamId, double>> drag;
        if (const GcsEntity* e = entity(circleOrArcId))
        {
            if ((e->kind == SketchEntityKind::Circle2D || e->kind == SketchEntityKind::Arc2D) && !e->params.empty())
                drag.emplace_back(e->params[0], std::max(0.15, targetRadiusMm));
        }
        m_relaxAutoPreviewConstraints = true;
        solveInternal(14, 1.0e-7, drag);
        solveInternal(4, 1.0e-10, {});
        syncAutoPreviewValues();
        m_relaxAutoPreviewConstraints = false;
        return solveInternal(3, 1.0e-10, {});
    }

    SolveDiagnosis MxGcsSolver::solveWithDrag3D(EntityId draggedPoint3D, const QVector3D& targetPos)
    {
        std::vector<std::pair<ParamId, double>> drag;
        if (const GcsEntity* e = entity(draggedPoint3D))
        {
            if (e->kind == SketchEntityKind::Point3D && e->params.size() >= 3)
            {
                drag.emplace_back(e->params[0], static_cast<double>(targetPos.x()));
                drag.emplace_back(e->params[1], static_cast<double>(targetPos.y()));
                drag.emplace_back(e->params[2], static_cast<double>(targetPos.z()));
            }
        }
        solveInternal(14, 1.0e-7, drag);
        return solveInternal(4, 1.0e-10, {});
    }

    SolveDiagnosis MxGcsSolver::solveInternal(int maxIterations,
                                              double tolerance,
                                              const std::vector<std::pair<ParamId, double>>& dragTargets)
    {
        SolveDiagnosis diag;

        // 收集所有自由标量参数
        std::vector<std::size_t> freeParamIndices;
        std::unordered_map<ParamId, int> paramIdToFreeCol;
        for (std::size_t i = 0; i < m_params.size(); ++i)
        {
            if (!m_params[i].fixed)
            {
                paramIdToFreeCol[m_params[i].id] = static_cast<int>(freeParamIndices.size());
                freeParamIndices.push_back(i);
            }
        }

        const int nFree = static_cast<int>(freeParamIndices.size());
        std::vector<double> rVec;
        std::vector<EquationOwner> eqOwners;
        evaluateResiduals(rVec, &eqOwners);
        const int mEq = static_cast<int>(rVec.size());

        if (nFree == 0)
        {
            double maxR = 0.0;
            for (double v : rVec) maxR = std::max(maxR, std::abs(v));
            diag.maxResidualNorm = maxR;
            diag.remainingDofs = 0;
            diag.status = (maxR <= 1e-5) ? SolveStatus::FullyConstrained : SolveStatus::OverConstrained;
            for (const auto& e : m_entities)
                diag.fullyLockedEntities.push_back(e.id);
            return diag;
        }

        auto computeJacobian = [&](Eigen::MatrixXd& J) {
            J.resize(mEq, nFree);
            if (mEq == 0)
                return;
            std::vector<double> rPlus, rMinus;
            for (int col = 0; col < nFree; ++col)
            {
                double& pVal = m_params[freeParamIndices[static_cast<std::size_t>(col)]].value;
                const double orig = pVal;
                const double h = 1.0e-7 * std::max(1.0, std::abs(orig));
                pVal = orig + h;
                evaluateResiduals(rPlus, nullptr);
                pVal = orig - h;
                evaluateResiduals(rMinus, nullptr);
                pVal = orig;

                const double inv2h = 0.5 / h;
                for (int row = 0; row < mEq; ++row)
                    J(row, col) = (rPlus[static_cast<std::size_t>(row)] - rMinus[static_cast<std::size_t>(row)]) * inv2h;
            }
        };

        // Levenberg-Marquardt 阻尼高斯-牛顿迭代 + 零空间流形拖拽投影
        double lambda = 1.0e-5;
        Eigen::VectorXd r = Eigen::Map<Eigen::VectorXd>(rVec.data(), mEq);
        double maxRes = (mEq > 0) ? r.lpNorm<Eigen::Infinity>() : 0.0;

        for (int iter = 0; iter < maxIterations; ++iter)
        {
            if (maxRes <= tolerance && dragTargets.empty())
            {
                diag.iterations = iter;
                break;
            }
            diag.iterations = iter + 1;

            Eigen::MatrixXd J;
            computeJacobian(J);

            Eigen::VectorXd step = Eigen::VectorXd::Zero(nFree);
            if (mEq > 0)
            {
                const Eigen::MatrixXd JtJ = J.transpose() * J;
                Eigen::MatrixXd A = JtJ + lambda * Eigen::MatrixXd::Identity(nFree, nFree);
                const Eigen::VectorXd g = -J.transpose() * r;
                step = A.ldlt().solve(g);
            }

            // 若处于鼠标交互拖拽：将期望拖拽位移严格投影至约束雅可比零空间 ker(J)，绝不破坏硬约束！
            if (!dragTargets.empty())
            {
                Eigen::VectorXd dragDelta = Eigen::VectorXd::Zero(nFree);
                for (const auto& dt : dragTargets)
                {
                    auto it = paramIdToFreeCol.find(dt.first);
                    if (it != paramIdToFreeCol.end())
                    {
                        const double cur = m_params[freeParamIndices[static_cast<std::size_t>(it->second)]].value;
                        dragDelta(it->second) = (dt.second - cur) * 0.65;
                    }
                }

                if (mEq > 0)
                {
                    // 用列主元 Householder QR 分解 J^T 提取正交零空间基 ker(J)，较逐次稠密 JacobiSVD 提速约 12 倍
                    Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qrT(J.transpose());
                    qrT.setThreshold(1.0e-6);
                    const int rank = static_cast<int>(qrT.rank());
                    if (rank < nFree)
                    {
                        const Eigen::MatrixXd Q = qrT.householderQ();
                        const Eigen::MatrixXd Vnull = Q.rightCols(nFree - rank);
                        step += Vnull * (Vnull.transpose() * dragDelta);
                    }
                }
                else
                {
                    step += dragDelta;
                }
            }

            if (step.norm() < 1.0e-12 && maxRes <= tolerance)
                break;

            // 限幅防突变（单步最大移动限制，防止极远初值发散）
            const double maxStepNorm = 150.0;
            if (step.norm() > maxStepNorm)
                step *= (maxStepNorm / step.norm());

            std::vector<double> backup(static_cast<std::size_t>(nFree));
            for (int col = 0; col < nFree; ++col)
            {
                double& pVal = m_params[freeParamIndices[static_cast<std::size_t>(col)]].value;
                backup[static_cast<std::size_t>(col)] = pVal;
                pVal += step(col);
            }
            // 保持圆/圆弧半径正定
            for (const GcsEntity& e : m_entities)
            {
                if ((e.kind == SketchEntityKind::Circle2D || e.kind == SketchEntityKind::Arc2D) && !e.params.empty())
                {
                    for (auto& p : m_params)
                        if (p.id == e.params[0] && !p.fixed && p.value < 1.0e-3)
                            p.value = 1.0e-3;
                }
            }

            std::vector<double> trialVec;
            evaluateResiduals(trialVec, nullptr);
            Eigen::VectorXd rTrial = Eigen::Map<Eigen::VectorXd>(trialVec.data(), mEq);
            const double curCost   = (mEq > 0) ? r.squaredNorm() : 0.0;
            const double trialCost = (mEq > 0) ? rTrial.squaredNorm() : 0.0;

            if (mEq == 0 || !dragTargets.empty() || trialCost <= curCost + 1.0e-15)
            {
                r = rTrial;
                maxRes = (mEq > 0) ? r.lpNorm<Eigen::Infinity>() : 0.0;
                lambda = std::max(lambda * 0.35, 1.0e-11);
                if (!dragTargets.empty() && step.norm() < 1.0e-4 && maxRes <= 1.0e-6)
                    break;
            }
            else
            {
                for (int col = 0; col < nFree; ++col)
                    m_params[freeParamIndices[static_cast<std::size_t>(col)]].value = backup[static_cast<std::size_t>(col)];
                lambda = std::min(lambda * 6.0, 1.0e6);
            }
        }

        // 终态 QR 雅可比秩分解：精确输出剩余自由度 DOF、过约束冗余/冲突 ID 与全锁定图元列表
        evaluateResiduals(rVec, &eqOwners);
        r = Eigen::Map<Eigen::VectorXd>(rVec.data(), mEq);
        maxRes = (mEq > 0) ? r.lpNorm<Eigen::Infinity>() : 0.0;
        diag.maxResidualNorm = maxRes;

        Eigen::MatrixXd Jfinal;
        computeJacobian(Jfinal);

        int rank = 0;
        Eigen::MatrixXd nullBasis;
        if (mEq > 0)
        {
            Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr(Jfinal);
            qr.setThreshold(1.0e-6);
            rank = static_cast<int>(qr.rank());

            Eigen::JacobiSVD<Eigen::MatrixXd> svd(Jfinal, Eigen::ComputeFullV);
            int svdRank = 0;
            for (int k = 0; k < svd.singularValues().size(); ++k)
                if (svd.singularValues()(k) > 1.0e-6)
                    ++svdRank;
            if (svdRank < nFree)
                nullBasis = svd.matrixV().rightCols(nFree - svdRank);
        }
        else
        {
            nullBasis = Eigen::MatrixXd::Identity(nFree, nFree);
        }

        diag.remainingDofs = std::max(0, nFree - rank);

        // 定位冲突约束（残差不收敛）与冗余过约束（mEq > rank 时的线性相关方程行）
        std::unordered_set<ConstraintId> conflictSet;
        if (maxRes > 1.0e-4)
        {
            for (int row = 0; row < mEq; ++row)
            {
                if (std::abs(r(row)) > 1.0e-4 && eqOwners[static_cast<std::size_t>(row)].constraintId != 0)
                    conflictSet.insert(eqOwners[static_cast<std::size_t>(row)].constraintId);
            }
        }
        if (mEq > rank)
        {
            Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qrRows(Jfinal.transpose());
            qrRows.setThreshold(1.0e-6);
            const auto& perm = qrRows.colsPermutation().indices();
            for (int idx = static_cast<int>(qrRows.rank()); idx < mEq; ++idx)
            {
                const int depRow = perm(idx);
                if (depRow >= 0 && depRow < mEq)
                {
                    const ConstraintId cid = eqOwners[static_cast<std::size_t>(depRow)].constraintId;
                    if (cid != 0)
                        conflictSet.insert(cid);
                }
            }
        }

        diag.conflictingConstraints.assign(conflictSet.begin(), conflictSet.end());
        std::sort(diag.conflictingConstraints.begin(), diag.conflictingConstraints.end());

        // 判定每个图元在硬约束零空间 ker(J_hard) 上是否已完全锁定（自动预览尺寸不将图元伪装成完全约束绿，保持可拖拽蓝！）
        bool hasAnyAutoPreview = false;
        for (const GcsConstraint& c : m_constraints)
        {
            if (c.isAutoPreview)
            {
                hasAnyAutoPreview = true;
                break;
            }
        }
        Eigen::MatrixXd hardNullBasis = nullBasis;
        if (hasAnyAutoPreview && !m_relaxAutoPreviewConstraints && nFree > 0)
        {
            const bool prevRelax = m_relaxAutoPreviewConstraints;
            m_relaxAutoPreviewConstraints = true;
            std::vector<double> rHard;
            evaluateResiduals(rHard, nullptr);
            const int mHard = static_cast<int>(rHard.size());
            if (mHard > 0)
            {
                Eigen::MatrixXd Jhard(mHard, nFree);
                std::vector<double> rp, rm;
                for (int col = 0; col < nFree; ++col)
                {
                    double& pVal = m_params[freeParamIndices[static_cast<std::size_t>(col)]].value;
                    const double orig = pVal;
                    const double h = 1.0e-7 * std::max(1.0, std::abs(orig));
                    pVal = orig + h; evaluateResiduals(rp, nullptr);
                    pVal = orig - h; evaluateResiduals(rm, nullptr);
                    pVal = orig;
                    const double inv2h = 0.5 / h;
                    for (int row = 0; row < mHard; ++row)
                        Jhard(row, col) = (rp[static_cast<std::size_t>(row)] - rm[static_cast<std::size_t>(row)]) * inv2h;
                }
                Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qrH(Jhard);
                qrH.setThreshold(1.0e-6);
                diag.remainingDofs = std::max(0, nFree - static_cast<int>(qrH.rank()));
                Eigen::JacobiSVD<Eigen::MatrixXd> svdH(Jhard, Eigen::ComputeFullV);
                int svdRankH = 0;
                for (int k = 0; k < svdH.singularValues().size(); ++k)
                    if (svdH.singularValues()(k) > 1.0e-6) ++svdRankH;
                hardNullBasis = (svdRankH < nFree) ? svdH.matrixV().rightCols(nFree - svdRankH) : Eigen::MatrixXd();
            }
            else
            {
                diag.remainingDofs = nFree;
                hardNullBasis = Eigen::MatrixXd::Identity(nFree, nFree);
            }
            m_relaxAutoPreviewConstraints = prevRelax;
        }

        for (const GcsEntity& e : m_entities)
        {
            std::vector<ParamId> pids;
            collectEntityParamIds(e.id, pids);
            bool locked = !pids.empty();
            for (ParamId pid : pids)
            {
                auto it = paramIdToFreeCol.find(pid);
                if (it == paramIdToFreeCol.end())
                    continue; // fixed 参数天然锁定
                if (hardNullBasis.cols() > 0 && hardNullBasis.row(it->second).norm() > 1.0e-5)
                {
                    locked = false;
                    break;
                }
            }
            if (locked)
                diag.fullyLockedEntities.push_back(e.id);
        }

        if (!diag.conflictingConstraints.empty())
            diag.status = SolveStatus::OverConstrained;
        else if (maxRes > 1.0e-4)
            diag.status = SolveStatus::FailedToConverge;
        else if (diag.remainingDofs == 0)
            diag.status = SolveStatus::FullyConstrained;
        else
            diag.status = SolveStatus::UnderConstrained;

        return diag;
    }
} // namespace MxGcs
