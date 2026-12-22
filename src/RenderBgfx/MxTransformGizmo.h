#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxCamera.h"

#include <QMatrix4x4>
#include <QQuaternion>
#include <QString>
#include <QVector3D>

#include <cstdint>
#include <vector>

namespace MxRender
{
    enum class GizmoHandle : uint8_t
    {
        None = 0,
        TranslateX,
        TranslateY,
        TranslateZ,
        TranslateXY,
        TranslateYZ,
        TranslateZX,
        RotateX,
        RotateY,
        RotateZ
    };

    class MxTransformGizmo
    {
    public:
        MxTransformGizmo() = default;

        void setEnabled(bool on) { m_enabled = on; if (!on) cancelDrag(); }
        bool isEnabled() const { return m_enabled; }

        void bindTargetNode(uint32_t nodeId, const QVector3D& worldPivot,const QMatrix4x4& world=QMatrix4x4());
        void attachToGeometry(const MxGeo::SmartPickHit& hit,const QMatrix4x4& world);
        QVector3D zDirection() const {return m_basis.rotatedVector(QVector3D(0,0,1));}
        void clearTargetNode();
        uint32_t targetNodeId() const { return m_targetNodeId; }
        QVector3D pivotWorld() const { return m_pivotWorld; }
        void setPivotWorld(const QVector3D& p) { m_pivotWorld = p; }

        GizmoHandle hoveredHandle() const { return m_hoveredHandle; }
        void setHoveredHandle(GizmoHandle h) { m_hoveredHandle = h; }
        GizmoHandle activeHandle() const { return m_activeHandle; }
        bool isDragging() const { return m_activeHandle != GizmoHandle::None; }

        // 计算恒定屏幕像素尺寸对应的世界空间缩放长度
        float computeWorldScale(const MxCamera& camera, int viewportHeight) const;

        // 射线命中检测（返回三轴箭头 / 双轴平面块 / 三轴旋转圆环命中柄）
        GizmoHandle hitTest(const QVector3D& rayOrig,
                            const QVector3D& rayDir,
                            float worldScale) const;

        // 交互拖拽状态机
        bool beginDrag(GizmoHandle handle,
                       const QMatrix4x4& startNodeWorldMtx,
                       const QVector3D& rayOrig,
                       const QVector3D& rayDir);

        bool updateDrag(const QVector3D& rayOrig,
                        const QVector3D& rayDir,
                        bool snapIncrement,
                        QMatrix4x4& outNewWorldMtx,
                        QString* outStatusText = nullptr);

        void endDrag(QMatrix4x4& outStartWorldMtx, QMatrix4x4& outFinalWorldMtx);
        void cancelDrag();

        // 生成 D3D11 实时绘制图元（圆锥箭头实体三角面 + 轴杆/平面框/三轴旋转圆环线段）
        void buildRenderGeometry(float worldScale,
                                 std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
                                 std::vector<MxGeo::RenderEdgeVertex>& outLines) const;

        static QString handleDisplayName(GizmoHandle h);

    private:
        QVector3D axisVector(GizmoHandle h) const;
        static bool projectRayOntoAxisParameter(const QVector3D& axisOrigin,
                                                const QVector3D& axisUnitDir,
                                                const QVector3D& rayOrig,
                                                const QVector3D& rayDir,
                                                float& outAxisParam,
                                                float* outRayAxisDist = nullptr);
        static bool intersectRayPlane(const QVector3D& planeOrigin,
                                      const QVector3D& planeNormal,
                                      const QVector3D& rayOrig,
                                      const QVector3D& rayDir,
                                      QVector3D& outHitPt);

        bool m_enabled = false;
        QQuaternion m_basis,m_localBasis;
        bool m_attached=false;
        QVector3D m_localPivot;
        uint32_t m_targetNodeId = 0;
        QVector3D m_pivotWorld{0.0f, 0.0f, 0.0f};
        QVector3D m_startPivotWorld{0.0f, 0.0f, 0.0f};

        GizmoHandle m_hoveredHandle = GizmoHandle::None;
        GizmoHandle m_activeHandle  = GizmoHandle::None;

        QMatrix4x4 m_startWorldMtx;
        QMatrix4x4 m_currentWorldMtx;
        float m_startAxisParam = 0.0f;
        QVector3D m_startPlaneHit{0.0f, 0.0f, 0.0f};
        QVector3D m_startRingRadialDir{1.0f, 0.0f, 0.0f};
        float m_currentDeltaAngleDeg = 0.0f;
    };
} // namespace MxRender
