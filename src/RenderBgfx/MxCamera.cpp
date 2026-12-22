#include "RenderBgfx/MxCamera.h"

#include <QVector4D>

#include <algorithm>
#include <cmath>

namespace MxRender
{
    namespace
    {
        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

        QMatrix4x4 makeRightHandedPerspectiveD3D(float fovYRad, float aspect, float zNear, float zFar, bool homogeneousNdc)
        {
            const float f = 1.0f / std::tan(fovYRad * 0.5f);
            QMatrix4x4 m;
            m.fill(0.0f);
            m(0, 0) = f / std::max(aspect, 1e-4f);
            m(1, 1) = f;
            if (homogeneousNdc)
            {
                // OpenGL [-1, 1] NDC Z
                m(2, 2) = (zFar + zNear) / (zNear - zFar);
                m(2, 3) = (2.0f * zFar * zNear) / (zNear - zFar);
            }
            else
            {
                // D3D11 [0, 1] NDC Z (右手视图空间：相机朝 -Z，z_view = -zNear 映射到 0，-zFar 映射到 1)
                m(2, 2) = zFar / (zNear - zFar);
                m(2, 3) = (zNear * zFar) / (zNear - zFar);
            }
            m(3, 2) = -1.0f;
            return m;
        }

        QMatrix4x4 makeRightHandedOrthoD3D(float left, float right, float bottom, float top, float zNear, float zFar, bool homogeneousNdc)
        {
            QMatrix4x4 m;
            m.fill(0.0f);
            const float rl = right - left;
            const float tb = top - bottom;
            const float nf = zNear - zFar;

            m(0, 0) = 2.0f / rl;
            m(1, 1) = 2.0f / tb;
            m(0, 3) = -(right + left) / rl;
            m(1, 3) = -(top + bottom) / tb;
            if (homogeneousNdc)
            {
                m(2, 2) = 2.0f / nf;
                m(2, 3) = (zFar + zNear) / nf;
            }
            else
            {
                m(2, 2) = 1.0f / nf;
                m(2, 3) = zNear / nf;
            }
            m(3, 3) = 1.0f;
            return m;
        }
    } // namespace

    MxCamera::MxCamera()
    {
        setStandardView(StandardView::Isometric);
    }

    void MxCamera::setOrthographic(bool ortho)
    {
        if (m_orthographic == ortho)
            return;
        const float tanHalf = std::max(std::tan(m_fovYDeg * 0.5f * kDegToRad), 1.0e-4f);
        if (ortho)
            m_orthoHalfHeight = std::max(0.01f, m_distance * tanHalf);
        else
            m_distance = std::max(0.03f, m_orthoHalfHeight / tanHalf);
        m_orthographic = ortho;
    }

    void MxCamera::setDistance(float d)
    {
        m_distance = std::clamp(d, 0.03f, 1.0e7f);
        m_orthoHalfHeight = std::max(0.01f, m_distance * std::tan(m_fovYDeg * 0.5f * kDegToRad));
    }

    void MxCamera::setOrthoHalfHeight(float h)
    {
        const float tanHalf = std::max(std::tan(m_fovYDeg * 0.5f * kDegToRad), 1.0e-4f);
        m_orthoHalfHeight = std::clamp(h, 0.01f, 1.0e6f);
        m_distance = std::clamp(m_orthoHalfHeight / tanHalf, 0.03f, 1.0e7f);
    }

    void MxCamera::setSceneBounds(const MxGeo::BBox3D& box)
    {
        if (!box.isValid())
            return;
        m_sceneBounds = box;
        const float diag = std::max(box.diagonal(), 1.0f);
        m_sceneRadius = diag * 0.50f;
    }

    void MxCamera::updateSceneBounds(const MxGeo::BBox3D& box)
    {
        setSceneBounds(box);
    }

    void MxCamera::fitBounds(const MxGeo::BBox3D& box)
    {
        if (!box.isValid())
            return;
        if (!m_sceneBounds.isValid())
        {
            setSceneBounds(box);
        }
        else
        {
            // 聚焦单个子零件或局部草图时仅合并扩展全局包围盒，绝不收缩全局裁剪边界，防止外围壳体被近远平面切开
            m_sceneBounds.expandBox(box, QMatrix4x4());
            m_sceneRadius = std::max(m_sceneBounds.diagonal(), 1.0f) * 0.50f;
        }
        m_target = box.center();
        const float boxRadius = std::max(box.diagonal(), 0.2f) * 0.50f;
        const float halfFovRad = m_fovYDeg * 0.5f * kDegToRad;
        const float tanHalf = std::max(std::tan(halfFovRad), 1.0e-4f);
        m_orthoHalfHeight = std::max(boxRadius * 0.86f, 0.01f);
        m_distance = std::max(m_orthoHalfHeight / tanHalf, 0.03f);
    }

