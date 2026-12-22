#pragma once

#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "MeshWorkbench/MxMeshWorkbench.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxHostProviders.h"
#include "SketchWorkbench/MxSketchWorkbench.h"
#include "UiShell/MxDefaultInspectorPanel.h"
#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxModelBrowserDock.h"
#include "UiShell/MxWorkspaceSession.h"
#include "XiaoMai/MxXiaoMaiWorkbench.h"

#include <QImage>
#include <QMainWindow>
#include <QMap>

#include <memory>
#include <vector>

class QAction;
class QComboBox;
class QLabel;
class QMenu;
class QProgressBar;
class QStackedWidget;
class QTabBar;
class QTextEdit;
class QToolButton;
class QTreeWidget;

namespace ads
{
    class CDockManager;
    class CDockWidget;
}

namespace MechMainWindow
{
    class mWindowTitleBar;
}

namespace MxUi
{
    class MxOutputInfoWindow;
    class MxSelectInfoWindow;

    // =========================================================================
    // MxMainWindow — 轻量主窗体外壳宿主（职责严格收敛为：窗体装饰、Ribbon/Panel 宿主门面、
    // QtADS 停靠区布局、主题切换与各独立 IWorkbenchModule 工作台插件装载）
    // =========================================================================
    class MxMainWindow : public QMainWindow,
                         public MechMainWindow::IRibbonHost,
                         public MechCommon::IPanelHost
    {
        Q_OBJECT
    public:
        explicit MxMainWindow(QWidget* parent = nullptr);
        ~MxMainWindow() override;

        // ==================== IRibbonHost & IPanelHost 插件兼容门面实现 ====================
        MechMainWindow::RibbonPage* createRibbonPage(const QString& name) override;
        MechMainWindow::RibbonPage* createRibbonPageAt(const QString& name,
                                                       const QString& insertBeforeName = QString());
        MechMainWindow::mGroupWidget* addGroup(QString menuName, QString txtGroupTitle) override;
        void setQToolButton(QToolButton* btn, QString name, QString image, QString describe,
                            Qt::ToolButtonStyle style = Qt::ToolButtonTextUnderIcon) override;
        void switchToPage(const QString& name) override;
        void installTooltip(QWidget* target, const QString& name, const QString& image,
                            const QString& describe, int msec = 200) override;
        QString currentTabText() const override;
        QStringList tabTexts() const override;
        QMenu* fileMenu() const override { return m_mainFileMenu; }
        QMenu* fileImportMenu() const override { return m_fileImportSubMenu; }
        QMenu* fileExportMenu() const override { return m_fileExportSubMenu; }
        MechMainWindow::mGroupWidget* homeGroup(int index) const override;
        void setAboutBranding(const QString& actionText, const QString& dialogTitle,
                              const QString& summaryText, const QString& detailText) override;

        // 规划中功能显隐控制（与顶部 ViewButton 下拉菜单“隐藏禁用规划功能”双向同步）
        void registerPlannedRibbonPage(const QString& pageName);
        void registerPlannedRibbonWidget(QWidget* widget, MechMainWindow::mGroupWidget* ownerGroup = nullptr);
        void setHidePlannedFeatures(bool hide);
        bool hidePlannedFeatures() const { return m_hidePlannedFeatures; }
        void openHelpManualPdf();
        void showAboutProductDialog();
        void openLicenseManagerDialog();
        void openDomesticComplianceDialog();
        bool ensureValidLicenseOrPrompt(const QString& featureName);

        void setMainWidget(QWidget* w) override;
        QWidget* mainWidget() const override;
        void unEditInfoWindow() override;
        void activatePanelDock() override;

        // ==================== 独立子系统与工作台模块访问器 ====================
        MxWorkspaceSession& workspaceSession() { return m_session; }
        const MxWorkspaceSession& workspaceSession() const { return m_session; }

        MxGeometryWorkbench* geometryWorkbench() const { return m_geometryWorkbench.get(); }
        MxSketchWorkbench* sketchWorkbench() const { return m_sketchWorkbench.get(); }
        MxMeshWorkbench* meshWorkbench() const { return m_meshWorkbench.get(); }
        MxMotionUi::MxMotionWorkbench* motionWorkbench() const { return m_motionWorkbench.get(); }
        MxXiaoMai::MxXiaoMaiWorkbench* xiaoMaiWorkbench() const { return m_xiaoMaiWorkbench.get(); }
        MxModelBrowserDock* modelBrowser() const { return m_modelBrowser.get(); }
        MxDefaultInspectorPanel* defaultInspector() const { return m_defaultInspector.get(); }
        const MxPlugin::ExtensionRuntimeSummary& pluginSummary() const { return m_pluginSummary; }

        // ==================== 领域会话便捷转发器（保持回归测试与外部调用零破坏兼容） ====================
        MxGeo::MxAssemblyDocument& assemblyDocument() { return m_session.document; }
        const MxGeo::MxAssemblyDocument& assemblyDocument() const { return m_session.document; }
        MxFound::MxUndoStack& undoStack() { return m_session.undoStack; }
        MxRender::SceneSelectionState& sceneSelection() { return m_session.selectionState; }
        MxRender::MxTransformGizmo& transformGizmo() { return m_session.transformGizmo; }
        MxRender::UnifiedPostRenderState& postRenderState() { return m_session.postRenderState; }
        MxSketch::MxSketchDocument* activeSketch() const { return m_session.activeSketch(); }
        const std::vector<std::unique_ptr<MxSketch::MxSketchDocument>>& sketches() const { return m_session.sketches; }
        std::unordered_map<uint32_t, MxMesh::PartMeshData>& instanceMeshes() { return m_session.instanceMeshes; }
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>& instanceMeshes() const { return m_session.instanceMeshes; }
        std::unordered_map<uint32_t, MxMesh::PartMeshData>& prototypeMeshes() { return m_session.prototypeMeshes; }
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>& prototypeMeshes() const { return m_session.prototypeMeshes; }
        std::unordered_set<uint32_t>& protoMeshExcludedNodes() { return m_session.protoMeshExcludedNodes; }
        const std::unordered_set<uint32_t>& protoMeshExcludedNodes() const { return m_session.protoMeshExcludedNodes; }
        const MxMesh::PartMeshData* resolveNodeMesh(uint32_t nodeId) const { return m_session.resolveNodeMesh(nodeId); }

        MxRender::MxBgfxViewport* primaryViewport() const { return m_primaryViewport; }
        MxRender::MxBgfxViewport* secondaryViewport() const { return m_secondaryViewport; }
        ads::CDockManager* dockManager() const { return m_dockManager; }
        ads::CDockWidget* primaryViewportDock() const { return m_primaryViewportDock; }
        ads::CDockWidget* secondaryViewportDock() const { return m_secondaryViewportDock; }
        ads::CDockWidget* logDock() const { return m_logDock; }
        ads::CDockWidget* selectInfoDock() const { return m_selectInfoDock; }
        ads::CDockWidget* treeDock() const { return m_treeDock; }
        ads::CDockWidget* inspectorDock() const { return m_inspectorDock; }
        MxOutputInfoWindow* outputInfoWindow() const { return m_outputInfoWindow; }
        MxSelectInfoWindow* selectInfoWindow() const { return m_selectInfoWindow; }
        QTreeWidget* assemblyTreeWidget() const { return m_modelBrowser ? m_modelBrowser->treeWidget() : nullptr; }

        // ==================== 壳层文件、工程生命周期、模型删除、主题、相机、视口与布局管理 ====================
        void newEmptyProject();
        void loadPlanetaryShowcase();
        bool openProjectOrCadFile(const QString& filePath);
        void promptOpenProjectOrCadFile();
        void promptSaveMotionPackage();
        bool saveMotionPackage(const QString& path, QString* error = nullptr);
        bool importCadFile(const QString& filePath, bool autoSyncToMotion = true);
        bool exportStepFile(const QString& filePath, uint32_t rootNodeId = 0);
        bool deleteAssemblyNodesWithUndo(const std::vector<uint32_t>& nodeIds);
        bool deleteSelectedModels();
        bool clearAllGeometryModelsWithUndo();

        void switchUiTheme(int themeIndex); // 0=Light, 1=Dark, 2=EyeCare
        void applyDockTheme();
        void setActiveRibbonTab(int tabIndex);
        bool setActiveRibbonTabByText(const QString& tabTitle);

        void setCameraOrthographic(bool orthographic);
        bool isCameraOrthographic() const { return m_cameraOrthographic; }
        void openCameraAndDisplaySettingsDialog();
        void openMaterialManagerPanel(uint32_t focusMaterialId = 0);
        void openCaseLibraryDialog();
        void openCaseLibraryFolder();
        QDialog* createPreferencesDialog(int initialPage = 0);
        void openPreferencesDialog(int initialPage = 0);

        QString userPreferencesFilePath() const;
        void loadUserPreferences(const QString& customIniPath = QString());
        void saveUserPreferences(const QString& customIniPath = QString()) const;
        void setNavigationPreset(MxRender::ViewportNavigationPreset preset, bool persist = true);
        MxRender::ViewportNavigationPreset navigationPreset() const;
        void setRotationCenterMode(MxRender::RotationCenterMode mode, bool persist = true);
        MxRender::RotationCenterMode rotationCenterMode() const;
        void setCustomRotationCenter(const QVector3D& worldPt, bool persist = true);

        void applyWorkspaceLayoutPreset(int presetIndex);
        void showLayoutManagerMenu();

        void setExplosionPercent(int percent);
        void setSectionEnabled(bool enabled);
        void setSectionOffsetMm(float offsetMm);
        void setDualViewportVisible(bool dual);

        void refreshAssemblyTree()
        {
            if (m_modelBrowser)
                m_modelBrowser->refreshAssemblyTree();
            syncDynamicOutputDiagnostics();
        }
        void syncDynamicOutputDiagnostics();
        void refreshPrototypeTable() {}
        void refreshPropertyAndSemanticPanels();
        void appendLog(const QString& message);

        void setSnapshotCanvasSize(int pixelWidth, int pixelHeight);
        QImage captureCompositeScreenshot();

        // ==================== 向独立 Workbench 的薄转发器 ====================
        void openModelingCommandPanel(ModelingCommandKind kind) { m_geometryWorkbench->openModelingCommandPanel(kind); }
        void openInteractivePrimitivePanel(MxGeo::PrimitiveKind kind) { m_geometryWorkbench->openPrimitivePanel(kind); }
        void openInteractiveSketchFeaturePanel(int mode) { m_sketchWorkbench->openSketchFeaturePanel(mode); }
        void activateInteractiveSketchTool(MxRender::SketchDrawTool t, bool ensure = true) { m_sketchWorkbench->activateInteractiveSketchTool(t, ensure); }
        void openInteractiveSketchPanel() { m_sketchWorkbench->openInteractiveSketchPanel(); }
        void applyInteractiveSketchConstraint(int mode) { m_sketchWorkbench->applyInteractiveSketchConstraint(mode); }

        int expandCoplanarHoleArraySelection() { return m_geometryWorkbench->expandCoplanarHoleArraySelection(); }
        std::vector<MxGeo::InferredJointCandidate> runCoaxialJointAutoScan() { return m_geometryWorkbench->runCoaxialJointAutoScan(); }
        MxGeo::MassProperties synthesizeRigidBodyForSelectedNode() { return m_geometryWorkbench->synthesizeRigidBodyForSelectedNode(); }
        bool runGcsProtocolSelfCheck() { return m_sketchWorkbench->runGcsProtocolSelfCheck(); }

        uint32_t createParametricPrimitive(MxGeo::PrimitiveKind kind, double p1, double p2, double p3,
                                           const QMatrix4x4& localTr = QMatrix4x4(), const QString& name = QString())
        {
            return m_geometryWorkbench->createParametricPrimitive(kind, p1, p2, p3, localTr, name);
        }
        bool updateSelectedPrimitiveParameters(double p1, double p2, double p3) { return m_geometryWorkbench->updateSelectedPrimitiveParameters(p1, p2, p3); }
        bool executeBooleanOnSelection(MxGeo::BooleanOp op, uint32_t t = 0, uint32_t u = 0) { return m_geometryWorkbench->executeBooleanOnSelection(op, t, u); }
        bool executeEdgeFilletOnSelection(double r) { return m_geometryWorkbench->executeEdgeFilletOnSelection(r); }
        bool executeEdgeChamferOnSelection(double d) { return m_geometryWorkbench->executeEdgeChamferOnSelection(d); }
        bool executeShellHollowOnSelection(double t) { return m_geometryWorkbench->executeShellHollowOnSelection(t); }
        bool executeHealAndSewOnSelectedNode(double tol = 1.0e-2) { return m_geometryWorkbench->executeHealAndSewOnSelectedNode(tol); }
        void setTransformGizmoEnabled(bool on) {
            m_geometryWorkbench->setTransformGizmoEnabled(on);
            emit viewportToolsChanged();
        }
        void syncTransformGizmoToSelection() { m_geometryWorkbench->syncTransformGizmoToSelection(); }
        MxGeo::MinDistanceMeasurement executeMeasureDistanceOnSelection() { return m_geometryWorkbench->executeMeasureDistanceOnSelection(); }
        std::vector<MxGeo::InterferencePair> executeAssemblyInterferenceCheck() { return m_geometryWorkbench->executeAssemblyInterferenceCheck(); }

        MxSketch::MxSketchDocument* createNew2DSketch(int datum = 0, bool align = true) { return m_sketchWorkbench->createNew2DSketch(datum, align); }
        MxSketch::MxSketchDocument* createNew3DSpatialSketch() { return m_sketchWorkbench->createNew3DSpatialSketch(); }
        void exitActiveSketch() { m_sketchWorkbench->exitActiveSketch(); }
        MxGcs::SolveDiagnosis solveActiveSketch() { return m_sketchWorkbench->solveActiveSketch(); }
        uint32_t extrudeActiveSketch(double depth, bool sym = false, const QString& name = QString()) { return m_sketchWorkbench->extrudeActiveSketch(depth, sym, name); }
        uint32_t revolveActiveSketch(double ang = 360.0, MxGcs::EntityId ax = 0, const QString& name = QString()) { return m_sketchWorkbench->revolveActiveSketch(ang, ax, name); }
        uint32_t sweepActive3DSketchPipe(double ro, double ri, double rb, const QString& name = QString()) { return m_sketchWorkbench->sweepActive3DSketchPipe(ro, ri, rb, name); }

        bool meshSelectedPart(const MxMesh::MeshSizingConfig& cfg, uint32_t nid = 0, bool syncSameProto = false)
        {
            return m_meshWorkbench->meshSelectedPart(cfg, nid, syncSameProto);
        }
        bool meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg) { return m_meshWorkbench->meshEntireAssemblyParallel(cfg); }
        bool refineSelectedFacesAndRemesh(double h) { return m_meshWorkbench->refineSelectedFacesAndRemesh(h); }
        int  autoFixSelectedPartPoorElements(double th = 0.30) { return m_meshWorkbench->autoFixSelectedPartPoorElements(th); }
        bool addRbeSpiderOnSelectedFace(bool rbe3, const QString& name = QString()) { return m_meshWorkbench->addRbeSpiderOnSelectedFace(rbe3, name); }
        bool exportSelectedPartMeshInp(const QString& path, uint32_t nid = 0) { return m_meshWorkbench->exportSelectedPartMeshInp(path, nid); }
        void setMeshQualityColorMode(bool on) { m_meshWorkbench->setMeshQualityColorMode(on); }
        void setShowFiniteElementMesh(bool vis) { m_meshWorkbench->setShowFiniteElementMesh(vis); }
        void clearAllMeshes() { m_meshWorkbench->clearAllMeshes(); }

