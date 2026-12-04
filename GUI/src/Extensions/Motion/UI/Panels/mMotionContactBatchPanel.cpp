#pragma execution_character_set("utf-8")

#include "mMotionContactBatchPanel.h"

#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionPanelColors.h"
#include "mMotionRefMap.h"
#include "mPanelHostProvider.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace MechMainWindow
{
    mMotionContactBatchPanel::mMotionContactBatchPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(4, 4, 4, 4);
        m_mainLayout->setSpacing(6);

        auto makeCalc = [this](const QString& initExpr, const QString& unitText) {
            auto* edit = new MxFunctions::mCalcLineEdit(initExpr, MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
            edit->setMinimumWidth(52);
            if (!unitText.isEmpty())
                edit->setUnit(unitText);
            return edit;
        };

        // ==================== 1. 近邻搜寻设置 ====================
        auto* foldSearch = new FoldSection("近邻搜寻设置", this);

        m_cmbScope = new QComboBox(foldSearch);
        m_cmbScope->addItem(QStringLiteral("全部运动体"), 0);
        m_cmbScope->addItem(QStringLiteral("所选体内部配对"), 1);
        m_cmbScope->addItem(QStringLiteral("所选体与其余体"), 2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbScope, 4);
        foldSearch->addRow(new PanelLabel("搜寻范围:"), m_cmbScope);

        m_listScopeBodies = new QListWidget(foldSearch);
        m_listScopeBodies->setMinimumWidth(80);
        m_listScopeBodies->setMaximumHeight(96);
        m_listScopeBodies->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listScopeBodies->setVisible(false);
        foldSearch->addRow(m_listScopeBodies);

        m_spbGapThreshold = makeCalc(QStringLiteral("5"), QStringLiteral("mm"));
        m_spbGapThreshold->setToolTip(QStringLiteral("自动搜索表面最小间隙不超过该阈值的运动体对（0 表示仅搜寻初始贴合或干涉体对）"));
        foldSearch->addRow(new PanelLabel("间隙阈值:"), m_spbGapThreshold);

        m_chkSkipJointed = new QCheckBox(QStringLiteral("跳过已直接建副连接体对"), foldSearch);
        m_chkSkipJointed->setChecked(true);
        foldSearch->addRow(m_chkSkipJointed);

        m_btnSearch = new QPushButton(QStringLiteral("自动搜寻候选接触对"), foldSearch);
        MxMotionExt::styleMotionPrimaryButton(m_btnSearch);
        m_btnSearch->setMinimumWidth(72);
        foldSearch->addRow(m_btnSearch);

        m_mainLayout->addWidget(foldSearch);
        m_foldWidgets.append(foldSearch);

        // ==================== 2. 候选接触对列表 ====================
        auto* foldPairs = new FoldSection("候选接触对", this);

        m_lblSummary = new QLabel(QStringLiteral("点击上方按钮自动搜寻近邻接触对"), foldPairs);
        m_lblSummary->setWordWrap(false);
        m_lblSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblSummary->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldPairs->addRow(m_lblSummary);

        m_tablePairs = new QTableWidget(0, 3, foldPairs);
        m_tablePairs->setHorizontalHeaderLabels({
            QStringLiteral("动作体"),
            QStringLiteral("基本体"),
            QStringLiteral("间隙(mm)")
        });
        m_tablePairs->setStyleSheet(QStringLiteral(
            "QTableWidget { font-size: 11px; }"
            "QTableWidget::item { padding: 0px 3px; }"
            "QHeaderView::section { font-size: 11px; padding: 2px 3px; }"));
        m_tablePairs->verticalHeader()->setVisible(false);
        m_tablePairs->verticalHeader()->setDefaultSectionSize(24);
        m_tablePairs->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tablePairs->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tablePairs->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tablePairs->setAlternatingRowColors(true);
        m_tablePairs->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tablePairs->setMinimumWidth(80);
        m_tablePairs->setMinimumHeight(132);
        m_tablePairs->setMaximumHeight(190);
        if (auto* hh = m_tablePairs->horizontalHeader())
        {
            hh->setSectionResizeMode(0, QHeaderView::Stretch);
            hh->setSectionResizeMode(1, QHeaderView::Stretch);
            hh->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        }
        foldPairs->addRow(m_tablePairs);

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
            b->setMinimumWidth(42);
            selLay->addWidget(b, 1);
        }
        foldPairs->addRow(selBtnRow);

        m_mainLayout->addWidget(foldPairs);
        m_foldWidgets.append(foldPairs);

        // ==================== 3. 材料接触预设与统一物理参数 ====================
        auto* foldParams = new FoldSection("接触材料预设与参数", this);

        m_cmbPreset = new QComboBox(foldParams);
        m_cmbPreset->addItem(QStringLiteral("钢-钢干摩擦"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::SteelDry));
        m_cmbPreset->addItem(QStringLiteral("钢-钢润滑"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::SteelLubricated));
        m_cmbPreset->addItem(QStringLiteral("铝合金"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::AluminumAlloy));
        m_cmbPreset->addItem(QStringLiteral("橡胶缓冲"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::RubberBuffer));
        m_cmbPreset->addItem(QStringLiteral("自定义"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::Custom));
        MxMotionExt::makeComboCompactShrinkable(m_cmbPreset, 4);
        foldParams->addRow(new PanelLabel("材料预设:"), m_cmbPreset);

        m_spbStiffness = makeCalc(QStringLiteral("100000"), QStringLiteral("N/mm"));
        foldParams->addRow(new PanelLabel("接触刚度:"), m_spbStiffness);

        m_spbDamping = makeCalc(QStringLiteral("5"), QStringLiteral("N·s/mm"));
        foldParams->addRow(new PanelLabel("接触阻尼:"), m_spbDamping);

        m_spbRestitution = makeCalc(QStringLiteral("0.55"), QString());
        m_spbRestitution->setToolTip(QStringLiteral("法向碰撞恢复系数 [0, 1]，随接触属性一并保存"));
        foldParams->addRow(new PanelLabel("恢复系数:"), m_spbRestitution);

        m_spbExponent = makeCalc(QStringLiteral("1.5"), QString());
        foldParams->addRow(new PanelLabel("力指数:"), m_spbExponent);

        m_spbPenetration = makeCalc(QStringLiteral("0.1"), QStringLiteral("mm"));
        foldParams->addRow(new PanelLabel("穿透深度:"), m_spbPenetration);

        m_chkFriction = new QCheckBox(QStringLiteral("启用库仑摩擦"), foldParams);
        m_chkFriction->setChecked(true);
        foldParams->addRow(m_chkFriction);

        m_spbStaticMu = makeCalc(QStringLiteral("0.30"), QString());
        foldParams->addRow(new PanelLabel("静摩擦系数:"), m_spbStaticMu);

        m_spbDynamicMu = makeCalc(QStringLiteral("0.22"), QString());
        foldParams->addRow(new PanelLabel("动摩擦系数:"), m_spbDynamicMu);

        m_mainLayout->addWidget(foldParams);
        m_foldWidgets.append(foldParams);

        // ==================== 4. 一键生成接触动作行 ====================
        auto* actionRow = new QWidget(this);
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(0, 2, 0, 0);
        actionLay->setSpacing(6);
        m_btnCreate = new QPushButton(QStringLiteral("一键生成接触"), actionRow);
        m_btnClose = new QPushButton(QStringLiteral("关闭"), actionRow);
        MxMotionExt::styleMotionPrimaryButton(m_btnCreate);
        MxMotionExt::styleMotionSecondaryButton(m_btnClose);
        m_btnCreate->setMinimumWidth(72);
        m_btnClose->setMinimumWidth(48);
        actionLay->addWidget(m_btnCreate, 2);
        actionLay->addWidget(m_btnClose, 1);
        m_mainLayout->addWidget(actionRow);

        m_mainLayout->addStretch();

        applyPresetToEditors(MxMotionExt::ContactMaterialPresetId::SteelDry);

        // ==================== 信号绑定 ====================
        connect(m_cmbScope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, foldSearch](int idx) {
            const bool needBodyList = (idx != 0);
            if (m_listScopeBodies)
                m_listScopeBodies->setVisible(needBodyList);
            if (needBodyList)
                refreshScopeBodyList();
            QTimer::singleShot(0, foldSearch, [foldSearch]() { foldSearch->refreshLayout(); });
        });

        connect(m_btnSearch, &QPushButton::clicked, this, [this]() {
            runAutoSearch(-1.0);
        });

        connect(m_tablePairs, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (m_updatingUi || !item || item->column() != 0)
                return;
            const int row = item->row();
            if (row >= 0 && static_cast<std::size_t>(row) < m_candidates.size())
            {
                m_candidates[static_cast<std::size_t>(row)].checked = (item->checkState() == Qt::Checked);
                updateSummaryLabel();
            }
        });

        connect(m_tablePairs, &QTableWidget::currentCellChanged, this, [this](int curRow, int, int, int) {
            highlightCandidatePair(curRow);
        });

        connect(m_btnSelectAll, &QPushButton::clicked, this, [this]() {
            m_updatingUi = true;
            for (std::size_t i = 0; i < m_candidates.size(); ++i)
            {
                if (!m_candidates[i].alreadyExists)
                {
                    m_candidates[i].checked = true;
                    if (auto* it = m_tablePairs->item(static_cast<int>(i), 0))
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
                if (auto* it = m_tablePairs->item(static_cast<int>(i), 0))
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
                if (auto* it = m_tablePairs->item(static_cast<int>(i), 0))
                    it->setCheckState(Qt::Unchecked);
            }
            m_updatingUi = false;
            updateSummaryLabel();
        });

        connect(m_cmbPreset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (m_updatingUi)
                return;
            const auto pid = static_cast<MxMotionExt::ContactMaterialPresetId>(m_cmbPreset->currentData().toInt());
            if (pid != MxMotionExt::ContactMaterialPresetId::Custom)
                applyPresetToEditors(pid);
        });

        auto markCustomOnEdit = [this]() {
            if (m_updatingUi || !m_cmbPreset)
                return;
            const QSignalBlocker b(m_cmbPreset);
            const int customIdx = m_cmbPreset->findData(static_cast<int>(MxMotionExt::ContactMaterialPresetId::Custom));
            if (customIdx >= 0)
                m_cmbPreset->setCurrentIndex(customIdx);
        };
        auto recomputeDampingFromRestitution = [this]() {
            if (m_updatingUi || !m_spbStiffness || !m_spbRestitution || !m_spbDamping)
                return;
            const double kVal = std::max(1.0, MxMotionExt::evalMotionCalcOrDefault(m_spbStiffness, 100000.0));
            const double eVal = std::clamp(MxMotionExt::evalMotionCalcOrDefault(m_spbRestitution, 0.55), 0.01, 0.999);
            double effMassKg = 1.0;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* md = vm->getModelData())
                {
                    auto& bodyMgr = MxMotionExt::mxMotionModel(md)->getManager<mMotionBodyManager>(Physical_MotionBody);
                    double sumM = 0.0;
                    int cntM = 0;
                    for (const auto& c : m_candidates)
                    {
                        if (!c.checked)
                            continue;
                        auto* bA = bodyMgr.getData(c.actionBodyId);
                        auto* bB = bodyMgr.getData(c.baseBodyId);
                        const double mA = (bA && !bA->getIsFixed() && bA->getMass() > 1e-6) ? bA->getMass() : 0.0;
                        const double mB = (bB && !bB->getIsFixed() && bB->getMass() > 1e-6) ? bB->getMass() : 0.0;
                        double mr = 0.0;
                        if (mA > 0.0 && mB > 0.0) mr = (mA * mB) / (mA + mB);
                        else if (mA > 0.0) mr = mA;
                        else if (mB > 0.0) mr = mB;
                        if (mr > 0.0) { sumM += mr; ++cntM; }
                    }
                    if (cntM > 0)
                        effMassKg = sumM / static_cast<double>(cntM);
                }
            }
            const double cEst = MxMotionExt::MotionContactBatchBuilder::dampingFromRestitution(kVal, effMassKg, eVal);
            const QSignalBlocker bDamp(m_spbDamping);
            m_spbDamping->setExpression(QString::number(cEst, 'g', 4));
        };
        for (auto* ed : {m_spbStiffness, m_spbDamping, m_spbRestitution, m_spbExponent, m_spbPenetration, m_spbStaticMu, m_spbDynamicMu})
            connect(ed, &QLineEdit::textEdited, this, [markCustomOnEdit](const QString&) { markCustomOnEdit(); });
        connect(m_spbRestitution, &QLineEdit::editingFinished, this, recomputeDampingFromRestitution);
        connect(m_spbStiffness, &QLineEdit::editingFinished, this, recomputeDampingFromRestitution);

        connect(m_chkFriction, &QCheckBox::toggled, this, [this, markCustomOnEdit](bool on) {
            m_spbStaticMu->setEnabled(on);
            m_spbDynamicMu->setEnabled(on);
            markCustomOnEdit();
        });

        connect(m_btnCreate, &QPushButton::clicked, this, [this]() {
            std::vector<int> createdIds;
            const int n = applyCheckedContacts(&createdIds);
            if (n > 0)
            {
                mFramelessMessageBox::information(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("批量生成接触"),
                    QStringLiteral("已成功生成 %1 对多体接触关系。").arg(n));
                runAutoSearch(-1.0);
            }
            else
            {
                mFramelessMessageBox::information(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("批量生成接触"),
                    QStringLiteral("当前没有新勾选的候选接触对可创建（已存在的接触对已自动去重跳过）。"));
            }
        });

        connect(m_btnClose, &QPushButton::clicked, this, [this]() {
            closeBatchContactPanel();
            if (auto* host = MechCommon::panelHostRef())
                host->unEditInfoWindow();
        });
    }

    mMotionContactBatchPanel::~mMotionContactBatchPanel()
    {
        clearPairHighlights();
    }

    void mMotionContactBatchPanel::openBatchContactPanel()
    {
        setEditing(true);
        refreshScopeBodyList();
        runAutoSearch(-1.0);
    }

    void mMotionContactBatchPanel::closeBatchContactPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        clearPairHighlights();
    }

    void mMotionContactBatchPanel::selectPreset(MxMotionExt::ContactMaterialPresetId preset)
    {
        applyPresetToEditors(preset);
    }

    void mMotionContactBatchPanel::setSkipJointConnectedPairs(bool skip)
    {
        if (m_chkSkipJointed)
            m_chkSkipJointed->setChecked(skip);
    }

    int mMotionContactBatchPanel::checkedCandidateCount() const
    {
        int n = 0;
        for (const auto& c : m_candidates)
        {
            if (c.checked && !c.alreadyExists)
                ++n;
        }
        return n;
    }

    void mMotionContactBatchPanel::refreshScopeBodyList()
    {
        if (!m_listScopeBodies)
            return;
        const QSignalBlocker b(m_listScopeBodies);
        m_listScopeBodies->clear();
        if (!getCVM || !getCVM->getModelData())
            return;

        auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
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

    int mMotionContactBatchPanel::runAutoSearch(double overrideGapThresholdMm)
    {
        clearPairHighlights();
        m_candidates.clear();
        if (!getCVM || !getCVM->getModelData())
        {
            rebuildCandidateTable();
            return 0;
        }

        if (overrideGapThresholdMm >= 0.0 && m_spbGapThreshold)
        {
            const QSignalBlocker b(m_spbGapThreshold);
            m_spbGapThreshold->setExpression(QString::number(overrideGapThresholdMm, 'g', 8));
        }

        MxMotionExt::ContactBatchSearchOptions opts;
        opts.gapThresholdMm = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbGapThreshold, 5.0));
        opts.skipFixedFixedPairs = true;
        opts.skipJointConnectedPairs = m_chkSkipJointed && m_chkSkipJointed->isChecked();
        opts.excludeExistingPairs = false;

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

        QString err;
        MxMotionExt::MotionContactBatchBuilder::discoverCandidatePairs(
            getCVM->getModelData(), opts, m_candidates, &err);

        rebuildCandidateTable();
        if (!err.isEmpty() && m_candidates.empty() && m_lblSummary)
        {
            m_lblSummary->setText(err);
            m_lblSummary->setToolTip(err);
        }
        return static_cast<int>(m_candidates.size());
    }

    int mMotionContactBatchPanel::applyCheckedContacts(std::vector<int>* outCreatedIds)
    {
        if (!getCVM || !getCVM->getModelData())
            return 0;
        const MxMotionExt::ContactBatchParams params = collectParamsFromUi();
        const int created = MxMotionExt::MotionContactBatchBuilder::createBatchContacts(
            getCVM->getModelData(), m_candidates, params, outCreatedIds, nullptr);
        if (created > 0)
            emit batchContactsCreated(created);
        return created;
    }

    void mMotionContactBatchPanel::rebuildCandidateTable()
    {
        if (!m_tablePairs)
            return;
        m_updatingUi = true;
        m_tablePairs->setRowCount(static_cast<int>(m_candidates.size()));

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

            auto* itGap = new QTableWidgetItem(QString::number(c.minGapMm, 'f', 2));
            itGap->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            itGap->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

            const QString tip = QStringLiteral("动作体: %1\n基本体: %2\n最小表面间隙: %3 mm%4")
                                    .arg(c.actionBodyName,
                                         c.baseBodyName,
                                         QString::number(c.minGapMm, 'f', 3),
                                         c.alreadyExists ? QStringLiteral("\n状态: 已存在接触对") : QString());
            itAct->setToolTip(tip);
            itBas->setToolTip(tip);
            itGap->setToolTip(tip);

            if (c.alreadyExists)
            {
                const QColor subCol(UiPalette::mutedHex());
                itAct->setForeground(subCol);
                itBas->setForeground(subCol);
                itGap->setForeground(subCol);
            }

            m_tablePairs->setItem(r, 0, itAct);
            m_tablePairs->setItem(r, 1, itBas);
            m_tablePairs->setItem(r, 2, itGap);
        }

        m_updatingUi = false;
        updateSummaryLabel();
    }

    void mMotionContactBatchPanel::updateSummaryLabel()
    {
        if (!m_lblSummary)
            return;
        const int total = static_cast<int>(m_candidates.size());
        const int checked = checkedCandidateCount();
        const QString msg = (total == 0)
                                ? QStringLiteral("当前阈值内未检出候选接触体对")
                                : QStringLiteral("检出 %1 对候选，待新建 %2 对").arg(total).arg(checked);
        m_lblSummary->setText(msg);
        m_lblSummary->setToolTip(msg);
        if (m_btnCreate)
            m_btnCreate->setEnabled(checked > 0);
    }

    void mMotionContactBatchPanel::applyPresetToEditors(MxMotionExt::ContactMaterialPresetId preset)
    {
        m_updatingUi = true;
        if (m_cmbPreset)
        {
            const int idx = m_cmbPreset->findData(static_cast<int>(preset));
            if (idx >= 0)
                m_cmbPreset->setCurrentIndex(idx);
        }
        if (preset != MxMotionExt::ContactMaterialPresetId::Custom)
        {
            const auto p = MxMotionExt::MotionContactBatchBuilder::presetParameters(preset);
            if (m_spbStiffness) m_spbStiffness->setExpression(QString::number(p.stiffness, 'g', 10));
            if (m_spbDamping) m_spbDamping->setExpression(QString::number(p.materialDamping, 'g', 10));
            if (m_spbRestitution) m_spbRestitution->setExpression(QString::number(p.restitution, 'g', 6));
            if (m_spbExponent) m_spbExponent->setExpression(QString::number(p.forceExponent, 'g', 6));
            if (m_spbPenetration) m_spbPenetration->setExpression(QString::number(p.penetrationDepth, 'g', 6));
            if (m_chkFriction) m_chkFriction->setChecked(p.frictionEnabled);
            if (m_spbStaticMu)
            {
                m_spbStaticMu->setExpression(QString::number(p.staticFriction, 'g', 6));
                m_spbStaticMu->setEnabled(p.frictionEnabled);
            }
            if (m_spbDynamicMu)
            {
                m_spbDynamicMu->setExpression(QString::number(p.dynamicFriction, 'g', 6));
                m_spbDynamicMu->setEnabled(p.frictionEnabled);
            }
        }
        m_updatingUi = false;
    }

    MxMotionExt::ContactBatchParams mMotionContactBatchPanel::collectParamsFromUi() const
    {
        MxMotionExt::ContactBatchParams p;
        if (m_cmbPreset)
            p.presetId = static_cast<MxMotionExt::ContactMaterialPresetId>(m_cmbPreset->currentData().toInt());
        p.stiffness = std::max(1.0, MxMotionExt::evalMotionCalcOrDefault(m_spbStiffness, 100000.0));
        p.materialDamping = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbDamping, 5.0));
        p.restitution = std::max(0.0, std::min(1.0, MxMotionExt::evalMotionCalcOrDefault(m_spbRestitution, 0.55)));
        p.forceExponent = std::max(0.5, MxMotionExt::evalMotionCalcOrDefault(m_spbExponent, 1.5));
        p.penetrationDepth = std::max(1e-4, MxMotionExt::evalMotionCalcOrDefault(m_spbPenetration, 0.1));
        p.frictionEnabled = m_chkFriction && m_chkFriction->isChecked();
        p.staticFriction = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbStaticMu, 0.30));
        p.dynamicFriction = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbDynamicMu, 0.22));
        p.useConvexHull = false;
        return p;
    }

    void mMotionContactBatchPanel::highlightCandidatePair(int row)
    {
        clearPairHighlights();
        if (row < 0 || static_cast<std::size_t>(row) >= m_candidates.size())
            return;
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;

        const auto& c = m_candidates[static_cast<std::size_t>(row)];
        auto* rw = getCVM->getPreRenderWidget();
        if (auto* hc = rw->getHighlightController())
        {
            auto highlightOne = [&](int bodyId, const std::string& key, const QColor& col) {
                auto* render = hc->getExtraPreGeoHighLightRender(key);
                if (!render)
                    return;
                render->setHighLightColor(col.red(), col.green(), col.blue());
                mGeoSelectData geoData;
                const std::set<int> pids = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
                geoData.UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart,
                                       std::vector<int>(pids.begin(), pids.end()));
                render->updateHighLightRender(&geoData, HighStyle::PartAABB);
            };
            highlightOne(c.actionBodyId, "batchContactAction", mMotionPanelColors::bodyA());
            highlightOne(c.baseBodyId, "batchContactBase", mMotionPanelColors::bodyB());
        }
        if (auto csr = rw->getCommonShapeRender())
        {
            csr->appendPoint("batchContactWitnessA", {c.witnessActionWorld}, mMotionPanelColors::vec(mMotionPanelColors::pointA()));
            csr->appendPoint("batchContactWitnessB", {c.witnessBaseWorld}, mMotionPanelColors::vec(mMotionPanelColors::pointB()));
        }
        rw->updatePaint();
    }

    void mMotionContactBatchPanel::clearPairHighlights()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* rw = getCVM->getPreRenderWidget();
        if (auto* hc = rw->getHighlightController())
        {
            for (const char* key : {"batchContactAction", "batchContactBase"})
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
            csr->deletePoint("batchContactWitnessA");
            csr->deletePoint("batchContactWitnessB");
        }
        rw->updatePaint();
    }
} // namespace MechMainWindow