    void MxCamera::setStandardView(StandardView view, const MxGeo::BBox3D* optionalFitBox)
    {
        // 基态（Identity orientation）：相机位于 +Z 看向原点（即 forward = -Z, right = +X, up = +Y）
        // 默认轴测图采用两端一致的 Y 向上视角。保留 Z 向上视角，工程坐标及正投影视向保持原定义
        QVector3D eyeOffset(1.0f, -1.15f, 0.85f);
        QVector3D worldUp(0.0f, 0.0f, 1.0f);

        switch (view)
        {
        case StandardView::Isometric:
            eyeOffset = QVector3D(1,1,1);
            worldUp = QVector3D(0,1,0);
            break;
        case StandardView::IsometricZUp:
            eyeOffset = QVector3D(1.05f, -1.15f, 0.82f);
            worldUp   = QVector3D(0.0f, 0.0f, 1.0f);
            break;
        case StandardView::Front: // 从 -Y 看向 +Y，Z 向上
            eyeOffset = QVector3D(0.0f, -1.0f, 0.0f);
            worldUp   = QVector3D(0.0f, 0.0f, 1.0f);
            break;
        case StandardView::Back:  // 从 +Y 看向 -Y，Z 向上
            eyeOffset = QVector3D(0.0f, 1.0f, 0.0f);
            worldUp   = QVector3D(0.0f, 0.0f, 1.0f);
            break;
        case StandardView::Top:   // 从 +Z 看向 -Z，Y 向上
            eyeOffset = QVector3D(0.0f, 0.0f, 1.0f);
            worldUp   = QVector3D(0.0f, 1.0f, 0.0f);
            break;
        case StandardView::Bottom:// 从 -Z 看向 +Z，-Y 向上
            eyeOffset = QVector3D(0.0f, 0.0f, -1.0f);
            worldUp   = QVector3D(0.0f, -1.0f, 0.0f);
            break;
        case StandardView::Left:  // 从 -X 看向 +X，Z 向上
            eyeOffset = QVector3D(-1.0f, 0.0f, 0.0f);
            worldUp   = QVector3D(0.0f, 0.0f, 1.0f);
            break;
        case StandardView::Right: // 从 +X 看向 -X，Z 向上
            eyeOffset = QVector3D(1.0f, 0.0f, 0.0f);
            worldUp   = QVector3D(0.0f, 0.0f, 1.0f);
            break;
        }

        const QVector3D zAxis = eyeOffset.normalized(); // 相机局部 +Z（背离目标）
        QVector3D xAxis = QVector3D::crossProduct(worldUp, zAxis);
        if (xAxis.lengthSquared() < 1e-8f)
            xAxis = QVector3D(1.0f, 0.0f, 0.0f);
        xAxis.normalize();
        const QVector3D yAxis = QVector3D::crossProduct(zAxis, xAxis).normalized();

        m_orientation = QQuaternion::fromAxes(xAxis, yAxis, zAxis).normalized();
        if (optionalFitBox && optionalFitBox->isValid())
            fitBounds(*optionalFitBox);
    }

    float MxCamera::effectiveEyeDistance() const
    {
        if (!m_orthographic)
            return std::max(m_distance, 0.03f);

        // 正交投影平行光线无汇聚焦点：将虚拟视点始终退置在全局场景最前端包络之外，
        // 既保持水平/垂直屏幕投影坐标完全不变，又彻底根除放大视图时视点钻入模型内部切开前景几何体的缺陷
        const QVector3D fwd = forwardDir();
        if (m_sceneBounds.isValid())
        {
            const QVector3D c  = m_sceneBounds.center();
            const QVector3D he = (m_sceneBounds.maxPt - m_sceneBounds.minPt) * 0.5f;
            const float dTargetToCenter = QVector3D::dotProduct(c - m_target, fwd);
            const float dSpan = std::abs(fwd.x()) * he.x()
                              + std::abs(fwd.y()) * he.y()
                              + std::abs(fwd.z()) * he.z();
            const float frontExtentFromTarget = std::max(0.0f, dSpan - dTargetToCenter);
            const float pad = std::max({dSpan * 0.55f, m_sceneRadius * 0.45f, m_orthoHalfHeight * 1.15f, 0.25f});
            return std::max({m_distance, frontExtentFromTarget + pad, m_sceneRadius * 1.70f, 0.5f});
        }
        return std::max({m_distance, m_sceneRadius * 2.0f, m_orthoHalfHeight * 2.2f, 0.5f});
    }

