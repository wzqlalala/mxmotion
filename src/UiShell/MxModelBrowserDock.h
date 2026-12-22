#pragma once

#include "UiShell/MxWorkspaceSession.h"

#include <QObject>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace MxMotionUi
{
    class MxMotionWorkbench;
}

namespace MxUi
{
    class MxGeometryWorkbench;
    class MxSketchWorkbench;
    class MxMeshWorkbench;
    class MxMainWindow;

    // =========================================================================
    // 独立模型树与标准视图设置浏览器模块（解耦自 MxMainWindow）
    // 负责模型树节点构建、过滤排序、可见性开关与分类右键菜单，以及“视图”停靠页
    // =========================================================================
    class MxModelBrowserDock final : public QObject
    {
        Q_OBJECT
    public:
        explicit MxModelBrowserDock(MxWorkspaceSession& session,
                                    MxMainWindow* hostWindow,
                                    QObject* parent = nullptr);
        ~MxModelBrowserDock() override = default;

        void bindWorkbenches(MxGeometryWorkbench* geoWb,
                             MxSketchWorkbench* sketchWb,
                             MxMeshWorkbench* meshWb,
                             MxMotionUi::MxMotionWorkbench* motionWb);

        QWidget* buildAssemblyTreePanel(QWidget* parent = nullptr);
        QWidget* buildViewSettingsPanel(QWidget* parent = nullptr);

        QTreeWidget* treeWidget() const { return m_assemblyTree; }
        QComboBox* viewProjectionCombo() const { return m_viewPanelProjCombo; }

        void refreshAssemblyTree();
        uint32_t currentSelectedNodeId() const;
        std::vector<uint32_t> selectedAssemblyNodeIds() const;
        bool deleteCurrentTreeSelection();
        bool renameGeometryTreeItem(QTreeWidgetItem* item);
        void selectNodeById(uint32_t nodeId);
        bool activateAssembly(uint32_t nodeId);
        bool moveComponentToAssembly(uint32_t nodeId,uint32_t parentId);
        bool toggleAssemblyFixation(uint32_t nodeId);
        void selectMaterialById(uint32_t materialId);
        void selectSketchByIndex(int sketchIndex);
        void selectMotionEntity(const QString& collection, int entityId);
        bool selectPluginTreeItem(int treeType, int entityId);
        bool updatePluginTreeItemInPlace(int treeType,
                                         int entityId,
                                         const QString& newTitle,
                                         const QString& newBadge = QString(),
                                         const QString& newWarning = QString(),
                                         int checkedState = -1);
        void toggleNodeVisibilityWithUndo(uint32_t nodeId);

    private:
        void populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText);
        void handleSingleClickOnTreeItem(QTreeWidgetItem* current);

        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;
        MxGeometryWorkbench* m_geoWb = nullptr;
        MxSketchWorkbench* m_sketchWb = nullptr;
        MxMeshWorkbench* m_meshWb = nullptr;
        MxMotionUi::MxMotionWorkbench* m_motionWb = nullptr;

        QLineEdit*   m_treeSearchEdit      = nullptr;
        QComboBox*   m_treeFilterTypeCombo = nullptr;
        QComboBox*   m_treeSortCombo       = nullptr;
        QTreeWidget* m_assemblyTree        = nullptr;
        QComboBox*   m_viewPanelProjCombo  = nullptr;
        bool         m_syncingTree         = false;
        int          m_treeCallbackDepth   = 0;
        bool         m_deferredTreeRefreshPending = false;
        QTreeWidgetItem* m_lastMouseHandledItem = nullptr;
    };
} // namespace MxUi
