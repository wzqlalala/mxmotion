#include "RenderBgfx/MxTransformGizmo.h"

#include <algorithm>
#include <cmath>

namespace MxRender
{
    namespace
    {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kRadToDeg = 180.0f / kPi;

        uint32_t packAbgr(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
        {
            return (static_cast<uint32_t>(a) << 24)
                 | (static_cast<uint32_t>(b) << 16)
                 | (static_cast<uint32_t>(g) << 8)
                 | static_cast<uint32_t>(r);
        }

        void pushSeg(std::vector<MxGeo::RenderEdgeVertex>& out,
                     const QVector3D& a,
                     const QVector3D& b,
                     uint32_t col)
        {
            const float len = (b - a).length();
            out.push_back({a.x(), a.y(), a.z(), col, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), col, len,  0.0f});
        }

        void appendConeTip(std::vector<MxGeo::RenderSolidVertex>& outTris,
                           const QVector3D& baseCenter,
                           const QVector3D& unitDir,
                           float radius,
                           float length,
                           uint32_t col)
        {
            const QVector3D ref = (std::abs(unitDir.z()) < 0.85f) ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0);
            const QVector3D u = QVector3D::crossProduct(ref, unitDir).normalized();
            const QVector3D v = QVector3D::crossProduct(unitDir, u).normalized();
            const QVector3D apex = baseCenter + unitDir * length;