    signals:
        void viewportToolsChanged();
        void viewportMetricsChanged();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

    private:
        void showViewportContextMenu(const QPoint& globalPos);
        QWidget* buildShellRibbonBar(QWidget* parent);
        void buildDockWorkspace();
        void applyStandardDockColumnWidths(int treeWidthPx = 265, int paramWidthPx = 250, int bottomHeightPx = 220);
        static void clampPanelChildMinWidths(QWidget* panel);
        QWidget* buildViewportContainer(MxRender::MxBgfxViewport* viewport, bool isSecondarySectionView);
        void updateViewportDockChrome();

        // 共享会话与各解耦子模块
        MxWorkspaceSession m_session;
        std::unique_ptr<MxModelBrowserDock> m_modelBrowser;
        std::unique_ptr<MxDefaultInspectorPanel> m_defaultInspector;
        std::unique_ptr<MxGeometryWorkbench> m_geometryWorkbench;
        std::unique_ptr<MxSketchWorkbench> m_sketchWorkbench;
        std::unique_ptr<MxMeshWorkbench> m_meshWorkbench;
        std::unique_ptr<MxMotionUi::MxMotionWorkbench> m_motionWorkbench;
        std::unique_ptr<MxXiaoMai::MxXiaoMaiWorkbench> m_xiaoMaiWorkbench;
        MxPlugin::ExtensionRuntimeSummary m_pluginSummary;

