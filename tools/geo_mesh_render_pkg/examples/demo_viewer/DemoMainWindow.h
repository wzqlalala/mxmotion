#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "RenderBgfx/MxBgfxContext.h"

#include <QMainWindow>

#include <unordered_map>
#include <unordered_set>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace MxRender
{
    class MxBgfxViewport;
}

// 演示查看器主窗口：把几何文档、网格数据和 bgfx 视口串起来的最小完整示例
class DemoMainWindow final : public QMainWindow
{
    Q_OBJECT
public:
    explicit DemoMainWindow(QWidget* parent = nullptr);
    ~DemoMainWindow() override;

    // 供命令行调用
    bool openModelFile(const QString& filePath);
    void loadShowcaseAssembly();
    bool generateMeshForAll(bool showProgressDialog);
    int  runSelfTest(const QString& outDir);

    MxRender::MxBgfxViewport* viewport() const { return m_viewport; }
    MxGeo::MxAssemblyDocument& document() { return m_doc; }

private:
    void buildUi();
    void buildToolBar();
    void buildDisplayDock();
    void buildTreeDock();
    void buildLogDock();

    void newEmptyAssembly();
    void openModelDialog();
    void addPrimitive(MxGeo::PrimitiveKind kind);
    void clearMeshes();
    void exportStepDialog();
    void exportMeshInpDialog();

    void onDocumentReplaced(bool fitView);
    void refreshTree();
    void requestRedraw();
    void appendLog(const QString& text);
    void onHoverChanged(const MxGeo::SmartPickHit& hit, int layer, int total);
    void onSelectionChanged();
    void onTreeItemChanged(QTreeWidgetItem* item, int column);
    void onTreeSelectionChanged();
    void applySectionPlane(bool enabled);
    QString describeHit(const MxGeo::SmartPickHit& hit) const;
    MxMesh::MeshSizingConfig currentMeshConfig() const;

    MxGeo::MxAssemblyDocument m_doc;
    MxRender::SceneSelectionState m_selection;
    std::unordered_map<uint32_t, MxMesh::PartMeshData> m_protoMeshes;
    std::unordered_map<uint32_t, MxMesh::PartMeshData> m_instanceMeshes;
    std::unordered_set<uint32_t> m_protoMeshExcluded;

    MxRender::MxBgfxViewport* m_viewport = nullptr;
    QTreeWidget*    m_tree = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QLabel*         m_hoverLabel = nullptr;
    QLabel*         m_rendererLabel = nullptr;

    QComboBox*      m_displayModeCombo = nullptr;
    QComboBox*      m_femEdgeCombo = nullptr;
    QComboBox*      m_navCombo = nullptr;
    QComboBox*      m_pickFilterCombo = nullptr;
    QComboBox*      m_orderCombo = nullptr;
    QComboBox*      m_surfacePolicyCombo = nullptr;
    QDoubleSpinBox* m_meshSizeSpin = nullptr;
    QCheckBox*      m_volumeMeshCheck = nullptr;
    QCheckBox*      m_showMeshCheck = nullptr;
    QCheckBox*      m_qualityColorCheck = nullptr;
    QCheckBox*      m_shrinkCheck = nullptr;
    QCheckBox*      m_sectionCheck = nullptr;
    QCheckBox*      m_orthoCheck = nullptr;
    bool            m_treeUpdating = false;
};