            constexpr int kSlices = 16;
            for (int i = 0; i < kSlices; ++i)
            {
                const float a0 = (static_cast<float>(i)     / kSlices) * 2.0f * kPi;
                const float a1 = (static_cast<float>(i + 1) / kSlices) * 2.0f * kPi;
                const QVector3D r0 = u * std::cos(a0) + v * std::sin(a0);
                const QVector3D r1 = u * std::cos(a1) + v * std::sin(a1);
                const QVector3D p0 = baseCenter + r0 * radius;
                const QVector3D p1 = baseCenter + r1 * radius;
                const QVector3D nSide = (r0 + r1 + unitDir * 0.5f).normalized();

                // 锥面
                outTris.push_back({p0.x(),   p0.y(),   p0.z(),   nSide.x(), nSide.y(), nSide.z(), col, 0, 0});
                outTris.push_back({p1.x(),   p1.y(),   p1.z(),   nSide.x(), nSide.y(), nSide.z(), col, 0, 0});
                outTris.push_back({apex.x(), apex.y(), apex.z(), nSide.x(), nSide.y(), nSide.z(), col, 0, 0});

                // 底盖
                const QVector3D nBase = -unitDir;
                outTris.push_back({baseCenter.x(), baseCenter.y(), baseCenter.z(), nBase.x(), nBase.y(), nBase.z(), col, 0, 0});
                outTris.push_back({p1.x(),         p1.y(),         p1.z(),         nBase.x(), nBase.y(), nBase.z(), col, 0, 0});
                outTris.push_back({p0.x(),         p0.y(),         p0.z(),         nBase.x(), nBase.y(), nBase.z(), col, 0, 0});
            }
        }
    } // namespace

    void MxTransformGizmo::bindTargetNode(uint32_t nodeId, const QVector3D& worldPivot,const QMatrix4x4& world)
    {
        if(m_attached && m_targetNodeId==nodeId) {
            m_pivotWorld=world.map(m_localPivot);
            m_basis=(QQuaternion::fromRotationMatrix(world.normalMatrix())*m_localBasis).normalized();
            return;
        }
        m_attached=false;m_basis=QQuaternion();
        m_targetNodeId = nodeId;
        m_pivotWorld   = worldPivot;
    }

    void MxTransformGizmo::attachToGeometry(const MxGeo::SmartPickHit& hit,const QMatrix4x4& world)
    {
        // 仅切换操纵器的参考点与方向，附件本身不产生装配约束或改变位姿。
        if(!hit.isValid())return;
        m_targetNodeId=hit.instanceNodeId;
        m_pivotWorld=hit.worldHitPoint;
        QVector3D z(0,0,1);
        if(hit.hasAnalyticInference) {
            using Feature=MxGeo::AnalyticFeatureMeta::FeatureKind;
            const auto& f=hit.worldFeature;
            if(f.kind==Feature::Sphere || f.kind==Feature::CircleEdge || f.hasInferredAxis())
                m_pivotWorld=f.origin;
            if(f.kind!=Feature::Sphere && f.axis.lengthSquared()>1.e-8f)z=f.axis.normalized();
        }
        m_basis=QQuaternion::rotationTo(QVector3D(0,0,1),z);
        m_localPivot=world.inverted().map(m_pivotWorld);
        m_localBasis=QQuaternion::fromRotationMatrix(world.normalMatrix()).conjugated()*m_basis;
        m_attached=true;
    }

    void MxTransformGizmo::clearTargetNode()
    {
        cancelDrag();
        m_attached=false;m_basis=QQuaternion();
        m_targetNodeId = 0;
        m_hoveredHandle = GizmoHandle::None;
    }

    float MxTransformGizmo::computeWorldScale(const MxCamera& camera, int viewportHeight) const
    {
        const float vpH = static_cast<float>(std::max(viewportHeight, 64));
        if (camera.isOrthographic())
            return std::max(camera.worldUnitsPerPixel(viewportHeight) * 88.0f, 0.02f);
        const float distToCam = std::max((camera.eyePosition() - m_pivotWorld).length(), 0.05f);
        // 36° 视场角下每像素世界长度 * 88px 恒定视觉半径
        const float worldPerPx = (2.0f * distToCam * std::tan(18.0f * kPi / 180.0f)) / vpH;
        return std::max(worldPerPx * 88.0f, 0.02f);
    }

    QVector3D MxTransformGizmo::axisVector(GizmoHandle h) const
    {
        switch (h)
        {
        case GizmoHandle::TranslateX:
        case GizmoHandle::RotateX:
        case GizmoHandle::TranslateYZ:
            return m_basis.rotatedVector(QVector3D(1.0f, 0.0f, 0.0f));
        case GizmoHandle::TranslateY:
        case GizmoHandle::RotateY:
        case GizmoHandle::TranslateZX:
            return m_basis.rotatedVector(QVector3D(0.0f, 1.0f, 0.0f));
        case GizmoHandle::TranslateZ:
        case GizmoHandle::RotateZ:
        case GizmoHandle::TranslateXY:
            return zDirection();
        default:
            return QVector3D(0.0f, 0.0f, 1.0f);
        }
    }

    bool MxTransformGizmo::projectRayOntoAxisParameter(const QVector3D& axisOrigin,
                                                       const QVector3D& axisUnitDir,
                                                       const QVector3D& rayOrig,
                                                       const QVector3D& rayDir,
                                                       float& outAxisParam,
                                                       float* outRayAxisDist)
    {
        const QVector3D d = rayDir.normalized();
        const QVector3D a = axisUnitDir.normalized();
        const QVector3D w0 = axisOrigin - rayOrig;
        const float b = QVector3D::dotProduct(a, d);
        const float denom = 1.0f - b * b;
        if (denom < 1e-5f)
            return false;

        const float dDotW = QVector3D::dotProduct(d, w0);
        const float aDotW = QVector3D::dotProduct(a, w0);
        const float sAxis = (b * dDotW - aDotW) / denom;
        const float tRay  = (dDotW - b * aDotW) / denom;
        if (tRay < 0.0f)
            return false;

        outAxisParam = sAxis;
        if (outRayAxisDist)
        {
            const QVector3D pAxis = axisOrigin + a * sAxis;
            const QVector3D pRay  = rayOrig + d * tRay;
            *outRayAxisDist = (pAxis - pRay).length();
        }
        return true;
    }

    bool MxTransformGizmo::intersectRayPlane(const QVector3D& planeOrigin,
                                             const QVector3D& planeNormal,
                                             const QVector3D& rayOrig,
                                             const QVector3D& rayDir,
                                             QVector3D& outHitPt)
    {
        const QVector3D d = rayDir.normalized();
        const float denom = QVector3D::dotProduct(d, planeNormal);
        if (std::abs(denom) < 1e-5f)
            return false;
        const float t = QVector3D::dotProduct(planeOrigin - rayOrig, planeNormal) / denom;
        if (t < 0.0f)
            return false;
        outHitPt = rayOrig + d * t;
        return true;
    }

    GizmoHandle MxTransformGizmo::hitTest(const QVector3D& rayOrig,
                                          const QVector3D& rayDir,
                                          float worldScale) const
    {
        if (!m_enabled || m_targetNodeId == 0)
            return GizmoHandle::None;

        GizmoHandle bestHandle = GizmoHandle::None;
        float bestTol = worldScale * 0.11f;

        // 1. 三轴平移杆与箭头 (参数区间 [0.12 * S, 1.08 * S])
        const GizmoHandle transHandles[3] = {
            GizmoHandle::TranslateX, GizmoHandle::TranslateY, GizmoHandle::TranslateZ
        };
        for (GizmoHandle th : transHandles)
        {
            float s = 0.0f, dist = 1e30f;
            if (projectRayOntoAxisParameter(m_pivotWorld, axisVector(th), rayOrig, rayDir, s, &dist))
            {
                if (s >= worldScale * 0.12f && s <= worldScale * 1.12f && dist < bestTol)
                {
                    bestTol = dist;
                    bestHandle = th;
                }
            }
        }
        if (bestHandle != GizmoHandle::None)
            return bestHandle;

        // 2. 双轴平面滑块方块 ([0.22 * S .. 0.42 * S])
        struct PlaneCheck { GizmoHandle h; QVector3D u, v, n; };
        const auto x=axisVector(GizmoHandle::TranslateX),y=axisVector(GizmoHandle::TranslateY),z=zDirection();
        const PlaneCheck planes[3] = {{GizmoHandle::TranslateXY,x,y,z},{GizmoHandle::TranslateYZ,y,z,x},
                                      {GizmoHandle::TranslateZX,z,x,y}};
        for (const auto& pc : planes)
        {
            QVector3D hp;
            if (intersectRayPlane(m_pivotWorld, pc.n, rayOrig, rayDir, hp))
            {
                const QVector3D rel = hp - m_pivotWorld;
                const float cu = QVector3D::dotProduct(rel, pc.u);
                const float cv = QVector3D::dotProduct(rel, pc.v);
                if (cu >= worldScale * 0.20f && cu <= worldScale * 0.44f
                    && cv >= worldScale * 0.20f && cv <= worldScale * 0.44f)
                {
                    return pc.h;
                }
            }
        }

        // 3. 三轴旋转圆环 (半径 0.78 * worldScale)
        const float ringR = worldScale * 0.78f;
        float bestRingDiff = worldScale * 0.09f;
        const GizmoHandle rotHandles[3] = {
            GizmoHandle::RotateX, GizmoHandle::RotateY, GizmoHandle::RotateZ
        };
        for (GizmoHandle rh : rotHandles)
        {
            QVector3D hp;
            if (intersectRayPlane(m_pivotWorld, axisVector(rh), rayOrig, rayDir, hp))
            {
                const float rDiff = std::abs((hp - m_pivotWorld).length() - ringR);
                if (rDiff < bestRingDiff)
                {
                    bestRingDiff = rDiff;
                    bestHandle = rh;
                }
            }
        }
        return bestHandle;
    }

    bool MxTransformGizmo::beginDrag(GizmoHandle handle,
                                     const QMatrix4x4& startNodeWorldMtx,
                                     const QVector3D& rayOrig,
                                     const QVector3D& rayDir)
    {
        if (!m_enabled || m_targetNodeId == 0 || handle == GizmoHandle::None)
            return false;

        m_activeHandle      = handle;
        m_startWorldMtx     = startNodeWorldMtx;
        m_currentWorldMtx   = startNodeWorldMtx;
        m_startPivotWorld   = m_pivotWorld;
        m_currentDeltaAngleDeg = 0.0f;

        if (handle == GizmoHandle::TranslateX || handle == GizmoHandle::TranslateY || handle == GizmoHandle::TranslateZ)
        {
            return projectRayOntoAxisParameter(m_startPivotWorld, axisVector(handle), rayOrig, rayDir, m_startAxisParam);
        }
        if (handle == GizmoHandle::TranslateXY || handle == GizmoHandle::TranslateYZ || handle == GizmoHandle::TranslateZX)
        {
            return intersectRayPlane(m_startPivotWorld, axisVector(handle), rayOrig, rayDir, m_startPlaneHit);
        }
        if (handle == GizmoHandle::RotateX || handle == GizmoHandle::RotateY || handle == GizmoHandle::RotateZ)
        {
            QVector3D hp;
            if (!intersectRayPlane(m_startPivotWorld, axisVector(handle), rayOrig, rayDir, hp))
                return false;
            QVector3D radial = hp - m_startPivotWorld;
            if (radial.lengthSquared() < 1e-6f)
                return false;
            m_startRingRadialDir = radial.normalized();
            return true;
        }
        return false;
    }

    bool MxTransformGizmo::updateDrag(const QVector3D& rayOrig,
                                      const QVector3D& rayDir,
                                      bool snapIncrement,
                                      QMatrix4x4& outNewWorldMtx,
                                      QString* outStatusText)
    {
        if (m_activeHandle == GizmoHandle::None)
            return false;

        const QVector3D ax = axisVector(m_activeHandle);

        if (m_activeHandle == GizmoHandle::TranslateX
            || m_activeHandle == GizmoHandle::TranslateY
            || m_activeHandle == GizmoHandle::TranslateZ)
        {
            float curParam = 0.0f;
            if (!projectRayOntoAxisParameter(m_startPivotWorld, ax, rayOrig, rayDir, curParam))
                return false;
            float deltaMm = curParam - m_startAxisParam;
            if (snapIncrement)
                deltaMm = std::round(deltaMm / 5.0f) * 5.0f;

            const QVector3D shift = ax * deltaMm;
            QMatrix4x4 tr;
            tr.translate(shift);
            m_currentWorldMtx = tr * m_startWorldMtx;
            m_pivotWorld = m_startPivotWorld + shift;
            outNewWorldMtx = m_currentWorldMtx;
            if (outStatusText)
                *outStatusText = QStringLiteral("%1：位移 Δ = %2 mm").arg(handleDisplayName(m_activeHandle)).arg(deltaMm, 0, 'f', 2);
            return true;
        }

        if (m_activeHandle == GizmoHandle::TranslateXY
            || m_activeHandle == GizmoHandle::TranslateYZ
            || m_activeHandle == GizmoHandle::TranslateZX)
        {
            QVector3D curHit;
            if (!intersectRayPlane(m_startPivotWorld, ax, rayOrig, rayDir, curHit))
                return false;
            QVector3D shift = curHit - m_startPlaneHit;
            if (snapIncrement)
            {
                auto uv=m_basis.conjugated().rotatedVector(shift);
                for(int i=0;i<3;++i)uv[i]=std::round(uv[i]/5.0f)*5.0f;
                shift=m_basis.rotatedVector(uv);
            }
            QMatrix4x4 tr;
            tr.translate(shift);
            m_currentWorldMtx = tr * m_startWorldMtx;
            m_pivotWorld = m_startPivotWorld + shift;
            outNewWorldMtx = m_currentWorldMtx;
            if (outStatusText)
            {
                *outStatusText = QStringLiteral("%1：平面位移 %2, %3, %4 mm")
                    .arg(handleDisplayName(m_activeHandle))
                    .arg(shift.x(), 0, 'f', 1).arg(shift.y(), 0, 'f', 1).arg(shift.z(), 0, 'f', 1);
            }
            return true;
        }

        if (m_activeHandle == GizmoHandle::RotateX
            || m_activeHandle == GizmoHandle::RotateY
            || m_activeHandle == GizmoHandle::RotateZ)
        {
            QVector3D curHit;
            if (!intersectRayPlane(m_startPivotWorld, ax, rayOrig, rayDir, curHit))
                return false;
            QVector3D curRadial = curHit - m_startPivotWorld;
            if (curRadial.lengthSquared() < 1e-6f)
                return false;
            curRadial.normalize();

            const float sinA = QVector3D::dotProduct(QVector3D::crossProduct(m_startRingRadialDir, curRadial), ax);
            const float cosA = QVector3D::dotProduct(m_startRingRadialDir, curRadial);
            float deg = std::atan2(sinA, cosA) * kRadToDeg;
            if (snapIncrement)
                deg = std::round(deg / 15.0f) * 15.0f;
            m_currentDeltaAngleDeg = deg;

            QMatrix4x4 rotAroundPivot;
            rotAroundPivot.translate(m_startPivotWorld);
            rotAroundPivot.rotate(deg, ax);
            rotAroundPivot.translate(-m_startPivotWorld);

            m_currentWorldMtx = rotAroundPivot * m_startWorldMtx;
            m_pivotWorld = m_startPivotWorld;
            outNewWorldMtx = m_currentWorldMtx;
            if (outStatusText)
                *outStatusText = QStringLiteral("%1：旋转角 Δθ = %2°").arg(handleDisplayName(m_activeHandle)).arg(deg, 0, 'f', 2);
            return true;
        }

        return false;
    }

    void MxTransformGizmo::endDrag(QMatrix4x4& outStartWorldMtx, QMatrix4x4& outFinalWorldMtx)
    {
        outStartWorldMtx = m_startWorldMtx;
        outFinalWorldMtx = m_currentWorldMtx;
        m_activeHandle   = GizmoHandle::None;
        m_currentDeltaAngleDeg = 0.0f;
    }

    void MxTransformGizmo::cancelDrag()
    {
        if (m_activeHandle != GizmoHandle::None)
            m_pivotWorld = m_startPivotWorld;
        m_activeHandle = GizmoHandle::None;
        m_currentDeltaAngleDeg = 0.0f;
    }

    void MxTransformGizmo::buildRenderGeometry(float worldScale,
                                               std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
                                               std::vector<MxGeo::RenderEdgeVertex>& outLines) const
    {
        if (!m_enabled || m_targetNodeId == 0)
            return;

        const uint32_t colGold = packAbgr(250, 204, 21, 255);
        auto pickCol = [&](GizmoHandle h, uint32_t baseCol) -> uint32_t {
            if (m_activeHandle == h || (m_activeHandle == GizmoHandle::None && m_hoveredHandle == h))
                return colGold;
            return baseCol;
        };

        const uint32_t colX = pickCol(GizmoHandle::TranslateX, packAbgr(239, 68, 68, 255));
        const uint32_t colY = pickCol(GizmoHandle::TranslateY, packAbgr(34, 197, 94, 255));
        const uint32_t colZ = pickCol(GizmoHandle::TranslateZ, packAbgr(59, 130, 246, 255));

        const float shaftEnd = worldScale * 0.84f;
        const float coneLen  = worldScale * 0.24f;
        const float coneRad  = worldScale * 0.068f;

        // 1. 三轴平移轴杆与三维圆锥箭头
        const auto x=axisVector(GizmoHandle::TranslateX),y=axisVector(GizmoHandle::TranslateY),z=zDirection();
        auto shaft=[&](const QVector3D& v,uint32_t col){
            const auto head=m_pivotWorld+shaftEnd*v;
            pushSeg(outLines,m_pivotWorld,head,col);
            appendConeTip(outSolidTris,head,v,coneRad,coneLen,col);
        };
        shaft(x,colX);shaft(y,colY);shaft(z,colZ);
        // 中心抓取区与视口按下判定采用相同的屏幕比例。
        const float r=worldScale*.078f;
        const auto center=packAbgr(202,61,43,255);
        appendConeTip(outSolidTris,m_pivotWorld,z,r,r,center);
        appendConeTip(outSolidTris,m_pivotWorld,-z,r,r,center);

        // 2. 双轴平面平移框
        auto drawPlaneQuad = [&](GizmoHandle h, const QVector3D& u, const QVector3D& v, uint32_t baseCol) {
            const uint32_t c = pickCol(h, baseCol);
            const float a = worldScale * 0.22f;
            const float b = worldScale * 0.40f;
            const QVector3D p0 = m_pivotWorld + u * a + v * a;
            const QVector3D p1 = m_pivotWorld + u * b + v * a;
            const QVector3D p2 = m_pivotWorld + u * b + v * b;
            const QVector3D p3 = m_pivotWorld + u * a + v * b;
            pushSeg(outLines, p0, p1, c);
            pushSeg(outLines, p1, p2, c);
            pushSeg(outLines, p2, p3, c);
            pushSeg(outLines, p3, p0, c);
        };
        drawPlaneQuad(GizmoHandle::TranslateXY,x,y,packAbgr(59,130,246,210));
        drawPlaneQuad(GizmoHandle::TranslateYZ,y,z,packAbgr(239,68,68,210));
        drawPlaneQuad(GizmoHandle::TranslateZX,z,x,packAbgr(34,197,94,210));

        // 3. 三轴旋转圆环 (半径 0.78 * worldScale)
        const float ringR = worldScale * 0.78f;
        auto drawRotRing = [&](GizmoHandle h, const QVector3D& u, const QVector3D& v, uint32_t baseCol) {
            const uint32_t c = pickCol(h, baseCol);
            constexpr int kSegs = 56;
            QVector3D prev = m_pivotWorld + u * ringR;
            for (int i = 1; i <= kSegs; ++i)
            {
                const float ang = (static_cast<float>(i) / kSegs) * 2.0f * kPi;
                const QVector3D cur = m_pivotWorld + (u * std::cos(ang) + v * std::sin(ang)) * ringR;
                pushSeg(outLines, prev, cur, c);
                prev = cur;
            }
        };
        drawRotRing(GizmoHandle::RotateX,y,z,packAbgr(248,113,113,225));
        drawRotRing(GizmoHandle::RotateY,z,x,packAbgr(74,222,128,225));
        drawRotRing(GizmoHandle::RotateZ,x,y,packAbgr(96,165,250,225));
    }

    QString MxTransformGizmo::handleDisplayName(GizmoHandle h)
    {
        switch (h)
        {
        case GizmoHandle::TranslateX:  return QStringLiteral("沿 X 轴平移");
        case GizmoHandle::TranslateY:  return QStringLiteral("沿 Y 轴平移");
        case GizmoHandle::TranslateZ:  return QStringLiteral("沿 Z 轴平移");
        case GizmoHandle::TranslateXY: return QStringLiteral("沿 XY 平面平移");
        case GizmoHandle::TranslateYZ: return QStringLiteral("沿 YZ 平面平移");
        case GizmoHandle::TranslateZX: return QStringLiteral("沿 ZX 平面平移");
        case GizmoHandle::RotateX:     return QStringLiteral("绕 X 轴旋转");
        case GizmoHandle::RotateY:     return QStringLiteral("绕 Y 轴旋转");
        case GizmoHandle::RotateZ:     return QStringLiteral("绕 Z 轴旋转");
        default:                       return QStringLiteral("未命中操纵轴");
        }
    }
} // namespace MxRender
