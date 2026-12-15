#pragma once

#include "UiShell/MxWorkspaceSession.h"

#include <QObject>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QToolButton;

namespace MechMainWindow
{
    class FoldSection;
}

namespace MxUi
{
    class MxGeometryWorkbench;
    class MxMeshWorkbench;
    class MxModelBrowserDock;
    class MxMainWindow;

    // =========================================================================
    // 独立默认部件属性与几何语义检视器模块（解耦自 MxMainWindow）
    // 当未激活特定业务编辑面板时，显示选中部件的基础外观、拾取参考、参数尺寸、网格概览与质量属性
    // =========================================================================
    class MxDefaultInspectorPanel final : public QObject
    {
        Q_OBJECT
    public:
        explicit MxDefaultInspectorPanel(MxWorkspaceSession& session,
                                         MxMainWindow* hostWindow,
                                         QObject* parent = nullptr);
        ~MxDefaultInspectorPanel() override = default;

        void bindCollaborators(MxModelBrowserDock* browser,
                               MxGeometryWorkbench* geoWb,
                               MxMeshWorkbench* meshWb);

        QWidget* buildWidget(QWidget* parent = nullptr);
        void refresh();

        void syncExplosionSlider(int percent);
        void syncSectionCheckbox(bool enabled);

    private:
        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;
        MxModelBrowserDock* m_browser = nullptr;
        MxGeometryWorkbench* m_geoWb = nullptr;
        MxMeshWorkbench* m_meshWb = nullptr;

        MechMainWindow::FoldSection* m_appearanceSection  = nullptr;
        MechMainWindow::FoldSection* m_semanticSection    = nullptr;
        MechMainWindow::FoldSection* m_modelingSection    = nullptr;
        MechMainWindow::FoldSection* m_meshSection        = nullptr;
        MechMainWindow::FoldSection* m_sectionViewSection = nullptr;
        MechMainWindow::FoldSection* m_sketchSection      = nullptr;
        MechMainWindow::FoldSection* m_massSection        = nullptr;

        QLineEdit*      m_nodeNameEdit        = nullptr;
        QComboBox*      m_materialCombo       = nullptr;
        QToolButton*    m_manageMaterialBtn   = nullptr;
        QCheckBox*      m_visibleCheck        = nullptr;
        QPushButton*    m_colorBtn            = nullptr;
        QSlider*        m_transparencySlider  = nullptr;
        QLabel*         m_transparencyValLbl  = nullptr;
        QPushButton*    m_deleteNodeBtn       = nullptr;

        QPushButton*    m_pickSummaryPillBtn  = nullptr;
        QPushButton*    m_expandHolesBtn      = nullptr;
        QLineEdit*      m_originCoordEdit     = nullptr;
        QLineEdit*      m_axisDirEdit         = nullptr;
        QCheckBox*      m_gizmoEnableCheck    = nullptr;

        QLabel*         m_primP1Label         = nullptr;
        QLabel*         m_primP2Label         = nullptr;
        QLabel*         m_primP3Label         = nullptr;
        QDoubleSpinBox* m_primP1Spin          = nullptr;
        QDoubleSpinBox* m_primP2Spin          = nullptr;
        QDoubleSpinBox* m_primP3Spin          = nullptr;
        QPushButton*    m_applyPrimParamBtn   = nullptr;
        QLabel*         m_measureStatusLbl    = nullptr;

        QDoubleSpinBox* m_meshMaxSizeSpin     = nullptr;
        QDoubleSpinBox* m_meshMinSizeSpin     = nullptr;
        QComboBox*      m_meshEdgeStyleCombo  = nullptr;
        QCheckBox*      m_meshShrinkCheck     = nullptr;
        QCheckBox*      m_meshQualityCheck    = nullptr;
        QLabel*         m_meshReportLbl       = nullptr;

        QCheckBox*      m_sectionCheck        = nullptr;
        QComboBox*      m_sectionAxisCombo    = nullptr;
        QSlider*        m_sectionOffsetSlider = nullptr;
        QSlider*        m_explodeSlider       = nullptr;
        QLabel*         m_explodeValLbl       = nullptr;

        QLabel*         m_sketchStatusLbl     = nullptr;
        QLabel*         m_massVolumeLbl       = nullptr;
        QLabel*         m_massTotalLbl        = nullptr;
        QLabel*         m_massCentroidLbl     = nullptr;
        QLabel*         m_massInertiaLbl      = nullptr;
    };
} // namespace MxUi