    QVector3D MxCamera::eyePosition() const
    {
        const QVector3D backDir = m_orientation.rotatedVector(QVector3D(0.0f, 0.0f, 1.0f));
        return m_target + backDir * effectiveEyeDistance();
    }

    QVector3D MxCamera::forwardDir() const
    {
        return m_orientation.rotatedVector(QVector3D(0.0f, 0.0f, -1.0f)).normalized();
    }

    QVector3D MxCamera::rightDir() const
    {
        return m_orientation.rotatedVector(QVector3D(1.0f, 0.0f, 0.0f)).normalized();
    }

    QVector3D MxCamera::upDir() const
    {
        return m_orientation.rotatedVector(QVector3D(0.0f, 1.0f, 0.0f)).normalized();
    }

    void MxCamera::orbit(float deltaX, float deltaY)
    {
        orbitAroundPivot(deltaX, deltaY, m_target);
    }

    void MxCamera::orbitAroundPivot(float deltaX, float deltaY, const QVector3D& pivotWorld)
    {
        const float magPx = std::hypot(deltaX, deltaY);
        if (magPx < 1.0e-5f)
            return;

        // 屏幕切平面各向同性轨迹球自由环绕（1:1 对齐原版 CameraController::orbitQuaternion 与主流 CAD/CAE 手感）：
        // 水平拖拽绕当前相机屏幕竖直轴 upDir() 旋转，垂直拖拽绕当前相机屏幕水平轴 rightDir() 旋转，
        // 彻底根除沿 Z 轴（顶视/底视）观察时的二维方向盘自旋死锁及越过极点后的水平反向，同时保证任意枢轴点屏幕像素零漂移。
        const QVector3D camRight = rightDir();
        const QVector3D camUp    = upDir();
        const QVector3D rawAxis  = (-deltaX * camUp) - (deltaY * camRight);
        if (rawAxis.lengthSquared() < 1.0e-10f)
            return;
        const QQuaternion deltaQ = QQuaternion::fromAxisAndAngle(rawAxis.normalized(), magPx * 0.35f).normalized();
        m_target      = pivotWorld + deltaQ.rotatedVector(m_target - pivotWorld);
        m_orientation = (deltaQ * m_orientation).normalized();
    }

    void MxCamera::pan(float deltaX, float deltaY, int viewportWidth, int viewportHeight)
    {
        const int vpH = std::max(viewportHeight, 1);
        const float worldPerPixel = m_orthographic
            ? (2.0f * m_orthoHalfHeight / static_cast<float>(vpH))
            : (2.0f * m_distance * std::tan(m_fovYDeg * 0.5f * kDegToRad) / static_cast<float>(vpH));
        (void)viewportWidth;

        m_target -= rightDir() * (deltaX * worldPerPixel);
        m_target += upDir()    * (deltaY * worldPerPixel);
    }

