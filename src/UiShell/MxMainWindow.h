#pragma once

#include "Foundation/MxUndoStack.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxPostOverlayTypes.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"

#include <QImage>
#include <QMainWindow>
#include <QMap>

#include <memory>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTabBar;
class QTableWidget;
class QTextEdit;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace ads
{
    class CDockManager;
    class CDockWidget;
}

namespace MechMainWindow
{
    class FoldSection;
    class mWindowTitleBar;
}

namespace MxUi
{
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

        void setMainWidget(QWidget* w) override;
        QWidget* mainWidget() const override;
        void unEditInfoWindow() override;
        void activatePanelDock() override;

        MxMotionUi::MxMotionWorkbench* motionWorkbench() const { return m_motionWorkbench.get(); }
        MxRender::UnifiedPostRenderState& postRenderState() { return m_postRenderState; }
        const MxPlugin::ExtensionRuntimeSummary& pluginSummary() const { return m_pluginSummary; }

        // 核心对象公开访问器（供自动化冒烟回归与交互测试直接驱动）
        MxGeo::MxAssemblyDocument& assemblyDocument() { return m_document; }
        const MxGeo::MxAssemblyDocument& assemblyDocument() const { return m_document; }

        MxFound::MxUndoStack& undoStack() { return m_undoStack; }
        MxRender::SceneSelectionState& sceneSelection() { return m_selectionState; }
        MxRender::MxTransformGizmo& transformGizmo() { return m_transformGizmo; }
        MxSketch::MxSketchDocument* activeSketch() const;
        const std::vector<std::unique_ptr<MxSketch::MxSketchDocument>>& sketches() const { return m_sketches; }
        std::unordered_map<uint32_t, MxMesh::PartMeshData>& prototypeMeshes() { return m_prototypeMeshes; }
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>& prototypeMeshes() const { return m_prototypeMeshes; }

        MxRender::MxBgfxViewport* primaryViewport() const { return m_primaryViewport; }
        MxRender::MxBgfxViewport* secondaryViewport() const { return m_secondaryViewport; }
        ads::CDockManager* dockManager() const { return m_dockManager; }
        ads::CDockWidget* primaryViewportDock() const { return m_primaryViewportDock; }
        ads::CDockWidget* secondaryViewportDock() const { return m_secondaryViewportDock; }

        // 业务动作入口
        void loadPlanetaryShowcase();
        bool importCadFile(const QString& filePath);
        bool exportStepFile(const QString& filePath, uint32_t rootNodeId = 0);

        void switchUiTheme(int themeIndex); // 0=Light, 1=Dark, 2=EyeCare
        void applyDockTheme();
        void setActiveRibbonTab(int tabIndex);

        void setExplosionPercent(int percent);
        void setSectionEnabled(bool enabled);
        void setSectionOffsetMm(float offsetMm);
        void setDualViewportVisible(bool dual);

        int expandCoplanarHoleArraySelection();
        std::vector<MxGeo::InferredJointCandidate> runCoaxialJointAutoScan();
        MxGeo::MassProperties synthesizeRigidBodyForSelectedNode();
        bool runGcsProtocolSelfCheck();

        // ==================== M1: 参数化造型、布尔、局部修饰、3D Gizmo 与精确测量 ====================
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

        // ==================== M2: 自研 GCS 2D/3D 草图与三维特征生成 ====================
        MxSketch::MxSketchDocument* createNew2DSketch(int fallbackDatumIndex = 0, bool alignCamera = true);
        MxSketch::MxSketchDocument* createNew3DSpatialSketch();
        void exitActiveSketch();
        MxGcs::SolveDiagnosis solveActiveSketch();
        uint32_t extrudeActiveSketch(double depthMm, bool symmetricMidplane = false, const QString& partName = QString());
        uint32_t revolveActiveSketch(double angleDeg = 360.0, MxGcs::EntityId axisLineId = 0, const QString& partName = QString());
        uint32_t sweepActive3DSketchPipe(double outerRadiusMm,
                                         double innerRadiusMm,
                                         double bendFilletRadiusMm,
                                         const QString& partName = QString());