        // 窗体顶栏与 Ribbon 宿主框架
        MechMainWindow::mWindowTitleBar* m_titleBar = nullptr;
        QWidget* m_menuWrapper = nullptr;
        QWidget* m_ribbonTopRow = nullptr;
        QToolButton* m_fileMenuBtn = nullptr;
        QMenu* m_mainFileMenu = nullptr;
        QMenu* m_fileImportSubMenu = nullptr;
        QMenu* m_fileExportSubMenu = nullptr;
        QWidget* m_ribbonWidget = nullptr;
        QTabBar* m_ribbonTabBar = nullptr;
        QStackedWidget* m_ribbonStack = nullptr;
        QMap<QString, MechMainWindow::RibbonPage*> m_ribbonPagesByName;
        QVector<MechMainWindow::mGroupWidget*> m_homeGroups;
        QStringList m_plannedRibbonPages;
        QVector<QPair<QWidget*, MechMainWindow::mGroupWidget*>> m_plannedRibbonWidgets;
        bool m_hidePlannedFeatures = false;
        QAction* m_actHidePlannedFeatures = nullptr;
        QAction* m_actAboutProduct = nullptr;
        QString m_aboutDialogTitle = QStringLiteral("关于 MxSim.Motion");
        QString m_aboutSummaryText = QStringLiteral("MxSim.Motion 多体动力学与机电液多物理场仿真工作台");
        QString m_aboutDetailText  = QStringLiteral("集成三维参数化几何建模、二维/三维约束草图、自研四面体有限元网格剖分、刚柔耦合多体动力学、机电液一维回路联合仿真及统一前后处理云图曲线分析。");