    void MxCamera::zoomAtPixel(float wheelSteps,
                               float pixelX,
                               float pixelY,
                               int viewportWidth,
                               int viewportHeight,
                               const QVector3D* optionalWorldAnchor)
    {
        const float vpWf = static_cast<float>(std::max(viewportWidth, 1));
        const float vpHf = static_cast<float>(std::max(viewportHeight, 1));
        const float aspect  = vpWf / vpHf;
        const float normX   = (2.0f * pixelX / vpWf) - 1.0f;
        const float normY   = 1.0f - (2.0f * pixelY / vpHf);
        const float tanHalf = std::max(std::tan(m_fovYDeg * 0.5f * kDegToRad), 1.0e-4f);

        const float oldHalfH = std::max(m_orthoHalfHeight, 0.01f);
        const float oldDist  = std::max(m_distance, 0.03f);
        const float factor   = std::pow(0.86f, wheelSteps);
        const float minHalfH = std::max(m_sceneRadius * 1.0e-4f, 0.01f);
        const float maxHalfH = std::max(m_sceneRadius * 60.0f + 2500.0f, 5000.0f);
        const float newHalfH = std::clamp(oldHalfH * factor, minHalfH, maxHalfH);
        const float actualFactor = newHalfH / oldHalfH;

        const QVector3D fwd   = forwardDir();
        const QVector3D right = rightDir();
        const QVector3D up    = upDir();

        // 放大且光标命中三维几何表面时：将该表面深度投影至精确光标射线上做三维位似缩放，
        // 既令光标下特征像素严格零抖动锁定、透视模式绝不撞穿表面，又将旋转中心平滑收敛到局部特征上
        if (wheelSteps > 0.0f && optionalWorldAnchor != nullptr)
        {
            if (m_orthographic)
            {
                const float dAnchorFromTarget = QVector3D::dotProduct(*optionalWorldAnchor - m_target, fwd);
                m_orthoHalfHeight = newHalfH;
                m_distance        = std::clamp(newHalfH / tanHalf, 0.03f, 1.0e7f);
                m_target += right * (normX * aspect * (oldHalfH - newHalfH))
                          + up    * (normY * (oldHalfH - newHalfH))
                          + fwd   * (dAnchorFromTarget * (1.0f - actualFactor));
                return;
            }
            else
            {
                const QVector3D backDir = m_orientation.rotatedVector(QVector3D(0.0f, 0.0f, 1.0f));
                const QVector3D eyeOld  = m_target + backDir * oldDist;
                const float dEyeToHit   = QVector3D::dotProduct(*optionalWorldAnchor - eyeOld, fwd);
                if (dEyeToHit > 1.0e-3f)
                {
                    const QVector3D rayAnchor = eyeOld
                        + fwd   * dEyeToHit
                        + right * (normX * aspect * tanHalf * dEyeToHit)
                        + up    * (normY * tanHalf * dEyeToHit);
                    const float newDist = std::clamp(newHalfH / tanHalf, 0.03f, 1.0e7f);
                    m_orthoHalfHeight = newHalfH;
                    m_distance        = newDist;
                    const QVector3D eyeNew = rayAnchor + (eyeOld - rayAnchor) * actualFactor;
                    m_target = eyeNew + fwd * newDist;
                    return;
                }
            }
        }

        m_orthoHalfHeight = newHalfH;
        m_distance        = std::clamp(newHalfH / tanHalf, 0.03f, 1.0e7f);
        m_target += right * (normX * aspect * (oldHalfH - newHalfH))
                  + up    * (normY * (oldHalfH - newHalfH));
    }

    QMatrix4x4 MxCamera::viewMatrix() const
    {
        QMatrix4x4 v;
        v.lookAt(eyePosition(), m_target, upDir());
        return v;
    }

    float MxCamera::worldUnitsPerPixel(int viewportHeight) const
    {
        const int vpH = std::max(viewportHeight, 1);
        return m_orthographic
            ? (2.0f * std::max(m_orthoHalfHeight, 0.01f) / static_cast<float>(vpH))
            : (2.0f * std::max(m_distance, 0.03f) * std::tan(m_fovYDeg * 0.5f * kDegToRad) / static_cast<float>(vpH));
    }

    void MxCamera::computeClipPlanes(float& outNear, float& outFar) const
    {
        const QVector3D eye = eyePosition();
        const QVector3D fwd = forwardDir();

        if (m_orthographic)
        {
            // 正交投影下 w_clip ≡ 1（无 z=0 透视除零奇点），除视点已外置包络前端外，
            // 近裁剪面直接按真实场景包络下界展开，绝不施加正值截断而切破前景零件或包围盒线框
            if (m_sceneBounds.isValid())
            {
                const QVector3D c  = m_sceneBounds.center();
                const QVector3D he = (m_sceneBounds.maxPt - m_sceneBounds.minPt) * 0.5f;
                const float dCenter = QVector3D::dotProduct(c - eye, fwd);
                const float dSpan   = std::abs(fwd.x()) * he.x()
                                    + std::abs(fwd.y()) * he.y()
                                    + std::abs(fwd.z()) * he.z();
                const float pad = std::max({dSpan * 0.50f, m_sceneRadius * 0.40f, m_orthoHalfHeight * 1.10f, 0.20f});
                outNear = dCenter - dSpan - pad;
                outFar  = std::max(dCenter + dSpan + pad, outNear + std::max(dSpan * 0.5f, 1.0f));
            }
            else
            {
                const float span    = std::max({m_sceneRadius * 2.0f, m_orthoHalfHeight * 2.5f, 10.0f});
                const float effDist = effectiveEyeDistance();
                outNear = effDist - span;
                outFar  = std::max(effDist + span, outNear + 4.0f);
            }
            return;
        }

        const float minInsideNear = std::clamp(m_distance * 0.0025f, 0.01f, std::max(m_sceneRadius * 0.005f, 0.20f));
        if (m_sceneBounds.isValid())
        {
            const QVector3D c  = m_sceneBounds.center();
            const QVector3D he = (m_sceneBounds.maxPt - m_sceneBounds.minPt) * 0.5f;
            const float dCenter = QVector3D::dotProduct(c - eye, fwd);
            const float dSpan   = std::abs(fwd.x()) * he.x()
                                + std::abs(fwd.y()) * he.y()
                                + std::abs(fwd.z()) * he.z();
            const float pad = std::max(dSpan * 0.45f, std::max(m_sceneRadius * 0.30f, 1.5f));
            outNear = std::max(dCenter - dSpan - pad, minInsideNear);
            outFar  = std::max(dCenter + dSpan + pad, outNear + std::max(dSpan * 0.5f, 4.0f));
        }
        else
        {
            const float span = std::max(m_sceneRadius * 2.0f, 10.0f);
            outNear = std::max(m_distance - span, minInsideNear);
            outFar  = std::max(m_distance + span, outNear + 10.0f);
        }
    }

