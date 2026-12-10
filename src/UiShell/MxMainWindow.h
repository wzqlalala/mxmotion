#pragma once

#include "Foundation/MxUndoStack.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"

#include <QImage>
#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QTableWidget;
class QTextEdit;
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
    class MxMainWindow : public QMainWindow
    {
        Q_OBJECT
    public:
        explicit MxMainWindow(QWidget* parent = nullptr);
        ~MxMainWindow() override;

        // 核心对象公开访问器（供自动化冒烟回归与交互测试直接驱动）
        MxGeo::MxAssemblyDocument& assemblyDocument() { return m_document; }
        const MxGeo::MxAssemblyDocument& assemblyDocument() const { return m_document; }

        MxFound::MxUndoStack& undoStack() { return m_undoStack; }
        MxRender::SceneSelectionState& sceneSelection() { return m_selectionState; }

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

        void setExplosionPercent(int percent);
        void setSectionEnabled(bool enabled);
        void setSectionOffsetMm(float offsetMm);
        void setDualViewportVisible(bool dual);

        int expandCoplanarHoleArraySelection();
        std::vector<MxGeo::InferredJointCandidate> runCoaxialJointAutoScan();
        MxGeo::MassProperties synthesizeRigidBodyForSelectedNode();
        bool runGcsProtocolSelfCheck();

        void refreshAssemblyTree();
        void refreshPrototypeTable();
        void refreshPropertyAndSemanticPanels();
        void appendLog(const QString& message);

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
        void populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText);
        uint32_t currentSelectedTreeNodeId() const;
        void selectTreeNodeById(uint32_t nodeId);

        MxGeo::MxAssemblyDocument m_document;
        MxFound::MxUndoStack m_undoStack;
        MxRender::SceneSelectionState m_selectionState;

        MechMainWindow::mWindowTitleBar* m_titleBar = nullptr;
        QWidget* m_ribbonWidget = nullptr;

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
        QLineEdit*    m_treeSearchEdit = nullptr;
        QTreeWidget*  m_assemblyTree = nullptr;
        QTableWidget* m_protoTable = nullptr;
        bool          m_syncingTree = false;

        // 左下属性与智能语义折叠面板控件
        MechMainWindow::FoldSection* m_appearanceSection = nullptr;
        MechMainWindow::FoldSection* m_semanticSection   = nullptr;
        MechMainWindow::FoldSection* m_massSection       = nullptr;

        QLabel*      m_nodeNameLabel      = nullptr;
        QLabel*      m_flyweightStatLabel = nullptr;
        QCheckBox*   m_visibleCheck       = nullptr;
        QSlider*     m_transparencySlider = nullptr;
        QLabel*      m_transparencyValLbl = nullptr;
        QPushButton* m_colorBtn           = nullptr;
        QSlider*     m_explodeSlider      = nullptr;
        QLabel*      m_explodeValLbl      = nullptr;
        QCheckBox*   m_sectionCheck       = nullptr;
        QComboBox*   m_sectionAxisCombo   = nullptr;
        QSlider*     m_sectionOffsetSlider= nullptr;

        QLabel*      m_pickTargetLabel    = nullptr;
        QLabel*      m_pickDepthLabel     = nullptr;
        QLabel*      m_analyticFeatureLbl = nullptr;
        QLabel*      m_inferredCenterLbl  = nullptr;
        QLabel*      m_inferredAxisLbl    = nullptr;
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
    };
} // namespace MxUi
