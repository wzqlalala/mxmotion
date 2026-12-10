#pragma once

#include "GeoKernel/MxAssemblyDocument.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QQuaternion>
#include <QVector3D>

namespace MxRender
{
    enum class StandardView : uint8_t
    {
        Isometric = 0,
        Front,
        Back,
        Top,
        Bottom,
        Left,
        Right
    };

    class MxCamera
    {
    public:
        MxCamera();

        void setOrthographic(bool ortho) { m_orthographic = ortho; }
        bool isOrthographic() const { return m_orthographic; }

        void fitBounds(const MxGeo::BBox3D& box);
        void setStandardView(StandardView view, const MxGeo::BBox3D* optionalFitBox = nullptr);

        // 交互导航操作（像素增量）
        void orbit(float deltaX, float deltaY);
        void pan(float deltaX, float deltaY, int viewportWidth, int viewportHeight);
        void zoomAtPixel(float wheelSteps, float pixelX, float pixelY, int viewportWidth, int viewportHeight);

        QVector3D target() const { return m_target; }
        void setTarget(const QVector3D& t) { m_target = t; }
        float distance() const { return m_distance; }
        void setDistance(float d);
        QQuaternion orientation() const { return m_orientation; }
        void setOrientation(const QQuaternion& q) { m_orientation = q.normalized(); }

        QVector3D eyePosition() const;
        QVector3D forwardDir() const;
        QVector3D rightDir() const;
        QVector3D upDir() const;

        float sceneRadius() const { return m_sceneRadius; }

        QMatrix4x4 viewMatrix() const;
        // homogeneousDepth=false 对应 D3D11/Vulkan/Metal 的 [0, 1] 齐次裁剪深度
        QMatrix4x4 projectionMatrix(int viewportWidth, int viewportHeight, bool homogeneousDepth = false) const;

        // 屏幕像素坐标 -> 世界空间拾取射线（支持透视与正交双投影）
        void screenRay(float pixelX,
                       float pixelY,
                       int viewportWidth,
                       int viewportHeight,
                       QVector3D& outOrigin,
                       QVector3D& outDir,
                       bool homogeneousDepth = false) const;

        // 世界空间点 -> 屏幕像素坐标（返回 false 表示在相机近裁剪面后方）
        bool worldToScreen(const QVector3D& worldPt,
                           int viewportWidth,
                           int viewportHeight,
                           QPointF& outPixel,
                           float* outNdcDepth = nullptr,
                           bool homogeneousDepth = false) const;

    private:
        QVector3D m_target{0.0f, 0.0f, 10.0f};
        QQuaternion m_orientation;
        float m_distance = 360.0f;
        float m_fovYDeg = 36.0f;
        float m_orthoHalfHeight = 120.0f;
        float m_sceneRadius = 140.0f;
        bool m_orthographic = false;
    };
} // namespace MxRender