        // QtADS 停靠容器与参数栏栈
        QStackedWidget* m_inspectorStack = nullptr;
        QWidget* m_defaultInspectorWidget = nullptr;
        QWidget* m_activeExtensionPanel = nullptr;

        ads::CDockManager* m_dockManager = nullptr;
        bool m_syncingPreferences = true;
        MxRender::ViewportNavigationPreset m_previousNavigation{};
        ads::CDockWidget*  m_treeDock = nullptr;
        ads::CDockWidget*  m_protoDock = nullptr;
        ads::CDockWidget*  m_inspectorDock = nullptr;
        ads::CDockWidget*  m_primaryViewportDock = nullptr;
        ads::CDockWidget*  m_secondaryViewportDock = nullptr;
        ads::CDockWidget*  m_logDock = nullptr;
        ads::CDockWidget*  m_selectInfoDock = nullptr;

        MxOutputInfoWindow* m_outputInfoWindow = nullptr;
        MxSelectInfoWindow* m_selectInfoWindow = nullptr;

        MxRender::MxBgfxViewport* m_primaryViewport = nullptr;
        MxRender::MxBgfxViewport* m_secondaryViewport = nullptr;

        // 状态栏与相机投影联动
        QTextEdit*    m_logConsole         = nullptr;
        QLabel*       m_statusMessageLbl   = nullptr;
        QLabel*       m_statusFlyweightLbl = nullptr;
        QLabel*       m_statusPickLbl      = nullptr;
        QLabel*       m_statusUnitLbl      = nullptr;
        QProgressBar* m_statusProgressBar  = nullptr;
        QToolButton*  m_statusSelectBtn    = nullptr;
        QToolButton*  m_statusLogBtn       = nullptr;
        QToolButton*  m_statusXiaoMaiBtn   = nullptr;

        bool       m_cameraOrthographic   = true;
        QComboBox* m_primaryVpProjCombo   = nullptr;
        QComboBox* m_secondaryVpProjCombo = nullptr;
        QAction*   m_actProjOrtho         = nullptr;
        QAction*   m_actProjPersp         = nullptr;
        QVector<QToolButton*> m_vpRotModelBtns;
        QVector<QToolButton*> m_vpRotCustomBtns;
        QVector<QToolButton*> m_vpRotViewBtns;
        void syncRotationCenterButtonsUi();
    };
} // namespace MxUi
