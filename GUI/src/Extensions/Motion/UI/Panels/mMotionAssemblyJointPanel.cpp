#pragma execution_character_set("utf-8")

#include "mMotionAssemblyJointPanel.h"

#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "mFramelessMessageBox.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionPanelColors.h"
#include "mMotionRefMap.h"
#include "mPanelHostProvider.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/HighlightController.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace MechMainWindow
{
    namespace
    {
        constexpr int kPreviewJointSymbolId = -9901;
    }

    mMotionAssemblyJointPanel::mMotionAssemblyJointPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(4, 4, 4, 4);
        m_mainLayout->setSpacing(6);

        auto makeCalc = [this](const QString& initExpr, const QString& unitText) {
            auto* edit = new MxFunctions::mCalcLineEdit(
                initExpr, MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
            edit->setMinimumWidth(52);
            if (!unitText.isEmpty())
                edit->setUnit(unitText);
            return edit;
        };

        // ==================== 1. 装配配合识别设置 ====================
        auto* foldSearch = new FoldSection("装配配合识别设置", this);

        m_cmbScope = new QComboBox(foldSearch);
        m_cmbScope->addItem(QStringLiteral("全部运动体"), 0);
        m_cmbScope->addItem(QStringLiteral("所选体内部配对"), 1);
        m_cmbScope->addItem(QStringLiteral("所选体与其余体"), 2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbScope, 4);
        foldSearch->addRow(new PanelLabel("识别范围:"), m_cmbScope);

        m_listScopeBodies = new QListWidget(foldSearch);
        m_listScopeBodies->setMinimumWidth(80);
        m_listScopeBodies->setMaximumHeight(92);
        m_listScopeBodies->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listScopeBodies->setVisible(false);
        foldSearch->addRow(m_listScopeBodies);

        m_spbRadialTol = makeCalc(QStringLiteral("1.5"), QStringLiteral("mm"));
        m_spbRadialTol->setToolTip(QStringLiteral("圆柱轴孔或同心球窝允许的最大半径配合公差"));
        foldSearch->addRow(new PanelLabel("孔轴公差:"), m_spbRadialTol);

        m_spbCoaxialTol = makeCalc(QStringLiteral("0.5"), QStringLiteral("mm"));
        m_spbCoaxialTol->setToolTip(QStringLiteral("两回转轴线同轴偏心距或球心重合最大容差"));
        foldSearch->addRow(new PanelLabel("同轴容差:"), m_spbCoaxialTol);

        m_spbAngleTol = makeCalc(QStringLiteral("2.0"), QStringLiteral("deg"));
        m_spbAngleTol->setToolTip(QStringLiteral("回转轴平行度与止推端面正交度最大角度容差"));
        foldSearch->addRow(new PanelLabel("角度容差:"), m_spbAngleTol);

        m_spbFaceGapTol = makeCalc(QStringLiteral("0.8"), QStringLiteral("mm"));
        m_spbFaceGapTol->setToolTip(QStringLiteral("止推定位端面或平面导槽的最大法向贴合间隙"));
        foldSearch->addRow(new PanelLabel("端面间隙:"), m_spbFaceGapTol);

        m_cmbCoaxialMode = new QComboBox(foldSearch);
        m_cmbCoaxialMode->addItem(QStringLiteral("端面与长径判别"), static_cast<int>(MxMotionExt::CoaxialDefaultMode::AutoShoulderOrLength));
        m_cmbCoaxialMode->addItem(QStringLiteral("优先旋转副"), static_cast<int>(MxMotionExt::CoaxialDefaultMode::PreferRevolute));
        m_cmbCoaxialMode->addItem(QStringLiteral("优先柱面副"), static_cast<int>(MxMotionExt::CoaxialDefaultMode::PreferCylindrical));
        m_cmbCoaxialMode->setToolTip(QStringLiteral(
            "端面与长径判别：带止推端面/锥面/对孔耳片识别为旋转副，长行程滑套/活塞缸筒识别为柱面副，常规等长销孔识别为旋转副"));
        MxMotionExt::makeComboCompactShrinkable(m_cmbCoaxialMode, 4);
        foldSearch->addRow(new PanelLabel("同轴映射:"), m_cmbCoaxialMode);

        m_chkFloatBearing = new QCheckBox(QStringLiteral("同轴多支点一固一游防过约束"), foldSearch);
        m_chkFloatBearing->setChecked(true);
        m_chkFloatBearing->setToolTip(QStringLiteral(
            "同一转轴存在多处闭环同轴轴承支座时，主端设为旋转副定位、副端自动降阶为柱面副游动，消除轴向过约束"));
        foldSearch->addRow(m_chkFloatBearing);

        m_chkAutoBodies = new QCheckBox(QStringLiteral("缺刚体时按零件自动建体"), foldSearch);
        m_chkAutoBodies->setChecked(true);
        m_chkAutoBodies->setToolTip(QStringLiteral("若刚导入 CAD 尚未建体，自动按零件继承材料属性生成刚体并固定基座"));
        foldSearch->addRow(m_chkAutoBodies);

        m_chkSinglePlanar = new QCheckBox(QStringLiteral("单平面贴合生成平面副"), foldSearch);
        m_chkSinglePlanar->setChecked(false);
        m_chkSinglePlanar->setToolTip(QStringLiteral("可分离搁置接触面建议保持关闭并改用接触力；仅永不脱离的平面导向滑板勾选此项"));
        foldSearch->addRow(m_chkSinglePlanar);

        m_btnDiscover = new QPushButton(QStringLiteral("识别装配运动副"), foldSearch);
        MxMotionExt::styleMotionPrimaryButton(m_btnDiscover);
        m_btnDiscover->setToolTip(QStringLiteral("扫描三维装配中的配合关系，列出可创建的运动副。"));
        m_btnDiscover->setMinimumWidth(72);
        foldSearch->addRow(m_btnDiscover);

        m_mainLayout->addWidget(foldSearch);
        m_foldWidgets.append(foldSearch);

        // ==================== 2. 候选装配运动副列表 ====================
        auto* foldPairs = new FoldSection("候选装配运动副", this);
        foldPairs->setObjectName("mxAssemblyJointCandidates");

        m_lblSummary = new QLabel(QStringLiteral("尚未识别"), foldPairs);
        m_lblSummary->setWordWrap(true);
        m_lblSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldPairs->addRow(m_lblSummary);

        m_tableCandidates = new QTableWidget(0, 3, foldPairs);
        m_tableCandidates->setToolTip(QStringLiteral("选中候选行可在视口中高亮配合面与轴线。"));
        m_tableCandidates->setHorizontalHeaderLabels({
            QStringLiteral("动作体"),
            QStringLiteral("基本体"),
            QStringLiteral("推荐副")
        });
        m_tableCandidates->setStyleSheet(QStringLiteral(
            "QTableWidget { font-size: 11px; }"
            "QTableWidget::item { padding: 0px 3px; }"
            "QHeaderView::section { font-size: 11px; padding: 2px 3px; }"));
        m_tableCandidates->verticalHeader()->setVisible(false);
        m_tableCandidates->verticalHeader()->setDefaultSectionSize(24);
        m_tableCandidates->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tableCandidates->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tableCandidates->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tableCandidates->setAlternatingRowColors(true);
        m_tableCandidates->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tableCandidates->setMinimumWidth(80);
        m_tableCandidates->setMinimumHeight(132);
        m_tableCandidates->setMaximumHeight(196);
        if (auto* hh = m_tableCandidates->horizontalHeader())
        {
            hh->setMinimumSectionSize(36);
            hh->setSectionResizeMode(0, QHeaderView::Stretch);
            hh->setSectionResizeMode(1, QHeaderView::Stretch);
            hh->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        }
        foldPairs->addRow(m_tableCandidates);

        m_lblRowFeature = new QLabel(foldPairs);
        m_lblRowFeature->setWordWrap(true);
        m_lblRowFeature->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldPairs->addRow(m_lblRowFeature);
        foldPairs->setRowVisible(m_lblRowFeature, false);

        auto* editRow = new QWidget(foldPairs);
        auto* editLay = new QHBoxLayout(editRow);
        editLay->setContentsMargins(0, 0, 0, 0);
        editLay->setSpacing(4);
        m_cmbRowJointType = new QComboBox(editRow);
        m_cmbRowJointType->addItem(QStringLiteral("旋转副"), static_cast<int>(JointType::Revolute));
        m_cmbRowJointType->addItem(QStringLiteral("柱面副"), static_cast<int>(JointType::Cylindrical));
        m_cmbRowJointType->addItem(QStringLiteral("移动副"), static_cast<int>(JointType::Translational));
        m_cmbRowJointType->addItem(QStringLiteral("球面副"), static_cast<int>(JointType::Spherical));
        m_cmbRowJointType->addItem(QStringLiteral("固定副"), static_cast<int>(JointType::Fixed));
        m_cmbRowJointType->addItem(QStringLiteral("平面副"), static_cast<int>(JointType::Planar));
        m_cmbRowJointType->addItem(QStringLiteral("点线副"), static_cast<int>(JointType::PointLine));
        MxMotionExt::makeComboCompactShrinkable(m_cmbRowJointType, 4);
        m_cmbRowJointType->setEnabled(false);

        m_btnFlipAxis = new QPushButton(QStringLiteral("反向轴"), editRow);
        MxMotionExt::styleMotionSecondaryButton(m_btnFlipAxis);
        m_btnFlipAxis->setProperty("mxBtnNoMinCap", true);
        m_btnFlipAxis->setMinimumWidth(44);
        m_btnFlipAxis->setEnabled(false);
        m_btnFlipAxis->setToolTip(QStringLiteral("翻转当前选中候选运动副的主轴正方向"));
        editLay->addWidget(m_cmbRowJointType, 1);
        editLay->addWidget(m_btnFlipAxis);
        m_cmbRowJointType->setToolTip(QStringLiteral("修改当前选中候选行的运动副类型"));
        foldPairs->addRow(editRow);

        auto* selBtnRow = new QWidget(foldPairs);
        auto* selLay = new QHBoxLayout(selBtnRow);
        selLay->setContentsMargins(0, 0, 0, 0);
        selLay->setSpacing(4);
        m_btnSelectAll = new QPushButton(QStringLiteral("全选"), selBtnRow);
        m_btnInvertSelect = new QPushButton(QStringLiteral("反选"), selBtnRow);
        m_btnClearSelect = new QPushButton(QStringLiteral("全不选"), selBtnRow);
        for (QPushButton* b : {m_btnSelectAll, m_btnInvertSelect, m_btnClearSelect})
        {
            MxMotionExt::styleMotionSecondaryButton(b);
            b->setMinimumWidth(40);
            selLay->addWidget(b, 1);
        }
        foldPairs->addRow(selBtnRow);

        m_mainLayout->addWidget(foldPairs);
        m_foldWidgets.append(foldPairs);

        // ==================== 3. 摩擦半径预填与附加项 ====================
        auto* foldFric = new FoldSection("关节摩擦参数", this);

        m_chkPrefillRadius = new QCheckBox(QStringLiteral("自动写入销轴等效摩擦圆半径"), foldFric);
        m_chkPrefillRadius->setChecked(true);
        m_chkPrefillRadius->setToolTip(QStringLiteral("将几何识别出的真实孔轴半径预填至运动副摩擦属性，后续开启摩擦时无需手动测量"));
        foldFric->addRow(m_chkPrefillRadius);

        m_chkEnableFriction = new QCheckBox(QStringLiteral("默认开启运动副库仑摩擦"), foldFric);
        m_chkEnableFriction->setChecked(false);
        foldFric->addRow(m_chkEnableFriction);

        m_spbStaticMu = makeCalc(QStringLiteral("0.15"), QString());
        m_spbStaticMu->setEnabled(false);
        foldFric->addRow(new PanelLabel("静摩擦系数:"), m_spbStaticMu);

        m_spbDynamicMu = makeCalc(QStringLiteral("0.10"), QString());
        m_spbDynamicMu->setEnabled(false);
        foldFric->addRow(new PanelLabel("动摩擦系数:"), m_spbDynamicMu);

        m_mainLayout->addWidget(foldFric);
        m_foldWidgets.append(foldFric);

        // ==================== 4. 底部操作按钮行 ====================
        auto* actionRow = new QWidget(this);
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(0, 2, 0, 0);
        actionLay->setSpacing(4);
        m_btnCreate = new QPushButton(QStringLiteral("生成运动副"), actionRow);
        m_btnUndo = new QPushButton(QStringLiteral("撤销"), actionRow);
        m_btnClose = new QPushButton(QStringLiteral("关闭"), actionRow);
        m_btnUndo->setToolTip(QStringLiteral("一键撤销上一批次自动建立的运动副"));
        MxMotionExt::styleMotionPrimaryButton(m_btnCreate);
        MxMotionExt::styleMotionSecondaryButton(m_btnUndo);
        MxMotionExt::styleMotionSecondaryButton(m_btnClose);
        m_btnCreate->setMinimumWidth(68);
        m_btnUndo->setProperty("mxBtnNoMinCap", true);
        m_btnUndo->setMinimumWidth(42);
        m_btnUndo->setEnabled(false);
        m_btnClose->setProperty("mxBtnNoMinCap", true);
        m_btnClose->setMinimumWidth(42);
        actionLay->addWidget(m_btnCreate, 3);
        actionLay->addWidget(m_btnUndo, 1);
        actionLay->addWidget(m_btnClose, 1);
        m_mainLayout->addWidget(actionRow);

        m_mainLayout->addStretch();

        // ==================== 信号连接 ====================
        connect(m_cmbScope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, foldSearch](int idx) {
            const bool needBodyList = (idx != 0);
            if (m_listScopeBodies)
                m_listScopeBodies->setVisible(needBodyList);
            if (needBodyList)
                refreshScopeBodyList();
            QTimer::singleShot(0, foldSearch, [foldSearch]() { foldSearch->refreshLayout(); });
        });

        connect(m_btnDiscover, &QPushButton::clicked, this, [this]() {
            runAutoDiscover();
        });

        connect(m_tableCandidates, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (m_updatingUi || !item || item->column() != 0)
                return;
            const int row = item->row();
            if (row >= 0 && static_cast<std::size_t>(row) < m_candidates.size())
            {
                if (m_candidates[static_cast<std::size_t>(row)].alreadyExists)
                {
                    const QSignalBlocker b(m_tableCandidates);
                    item->setCheckState(Qt::Unchecked);
                    m_candidates[static_cast<std::size_t>(row)].checked = false;
                }
                else
                {
                    m_candidates[static_cast<std::size_t>(row)].checked = (item->checkState() == Qt::Checked);
                }
                updateSummaryLabel();
            }
        });

        connect(m_tableCandidates, &QTableWidget::currentCellChanged, this, [this](int curRow, int, int, int) {
            syncSelectedRowEditor(curRow);
            highlightCandidateRow(curRow);
        });

        connect(m_cmbRowJointType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (m_updatingUi || !m_tableCandidates || !m_cmbRowJointType)
                return;
            const int row = m_tableCandidates->currentRow();
            setRowJointType(row, static_cast<JointType>(m_cmbRowJointType->currentData().toInt()));
        });

        connect(m_btnFlipAxis, &QPushButton::clicked, this, [this]() {
            if (!m_tableCandidates)
                return;
            flipRowAxis(m_tableCandidates->currentRow());
        });

        connect(m_btnSelectAll, &QPushButton::clicked, this, [this]() {
            m_updatingUi = true;
            for (std::size_t i = 0; i < m_candidates.size(); ++i)
            {
                if (!m_candidates[i].alreadyExists)
                {
                    m_candidates[i].checked = true;
                    if (auto* it = m_tableCandidates->item(static_cast<int>(i), 0))
                        it->setCheckState(Qt::Checked);
                }
            }
            m_updatingUi = false;
            updateSummaryLabel();
        });

        connect(m_btnInvertSelect, &QPushButton::clicked, this, [this]() {
            m_updatingUi = true;
            for (std::size_t i = 0; i < m_candidates.size(); ++i)
            {
                if (m_candidates[i].alreadyExists)
                    continue;
                m_candidates[i].checked = !m_candidates[i].checked;
                if (auto* it = m_tableCandidates->item(static_cast<int>(i), 0))
                    it->setCheckState(m_candidates[i].checked ? Qt::Checked : Qt::Unchecked);
            }
            m_updatingUi = false;
            updateSummaryLabel();
        });

        connect(m_btnClearSelect, &QPushButton::clicked, this, [this]() {
            m_updatingUi = true;
            for (std::size_t i = 0; i < m_candidates.size(); ++i)
            {
                m_candidates[i].checked = false;
                if (auto* it = m_tableCandidates->item(static_cast<int>(i), 0))
                    it->setCheckState(Qt::Unchecked);
            }
            m_updatingUi = false;
            updateSummaryLabel();
        });

        connect(m_chkEnableFriction, &QCheckBox::toggled, this, [this](bool on) {
            if (m_spbStaticMu) m_spbStaticMu->setEnabled(on);
            if (m_spbDynamicMu) m_spbDynamicMu->setEnabled(on);
        });

        connect(m_btnCreate, &QPushButton::clicked, this, [this]() {
            std::vector<int> createdIds;
            const int n = applyCheckedJoints(&createdIds);
            if (n > 0)
            {
                mFramelessMessageBox::information(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("智能建立运动副"),
                    QStringLiteral("已根据三维装配配合关系建立 %1 个运动副。").arg(n));
                runAutoDiscover();
            }
            else
            {
                mFramelessMessageBox::information(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("智能建立运动副"),
                    QStringLiteral("当前没有待新建的勾选候选运动副。"));
            }
        });

        connect(m_btnUndo, &QPushButton::clicked, this, [this]() {
            const int removed = undoLastCreatedBatch();
            if (removed > 0)
                runAutoDiscover();
        });

        connect(m_btnClose, &QPushButton::clicked, this, [this]() {
            closeAssemblyJointPanel();
            if (auto* host = MechCommon::panelHostRef())
                host->unEditInfoWindow();
        });
    }

    mMotionAssemblyJointPanel::~mMotionAssemblyJointPanel()
    {
        clearCandidateHighlights();
    }

    void mMotionAssemblyJointPanel::openAssemblyJointPanel()
    {
        setEditing(true);
        refreshScopeBodyList();
        runAutoDiscover();
    }

    void mMotionAssemblyJointPanel::closeAssemblyJointPanel()
    {
        if (!isEditing())
        {
            clearCandidateHighlights();
            return;
        }
        setEditing(false);
        clearCandidateHighlights();
    }

    int mMotionAssemblyJointPanel::checkedCandidateCount() const
    {
        int cnt = 0;
        for (const auto& c : m_candidates)
        {
            if (c.checked && !c.alreadyExists)
                ++cnt;
        }
        return cnt;
    }

    void mMotionAssemblyJointPanel::refreshScopeBodyList()
    {
        if (!m_listScopeBodies)
            return;
        const QSignalBlocker b(m_listScopeBodies);
        m_listScopeBodies->clear();
        if (!getCVM || !getCVM->getModelData())
            return;

        auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                            ->getManager<mMotionBodyManager>(Physical_MotionBody);
        for (int bid : bodyMgr.getAllIDs())
        {
            auto* body = bodyMgr.getData(bid);
            if (!body)
                continue;
            auto* item = new QListWidgetItem(body->getName(), m_listScopeBodies);
            item->setData(Qt::UserRole, bid);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
        }
    }

    MxMotionExt::AssemblyJointSearchOptions mMotionAssemblyJointPanel::collectSearchOptionsFromUi() const
    {
        MxMotionExt::AssemblyJointSearchOptions opts;
        opts.radialClearanceTolMm = std::max(0.02, MxMotionExt::evalMotionCalcOrDefault(m_spbRadialTol, 1.5));
        opts.coaxialOffsetTolMm = std::max(0.02, MxMotionExt::evalMotionCalcOrDefault(m_spbCoaxialTol, 0.5));
        opts.angleTolDeg = std::clamp(MxMotionExt::evalMotionCalcOrDefault(m_spbAngleTol, 2.0), 0.1, 15.0);
        opts.faceGapTolMm = std::max(0.02, MxMotionExt::evalMotionCalcOrDefault(m_spbFaceGapTol, 0.8));
        if (m_cmbCoaxialMode)
        {
            opts.coaxialMode = static_cast<MxMotionExt::CoaxialDefaultMode>(
                m_cmbCoaxialMode->currentData().toInt());
        }
        opts.floatSecondaryCoaxialBearing = m_chkFloatBearing && m_chkFloatBearing->isChecked();
        opts.autoCreateBodiesIfMissing = m_chkAutoBodies && m_chkAutoBodies->isChecked();
        opts.autoFixBaseWhenCreatingBodies = true;
        opts.detectSinglePlaneAsPlanar = m_chkSinglePlanar && m_chkSinglePlanar->isChecked();

        const int scopeMode = m_cmbScope ? m_cmbScope->currentData().toInt() : 0;
        if (scopeMode != 0 && m_listScopeBodies)
        {
            opts.selectedAgainstAll = (scopeMode == 2);
            for (int r = 0; r < m_listScopeBodies->count(); ++r)
            {
                if (auto* it = m_listScopeBodies->item(r))
                {
                    if (it->checkState() == Qt::Checked)
                        opts.selectedBodyIds.push_back(it->data(Qt::UserRole).toInt());
                }
            }
        }
        return opts;
    }

    MxMotionExt::AssemblyJointCreateParams mMotionAssemblyJointPanel::collectCreateParamsFromUi() const
    {
        MxMotionExt::AssemblyJointCreateParams p;
        p.prefillFrictionRadius = m_chkPrefillRadius && m_chkPrefillRadius->isChecked();
        p.enableJointFriction = m_chkEnableFriction && m_chkEnableFriction->isChecked();
        p.staticFriction = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbStaticMu, 0.15));
        p.dynamicFriction = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbDynamicMu, 0.10));
        return p;
    }

    int mMotionAssemblyJointPanel::runAutoDiscover()
    {
        clearCandidateHighlights();
        m_candidates.clear();
        if (!getCVM || !getCVM->getModelData())
        {
            rebuildCandidateTable();
            return 0;
        }

        const auto opts = collectSearchOptionsFromUi();
        QString summary;
        QString err;
        const bool ok = MxMotionExt::MotionAssemblyJointBuilder::discoverAssemblyJoints(
            getCVM->getModelData(), opts, m_candidates, &summary, &err);

        refreshScopeBodyList();
        rebuildCandidateTable();

        if (!ok && !err.isEmpty() && m_lblSummary)
        {
            m_lblSummary->setText(err);
            m_lblSummary->setToolTip(err);
        }
        else if (!summary.isEmpty() && m_lblSummary)
        {
            m_lblSummary->setText(summary);
            m_lblSummary->setToolTip(summary);
        }

        if (!m_candidates.empty() && m_tableCandidates && m_tableCandidates->rowCount() > 0)
            m_tableCandidates->setCurrentCell(0, 0);

        return static_cast<int>(m_candidates.size());
    }

    int mMotionAssemblyJointPanel::applyCheckedJoints(std::vector<int>* outCreatedIds)
    {
        if (!getCVM || !getCVM->getModelData())
            return 0;
        clearCandidateHighlights();

        std::vector<int> localCreated;
        const auto params = collectCreateParamsFromUi();
        const int created = MxMotionExt::MotionAssemblyJointBuilder::createAssemblyJoints(
            getCVM->getModelData(), m_candidates, params, &localCreated, nullptr);

        if (created > 0)
        {
            m_lastCreatedIds = localCreated;
            m_lastCreatedModelId = getCVM->getModelData()->getModelDataID();
            if (m_btnUndo)
                m_btnUndo->setEnabled(true);
            emit assemblyJointsCreated(created);
        }
        if (outCreatedIds)
            *outCreatedIds = std::move(localCreated);
        return created;
    }

    int mMotionAssemblyJointPanel::undoLastCreatedBatch()
    {
        if (!getCVM || !getCVM->getModelData() || m_lastCreatedIds.empty())
            return 0;
        if (getCVM->getModelData()->getModelDataID() != m_lastCreatedModelId)
        {
            m_lastCreatedIds.clear();
            if (m_btnUndo)
                m_btnUndo->setEnabled(false);
            return 0;
        }
        clearCandidateHighlights();
        const int removed = MxMotionExt::MotionAssemblyJointBuilder::undoCreatedJoints(
            getCVM->getModelData(), m_lastCreatedIds);
        m_lastCreatedIds.clear();
        if (m_btnUndo)
            m_btnUndo->setEnabled(false);
        return removed;
    }

    void mMotionAssemblyJointPanel::setRowJointType(int row, MxFunctions::JointType newType)
    {
        if (row < 0 || static_cast<std::size_t>(row) >= m_candidates.size())
            return;
        auto& cand = m_candidates[static_cast<std::size_t>(row)];
        cand.jointType = newType;
        if (m_tableCandidates)
        {
            if (auto* itType = m_tableCandidates->item(row, 2))
                itType->setText(MxMotionExt::MotionAssemblyJointBuilder::jointTypeDisplayName(newType));
        }
        syncSelectedRowEditor(row);
        highlightCandidateRow(row);
    }

    void mMotionAssemblyJointPanel::flipRowAxis(int row)
    {
        if (row < 0 || static_cast<std::size_t>(row) >= m_candidates.size())
            return;
        auto& cand = m_candidates[static_cast<std::size_t>(row)];
        cand.axis = -cand.axis;
        syncSelectedRowEditor(row);
        highlightCandidateRow(row);
    }

    void mMotionAssemblyJointPanel::rebuildCandidateTable()
    {
        if (!m_tableCandidates)
            return;
        m_updatingUi = true;
        m_tableCandidates->setRowCount(static_cast<int>(m_candidates.size()));

        for (std::size_t i = 0; i < m_candidates.size(); ++i)
        {
            const auto& c = m_candidates[i];
            const int r = static_cast<int>(i);

            auto* itAct = new QTableWidgetItem(c.actionBodyName);
            itAct->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            itAct->setCheckState(c.checked ? Qt::Checked : Qt::Unchecked);

            QString baseText = c.baseBodyName;
            if (c.alreadyExists)
                baseText += QStringLiteral(" (已建)");
            auto* itBas = new QTableWidgetItem(baseText);
            itBas->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

            const QString jName = MxMotionExt::MotionAssemblyJointBuilder::jointTypeDisplayName(c.jointType);
            auto* itType = new QTableWidgetItem(jName);
            itType->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

            const QString tip = QStringLiteral(
                "动作体: %1\n基本体: %2\n推荐运动副: %3\n配合特征: %4\n原点: (%5, %6, %7) mm\n主轴: (%8, %9, %10)\n说明: %11%12")
                .arg(c.actionBodyName,
                     c.baseBodyName,
                     jName,
                     c.matePattern)
                .arg(c.origin.x(), 0, 'f', 2)
                .arg(c.origin.y(), 0, 'f', 2)
                .arg(c.origin.z(), 0, 'f', 2)
                .arg(c.axis.x(), 0, 'f', 3)
                .arg(c.axis.y(), 0, 'f', 3)
                .arg(c.axis.z(), 0, 'f', 3)
                .arg(c.detailReason,
                     c.alreadyExists ? QStringLiteral("\n状态: 该体对已存在运动副") : QString());

            itAct->setToolTip(tip);
            itBas->setToolTip(tip);
            itType->setToolTip(tip);

            if (c.alreadyExists)
            {
                const QColor subCol(UiPalette::mutedHex());
                itAct->setForeground(subCol);
                itBas->setForeground(subCol);
                itType->setForeground(subCol);
            }

            m_tableCandidates->setItem(r, 0, itAct);
            m_tableCandidates->setItem(r, 1, itBas);
            m_tableCandidates->setItem(r, 2, itType);
        }

        m_updatingUi = false;
        updateSummaryLabel();
        syncSelectedRowEditor(m_tableCandidates->currentRow());
    }

    void mMotionAssemblyJointPanel::updateSummaryLabel()
    {
        if (!m_lblSummary)
            return;
        const int total = static_cast<int>(m_candidates.size());
        const int checked = checkedCandidateCount();
        const QString msg = (total == 0)
                                ? QStringLiteral("当前容差内未检出几何配合运动副")
                                : QStringLiteral("识别 %1 处配合，待新建 %2 个运动副").arg(total).arg(checked);
        m_lblSummary->setText(msg);
        m_lblSummary->setToolTip(msg);
        if (m_btnCreate)
            m_btnCreate->setEnabled(checked > 0);
    }

    void mMotionAssemblyJointPanel::syncSelectedRowEditor(int row)
    {
        const bool validRow = (row >= 0 && static_cast<std::size_t>(row) < m_candidates.size());
        if (m_cmbRowJointType)
            m_cmbRowJointType->setEnabled(validRow);
        if (m_btnFlipAxis)
            m_btnFlipAxis->setEnabled(validRow);

        if (!validRow)
        {
            if (auto* fold = findChild<FoldSection*>("mxAssemblyJointCandidates"))
                fold->setRowVisible(m_lblRowFeature, false);
            return;
        }

        const auto& c = m_candidates[static_cast<std::size_t>(row)];
        if (m_cmbRowJointType)
        {
            const QSignalBlocker b(m_cmbRowJointType);
            const int idx = m_cmbRowJointType->findData(static_cast<int>(c.jointType));
            if (idx >= 0)
                m_cmbRowJointType->setCurrentIndex(idx);
        }

        if (m_lblRowFeature)
        {
            const auto cleanZero = [](float v) { return std::abs(v) < 5e-4f ? 0.0f : v; };
            QString featText = c.matePattern;
            if (c.detectedRadiusMm > 0.0)
                featText += QStringLiteral(" | R=%1 mm").arg(c.detectedRadiusMm, 0, 'f', 2);
            featText += QStringLiteral(" | 轴(%1,%2,%3)")
                            .arg(cleanZero(c.axis.x()), 0, 'f', 2)
                            .arg(cleanZero(c.axis.y()), 0, 'f', 2)
                            .arg(cleanZero(c.axis.z()), 0, 'f', 2);
            m_lblRowFeature->setText(featText);
            m_lblRowFeature->setToolTip(c.detailReason);
            if (auto* fold = findChild<FoldSection*>("mxAssemblyJointCandidates"))
                fold->setRowVisible(m_lblRowFeature, true);
        }
    }

    void mMotionAssemblyJointPanel::highlightCandidateRow(int row)
    {
        clearCandidateHighlights();
        if (row < 0 || static_cast<std::size_t>(row) >= m_candidates.size())
            return;
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;

        const auto& c = m_candidates[static_cast<std::size_t>(row)];
        auto* rw = getCVM->getPreRenderWidget();

        if (auto* hc = rw->getHighlightController())
        {
            auto highlightSide = [&](int bodyId,
                                     const std::vector<int>& faceIds,
                                     const std::string& faceKey,
                                     const std::string& partKey,
                                     const QColor& col) {
                // 优先高亮参与配合的精确 B-Rep 几何面，同时以部件包围盒辅助定位
                if (!faceIds.empty())
                {
                    if (auto* faceRender = hc->getExtraPreGeoHighLightRender(faceKey, true))
                    {
                        faceRender->setHighLightColor(col.red(), col.green(), col.blue());
                        mGeoSelectData faceData;
                        faceData.UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoFace, faceIds);
                        faceRender->updateHighLightRender(&faceData);
                    }
                }
                if (auto* partRender = hc->getExtraPreGeoHighLightRender(partKey))
                {
                    partRender->setHighLightColor(col.red(), col.green(), col.blue());
                    mGeoSelectData partData;
                    const std::set<int> pids = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
                    partData.UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart,
                                            std::vector<int>(pids.begin(), pids.end()));
                    partRender->updateHighLightRender(&partData, HighStyle::PartAABB);
                }
            };

            highlightSide(c.actionBodyId, c.actionFaceIds,
                          "smartJointActionFaces", "smartJointActionPart", mMotionPanelColors::bodyA());
            highlightSide(c.baseBodyId, c.baseFaceIds,
                          "smartJointBaseFaces", "smartJointBasePart", mMotionPanelColors::bodyB());
        }

        if (auto csr = rw->getCommonShapeRender())
        {
            csr->appendPoint("smartJointOrigin", {c.origin}, mMotionPanelColors::vec(mMotionPanelColors::pointA()));
        }
        if (auto* sc = rw->GetSymbolController())
        {
            mMotionJointSymbolHelper::createOrUpdateJointSymbol(
                sc, kPreviewJointSymbolId, c.jointType, QString(), c.origin, c.axis, rw);
            mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(rw);
        }
        rw->updatePaint();
    }

    void mMotionAssemblyJointPanel::clearCandidateHighlights()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* rw = getCVM->getPreRenderWidget();
        if (auto* hc = rw->getHighlightController())
        {
            hc->deleteExtraPreGeoHighLightRender({"smartJointActionFaces", "smartJointBaseFaces"});
            for (const char* key : {"smartJointActionPart", "smartJointBasePart"})
            {
                if (auto* render = hc->getExtraPreGeoHighLightRender(std::string(key)))
                {
                    mGeoSelectData empty;
                    empty.UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart, std::vector<int>{});
                    render->updateHighLightRender(&empty, HighStyle::PartAABB);
                }
            }
        }
        if (auto csr = rw->getCommonShapeRender())
        {
            csr->deletePoint("smartJointOrigin");
        }
        if (auto* sc = rw->GetSymbolController())
        {
            mMotionJointSymbolHelper::clearJointSymbol(sc, kPreviewJointSymbolId);
            mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(rw);
        }
        rw->updatePaint();
    }
} // namespace MechMainWindow
