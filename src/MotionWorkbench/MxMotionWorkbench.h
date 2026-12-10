#pragma once

#include "Foundation/MxUndoStack.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxPostOverlayTypes.h"

#include "MultiphysicsSchematicDialog.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

class QTreeWidget;
class QTreeWidgetItem;

namespace ads
{
    class CDockManager;
    class CDockWidget;
}

namespace MxMotionUi
{
    // 模型树自定义角色：存储多体集合名称与实体 ID
    inline constexpr int kMotionTreeCollectionRole = Qt::UserRole + 31;
    inline constexpr int kMotionTreeEntityIdRole   = Qt::UserRole + 32;

    struct HostWorkspaceBindings
    {
        QMainWindow* mainWindow = nullptr;
        MxGeo::MxAssemblyDocument* assemblyDoc = nullptr;
        std::unordered_map<uint32_t, MxMesh::PartMeshData>* prototypeMeshes = nullptr;
        MxFound::MxUndoStack* undoStack = nullptr;
        MxRender::MxBgfxViewport* primaryViewport = nullptr;
        MxRender::MxBgfxViewport* secondaryViewport = nullptr;
        MxRender::UnifiedPostRenderState* postRenderState = nullptr;
        ads::CDockManager* dockManager = nullptr;
        ads::CDockWidget* centralViewportDock = nullptr;
        std::function<void(const QString&)> appendLog;
        std::function<void()> requestTreeRefresh;
        std::function<void(const QString&)> setStatusBanner;
    };