    QMatrix4x4 MxCamera::projectionMatrix(int viewportWidth, int viewportHeight, bool homogeneousDepth) const
    {
        const float aspect = static_cast<float>(std::max(viewportWidth, 1))
                           / static_cast<float>(std::max(viewportHeight, 1));
        float zNear = 0.25f;
        float zFar  = 2000.0f;
        computeClipPlanes(zNear, zFar);

        if (m_orthographic)
        {
            const float halfH = std::max(m_orthoHalfHeight, 0.01f);
            const float halfW = halfH * aspect;
            return makeRightHandedOrthoD3D(-halfW, halfW, -halfH, halfH, zNear, zFar, homogeneousDepth);
        }
        return makeRightHandedPerspectiveD3D(m_fovYDeg * kDegToRad, aspect, zNear, zFar, homogeneousDepth);
    }

    void MxCamera::screenRay(float pixelX,
                             float pixelY,
                             int viewportWidth,
                             int viewportHeight,
                             QVector3D& outOrigin,
                             QVector3D& outDir,
                             bool homogeneousDepth) const
    {
        const float vpW = static_cast<float>(std::max(viewportWidth, 1));
        const float vpH = static_cast<float>(std::max(viewportHeight, 1));
        const float ndcX =  (2.0f * pixelX / vpW) - 1.0f;
        const float ndcY = -(2.0f * pixelY / vpH) + 1.0f;

        const QMatrix4x4 vp = projectionMatrix(viewportWidth, viewportHeight, homogeneousDepth) * viewMatrix();
        bool invertible = false;
        const QMatrix4x4 invVp = vp.inverted(&invertible);
        if (!invertible)
        {
            outOrigin = eyePosition();
            outDir    = forwardDir();
            return;
        }

        const float zNearNdc = homogeneousDepth ? -1.0f : 0.0f;
        QVector4D nearH = invVp * QVector4D(ndcX, ndcY, zNearNdc, 1.0f);
        QVector4D farH  = invVp * QVector4D(ndcX, ndcY, 1.0f,     1.0f);
        if (std::abs(nearH.w()) > 1e-7f) nearH /= nearH.w();
        if (std::abs(farH.w())  > 1e-7f) farH  /= farH.w();

        const QVector3D nearPt = nearH.toVector3D();
        const QVector3D farPt  = farH.toVector3D();
        if (m_orthographic)
        {
            outOrigin = nearPt;
            outDir    = (farPt - nearPt).normalized();
        }
        else
        {
            outOrigin = eyePosition();
            outDir    = (farPt - outOrigin).normalized();
        }
    }

    bool MxCamera::worldToScreen(const QVector3D& worldPt,
                                 int viewportWidth,
                                 int viewportHeight,
                                 QPointF& outPixel,
                                 float* outNdcDepth,
                                 bool homogeneousDepth) const
    {
        const QMatrix4x4 vp = projectionMatrix(viewportWidth, viewportHeight, homogeneousDepth) * viewMatrix();
        const QVector4D clip = vp * QVector4D(worldPt, 1.0f);
        if (clip.w() <= 1e-5f)
            return false;
        const QVector3D ndc = clip.toVector3D() / clip.w();
        const float vpW = static_cast<float>(std::max(viewportWidth, 1));
        const float vpH = static_cast<float>(std::max(viewportHeight, 1));
        outPixel = QPointF((ndc.x() * 0.5f + 0.5f) * vpW,
                           (-ndc.y() * 0.5f + 0.5f) * vpH);
        if (outNdcDepth)
            *outNdcDepth = ndc.z();
        return true;
    }
} // namespace MxRender
