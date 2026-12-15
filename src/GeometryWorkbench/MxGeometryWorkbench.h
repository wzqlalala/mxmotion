#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "PluginBridge/MxHostProviders.h"
#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxWorkspaceSession.h"

#include <QObject>

#include <functional>
#include <vector>

namespace MxUi
{
    class MxMainWindow;

    // =========================================================================
    // 独立几何造型与无历史同步建模工作台模块（实现 MechCommon::IWorkbenchModule）
    // 负责注册“几何”功能区页签、管理设计特征/同步建模交互面板、布尔/修饰/阵列/测距/干涉检查
    // =========================================================================
    class MxGeometryWorkbench final : public QObject,
                                      public MechCommon::IWorkbenchModule
    {
        Q_OBJECT
    public:
        explicit MxGeometryWorkbench(MxWorkspaceSession& session,
                                     MxMainWindow* hostWindow,
                                     QObject* parent = nullptr);
        ~MxGeometryWorkbench() override = default;

        QString moduleId() const override { return QStringLiteral("MxSim.Geometry.Workbench"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        void setEnter2DSketchCallback(std::function<void()> cb) { m_onEnter2DSketch = std::move(cb); }

        // 打开任意设计特征或同步建模参数面板（带实时 D3D11 半透明预览与方向锥）
        void openModelingCommandPanel(ModelingCommandKind kind);
        void openPrimitivePanel(MxGeo::PrimitiveKind kind);
        void openEditPrimitivePanel(uint32_t nodeId);
        void openSpatialMeasurementPanel();
        void openInterferenceCheckPanel();
        void openHealAndSewPanel();

        // 几何建模与空间测量业务动作
        uint32_t createParametricPrimitive(MxGeo::PrimitiveKind kind,
                                           double p1,
                                           double p2,
                                           double p3,
                                           const QMatrix4x4& localTr = QMatrix4x4(),
                                           const QString& customName = QString());
        bool updateSelectedPrimitiveParameters(double p1, double p2, double p3);
        bool executeBooleanOnSelection(MxGeo::BooleanOp op,
                                       uint32_t explicitTargetNodeId = 0,
                                       uint32_t explicitToolNodeId = 0);
        bool executeEdgeFilletOnSelection(double radiusMm);
        bool executeEdgeChamferOnSelection(double distanceMm);
        bool executeShellHollowOnSelection(double wallThicknessMm);
        bool executeHealAndSewOnSelectedNode(double toleranceMm = 1.0e-2);

        void setTransformGizmoEnabled(bool enabled);
        void syncTransformGizmoToSelection();
        MxGeo::MinDistanceMeasurement executeMeasureDistanceOnSelection();
        std::vector<MxGeo::InterferencePair> executeAssemblyInterferenceCheck();

        int expandCoplanarHoleArraySelection();
        std::vector<MxGeo::InferredJointCandidate> runCoaxialJointAutoScan();
        MxGeo::MassProperties synthesizeRigidBodyForSelectedNode();

    private:
        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;
        std::function<void()> m_onEnter2DSketch;
    };
} // namespace MxUi