    // 多体动力学 + 机电液多物理场 + 前后处理云图变形动画大一统工作台模块
    // 标准实现 IWorkbenchModule + IModelStreamParticipant 插件门面契约
    class MxMotionWorkbench final : public QObject,
                                    public MechCommon::IWorkbenchModule,
                                    public MechCommon::IModelStreamParticipant
    {
        Q_OBJECT
    public:
        explicit MxMotionWorkbench(QObject* parent = nullptr);
        ~MxMotionWorkbench() override;

        void bindHostWorkspace(const HostWorkspaceBindings& bindings);

        // --- MechCommon::IWorkbenchModule ---
        QString moduleId() const override { return QStringLiteral("MxSim.Motion.Unified"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        // --- MechCommon::IModelStreamParticipant (.mxstudio / MXEX 扩展工程块读写) ---
        QString participantId() const override { return QStringLiteral("MxSim.Motion.NativeDocument.v2"); }
        QByteArray serializeModel(int modelID) const override;
        void deserializeModel(int modelID, const QByteArray& payload) override;
        void clearModel(int modelID) override;

        // --- 文档与求解/后处理直接访问接口（供界面与自动化回归测试统一驱动） ---
        MotionOcc::NativeMotionDocument& motionDocument() { return m_motionDoc; }
        const MotionOcc::NativeMotionDocument& motionDocument() const { return m_motionDoc; }
        void commitMotionDocument(MotionOcc::NativeMotionDocument nextDoc, const QString& undoTitle);

        const MotionOcc::RigidResult* lastSolvedResult() const
        {
            return m_hasSolvedResult ? &m_lastResult : nullptr;
        }
        const MotionOcc::NativeMotionInput* lastPreparedInput() const
        {
            return m_hasSolvedResult ? &m_lastPreparedInput : nullptr;
        }
        MxMotionPlotDockWidget* plotDockWidget() const { return m_plotWidget; }

        // 一键建体 / 智能同轴建副 / 新建与编辑任意集合实体
        int createBodiesOneKey(bool groupBySubAssembly = false);
        int createCoaxialJointsOneKey(const QString& defaultJointType = QStringLiteral("Revolute"));
        int createDefaultEntity(const QString& collection, const QString& subType = {}, bool openPanel = true);
        void openEntityEditorPanel(const QString& collection, int id);
        void openAnimationAndContourPanel(bool defaultToVonMisesStress = false);
        void openModalInspectorPanel(int autoFlexId = -1);
        void openMultiphysicsSchematicDialog();
        void showCurvePlotDock(bool fftSpectrumMode = false);

        // 三维视口几何拾取联动：当多体参数面板处于激活态时，点击视口圆孔/顶点自动回填原点、轴向与运动体
        bool onViewportPickForActivePanel(const MxGeo::SmartPickHit& hit);

        // 填充模型树的多体与机电液分组节点，处理点击与右键菜单
        void populateMotionTreeNodes(QTreeWidgetItem* rootItem, const QString& textFilter);
        bool handleMotionTreeItemClicked(QTreeWidgetItem* item);
        bool buildMotionTreeContextMenu(QTreeWidgetItem* item, QMenu* menu);

        // 求解、模态检查、诊断、状态空间线性化与跨软件载荷导出
        bool runSolveScenario(int scenarioId = -1, QString* outError = nullptr);
        bool runKinematicScenario(double durationSec = 1.0, double stepSec = 0.01, QString* outError = nullptr);
        bool runQuasiStaticScenario(double durationSec = 1.0, double stepSec = 0.05, QString* outError = nullptr);
        bool inspectAutoFlexModes(int autoFlexId, MotionOcc::RigidFlexResult& outModalRes, QString* outError = nullptr);
        MotionOcc::MotionDiagnosticReport runFullDiagnostics(int scenarioId = -1);
        bool runLinearizationAndFrf(MotionOcc::LinearizedStateSpaceResult& outStateSpace,
                                    MotionOcc::FrequencyResponseResult& outFrf,
                                    QString* outError = nullptr);
        bool exportJointLoadsToFile(const QString& filePath,
                                    int jointId,
                                    MotionOcc::NativeLoadFormat format,
                                    QString* outError = nullptr);
        bool exportMxStructuralLoadCases(const QString& filePath,
                                         int bodyId,
                                         QString* outError = nullptr);

        // 后处理动画帧定位、物理量云图切换、变形放大倍率控制与三维符号同步
        void setContourQuantity(MxMotionCore::FlexDynamicQuantity quantity);
        MxMotionCore::FlexDynamicQuantity contourQuantity() const noexcept { return m_contourQuantity; }
        void setContourColormap(MxRender::ContourColormapKind cmap, bool discreteBands = true);
        void setDeformationScale(double scale);
        double deformationScale() const noexcept { return m_deformScale; }
        void seekAnimationTime(double timeSec);
        void seekAnimationFrame(int frameIndex);
        bool jumpToPeakFlexHotspotFrame();
        void setAnimationPlaying(bool playing);
        bool isAnimationPlaying() const noexcept { return m_animTimer.isActive(); }

        // 同步前/后处理三维多体符号（运动副、动态螺旋弹簧、外力箭头、轨迹线与变形云图）到 D3D11 视口
        void syncViewportSymbolsAndPostFrame();

    private:
        QJsonObject buildDefaultEntityObject(const QString& collection, const QString& subType) const;
        void rebuildFlexEvaluatorsAndTrajectories();
        void ensurePlotDockCreated();
        void logMessage(const QString& msg) const;

        HostWorkspaceBindings m_host;
        MechMainWindow::IRibbonHost* m_ribbonHost = nullptr;

        MotionOcc::NativeMotionDocument m_motionDoc;
        MotionOcc::NativeMotionInput    m_lastPreparedInput;
        MotionOcc::RigidResult          m_lastResult;
        bool m_hasSolvedResult = false;
        std::atomic<bool> m_stopRequested{false};

        // 柔性体动应力/应变高速评估器缓存（flexIndex -> Evaluator）
        std::vector<MxMotionCore::MxFlexStressEvaluator> m_flexEvaluators;
        MxMotionCore::VirtualStrainGaugeReport m_latestHotspotReport;

        // 模态振型实时预览态
        bool m_modalPreviewActive = false;
        MotionOcc::RigidFlexResult m_modalPreviewData;
        int m_modalPreviewModeIdx = 0;
        double m_modalPreviewPhase = 1.0;

        // 统一动画与云图控制参数
        QTimer m_animTimer;
        double m_currentAnimTimeSec = 0.0;
        double m_playSpeed = 1.0;
        double m_deformScale = 20.0;
        MxMotionCore::FlexDynamicQuantity m_contourQuantity = MxMotionCore::FlexDynamicQuantity::VonMisesStress;
        MxRender::ContourColormapKind m_colormapKind = MxRender::ContourColormapKind::CaeRainbow;
        bool m_discreteIsoBands = true;
        bool m_showTrajectories = true;

        // 当前激活参数面板的视口拾取回填回调
        QString m_activeEditCollection;
        int m_activeEditEntityId = -1;
        std::function<bool(const MxMotionCore::MxNextMotionBridge::SmartJointPickSeed&)> m_activePanelPickReceiver;

        // 停靠结果曲线窗与二维机电液原理图弹窗
        ads::CDockWidget* m_plotDock = nullptr;
        MxMotionPlotDockWidget* m_plotWidget = nullptr;
        QPointer<MotionOcc::MultiphysicsSchematicDialog> m_schematicDlg;
    };
}
