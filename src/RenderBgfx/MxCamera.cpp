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

    void MxCamera::setDistance(float d)
    {
        m_distance = std::clamp(d, 5.0f, 1.0e6f);
        m_orthoHalfHeight = m_distance * std::tan(m_fovYDeg * 0.5f * kDegToRad);
    }

    void MxCamera::fitBounds(const MxGeo::BBox3D& box)
    {
        if (!box.isValid())
            return;
        m_target = box.center();
        const float diag = std::max(box.diagonal(), 10.0f);
        m_sceneRadius = diag * 0.50f;
        const float halfFovRad = m_fovYDeg * 0.5f * kDegToRad;
        m_distance = std::max((m_sceneRadius / std::sin(halfFovRad)) * 0.80f, 20.0f);
        m_orthoHalfHeight = m_sceneRadius * 0.86f;
    }

    void MxCamera::setStandardView(StandardView view, const MxGeo::BBox3D* optionalFitBox)
    {
        // 基态（Identity orientation）：相机位于 +Z 看向原点（即 forward = -Z, right = +X, up = +Y）
        // 工程机械 Z 轴向上约定：轴测图从 (+X, -Y, +Z) 象限俯视观察
        QVector3D eyeOffset(1.0f, -1.15f, 0.85f);
        QVector3D worldUp(0.0f, 0.0f, 1.0f);

        switch (view)
        {
        case StandardView::Isometric:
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

    QVector3D MxCamera::eyePosition() const
    {
        const QVector3D backDir = m_orientation.rotatedVector(QVector3D(0.0f, 0.0f, 1.0f));
        return m_target + backDir * m_distance;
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
        const float yawDeg   = -deltaX * 0.35f;
        const float pitchDeg = -deltaY * 0.35f;

        // 绕世界 Z 轴水平环绕 + 绕相机局部右轴俯仰，无万向节死锁
        const QQuaternion qYaw   = QQuaternion::fromAxisAndAngle(QVector3D(0.0f, 0.0f, 1.0f), yawDeg);
        const QQuaternion qPitch = QQuaternion::fromAxisAndAngle(rightDir(), pitchDeg);
        m_orientation = (qYaw * qPitch * m_orientation).normalized();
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

    void MxCamera::zoomAtPixel(float wheelSteps, float pixelX, float pixelY, int viewportWidth, int viewportHeight)
    {
        QVector3D rayBeforeOrig, rayBeforeDir;
        screenRay(pixelX, pixelY, viewportWidth, viewportHeight, rayBeforeOrig, rayBeforeDir);

        // 取过 target 且垂直于相机视线的焦点平面做光标锚定缩放
        const QVector3D fwd = forwardDir();
        const float denom = QVector3D::dotProduct(rayBeforeDir, fwd);
        QVector3D anchorPt = m_target;
        bool hasAnchor = false;
        if (std::abs(denom) > 1e-4f)
        {
            const float t = QVector3D::dotProduct(m_target - rayBeforeOrig, fwd) / denom;
            if (t > 0.0f && t < m_distance * 5.0f)
            {
                anchorPt = rayBeforeOrig + rayBeforeDir * t;
                hasAnchor = true;
            }
        }

        const float factor = std::pow(0.86f, wheelSteps);
        m_distance = std::clamp(m_distance * factor, std::max(m_sceneRadius * 0.04f, 4.0f), m_sceneRadius * 40.0f + 5000.0f);
        m_orthoHalfHeight = std::clamp(m_orthoHalfHeight * factor, 1.0f, m_sceneRadius * 30.0f + 2000.0f);

        if (hasAnchor)
        {
            QVector3D rayAfterOrig, rayAfterDir;
            screenRay(pixelX, pixelY, viewportWidth, viewportHeight, rayAfterOrig, rayAfterDir);
            const float denomAfter = QVector3D::dotProduct(rayAfterDir, fwd);
            if (std::abs(denomAfter) > 1e-4f)
            {
                const float tAfter = QVector3D::dotProduct(m_target - rayAfterOrig, fwd) / denomAfter;
                const QVector3D anchorAfter = rayAfterOrig + rayAfterDir * tAfter;
                m_target += (anchorPt - anchorAfter);
            }
        }
    }

    QMatrix4x4 MxCamera::viewMatrix() const
    {
        QMatrix4x4 v;
        v.lookAt(eyePosition(), m_target, upDir());
        return v;
    }

    QMatrix4x4 MxCamera::projectionMatrix(int viewportWidth, int viewportHeight, bool homogeneousDepth) const
    {
        const float aspect = static_cast<float>(std::max(viewportWidth, 1))
                           / static_cast<float>(std::max(viewportHeight, 1));
        const float zNear = std::max(std::min(m_distance * 0.02f, m_sceneRadius * 0.05f), 0.25f);
        const float zFar  = std::max(m_distance + m_sceneRadius * 8.0f, zNear + 500.0f);

        if (m_orthographic)
        {
            const float halfH = std::max(m_orthoHalfHeight, 0.5f);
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