        // ==================== M3: 自研无状态 1D/2D/3D 网格剖分、质量诊断、RBE 耦合与 FEA 导出 ====================
        bool meshSelectedPart(const MxMesh::MeshSizingConfig& cfg, uint32_t explicitNodeId = 0);
        bool meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg);
        bool refineSelectedFacesAndRemesh(double localFaceSizeMm);
        int  autoFixSelectedPartPoorElements(double qualityThreshold = 0.30);
        bool addRbeSpiderOnSelectedFace(bool isRbe3, const QString& customName = QString());
        bool exportSelectedPartMeshInp(const QString& filePath, uint32_t explicitNodeId = 0);
        void setMeshQualityColorMode(bool enabled);
        void setShowFiniteElementMesh(bool visible);
        void clearAllMeshes();

        void refreshAssemblyTree();
        void refreshPrototypeTable();
        void refreshPropertyAndSemanticPanels();
        void appendLog(const QString& message);

        // 设定窗口像素级画布尺寸（突破单显示器尺寸限制，供 2560x1600 高分整窗回归截图使用）
        void setSnapshotCanvasSize(int pixelWidth, int pixelHeight);

        // 复合整窗截图：将 Qt 无边框主窗/Ribbon/ADS 面板截图与真实 D3D11 GPU 帧缓冲图像精确合成
        QImage captureCompositeScreenshot();

    protected:
        bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

    private:
        QWidget* buildRibbonBar(QWidget* parent);
        void buildDockWorkspace();
        QWidget* buildViewportContainer(MxRender::MxBgfxViewport* viewport, bool isSecondarySectionView);
        QWidget* buildAssemblyTreePanel();
        QWidget* buildPrototypeLibraryPanel();
        QWidget* buildPropertyInspectorPanel();
        void updateViewportDockChrome();
        void toggleNodeVisibilityWithUndo(uint32_t nodeId);
        void populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText);
        uint32_t currentSelectedTreeNodeId() const;
        void selectTreeNodeById(uint32_t nodeId);

        MxGeo::MxAssemblyDocument m_document;
        MxFound::MxUndoStack m_undoStack;
        MxRender::SceneSelectionState m_selectionState;
        MxRender::MxTransformGizmo m_transformGizmo;
        std::vector<std::unique_ptr<MxSketch::MxSketchDocument>> m_sketches;
        int m_activeSketchIndex = -1;
        std::unordered_map<uint32_t, MxMesh::PartMeshData> m_prototypeMeshes;
        MxRender::UnifiedPostRenderState m_postRenderState;
        std::unique_ptr<MxMotionUi::MxMotionWorkbench> m_motionWorkbench;
        MxPlugin::ExtensionRuntimeSummary m_pluginSummary;

        MechMainWindow::mWindowTitleBar* m_titleBar = nullptr;
        QToolButton* m_fileMenuBtn = nullptr;
        QMenu* m_mainFileMenu = nullptr;
        QMenu* m_fileImportSubMenu = nullptr;
        QMenu* m_fileExportSubMenu = nullptr;
        QWidget* m_ribbonWidget = nullptr;
        QTabBar* m_ribbonTabBar = nullptr;
        QStackedWidget* m_ribbonStack = nullptr;
        QMap<QString, MechMainWindow::RibbonPage*> m_ribbonPagesByName;
        QStackedWidget* m_inspectorStack = nullptr;
        QWidget* m_defaultInspectorWidget = nullptr;
        QWidget* m_activeExtensionPanel = nullptr;

        ads::CDockManager* m_dockManager = nullptr;
        ads::CDockWidget*  m_treeDock = nullptr;
        ads::CDockWidget*  m_protoDock = nullptr;
        ads::CDockWidget*  m_inspectorDock = nullptr;
        ads::CDockWidget*  m_primaryViewportDock = nullptr;
        ads::CDockWidget*  m_secondaryViewportDock = nullptr;
        ads::CDockWidget*  m_logDock = nullptr;

        MxRender::MxBgfxViewport* m_primaryViewport = nullptr;
        MxRender::MxBgfxViewport* m_secondaryViewport = nullptr;
        MxRender::MxBgfxViewport* m_activeViewport = nullptr;

        // 左侧装配树与享元原型表
        QLineEdit*    m_treeSearchEdit      = nullptr;
        QComboBox*    m_treeFilterTypeCombo = nullptr;
        QComboBox*    m_treeSortCombo       = nullptr;
        QTreeWidget*  m_assemblyTree        = nullptr;
        QTableWidget* m_protoTable          = nullptr;
        bool          m_syncingTree         = false;
        std::vector<MxGeo::InferredJointCandidate> m_cachedJointCandidates;

        // 右侧参数面板折叠分组（面向最终客户业务属性，零内部调试字段）
        MechMainWindow::FoldSection* m_appearanceSection  = nullptr;
        MechMainWindow::FoldSection* m_semanticSection    = nullptr;
        MechMainWindow::FoldSection* m_modelingSection    = nullptr;
        MechMainWindow::FoldSection* m_meshSection        = nullptr;
        MechMainWindow::FoldSection* m_sectionViewSection = nullptr;
        MechMainWindow::FoldSection* m_sketchSection      = nullptr;
        MechMainWindow::FoldSection* m_massSection        = nullptr;

        QLabel*         m_primP1Label        = nullptr;
        QLabel*         m_primP2Label        = nullptr;
        QLabel*         m_primP3Label        = nullptr;
        QDoubleSpinBox* m_primP1Spin         = nullptr;
        QDoubleSpinBox* m_primP2Spin         = nullptr;
        QDoubleSpinBox* m_primP3Spin         = nullptr;
        QPushButton*    m_applyPrimParamBtn  = nullptr;
        QDoubleSpinBox* m_featureValueSpin   = nullptr;
        QCheckBox*      m_gizmoEnableCheck   = nullptr;
        QLabel*         m_measureStatusLbl   = nullptr;
        QLabel*         m_sketchStatusLbl    = nullptr;
        QDoubleSpinBox* m_meshMaxSizeSpin    = nullptr;
        QDoubleSpinBox* m_meshMinSizeSpin    = nullptr;
        QCheckBox*      m_meshQualityCheck   = nullptr;
        QLabel*         m_meshReportLbl      = nullptr;

        QLineEdit*   m_nodeNameEdit       = nullptr;
        QComboBox*   m_materialCombo      = nullptr;
        QCheckBox*   m_visibleCheck       = nullptr;
        QSlider*     m_transparencySlider = nullptr;
        QLabel*      m_transparencyValLbl = nullptr;
        QPushButton* m_colorBtn           = nullptr;
        QSlider*     m_explodeSlider      = nullptr;
        QLabel*      m_explodeValLbl      = nullptr;
        QCheckBox*   m_sectionCheck       = nullptr;
        QComboBox*   m_sectionAxisCombo   = nullptr;
        QSlider*     m_sectionOffsetSlider= nullptr;

        QLineEdit*   m_originCoordEdit    = nullptr;
        QLineEdit*   m_axisDirEdit        = nullptr;
        QPushButton* m_pickSummaryPillBtn = nullptr;
        QPushButton* m_expandHolesBtn     = nullptr;

        QLabel*      m_massVolumeLbl      = nullptr;
        QLabel*      m_massTotalLbl       = nullptr;
        QLabel*      m_massCentroidLbl    = nullptr;
        QLabel*      m_massInertiaLbl     = nullptr;

        // 底部输出与状态栏
        QTextEdit*   m_logConsole         = nullptr;
        QLabel*      m_statusBackendLbl   = nullptr;
        QLabel*      m_statusFlyweightLbl = nullptr;
        QLabel*      m_statusPickLbl      = nullptr;
        QLabel*      m_statusUnitLbl      = nullptr;
        QToolButton* m_statusLogBtn       = nullptr;
    };
} // namespace MxUi
