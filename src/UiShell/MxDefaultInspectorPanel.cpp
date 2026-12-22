#include "UiShell/MxDefaultInspectorPanel.h"

#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "MeshWorkbench/MxMeshWorkbench.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "SketchWorkbench/MxSketchWorkbench.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxMaterialManagerPanel.h"
#include "UiShell/MxModelBrowserDock.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFoldSection.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

using MechMainWindow::FoldSection;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxUi
{
    namespace
    {
        // 属性名至多四个汉字。优先给右侧的材料和拾取控件留足空间，
        // 用户继续收窄停靠栏时，标签移到控件上方。
        class InspectorSection final : public FoldSection
        {
        public:
            using FoldSection::FoldSection;
        protected:
            void applyUiTokens() override
            {
                FoldSection::applyUiTokens();
                fitFields();
            }
            void resizeEvent(QResizeEvent* event) override
            {
                fitFields();
                FoldSection::resizeEvent(event);
            }
        private:
            void fitFields()
            {
                auto* form = layout();
                const auto margins = form->contentsMargins();
                const int space = width() - margins.left() - margins.right() - form->horizontalSpacing();
                QFont body = font();
                body.setPixelSize(UiMetrics::bodyFontSize());
                const QFontMetrics fm(body);
                const int compact = fm.horizontalAdvance(QStringLiteral("外观颜色:")) + 2;
                const int field = qMax(2 * (fm.horizontalAdvance(QStringLiteral("同径孔")) + 13) + 4,
                    fm.horizontalAdvance(QStringLiteral("删除所选部件")) + 12);
                const int column = qBound(compact, space - field, qMax(compact, UiMetrics::labelWidth()));
                for (auto* label : findChildren<PanelLabel*>())
                    if (label->minimumWidth() != column)
                        label->setFixedWidth(column);
                const auto wrap = space < compact + field ? QFormLayout::WrapAllRows : QFormLayout::DontWrapRows;
                if (form->rowWrapPolicy() != wrap)
                    form->setRowWrapPolicy(wrap);
            }
        };

        QIcon makeColorSwatchIcon(const QColor& col, int px = 14)
        {
            QPixmap pm(px, px);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(UiPalette::border().darker(115), 1.0));
            p.setBrush(col);
            p.drawRoundedRect(QRectF(0.5, 0.5, px - 1.0, px - 1.0), 2.5, 2.5);
            return QIcon(pm);
        }

        QString topoKindDisplay(MxGeo::TopoKind kind)
        {
            switch (kind)
            {
            case MxGeo::TopoKind::Vertex: return QStringLiteral("顶点");
            case MxGeo::TopoKind::Edge:   return QStringLiteral("边");
            case MxGeo::TopoKind::Face:   return QStringLiteral("曲面");
            case MxGeo::TopoKind::Solid:  return QStringLiteral("实体");
            case MxGeo::TopoKind::Part:   return QStringLiteral("部件");
            default:                      return QStringLiteral("无");
            }
        }
    } // namespace

    MxDefaultInspectorPanel::MxDefaultInspectorPanel(MxWorkspaceSession& session,
                                                     MxMainWindow* hostWindow,
                                                     QObject* parent)
        : QObject(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
        connect(&m_session, &MxWorkspaceSession::inspectorRefreshRequested,
                this, &MxDefaultInspectorPanel::refresh);
    }

    void MxDefaultInspectorPanel::bindCollaborators(MxModelBrowserDock* browser,
                                                    MxGeometryWorkbench* geoWb,
                                                    MxMeshWorkbench* meshWb)
    {
        m_browser = browser;
        m_geoWb   = geoWb;
        m_meshWb  = meshWb;
    }

    QWidget* MxDefaultInspectorPanel::buildWidget(QWidget* parent)
    {
        auto* scroll = new QScrollArea(parent);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        content->setAttribute(Qt::WA_StyledBackground, true);
        content->setMinimumWidth(0);
        content->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto* mainLay = new QVBoxLayout(content);
        const int gap = UiMetrics::foldSideGap();
        mainLay->setContentsMargins(gap, gap, gap, gap + 2);
        mainLay->setSpacing(gap);

        const int ctrlH = UiMetrics::controlHeight();
        auto makeParamSpin = [ctrlH](QWidget* p, double val) {
            auto* sp = new QDoubleSpinBox(p);
            sp->setRange(0.2, 5000.0);
            sp->setDecimals(2);
            sp->setSingleStep(2.0);
            sp->setSuffix(QStringLiteral(" mm"));
            sp->setValue(val);
            sp->setFixedHeight(ctrlH);
            sp->setMinimumWidth(50);
            sp->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return sp;
        };
        auto makeElasticLabel = [](const QString& text, QWidget* p) {
            auto* lbl = new QLabel(text, p);
            lbl->setWordWrap(true);
            lbl->setMinimumWidth(40);
            lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            return lbl;
        };
        auto makeReadOnlyField = [ctrlH](const QString& text, QWidget* p) {
            auto* ed = new QLineEdit(text, p);
            ed->setReadOnly(true);
            ed->setFixedHeight(ctrlH);
            ed->setMinimumWidth(50);
            ed->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return ed;
        };

        // 1. 基础信息
        m_appearanceSection = new InspectorSection(QStringLiteral("基础信息"), content);
        m_materialCombo = new QComboBox(m_appearanceSection);
        m_materialCombo->setObjectName(QStringLiteral("mxInspectorMaterialCombo"));
        m_materialCombo->setFixedHeight(ctrlH);
        m_materialCombo->setMinimumWidth(40);
        m_materialCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        for (const auto& mat : m_session.document.materials())
            m_materialCombo->addItem(mat.name, mat.materialId);

        m_manageMaterialBtn = new QToolButton(m_appearanceSection);
        m_manageMaterialBtn->setObjectName(QStringLiteral("mxInspectorManageMaterialBtn"));
        m_manageMaterialBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/BrowserTree/cailiao3x.png")));
        m_manageMaterialBtn->setFixedSize(ctrlH, ctrlH);
        m_manageMaterialBtn->setToolTip(QStringLiteral("打开材料管理面板创建、编辑或批量指派工程材料"));

        auto* matRowWidget = new QWidget(m_appearanceSection);
        matRowWidget->setMinimumWidth(0);
        matRowWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* matRowLay = new QHBoxLayout(matRowWidget);
        matRowLay->setContentsMargins(0, 0, 0, 0);
        matRowLay->setSpacing(UiMetrics::baseG());
        matRowLay->addWidget(m_materialCombo, 1);
        matRowLay->addWidget(m_manageMaterialBtn, 0);

        m_visibleCheck = new QCheckBox(QStringLiteral("显示部件"), m_appearanceSection);
        m_visibleCheck->setChecked(true);

        m_colorBtn = new QPushButton(QStringLiteral("设置颜色"), m_appearanceSection);
        m_colorBtn->setObjectName(QStringLiteral("mxSwatchBtn"));
        m_colorBtn->setFixedHeight(ctrlH);
        m_colorBtn->setMinimumWidth(50);
        m_colorBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_colorBtn->setToolTip(QStringLiteral("修改当前所选几何部件的显示颜色"));

        auto* transRow = new QWidget(m_appearanceSection);
        auto* transLay = new QHBoxLayout(transRow);
        transLay->setContentsMargins(0, 0, 0, 0);
        transLay->setSpacing(6);
        m_transparencySlider = new QSlider(Qt::Horizontal, transRow);
        m_transparencySlider->setRange(0, 88);
        m_transparencyValLbl = new QLabel(QStringLiteral("0%"), transRow);
        m_transparencyValLbl->setFixedWidth(34);
        transLay->addWidget(m_transparencySlider, 1);
        transLay->addWidget(m_transparencyValLbl);

        m_appearanceSection->addRow(QStringLiteral("材料:"),     matRowWidget);
        m_appearanceSection->addRow(QStringLiteral("状态:"),     m_visibleCheck);
        m_appearanceSection->addRow(QStringLiteral("外观颜色:"), m_colorBtn);
        m_appearanceSection->addRow(QStringLiteral("透明度:"),   transRow);

        m_deleteNodeBtn = new QPushButton(QStringLiteral("删除所选部件"), m_appearanceSection);
        m_deleteNodeBtn->setObjectName(QStringLiteral("mxActionBtn"));
        m_deleteNodeBtn->setFixedHeight(ctrlH);
        m_deleteNodeBtn->setMinimumWidth(40);
        m_deleteNodeBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_deleteNodeBtn->setToolTip(QStringLiteral("删除当前所选部件，快捷键 Delete"));
        connect(m_deleteNodeBtn, &QPushButton::clicked, this, [this] {
            if (!m_hostWindow)
                return;
            const uint32_t selId = m_session.selectedTreeNodeId();
            if (selId != 0 && selId != m_session.document.rootNodeId())
                m_hostWindow->deleteAssemblyNodesWithUndo({selId});
            else
                m_hostWindow->deleteSelectedModels();
        });
        m_appearanceSection->addRow(QStringLiteral("模型操作:"), m_deleteNodeBtn);
        mainLay->addWidget(m_appearanceSection);

        // 2. 位置与几何参考
        m_semanticSection = new InspectorSection(QStringLiteral("位置与几何参考"), content);
        auto* pickBarHost = new QWidget(m_semanticSection);
        pickBarHost->setMinimumWidth(0);
        pickBarHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* pickBarLay  = new QHBoxLayout(pickBarHost);
        pickBarLay->setContentsMargins(0, 0, 0, 0);
        pickBarLay->setSpacing(4);

        m_pickSummaryPillBtn = new QPushButton(QStringLiteral("请选择"), pickBarHost);
        m_pickSummaryPillBtn->setObjectName(QStringLiteral("mxPickPillBtn"));
        m_pickSummaryPillBtn->setFixedHeight(ctrlH);
        m_pickSummaryPillBtn->setMinimumWidth(36);
        m_pickSummaryPillBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_pickSummaryPillBtn->setToolTip(QStringLiteral("在视口中选择点、边或面"));

        m_expandHolesBtn = new QPushButton(QStringLiteral("同径孔"), pickBarHost);
        m_expandHolesBtn->setObjectName(QStringLiteral("mxActionBtn"));
        m_expandHolesBtn->setFixedHeight(ctrlH);
        m_expandHolesBtn->setToolTip(QStringLiteral("自动选中同平面等直径孔组"));

        pickBarLay->addWidget(m_pickSummaryPillBtn, 1);
        pickBarLay->addWidget(m_expandHolesBtn);

        m_originCoordEdit  = makeReadOnlyField(QStringLiteral("—"), m_semanticSection);
        m_axisDirEdit      = makeReadOnlyField(QStringLiteral("—"), m_semanticSection);
        m_gizmoEnableCheck = new QCheckBox(QStringLiteral("显示手柄"), m_semanticSection);
        m_gizmoEnableCheck->setToolTip(QStringLiteral("显示三维移动与旋转变换手柄"));

        m_semanticSection->addRow(QStringLiteral("模型拾取:"), pickBarHost);
        m_semanticSection->addRow(QStringLiteral("参考原点:"), m_originCoordEdit);
        m_semanticSection->addRow(QStringLiteral("方向向量:"), m_axisDirEdit);
        m_semanticSection->addRow(QStringLiteral("位置调整:"), m_gizmoEnableCheck);
        mainLay->addWidget(m_semanticSection);

        // 3. 参数化几何尺寸
        m_modelingSection = new InspectorSection(QStringLiteral("几何尺寸"), content);
        m_primP1Label = new PanelLabel(QStringLiteral("长度:"));
        m_primP2Label = new PanelLabel(QStringLiteral("宽度:"));
        m_primP3Label = new PanelLabel(QStringLiteral("高度:"));
        m_primP1Spin  = makeParamSpin(m_modelingSection, 40.0);
        m_primP2Spin  = makeParamSpin(m_modelingSection, 30.0);
        m_primP3Spin  = makeParamSpin(m_modelingSection, 25.0);

        m_applyPrimParamBtn = new QPushButton(QStringLiteral("应用尺寸"), m_modelingSection);
        m_applyPrimParamBtn->setObjectName(QStringLiteral("mxActionBtn"));
        m_applyPrimParamBtn->setFixedHeight(ctrlH);
        m_applyPrimParamBtn->setToolTip(QStringLiteral("按输入尺寸原位更新当前参数化基本体及全部享元实例"));
        m_measureStatusLbl = makeElasticLabel(QString(), m_modelingSection);

        m_modelingSection->addRow(m_primP1Label, m_primP1Spin);
        m_modelingSection->addRow(m_primP2Label, m_primP2Spin);
        m_modelingSection->addRow(m_primP3Label, m_primP3Spin);
        m_modelingSection->addRow(QStringLiteral(""), m_applyPrimParamBtn);
        m_modelingSection->addRow(QStringLiteral("距离测量:"), m_measureStatusLbl);
        m_modelingSection->setRowVisible(m_measureStatusLbl, false);
        mainLay->addWidget(m_modelingSection);

        // 4. 网格参数概览
        m_meshSection = new InspectorSection(QStringLiteral("网格参数"), content, QColor(), false);
        m_meshMaxSizeSpin  = makeParamSpin(m_meshSection, 6.5);
        m_meshMinSizeSpin  = makeParamSpin(m_meshSection, 1.8);
        m_meshEdgeStyleCombo = new QComboBox(m_meshSection);
        m_meshEdgeStyleCombo->setFixedHeight(ctrlH);
        m_meshEdgeStyleCombo->addItems({
            QStringLiteral("单元边 + 特征轮廓边"),
            QStringLiteral("仅特征轮廓边"),
            QStringLiteral("隐藏网格边线")
        });
        m_meshShrinkCheck  = new QCheckBox(QStringLiteral("向心内缩检视 · 0.86"), m_meshSection);
        m_meshShrinkCheck->setToolTip(QStringLiteral("单元向心内缩检视，系数 0.86"));
        m_meshQualityCheck = new QCheckBox(QStringLiteral("显示单元质量云图"), m_meshSection);
        m_meshReportLbl    = makeElasticLabel(QStringLiteral("未划分网格"), m_meshSection);

        auto* meshBtnHost = new QWidget(m_meshSection);
        meshBtnHost->setMinimumWidth(0);
        meshBtnHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* meshBtnLay  = new QHBoxLayout(meshBtnHost);
        meshBtnLay->setContentsMargins(0, 0, 0, 0);
        meshBtnLay->setSpacing(4);
        auto* btnGenMesh = new QPushButton(QStringLiteral("生成网格"), meshBtnHost);
        btnGenMesh->setObjectName(QStringLiteral("mxActionBtn"));
        btnGenMesh->setFixedHeight(ctrlH);
        btnGenMesh->setMinimumWidth(36);
        btnGenMesh->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        btnGenMesh->setToolTip(QStringLiteral("按当前单元尺寸与阶次对所选部件或全装配执行有限元网格剖分"));
        auto* btnAutoMesh = new QPushButton(QStringLiteral("自适应"), meshBtnHost);
        btnAutoMesh->setToolTip(QStringLiteral("按模型特征自动推荐网格尺寸并划分"));
        btnAutoMesh->setObjectName(QStringLiteral("mxActionBtn"));
        btnAutoMesh->setFixedHeight(ctrlH);
        btnAutoMesh->setMinimumWidth(36);
        btnAutoMesh->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* btnClrMesh = new QPushButton(QStringLiteral("清除"), meshBtnHost);
        btnClrMesh->setObjectName(QStringLiteral("mxActionBtn"));
        btnClrMesh->setFixedHeight(ctrlH);
        btnClrMesh->setFixedWidth(44);
        btnClrMesh->setToolTip(QStringLiteral("清除当前工作区已生成的有限元网格"));
        meshBtnLay->addWidget(btnGenMesh, 1);
        meshBtnLay->addWidget(btnAutoMesh, 1);
        meshBtnLay->addWidget(btnClrMesh);

        connect(btnGenMesh, &QPushButton::clicked, this, [this] {
            if (!m_meshWb) return;
            MxMesh::MeshSizingConfig cfg;
            cfg.globalMaxSizeMm = m_meshMaxSizeSpin->value();
            cfg.globalMinSizeMm = m_meshMinSizeSpin->value();
            m_meshWb->setDefaultMeshSizes(cfg.globalMaxSizeMm, cfg.globalMinSizeMm);
            m_meshWb->meshSelectedPart(cfg);
        });
        connect(btnAutoMesh, &QPushButton::clicked, this, [this] {
            if (!m_meshWb) return;
            const MxMesh::MeshSizingConfig cfg = m_meshWb->recommendedConfigForTarget();
            {
                QSignalBlocker b1(m_meshMaxSizeSpin), b2(m_meshMinSizeSpin);
                m_meshMaxSizeSpin->setValue(cfg.globalMaxSizeMm);
                m_meshMinSizeSpin->setValue(cfg.globalMinSizeMm);
            }
            m_meshWb->setDefaultMeshSizes(cfg.globalMaxSizeMm, cfg.globalMinSizeMm);
            m_meshWb->meshSelectedPart(cfg);
        });
        connect(btnClrMesh, &QPushButton::clicked, this, [this] {
            if (m_meshWb) m_meshWb->clearAllMeshes();
        });

        m_meshSection->addRow(QStringLiteral("单元尺寸:"), m_meshMaxSizeSpin);
        m_meshSection->addRow(QStringLiteral("最小尺寸:"), m_meshMinSizeSpin);
        m_meshSection->addRow(QStringLiteral("边线样式:"), m_meshEdgeStyleCombo);
        m_meshSection->addRow(QStringLiteral("内缩检视:"), m_meshShrinkCheck);
        m_meshSection->addRow(QStringLiteral("云图显示:"), m_meshQualityCheck);
        m_meshSection->addRow(QStringLiteral("体网格:"),   m_meshReportLbl);
        m_meshSection->addRow(meshBtnHost);
        mainLay->addWidget(m_meshSection);

        // 5. 剖面与分解视图
        m_sectionViewSection = new InspectorSection(QStringLiteral("剖面与分解视图"), content, QColor(), false);
        m_sectionCheck = new QCheckBox(QStringLiteral("启用剖面视图"), m_sectionViewSection);
        m_sectionAxisCombo = new QComboBox(m_sectionViewSection);
        m_sectionAxisCombo->setFixedHeight(ctrlH);
        m_sectionAxisCombo->addItems({QStringLiteral("Y 向剖面"), QStringLiteral("X 向剖面"), QStringLiteral("Z 向剖面")});
        m_sectionOffsetSlider = new QSlider(Qt::Horizontal, m_sectionViewSection);
        m_sectionOffsetSlider->setRange(-95, 95);
        m_sectionOffsetSlider->setValue(0);

        auto* expRow = new QWidget(m_sectionViewSection);
        auto* expLay = new QHBoxLayout(expRow);
        expLay->setContentsMargins(0, 0, 0, 0);
        expLay->setSpacing(6);
        m_explodeSlider = new QSlider(Qt::Horizontal, expRow);
        m_explodeSlider->setRange(0, 100);
        m_explodeValLbl = new QLabel(QStringLiteral("0%"), expRow);
        m_explodeValLbl->setFixedWidth(34);
        expLay->addWidget(m_explodeSlider, 1);
        expLay->addWidget(m_explodeValLbl);

        m_sectionViewSection->addRow(QStringLiteral("实时剖面:"), m_sectionCheck);
        m_sectionViewSection->addRow(QStringLiteral("剖切方向:"), m_sectionAxisCombo);
        m_sectionViewSection->addRow(QStringLiteral("剖面位置:"), m_sectionOffsetSlider);
        m_sectionViewSection->addRow(QStringLiteral("装配分解:"), expRow);
        mainLay->addWidget(m_sectionViewSection);

        // 6. 草图状态与质量属性
        m_sketchSection = new InspectorSection(QStringLiteral("草图约束"), content, QColor(), false);
        m_sketchStatusLbl = makeElasticLabel(QStringLiteral("未进入草图"), m_sketchSection);
        m_sketchSection->addRow(QStringLiteral("约束状态:"), m_sketchStatusLbl);
        mainLay->addWidget(m_sketchSection);

        m_massSection = new InspectorSection(QStringLiteral("质量属性"), content, QColor(), false);
        m_massVolumeLbl   = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massTotalLbl    = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massCentroidLbl = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massInertiaLbl  = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massSection->addRow(QStringLiteral("体积:"),     m_massVolumeLbl);
        m_massSection->addRow(QStringLiteral("质量:"),     m_massTotalLbl);
        m_massSection->addRow(QStringLiteral("质心坐标:"), m_massCentroidLbl);
        m_massSection->addRow(QStringLiteral("主惯量矩:"), m_massInertiaLbl);
        mainLay->addWidget(m_massSection);
        mainLay->addStretch(1);

        auto fitControls = [this, btnGenMesh, btnAutoMesh, btnClrMesh] {
            QFont body = m_expandHolesBtn->font();
            body.setPixelSize(UiMetrics::bodyFontSize());
            m_expandHolesBtn->setFixedWidth(QFontMetrics(body).horizontalAdvance(m_expandHolesBtn->text()) + 13);
            const int height = UiMetrics::controlHeight();
            const QList<QWidget*> fields{m_materialCombo, m_colorBtn, m_deleteNodeBtn,
                m_pickSummaryPillBtn, m_expandHolesBtn, m_axisDirEdit, m_originCoordEdit,
                m_primP1Spin, m_primP2Spin, m_primP3Spin, m_applyPrimParamBtn, m_meshMaxSizeSpin,
                m_meshMinSizeSpin, m_meshEdgeStyleCombo, m_sectionAxisCombo, btnGenMesh, btnAutoMesh, btnClrMesh};
            for (auto* field : fields)
                field->setFixedHeight(height);
            m_manageMaterialBtn->setFixedSize(height, height);
        };
        fitControls();
        if (m_hostWindow)
            connect(m_hostWindow, &MxMainWindow::viewportMetricsChanged, m_expandHolesBtn, fitControls);

        // 控件事件联动
        connect(m_materialCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (idx < 0 || !m_materialCombo) return;
            const uint32_t nid = m_session.selectedTreeNodeId();
            if (!m_session.document.node(nid))
                return;
            const uint32_t matId = m_materialCombo->itemData(idx).toUInt();
            const QString matText = m_materialCombo->itemText(idx).trimmed();
            const auto beforeSnap = m_session.document.captureSnapshot();
            int updated = 0;
            if (matId != 0 && m_session.document.findMaterialById(matId))
            {
                updated = m_session.document.assignMaterialToNodes(matId, {nid});
            }
            else if (auto* n = m_session.document.mutableNode(nid))
            {
                MxGeo::CadMaterialInfo matInfo = MxGeo::MxAssemblyDocument::lookupEngineeringMaterialByName(matText);
                matInfo.fromCadExplicit = true;
                const uint32_t regId = m_session.document.upsertProjectMaterial(matInfo);
                if (regId != 0)
                    updated = m_session.document.assignMaterialToNodes(regId, {nid});
                else
                {
                    n->material = matInfo;
                    n->densityKgPerMm3 = matInfo.densityKgPerMm3;
                    updated = 1;
                }
            }
            if (updated > 0)
            {
                const auto afterSnap = m_session.document.captureSnapshot();
                m_session.undoStack.push(
                    QStringLiteral("指派部件材料: %1").arg(matText),
                    [this, afterSnap] {
                        m_session.document.restoreSnapshot(afterSnap);
                        if (m_hostWindow && m_hostWindow->motionWorkbench())
                            m_hostWindow->motionWorkbench()->syncMaterialsFromAssemblyAndPropagate();
                        m_session.notifyTreeChanged();
                        refresh();
                    },
                    [this, beforeSnap] {
                        m_session.document.restoreSnapshot(beforeSnap);
                        if (m_hostWindow && m_hostWindow->motionWorkbench())
                            m_hostWindow->motionWorkbench()->syncMaterialsFromAssemblyAndPropagate();
                        m_session.notifyTreeChanged();
                        refresh();
                    });
                if (m_hostWindow && m_hostWindow->motionWorkbench())
                    m_hostWindow->motionWorkbench()->syncMaterialsFromAssemblyAndPropagate();
                m_session.notifyTreeChanged();
                refresh();
            }
        });

        connect(m_manageMaterialBtn, &QToolButton::clicked, this, [this] {
            if (!m_hostWindow)
                return;
            uint32_t focusMatId = 0;
            if (const auto* n = m_session.document.node(m_session.selectedTreeNodeId()))
                focusMatId = n->material.materialId;
            m_hostWindow->openMaterialManagerPanel(focusMatId);
        });

        connect(m_visibleCheck, &QCheckBox::toggled, this, [this](bool vis) {
            const uint32_t nid = m_session.selectedTreeNodeId();
            if (auto* n = m_session.document.mutableNode(nid))
            {
                if (n->visible != vis && m_browser)
                    m_browser->toggleNodeVisibilityWithUndo(nid);
            }
        });

        connect(m_transparencySlider, &QSlider::valueChanged, this, [this](int val) {
            m_transparencyValLbl->setText(QStringLiteral("%1%").arg(val));
            if (auto* n = m_session.document.mutableNode(m_session.selectedTreeNodeId()))
            {
                n->transparencyPercent = val;
                m_session.notifyTreeChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        connect(m_colorBtn, &QPushButton::clicked, this, [this] {
            const uint32_t nid = m_session.selectedTreeNodeId();
            MxGeo::AssemblyNode* n = m_session.document.mutableNode(nid);
            if (!n) return;
            const QColor chosen = QColorDialog::getColor(
                m_session.document.effectiveNodeColor(nid), m_hostWindow, QStringLiteral("选择部件外观颜色"));
            if (!chosen.isValid()) return;
            const auto prevOverride = n->colorOverride;
            m_session.undoStack.push(
                QStringLiteral("修改颜色: %1").arg(n->name),
                [this, nid, chosen] {
                    if (auto* target = m_session.document.mutableNode(nid)) target->colorOverride = chosen;
                    refresh();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, nid, prevOverride] {
                    if (auto* target = m_session.document.mutableNode(nid)) target->colorOverride = prevOverride;
                    refresh();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        });

        if (m_hostWindow)
        {
            connect(m_explodeSlider, &QSlider::valueChanged, m_hostWindow, &MxMainWindow::setExplosionPercent);
            connect(m_sectionCheck, &QCheckBox::toggled, m_hostWindow, &MxMainWindow::setSectionEnabled);
            connect(m_sectionOffsetSlider, &QSlider::valueChanged, m_hostWindow, [hw = m_hostWindow](int val) {
                hw->setSectionOffsetMm(static_cast<float>(val));
            });
        }
        connect(m_sectionAxisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            QVector3D nrm(0.0f, -1.0f, 0.0f);
            if (idx == 1) nrm = QVector3D(1.0f, 0.0f, 0.0f);
            else if (idx == 2) nrm = QVector3D(0.0f, 0.0f, 1.0f);
            if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().sectionNormal = nrm;
            if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().sectionNormal = nrm;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(m_pickSummaryPillBtn, &QPushButton::clicked, this, [this] {
            m_session.selectionState.selectedHits.clear();
            refresh();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(m_expandHolesBtn, &QPushButton::clicked, this, [this] {
            if (m_geoWb) m_geoWb->expandCoplanarHoleArraySelection();
        });
        connect(m_applyPrimParamBtn, &QPushButton::clicked, this, [this] {
            if (m_geoWb && m_primP1Spin && m_primP2Spin && m_primP3Spin)
                m_geoWb->updateSelectedPrimitiveParameters(m_primP1Spin->value(), m_primP2Spin->value(), m_primP3Spin->value());
        });
        connect(m_gizmoEnableCheck, &QCheckBox::toggled, this, [this](bool on) {
            if (m_geoWb) m_geoWb->setTransformGizmoEnabled(on);
        });
        connect(m_meshEdgeStyleCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (!m_meshWb || idx < 0 || idx > 2) return;
            const MxRender::FemEdgeDisplayMode modes[3] = {
                MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges,
                MxRender::FemEdgeDisplayMode::FeatureEdgesOnly,
                MxRender::FemEdgeDisplayMode::NoMeshEdges
            };
            m_meshWb->setMeshEdgeDisplayMode(modes[idx]);
        });
        connect(m_meshShrinkCheck, &QCheckBox::toggled, this, [this](bool on) {
            if (m_meshWb) m_meshWb->setMeshShrinkEnabled(on);
        });
        connect(m_meshQualityCheck, &QCheckBox::toggled, this, [this](bool on) {
            if (m_meshWb) m_meshWb->setMeshQualityColorMode(on);
        });

        // 统一收敛所有下拉框、复选框与普通按钮的水平最小尺寸提示，防止撑爆 248px 紧凑侧栏导致右侧折叠箭头与边框被裁切
        for (auto* cmb : content->findChildren<QComboBox*>())
        {
            cmb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            cmb->setMinimumContentsLength(3);
            cmb->setMinimumWidth(40);
            cmb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        for (auto* chk : content->findChildren<QCheckBox*>())
        {
            chk->setMinimumWidth(40);
            chk->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        if (m_applyPrimParamBtn)
        {
            m_applyPrimParamBtn->setMinimumWidth(40);
            m_applyPrimParamBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }

        scroll->setWidget(content);
        return scroll;
    }

    void MxDefaultInspectorPanel::syncExplosionSlider(int percent)
    {
        if (m_explodeSlider && m_explodeSlider->value() != percent)
        {
            QSignalBlocker b(m_explodeSlider);
            m_explodeSlider->setValue(percent);
        }
        if (m_explodeValLbl)
            m_explodeValLbl->setText(QStringLiteral("%1%").arg(percent));
    }

    void MxDefaultInspectorPanel::syncSectionCheckbox(bool enabled)
    {
        if (m_sectionCheck && m_sectionCheck->isChecked() != enabled)
        {
            QSignalBlocker b(m_sectionCheck);
            m_sectionCheck->setChecked(enabled);
        }
    }

    void MxDefaultInspectorPanel::refresh()
    {
        if (!m_appearanceSection)
            return;

        const uint32_t nid = m_session.selectedTreeNodeId() ? m_session.selectedTreeNodeId() : m_session.document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_session.document.node(nid);

        if (n)
        {
            if (m_materialCombo)
            {
                QSignalBlocker bm(m_materialCombo);
                m_materialCombo->clear();
                for (const auto& mat : m_session.document.materials())
                    m_materialCombo->addItem(mat.name, mat.materialId);

                const QString targetMat = n->material.name.trimmed().isEmpty()
                    ? QStringLiteral("结构钢")
                    : n->material.name.trimmed();
                int foundIdx = (n->material.materialId != 0)
                    ? m_materialCombo->findData(n->material.materialId)
                    : -1;
                if (foundIdx < 0)
                    foundIdx = m_materialCombo->findText(targetMat, Qt::MatchFixedString);
                if (foundIdx < 0)
                {
                    m_materialCombo->addItem(targetMat, n->material.materialId);
                    foundIdx = m_materialCombo->count() - 1;
                }
                m_materialCombo->setCurrentIndex(foundIdx);
                m_materialCombo->setToolTip(QStringLiteral("材料 %1 · 密度 %2 kg/mm³ · 弹性模量 %3 MPa · 泊松比 %4")
                    .arg(targetMat)
                    .arg(n->densityKgPerMm3, 0, 'e', 2)
                    .arg(n->material.youngModulusMPa, 0, 'f', 0)
                    .arg(n->material.poissonRatio, 0, 'f', 2));
            }
            {
                QSignalBlocker b1(m_visibleCheck);
                m_visibleCheck->setChecked(n->visible);
            }
            {
                QSignalBlocker b2(m_transparencySlider);
                m_transparencySlider->setValue(n->transparencyPercent);
                m_transparencyValLbl->setText(QStringLiteral("%1%").arg(n->transparencyPercent));
            }
            m_colorBtn->setIcon(makeColorSwatchIcon(m_session.document.effectiveNodeColor(nid), 14));
            if (m_deleteNodeBtn)
            {
                const bool canDelCur = (nid != 0 && nid != m_session.document.rootNodeId())
                                    || !m_session.selectionState.selectedHits.empty();
                m_deleteNodeBtn->setEnabled(canDelCur);
            }

            const MxGeo::MassProperties mp = m_session.document.computeSubtreeRigidMassProperties(nid, m_session.currentExplosionFactor());
            m_massVolumeLbl->setText(QStringLiteral("%1 mm³").arg(mp.volumeMm3, 0, 'f', 1));
            m_massTotalLbl->setText(QStringLiteral("%1 kg").arg(mp.massKg, 0, 'f', 4));
            m_massCentroidLbl->setText(QStringLiteral("%1, %2, %3 mm")
                .arg(mp.centroidMm.x(), 0, 'f', 2).arg(mp.centroidMm.y(), 0, 'f', 2).arg(mp.centroidMm.z(), 0, 'f', 2));
            m_massInertiaLbl->setText(QStringLiteral("%1, %2, %3 kg·mm²")
                .arg(mp.inertiaAtCentroid[0], 0, 'f', 0).arg(mp.inertiaAtCentroid[4], 0, 'f', 0).arg(mp.inertiaAtCentroid[8], 0, 'f', 0));

            const MxGeo::PartPrototype* proto = (!n->isSubAssembly) ? m_session.document.prototype(n->protoId) : nullptr;
            const bool isPrim = (proto && proto->primitiveSpec.kind != MxGeo::PrimitiveKind::None);
            bool showP1 = false, showP2 = false, showP3 = false;
            if (isPrim)
            {
                switch (proto->primitiveSpec.kind)
                {
                case MxGeo::PrimitiveKind::Box:
                    m_primP1Label->setText(QStringLiteral("长度:"));
                    m_primP2Label->setText(QStringLiteral("宽度:"));
                    m_primP3Label->setText(QStringLiteral("高度:"));
                    showP1 = showP2 = showP3 = true;
                    break;
                case MxGeo::PrimitiveKind::Cylinder:
                    m_primP1Label->setText(QStringLiteral("半径:"));
                    m_primP2Label->setText(QStringLiteral("高度:"));
                    showP1 = showP2 = true;
                    break;
                case MxGeo::PrimitiveKind::Sphere:
                    m_primP1Label->setText(QStringLiteral("球半径:"));
                    showP1 = true;
                    break;
                case MxGeo::PrimitiveKind::Cone:
                    m_primP1Label->setText(QStringLiteral("下底半径:"));
                    m_primP2Label->setText(QStringLiteral("上底半径:"));
                    m_primP3Label->setText(QStringLiteral("高度:"));
                    showP1 = showP2 = showP3 = true;
                    break;
                case MxGeo::PrimitiveKind::Torus:
                    m_primP1Label->setText(QStringLiteral("主半径:"));
                    m_primP2Label->setText(QStringLiteral("截面半径:"));
                    showP1 = showP2 = true;
                    break;
                default:
                    break;
                }
                QSignalBlocker bp1(m_primP1Spin), bp2(m_primP2Spin), bp3(m_primP3Spin);
                m_primP1Spin->setValue(proto->primitiveSpec.p1);
                m_primP2Spin->setValue(std::max(proto->primitiveSpec.p2, 0.2));
                m_primP3Spin->setValue(std::max(proto->primitiveSpec.p3, 0.2));
            }
            m_modelingSection->setRowVisible(m_primP1Spin, showP1);
            m_modelingSection->setRowVisible(m_primP2Spin, showP2);
            m_modelingSection->setRowVisible(m_primP3Spin, showP3);
            m_modelingSection->setRowVisible(m_applyPrimParamBtn, isPrim);
            m_modelingSection->setRowVisible(m_measureStatusLbl, m_session.selectionState.activeMeasurement.valid);
            if (m_session.selectionState.activeMeasurement.valid)
                m_measureStatusLbl->setText(QStringLiteral("%1 mm").arg(m_session.selectionState.activeMeasurement.distanceMm, 0, 'f', 3));
        }

        if (m_gizmoEnableCheck)
        {
            QSignalBlocker bg(m_gizmoEnableCheck);
            m_gizmoEnableCheck->setChecked(m_session.transformGizmo.isEnabled());
        }
        if (m_sketchStatusLbl)
        {
            if (auto* sk = m_session.activeSketch())
                m_sketchStatusLbl->setText(MxSketchWorkbench::formatCustomerSketchStatus(*sk));
            else
                m_sketchStatusLbl->setText(QStringLiteral("未进入草图"));
        }
        if (m_session.primaryViewport)
        {
            const auto& rs = m_session.primaryViewport->renderSettings();
            if (m_meshEdgeStyleCombo)
            {
                QSignalBlocker bme(m_meshEdgeStyleCombo);
                m_meshEdgeStyleCombo->setCurrentIndex(static_cast<int>(rs.femEdgeMode));
            }
            if (m_meshShrinkCheck)
            {
                QSignalBlocker bms(m_meshShrinkCheck);
                m_meshShrinkCheck->setChecked(rs.meshShrinkEnabled);
            }
            if (m_meshQualityCheck)
            {
                QSignalBlocker bmq(m_meshQualityCheck);
                m_meshQualityCheck->setChecked(rs.meshQualityColorMode);
            }
        }
        if (m_meshReportLbl)
        {
            const bool anyMesh = m_session.hasAnyMesh();
            if (anyMesh && m_meshSection && !m_meshSection->isExpanded())
                m_meshSection->setExpanded(true);

            const MxMesh::PartMeshData* nodeMesh = (n && !n->isSubAssembly)
                ? m_session.resolveNodeMesh(n->nodeId)
                : nullptr;
            if (nodeMesh)
            {
                const auto& rep = nodeMesh->report;
                m_meshReportLbl->setText(rep.tetCount > 0
                    ? QStringLiteral("%1 节点 / %2 四面体").arg(rep.nodeCount).arg(rep.tetCount)
                    : QStringLiteral("%1 节点 / %2 壳单元").arg(rep.nodeCount).arg(rep.triCount + rep.quadCount));
            }
            else if (anyMesh)
            {
                uint32_t totalNodes = 0, totalElems = 0;
                for (const auto& nd : m_session.document.nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0)
                        continue;
                    if (const auto* pm = m_session.resolveNodeMesh(nd.nodeId))
                    {
                        totalNodes += pm->report.nodeCount;
                        totalElems += pm->report.tetCount + pm->report.triCount + pm->report.quadCount;
                    }
                }
                m_meshReportLbl->setText(QStringLiteral("%1 节点 / %2 单元").arg(totalNodes).arg(totalElems));
            }
            else
            {
                m_meshReportLbl->setText(QStringLiteral("未划分网格"));
            }
        }

        MxGeo::SmartPickHit activeHit = m_session.selectionState.hoveredHit;
        if (!activeHit.isValid() && !m_session.selectionState.selectedHits.empty())
            activeHit = m_session.selectionState.selectedHits.back();

        const auto showVector = [](QLineEdit* field,const QVector3D& value,int digits,const QString& label) {
            const auto number = [digits](float x) {
                QString text = QString::number(x,'f',digits);
                while (text.contains('.') && text.endsWith('0')) text.chop(1);
                if (text.endsWith('.')) text.chop(1);
                return text=="-0" ? QString("0") : text;
            };
            const QString text = number(value.x())+", "+number(value.y())+", "+number(value.z());
            field->setText(text);
            field->setCursorPosition(0);
            field->setToolTip(label+"  "+text);
        };
        m_axisDirEdit->setText(QStringLiteral("—"));
        m_axisDirEdit->setToolTip(QStringLiteral("拾取具有确定轴线、法向或直线方向的几何元素"));
        if (!activeHit.isValid())
        {
            m_pickSummaryPillBtn->setText(QStringLiteral("请选择"));
            m_pickSummaryPillBtn->setToolTip(QStringLiteral("在视口中选择点、边或面"));
            if (n && !n->isSubAssembly)
            {
                const QMatrix4x4 wMtx = m_session.document.effectiveWorldMatrix(n->nodeId,0.0f);
                showVector(m_originCoordEdit,wMtx.column(3).toVector3D(),2,"部件原点 / mm");
            }
            else
            {
                m_originCoordEdit->setText(QStringLiteral("—"));
                m_originCoordEdit->setToolTip(QStringLiteral("选择部件或拾取几何元素"));
            }
        }
        else
        {
            const MxGeo::AssemblyNode* hn = m_session.document.node(activeHit.instanceNodeId);
            const QString shortHit = QStringLiteral("%1 · %2")
                .arg(hn ? hn->name : QStringLiteral("部件"), topoKindDisplay(activeHit.topoKind));
            const auto count = m_session.selectionState.selectedHits.size();
            m_pickSummaryPillBtn->setText(count > 1
                ? QStringLiteral("%1 项").arg(count) : topoKindDisplay(activeHit.topoKind));
            m_pickSummaryPillBtn->setToolTip((count > 1
                ? QStringLiteral("%1 · 共 %2 项").arg(shortHit).arg(count) : shortHit)
                + QStringLiteral("\n单击清除选择"));

            const QVector3D pt = activeHit.hasAnalyticInference ? activeHit.snappedWorldCenter : activeHit.worldHitPoint;
            showVector(m_originCoordEdit,pt,2,activeHit.hasAnalyticInference ? "几何参考点 / mm" : "拾取点 / mm");
            using Kind = MxGeo::AnalyticFeatureMeta::FeatureKind;
            const auto& feature=activeHit.worldFeature;
            if (activeHit.hasAnalyticInference && feature.kind!=Kind::Sphere && feature.kind!=Kind::Other &&
                feature.axis.lengthSquared()>1.e-12f) {
                const auto label = feature.kind==Kind::Plane ? "法向" : feature.kind==Kind::LineEdge ? "直线方向" : "轴向";
                showVector(m_axisDirEdit,feature.axis.normalized(),3,label);
            }
        }
    }
} // namespace MxUi
