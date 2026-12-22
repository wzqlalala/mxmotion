
#include "mMotionLoadExportPanel.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mParameterPageLayout.h"
#include "mMotionRefMap.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"
#include "mMotionResultQueryService.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include <QSaveFile>
#include "mMotionJointSymbolHelper.h"
#include "mMotionLoadCaseGenerator.h"
#include "mGeneralPickUp.h"
#include "mPickWidgetController.h"
#include "mGetSetTypeTemplate.h"

#include "PickCommonFunction.h"
#include "mxr/label/mSymbolController.h"

#include "mModelData.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mMotionJointManager.h"
#include "mMotionJointBase.h"
#include "mMotionJointBasic.h"
#include "mMotionBodyManager.h"
#include "mMotionBody.h"
#include "mMotionCouplingManager.h"
#include "mMotionCouplingBase.h"
#include "mMotionDriveManager.h"
#include "mMotionDriveBase.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QTextStream>
#include <QTimer>
#ifdef MX_MOTION_OCC_COMPAT
#include "picking/LegacyPickContext.h"
#include "model/LegacyMotionContext.h"
#endif

using namespace MxFunctions;

namespace MechMainWindow
{
#ifndef MX_MOTION_OCC_COMPAT
    // 兼容入口也必须取得同一方案的一对快照。旧结果表只有 J 端反力，不能靠取反推算 I 端力矩。
    static bool solvedRun(int id,MxMotionExt::MotionModelRecord::Run& run,QString& error)
    {
        auto* model=getCVM?getCVM->getModelData():nullptr;
        auto* record=model?MxMotionExt::MotionModelStore::instance().findRecord(model->getModelDataID()):nullptr;
        if (record && id>=0) {
            const auto r=record->solvedResults.find(id);
            const auto i=record->solvedInputs.find(id);
            if (r!=record->solvedResults.end() && i!=record->solvedInputs.end() &&
                r->second && i->second && r->second->scenarioId==id && i->second->scenario.id==id &&
                !r->second->frames.empty()) {
                run.result=r->second;
                run.input=i->second;
                return true;
            }
        }
        error=QStringLiteral("当前方案缺少解算时的模型或结果，请重新求解后导出。");
        return false;
    }
#endif

    mMotionLoadExportPanel::mMotionLoadExportPanel(QWidget* parent) : mPanelBase(parent)
    {
        m_scenarioId = -1;

        QVBoxLayout* mainLayout = new QVBoxLayout(this);

        // ========== 顶部：导出模式切换 ==========
        FoldSection* modeSection = new FoldSection("导出模式", this);
        m_comboExportMode = new QComboBox();
        m_comboExportMode->addItems({ "手动提取", "特征工况导出", "连杆同步工况导出" });
        modeSection->addRow(new PanelLabel("模式:"), m_comboExportMode);
        mainLayout->addWidget(modeSection);

        auto* exportParameters = new QWidget(this);
        m_modeStack = new ParameterPageLayout(exportParameters);

        // ==================================================
        // 模式一：手动提取（原功能）
        // ==================================================
        QWidget* manualPage = new QWidget(this);
        QVBoxLayout* manualLayout = new QVBoxLayout(manualPage);
        manualLayout->setContentsMargins(0, 0, 0, 0);
        manualLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        FoldSection* basicSection = new FoldSection("基本设置", manualPage);

        m_comboSourceType = new QComboBox();
        m_comboSourceType->addItems({ "运动副", "耦合副", "驱动器" });
        basicSection->addRow(new PanelLabel("来源类型:"), m_comboSourceType);

        m_comboSourceId = new QComboBox();
        basicSection->addRow(new PanelLabel("来源对象:"), m_comboSourceId);

        m_btnGroupMarker = new QButtonGroup(manualPage);
        m_radioIMarker = new QRadioButton("动作端 I");
        m_radioJMarker = new QRadioButton("基本端 J");
        m_radioIMarker->setChecked(true);
        m_btnGroupMarker->addButton(m_radioIMarker, 0);
        m_btnGroupMarker->addButton(m_radioJMarker, 1);
        basicSection->addRow(new PanelLabel("作用端:"), m_radioIMarker, m_radioJMarker);

        m_editNodeId = new QLineEdit();
        m_editNodeId->setToolTip(QStringLiteral("BDF 输出需要正整数节点编号，例如 3091。"));
#ifdef MX_MOTION_OCC_COMPAT
        m_editNodeId->setToolTip(m_editNodeId->toolTip() + QStringLiteral("\n手动输入仅指定输出节点编号，力矩关于所选 Marker。拾取节点则按该节点的随体位置逐帧转换力矩。拾取的节点必须属于唯一运动体。"));
        connect(m_editNodeId,&QLineEdit::textEdited,this,[this] {
            m_editNodeId->setProperty("mxPickedNodeId",QVariant{});
            m_editNodeId->setProperty("mxPickedNodePartId",QVariant{});
            m_editNodeId->setProperty("mxPickedNodePosition",QVariant{});
        });
#endif
        m_btnPickNode = new QPushButton("拾取");
        MxMotionExt::styleMotionSecondaryButton(m_btnPickNode);
        basicSection->addRow(new PanelLabel("节点编号:"), m_editNodeId, m_btnPickNode);
        {
            auto* nodePick = mGeneralPickUp::createOnePickWidget(CBRed, this);
            nodePick->setObjectName(QStringLiteral("originalLoadNodePickController"));
            nodePick->setAllowedTypes(&MechCommon::pickOnlyNode);
            nodePick->setKeepHighlightOnDeactivate(false);
            nodePick->widget()->hide();
            connect(m_btnPickNode, &QPushButton::clicked, this, [nodePick] {
                if (nodePick->isPickActive())
                    nodePick->setPickActive(false);
                else {
                    nodePick->displayData(PickWidgetData{});
                    nodePick->setPickActive(true);
                }
            });
            connect(nodePick, &mPickWidgetController::dataChanged, this, [this, nodePick] {
#ifdef MX_MOTION_OCC_COMPAT
                auto* context = nodePick->context();
                if (!context) return;
                const auto picks = context->resolve(nodePick->getAllData().pickedData);
                if (picks.isEmpty() || picks.back().kind != MotionOcc::PickKind::Node) return;
                const auto& pick = picks.back();
                m_editNodeId->setText(QString::number(pick.nodeId));
                m_editNodeId->setProperty("mxPickedNodeId", pick.nodeId);
                m_editNodeId->setProperty("mxPickedNodePartId", pick.partId);
                m_editNodeId->setProperty("mxPickedNodePosition", QVariantList{pick.position[0], pick.position[1], pick.position[2]});
#else
                const auto& picked = nodePick->getAllData().pickedData;
                const auto it = picked.find(MxFunctions::PickDataType::Node);
                if (it == picked.end() || it->second.empty())
                    return;
                const int nid = it->second.back().result_id;
                if (nid > 0)
                    m_editNodeId->setText(QString::number(nid));
#endif
                QTimer::singleShot(0, nodePick, [nodePick] { nodePick->setPickActive(false); });
            });
        }
        manualLayout->addWidget(basicSection);

        FoldSection* extractSection = new FoldSection("载荷提取", manualPage);
        m_btnGroupMode = new QButtonGroup(manualPage);
        m_radioMaxFrame = new QRadioButton("最大载荷帧");
        m_radioSingleFrame = new QRadioButton("指定帧");
        m_radioAllFrames = new QRadioButton("全部帧");
        m_radioMaxFrame->setChecked(true);
        m_btnGroupMode->addButton(m_radioMaxFrame, 0);
        m_btnGroupMode->addButton(m_radioSingleFrame, 1);
        m_btnGroupMode->addButton(m_radioAllFrames, 2);
        extractSection->addRow(new PanelLabel("提取模式:"), m_radioMaxFrame, m_radioSingleFrame, m_radioAllFrames);

        m_spinFrameIndex = new QSpinBox();
        m_spinFrameIndex->setRange(0, 999999);
        m_spinFrameIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spinFrameIndex->setEnabled(false);
        extractSection->addRow(new PanelLabel("帧编号:"), m_spinFrameIndex);
        manualLayout->addWidget(extractSection);

        FoldSection* outputSection = new FoldSection("输出设置", manualPage);
        m_comboFormat = new QComboBox();
        m_comboFormat->addItems({ "CSV 表格", "BDF 载荷卡片" });
        outputSection->addRow(new PanelLabel("导出格式:"), m_comboFormat);

        m_chkExportForce = new QCheckBox("输出力分量");
        m_chkExportForce->setChecked(true);
        outputSection->addRow(m_chkExportForce);

        m_chkExportTorque = new QCheckBox("输出力矩分量");
        m_chkExportTorque->setChecked(true);
        outputSection->addRow(m_chkExportTorque);

        m_chkFx = new QCheckBox("Fx");
        m_chkFy = new QCheckBox("Fy");
        m_chkFz = new QCheckBox("Fz");
        m_chkFx->setChecked(true);
        m_chkFy->setChecked(true);
        m_chkFz->setChecked(true);
        outputSection->addRow(new PanelLabel("力分量:"), m_chkFx, m_chkFy, m_chkFz);

        m_chkMx = new QCheckBox("Mx");
        m_chkMy = new QCheckBox("My");
        m_chkMz = new QCheckBox("Mz");
        m_chkMx->setChecked(true);
        m_chkMy->setChecked(true);
        m_chkMz->setChecked(true);
        outputSection->addRow(new PanelLabel("力矩分量:"), m_chkMx, m_chkMy, m_chkMz);

        m_chkUseGlobal = new QCheckBox("全局坐标系");
        m_chkUseGlobal->setChecked(true);
        m_chkUseGlobal->setEnabled(false);
        outputSection->addRow(m_chkUseGlobal);

        m_spinScale = new QDoubleSpinBox();
        m_spinScale->setRange(-1e6, 1e6);
        m_spinScale->setDecimals(4);
        m_spinScale->setValue(1.0);
        m_spinScale->setButtonSymbols(QAbstractSpinBox::NoButtons);
        outputSection->addRow(new PanelLabel("缩放系数:"), m_spinScale);
        manualLayout->addWidget(outputSection);

        m_btnExport = new QPushButton("导出载荷文件");
        MxMotionExt::styleMotionPrimaryButton(m_btnExport);
        manualLayout->addWidget(m_btnExport);
        manualLayout->addStretch();

        // ==================================================
        // 模式二/三：特征工况导出 / 连杆同步工况导出（共用建页）
        // ==================================================
        QWidget* casePage = buildCasePage(m_casePage, false);
        QWidget* syncPage = buildCasePage(m_syncPage, true);

        // ==================================================
        m_modeStack->addWidget(manualPage);
        m_modeStack->addWidget(casePage);
        m_modeStack->addWidget(syncPage);
        mainLayout->addWidget(exportParameters);
        mainLayout->addStretch();

        // 信号连接
        connect(m_comboExportMode, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionLoadExportPanel::onExportModeChanged);
        connect(m_comboSourceType, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionLoadExportPanel::onSourceTypeChanged);
        connect(m_btnGroupMode, QOverload<int>::of(&QButtonGroup::buttonClicked),
                this, &mMotionLoadExportPanel::onModeChanged);
        connect(m_btnExport, &QPushButton::clicked,
                this, &mMotionLoadExportPanel::onExportClicked);

        onExportModeChanged(0);
    }

    QWidget* mMotionLoadExportPanel::buildCasePage(CasePageCtx& ctx, bool synchronized)
    {
        QWidget* page = new QWidget(this);
        QVBoxLayout* pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        FoldSection* selSection = new FoldSection("载荷来源", page);
        ctx.sourceSection = selSection;
        ctx.comboBody = new QComboBox();
        selSection->addRow(new PanelLabel("运动体:"), ctx.comboBody);

        ctx.jointCheckArea = new QWidget(page);
        ctx.jointCheckLayout = new QVBoxLayout(ctx.jointCheckArea);
        ctx.jointCheckLayout->setContentsMargins(8, 2, 2, 2);
        ctx.jointCheckLayout->setSpacing(2);
        selSection->addRow(new PanelLabel("运动副:"), ctx.jointCheckArea);
        pageLayout->addWidget(selSection);

        // 几何面绑定（免导入生成用）：行随运动副复选框同步重建（refreshJointChecks）
        ctx.faceSection = new FoldSection("运动副几何面", page);
        pageLayout->addWidget(ctx.faceSection);

        FoldSection* paramSection = new FoldSection("筛选参数", page);
        ctx.spinPeaks = new QSpinBox();
        ctx.spinPeaks->setRange(1, 32);
        ctx.spinPeaks->setValue(4);
        ctx.spinPeaks->setButtonSymbols(QAbstractSpinBox::NoButtons);
        paramSection->addRow(new PanelLabel("极值点数:"), ctx.spinPeaks);

        ctx.spinMergeTol = new QDoubleSpinBox();
        ctx.spinMergeTol->setDecimals(9);
        ctx.spinMergeTol->setRange(0.0, 1.0);
        ctx.spinMergeTol->setValue(1e-9);
        ctx.spinMergeTol->setSingleStep(1e-9);
        ctx.spinMergeTol->setSuffix(QStringLiteral(" s"));
        ctx.spinMergeTol->setButtonSymbols(QAbstractSpinBox::NoButtons);
        auto* tolLabel = new PanelLabel("合并容差:");
        tolLabel->setToolTip(QStringLiteral("时刻合并容差（单位：秒）"));
        paramSection->addRow(tolLabel, ctx.spinMergeTol);
        pageLayout->addWidget(paramSection);

        ctx.chkAutoGenerate = new QCheckBox(QStringLiteral("直接生成静力工况"));
        ctx.chkAutoGenerate->setChecked(false);
        ctx.chkAutoGenerate->setVisible(false);
        pageLayout->addWidget(ctx.chkAutoGenerate);

        ctx.chkExportJson = new QCheckBox(QStringLiteral("同时导出工况 JSON"));
        ctx.chkExportJson->setChecked(true);
        ctx.chkExportJson->setVisible(false);
        pageLayout->addWidget(ctx.chkExportJson);

        // 按钮文案随选择联动：只生成不导 JSON 时不再叫"导出 JSON"
        auto updateExportBtnText = [this, &ctx, synchronized]() {
            if (!ctx.btnExport)
                return;
            const bool genOnly = ctx.chkAutoGenerate && ctx.chkAutoGenerate->isChecked()
                && ctx.chkExportJson && !ctx.chkExportJson->isChecked();
            ctx.btnExport->setText(genOnly
                ? QStringLiteral("筛选并生成静力工况")
                : (synchronized ? QStringLiteral("筛选并导出同步工况 JSON")
                                : QStringLiteral("筛选并导出工况 JSON")));
        };
        connect(ctx.chkAutoGenerate, &QCheckBox::toggled, this, updateExportBtnText);
        connect(ctx.chkExportJson, &QCheckBox::toggled, this, updateExportBtnText);

        ctx.btnExport = new QPushButton(synchronized
            ? QStringLiteral("筛选并导出同步工况 JSON")
            : QStringLiteral("筛选并导出工况 JSON"));
        MxMotionExt::styleMotionPrimaryButton(ctx.btnExport);
        pageLayout->addWidget(ctx.btnExport);
        pageLayout->addStretch();

        connect(ctx.comboBody, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this, &ctx](int) { refreshJointChecks(ctx); });
        connect(ctx.btnExport, &QPushButton::clicked,
            this, &mMotionLoadExportPanel::onExportCaseClicked);
        return page;
    }

    mMotionLoadExportPanel::CasePageCtx* mMotionLoadExportPanel::currentCasePage()
    {
        return m_comboExportMode->currentIndex() == 2 ? &m_syncPage : &m_casePage;
    }

    void mMotionLoadExportPanel::highlightSelection()
    {
        if (!isEditing() || !getCVM || !getCVM->getPreRenderWidget())
            return;
        CasePageCtx* ctx = currentCasePage();
        if (!ctx)
            return;
        // 几何面拾取激活期间让位：避免部件选择集的整体重绘干扰正在进行的面拾取
        for (auto it = ctx->jointFacePicks.begin(); it != ctx->jointFacePicks.end(); ++it)
            if (it.value() && it.value()->isPickActive())
                return;
        auto* widget = getCVM->getPreRenderWidget();

        // 1) 体部件：拾取选择集覆盖式同步高亮（同运动体/截面属性面板的互通机制）
        std::vector<int> partIds;
        const int bodyId = ctx->comboBody->currentData().toInt();
        if (bodyId >= 0) {
            const auto partSet = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
            partIds.assign(partSet.begin(), partSet.end());
        }
        MechPreData::reducePreWidgetSelectPartID(widget, MechPreData::getPreWidgetSelectPartID(widget));
        if (!partIds.empty())
            MechPreData::addPreWidgetSelectPartID(widget, partIds);
        MechPreData::UpdatePreWidgetHighlight(widget);

        // 2) 运动副：勾选的确保符号存在并显示，未勾选的隐藏（借用模式，退出面板时统一隐藏）
        auto* symbolController = widget->GetSymbolController();
        if (symbolController) {
            auto& jointMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                ->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
            for (auto it = ctx->jointChecks.begin(); it != ctx->jointChecks.end(); ++it) {
                const QString symbolName = QString("motionJoint_%1").arg(it.key());
                if (it.value()->isChecked()) {
                    auto* joint = jointMgr.getData(it.key());
                    if (joint) {
                        mMotionJointSymbolHelper::ensureJointSymbolByData(symbolController, joint, widget);
                        symbolController->setSymbolShowState({ symbolName }, true);
                        m_shownJointSymbols.insert(symbolName);
                    }
                }
                else {
                    symbolController->setSymbolShowState({ symbolName }, false);
                    m_shownJointSymbols.remove(symbolName);
                }
            }
            symbolController->UpdateAllSymbol();
            mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(widget);
        }
        widget->updatePaint();
    }

    void mMotionLoadExportPanel::clearViewportHighlight()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* widget = getCVM->getPreRenderWidget();

        // 清体部件拾取集高亮
        MechPreData::reducePreWidgetSelectPartID(widget, MechPreData::getPreWidgetSelectPartID(widget));
        MechPreData::UpdatePreWidgetHighlight(widget);

        // 隐藏本面板显示过的副符号（符号本体保留，树上点击可再显示）
        auto* symbolController = widget->GetSymbolController();
        if (symbolController && !m_shownJointSymbols.isEmpty()) {
            std::vector<QString> names(m_shownJointSymbols.begin(), m_shownJointSymbols.end());
            symbolController->setSymbolShowState(names, false);
            symbolController->UpdateAllSymbol();
            mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(widget);
        }
        m_shownJointSymbols.clear();
        widget->updatePaint();
    }

    mMotionLoadExportPanel::~mMotionLoadExportPanel()
    {
    }

    void mMotionLoadExportPanel::editLoadExportPanel(int id)
    {
        setEditing(true);
        m_scenarioId = id;

        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData())) {
            refreshSourceObjects();
            refreshResultState();
            refreshBodies();
            return;
        }

        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(m_scenarioId);
        m_loadCase = scenario ? QString("%1_LoadCase").arg(scenario->getName()) : QStringLiteral("LoadCase_1");

        refreshSourceObjects();
        refreshResultState();
        refreshBodies();
    }

    void mMotionLoadExportPanel::uneditLoadExportPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_scenarioId = -1;
        if (auto* pick = findChild<mPickWidgetController*>(QStringLiteral("originalLoadNodePickController"))) {
            pick->setPickActive(false);
            pick->clearAllHighlight();
        }
        // 失活并清空两页的几何面拾取控件：激活中的拾取全局互斥占用拾取会话，
        // 拾取数据是临时的，退出编辑清空防残留高亮与串到下个面板
        for (CasePageCtx* pageCtx : { &m_casePage, &m_syncPage }) {
            for (auto it = pageCtx->jointFacePicks.begin(); it != pageCtx->jointFacePicks.end(); ++it) {
                if (!it.value())
                    continue;
                it.value()->setPickActive(false);
                it.value()->displayData(PickWidgetData());
            }
        }
        clearViewportHighlight();  // 退出面板清掉体部件高亮与显示中的副符号
    }

    void mMotionLoadExportPanel::onExportModeChanged(int index)
    {
        m_modeStack->setCurrentIndex(index);
        // 切到工况页按当前页选择联动高亮；切回手动页则清掉联动高亮
        if (index == 1 || index == 2)
            highlightSelection();
        else
            clearViewportHighlight();
    }

    // ==================== 手动提取（原逻辑） ====================

    void mMotionLoadExportPanel::onSourceTypeChanged(int index)
    {
        Q_UNUSED(index)
        refreshSourceObjects();
    }

    void mMotionLoadExportPanel::onModeChanged(int id)
    {
        m_spinFrameIndex->setEnabled(id == 1);
    }

    void mMotionLoadExportPanel::onExportClicked()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || m_scenarioId < 0)
            return;

        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(m_scenarioId);
        if (!scenario || !scenario->hasResult()) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("当前方案没有求解结果，无法导出载荷。"));
            return;
        }

        const int sourceId = m_comboSourceId->currentData().toInt();
        if (sourceId < 0) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择载荷来源对象。"));
            return;
        }

        if (!m_chkExportForce->isChecked() && !m_chkExportTorque->isChecked()) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请至少选择一种输出载荷类型。"));
            return;
        }

        const auto loadSeries = mMotionResultQueryService::getLoadSeries(
            scenario->getResult(), getCurrentSourceType(), sourceId);
        if (!loadSeries.isValid()) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("求解结果中没有当前来源对象的载荷数据。"));
            return;
        }

        if (m_radioSingleFrame->isChecked() && (m_spinFrameIndex->value()<0 || m_spinFrameIndex->value()>=loadSeries.times.size())) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),tr("提示"),tr("帧编号超出求解结果范围。"));
            return;
        }
        const int frameCount=m_radioAllFrames->isChecked()?loadSeries.times.size():1;

        const bool exportBdf = m_comboFormat->currentIndex() == 1;
        if (exportBdf) {
            bool nodeIdOk = false;
            const int nodeId = m_editNodeId->text().trimmed().toInt(&nodeIdOk);
            if (!nodeIdOk || nodeId <= 0) {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"),
                    tr("BDF 格式需要填写有效的有限元节点编号（正整数）。"));
                return;
            }
        }

        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo(defaultDir).exists()) {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出载荷数据"),
            defaultDir,
            exportBdf ? tr("BDF(*.bdf *.dat)") : tr("CSV File(*.csv)"));
        if (fileName.isEmpty())
            return;
        if (QFileInfo(fileName).suffix().isEmpty())
            fileName += exportBdf ? ".bdf" : ".csv";

#ifdef MX_MOTION_OCC_COMPAT
        if (!getCVM->exportMotionLoads) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("当前方案的载荷结果服务未连接。"));
            return;
        }
#endif
        MotionOcc::NativeLoadExportOptions options;
        options.name = m_loadCase;
        options.end = m_radioJMarker->isChecked() ? MotionOcc::NativeLoadEnd::J : MotionOcc::NativeLoadEnd::I;
        options.frames = m_radioAllFrames->isChecked() ? MotionOcc::NativeLoadFrames::All
            : m_radioSingleFrame->isChecked() ? MotionOcc::NativeLoadFrames::Specified : MotionOcc::NativeLoadFrames::Maximum;
        options.frameIndex = std::size_t(m_spinFrameIndex->value());
        options.format = exportBdf ? MotionOcc::NativeLoadFormat::NastranBdf : MotionOcc::NativeLoadFormat::Csv;
        options.nodeId = m_editNodeId->text().trimmed().toInt();
        options.scale = m_spinScale->value();
#ifdef MX_MOTION_OCC_COMPAT
        const auto target=m_editNodeId->property("mxPickedNodePosition").toList();
        if(options.nodeId>0 && m_editNodeId->property("mxPickedNodeId").toInt()==options.nodeId && target.size()==3) {
            const int partId=m_editNodeId->property("mxPickedNodePartId").toInt();
            const auto context = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->context;
            std::set<int> owners;
            if(context) {
                const auto& bindings=context->document().bodyPartBindings;
                for(auto entry=bindings.begin();entry!=bindings.end();++entry)
                    if(entry.value().contains(partId))owners.insert(entry.key());
            }
            if(owners.size()!=1) {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),tr("提示"),tr("所拾取的目标节点没有唯一的运动体绑定，无法确定其逐帧位置。请检查部件与运动体的对应关系。"));
                return;
            }
            options.useTargetPoint=true;
            options.targetBodyId=*owners.begin();
            for(int component=0;component<3;++component)options.targetPointMm[component]=target[component].toDouble();
        }
#endif
        options.components = {{
            m_chkExportForce->isChecked() && m_chkFx->isChecked(),
            m_chkExportForce->isChecked() && m_chkFy->isChecked(),
            m_chkExportForce->isChecked() && m_chkFz->isChecked(),
            m_chkExportTorque->isChecked() && m_chkMx->isChecked(),
            m_chkExportTorque->isChecked() && m_chkMy->isChecked(),
            m_chkExportTorque->isChecked() && m_chkMz->isChecked()}};
        const QStringList collections{QStringLiteral("joints"),QStringLiteral("couplings"),QStringLiteral("drives")};
        const MotionOcc::NativeLoadSource source{collections.value(m_comboSourceType->currentIndex()),sourceId};
        QString error;
#ifdef MX_MOTION_OCC_COMPAT
        const bool ok=getCVM->exportMotionLoads(m_scenarioId,fileName,source,options,error);
#else
        MxMotionExt::MotionModelRecord::Run run;
        const bool ok=solvedRun(m_scenarioId,run,error) &&
            MotionOcc::exportNativeLoads(fileName,*run.input,*run.result,source,options,error);
#endif
        if (!ok) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),tr("提示"),error);
            return;
        }
        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir=QFileInfo(fileName).absolutePath();

        mFramelessMessageBox::information(MxMotionExt::motionDialogParent(this), tr("提示"),
            tr("载荷导出完成：已写入 %1 帧到\n%2")
                .arg(frameCount)
                .arg(QDir::toNativeSeparators(fileName)));
    }

    void mMotionLoadExportPanel::refreshSourceObjects()
    {
        if (!m_comboSourceId)
            return;

        m_comboSourceId->clear();
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        auto modelData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()));
        switch (getCurrentSourceType()) {
        case MechMotionData::CurveSourceType::Joint: {
            auto& manager = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
            for (int id : manager.getAllIDs()) {
                auto* data = manager.getData(id);
                if (data) m_comboSourceId->addItem(data->getName(), id);
            }
            break;
        }
        case MechMotionData::CurveSourceType::Coupling: {
            auto& manager = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionCouplingManager>(Physical_MotionCoupling);
            for (int id : manager.getAllIDs()) {
                auto* data = manager.getData(id);
                if (data) m_comboSourceId->addItem(data->getName(), id);
            }
            break;
        }
        case MechMotionData::CurveSourceType::Drive: {
            auto& manager = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionDriveManager>(Physical_MotionDrive);
            for (int id : manager.getAllIDs()) {
                auto* data = manager.getData(id);
                if (data) m_comboSourceId->addItem(data->getName(), id);
            }
            break;
        }
        default:
            break;
        }
    }

    void mMotionLoadExportPanel::refreshResultState()
    {
        const bool hasScenario = getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData()) && m_scenarioId >= 0;
        int maxFrame = 0;
        bool hasResult = false;
        if (hasScenario) {
            auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
                Physical_MotionScenario).getData(m_scenarioId);
            hasResult = scenario && scenario->hasResult()
                && scenario->getResult()->getFrameCount() > 0;
            if (hasResult)
                maxFrame = qMax(0, scenario->getResult()->getFrameCount() - 1);
        }
        m_spinFrameIndex->setRange(0, maxFrame);
        // A converged static equilibrium is one accepted frame (index 0),
        // and is a valid load history for manual CSV/BDF export. The case
        // selector reports if that history contains no internal extrema.
        m_btnExport->setEnabled(hasResult);
        m_casePage.btnExport->setEnabled(hasResult);
        m_syncPage.btnExport->setEnabled(hasResult);
    }

    MechMotionData::CurveSourceType mMotionLoadExportPanel::getCurrentSourceType() const
    {
        switch (m_comboSourceType->currentIndex()) {
        case 1:
            return MechMotionData::CurveSourceType::Coupling;
        case 2:
            return MechMotionData::CurveSourceType::Drive;
        default:
            return MechMotionData::CurveSourceType::Joint;
        }
    }

    // ==================== 特征工况导出 ====================

    void mMotionLoadExportPanel::refreshBodies()
    {
        auto fill = [this](CasePageCtx& ctx) {
            const QSignalBlocker blocker(ctx.comboBody);
            ctx.comboBody->clear();
            if (getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData())) {
                auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                    ->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
                for (int id : bodyMgr.getAllIDs()) {
                    auto* body = bodyMgr.getData(id);
                    if (body)
                        ctx.comboBody->addItem(body->getName(), id);
                }
            }
            refreshJointChecks(ctx);
        };
        fill(m_casePage);
        fill(m_syncPage);
    }

    void mMotionLoadExportPanel::refreshJointChecks(CasePageCtx& ctx)
    {
        // 清空旧复选框
        QLayoutItem* item;
        while ((item = ctx.jointCheckLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }
        ctx.jointChecks.clear();

        // 清空旧几何面拾取行（切换运动体后副集合变化，拾取行随之重建；
        // 清理方式与导入面板 refreshJointRows 同款：removeAll 只移除布局项，控件显式 deleteLater）
        if (ctx.faceSection) {
            ctx.faceSection->removeAll();
            for (auto it = ctx.jointFacePicks.begin(); it != ctx.jointFacePicks.end(); ++it) {
                if (it.value() && it.value()->widget())
                    it.value()->widget()->deleteLater();
            }
            ctx.jointFacePicks.clear();
        }

        const int bodyId = ctx.comboBody->currentData().toInt();
        if (bodyId >= 0 && getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData()))
        {
            auto& jointMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                ->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
            for (int jid : jointMgr.getAllIDs()) {
                auto* joint = jointMgr.getData(jid);
                if (!joint)
                    continue;
                if (mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody) != bodyId
                    && mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody) != bodyId)
                    continue;
                QCheckBox* chk = new QCheckBox(
                    QString("%1（%2）").arg(joint->getName(), joint->getTypeName()),
                    ctx.jointCheckArea);
                chk->setChecked(true);
                connect(chk, &QCheckBox::toggled, this, [this](bool) { highlightSelection(); });
                ctx.jointCheckLayout->addWidget(chk);
                ctx.jointChecks.insert(jid, chk);

                // 同一副一行的几何面拾取器（免导入生成用，同导入面板控件）
                if (ctx.faceSection) {
                    auto* facePick = mGeneralPickUp::createMorePickWidget(CBRed);
                    facePick->setDefultTip(QStringLiteral("几何面"));
                    facePick->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
                    ctx.faceSection->addRow(new PanelLabel(joint->getName() + QStringLiteral(":")), facePick->widget());
                    ctx.jointFacePicks.insert(jid, facePick);
                }
            }
        }
        ctx.jointCheckLayout->addStretch();

        // 运动副数量随所选运动体增减，折叠区内容高度需要重算，否则截断或留白
        if (ctx.sourceSection)
            ctx.sourceSection->refreshLayout();
        if (ctx.faceSection)
            ctx.faceSection->refreshLayout();

        // 体/勾选变化后联动视口高亮（体部件 + 勾选副符号）
        highlightSelection();
    }

    bool mMotionLoadExportPanel::collectCaseJoints(const CasePageCtx& ctx, QVector<JointSel>& out, QString& error)
    {
        out.clear();
        for (auto it = ctx.jointChecks.begin(); it != ctx.jointChecks.end(); ++it) {
            if (!it.value()->isChecked())
                continue;
            const int jid = it.key();
            auto& jointMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                ->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
            auto* joint = jointMgr.getData(jid);
            if (!joint)
                continue;
            JointSel sel;
            sel.jointId = jid;
            sel.jointName = joint->getName();
            sel.jointType = joint->getTypeName();
            sel.actionBodyId = mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody);
            sel.baseBodyId = mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody);
            out.push_back(sel);
        }
        if (out.isEmpty()) {
            error = QStringLiteral("请至少勾选一个运动副。");
            return false;
        }
        return true;
    }

    void mMotionLoadExportPanel::onExportCaseClicked()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || m_scenarioId < 0)
            return;
        const bool synchronized = (m_comboExportMode->currentIndex() == 2);
        CasePageCtx* ctx = currentCasePage();
        if (!ctx)
            return;
        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(m_scenarioId);
        if (!scenario || !scenario->hasResult()) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("当前方案没有求解结果，无法导出工况。"));
            return;
        }

        const bool autoGenerate = ctx->chkAutoGenerate && ctx->chkAutoGenerate->isChecked();
        // JSON 是否落盘由用户选择：直接生成时可通过复选框关掉 JSON 导出（连文件对话框都不弹）
        const bool writeJson = !autoGenerate || !ctx->chkExportJson || ctx->chkExportJson->isChecked();

        QString fileName;
        if (writeJson) {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo(defaultDir).exists())
                defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();

            const QString defaultName = QString("%1/%2%3_loadcases.json")
                .arg(defaultDir, scenario->getName(), synchronized ? "_sync" : "");
            fileName = QFileDialog::getSaveFileName(
                this, synchronized ? tr("导出连杆同步工况") : tr("导出特征工况"),
                defaultName, tr("LoadCase JSON(*.json)"));
            if (fileName.isEmpty())
                return;
            if (QFileInfo(fileName).suffix().isEmpty())
                fileName += ".json";
        }

        QString error;
        int nGenCases = 0, nGenLoads = 0, nGenRbe3 = 0;
        if (!exportLoadCaseJson(fileName, synchronized, autoGenerate, writeJson, error,
                &nGenCases, &nGenLoads, &nGenRbe3)) {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), error);
            return;
        }

        // 生成统计打到信息栏（与导入面板同通道同文案），不弹窗打断
        if (autoGenerate) {
            mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("[多体载荷] 已生成 %1 个静力工况、%2 个载荷、%3 个 RBE3 耦合。")
                    .arg(nGenCases).arg(nGenLoads).arg(nGenRbe3));
        }

        if (!writeJson)
            return;   // 纯生成：无文件路径可报，结果走信息栏

        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir =
            QFileInfo(fileName).absolutePath();

        // 上报平台（平台模式下把工况 JSON 挂到 results 通道）
        reportToPlatform(QFileInfo(fileName).absoluteFilePath());

        mFramelessMessageBox::information(MxMotionExt::motionDialogParent(this), tr("提示"),
            tr("%1导出完成：\n%2")
                .arg(synchronized ? tr("连杆同步工况") : tr("特征工况"))
                .arg(QDir::toNativeSeparators(fileName)));
    }

    bool mMotionLoadExportPanel::exportLoadCaseJson(const QString& fileName, bool synchronized,
        bool autoGenerate, bool writeJson, QString& error,
        int* genCases, int* genLoads, int* genRbe3)
    {
#ifdef MX_MOTION_OCC_COMPAT
        if (!getCVM || !getCVM->buildMotionLoadCases) {
            error = QStringLiteral("当前方案的载荷工况服务未连接。");
            return false;
        }
        // No partial JSON or fictitious static cases when the separate
        // structural-model backend has not been installed in this host.
        if (autoGenerate && !getCVM->generateMotionStaticCases) {
            error = QStringLiteral("隐式静力模型生成尚未连接：此流程需要结构工况、载荷、RBE3、集合及几何面到网格的真实数据接口。当前没有创建任何静力工况或写入文件。");
            return false;
        }
#endif
        CasePageCtx* ctx = synchronized ? &m_syncPage : &m_casePage;
        QVector<JointSel> selected;
        if (!collectCaseJoints(*ctx,selected,error)) return false;
        MotionOcc::NativeLoadCaseOptions options;
        options.analysisBodyId = ctx->comboBody->currentData().toInt();
        options.peaksPerSignal = ctx->spinPeaks->value();
        options.mergeTolerance = ctx->spinMergeTol->value();
        options.synchronized = synchronized;
        options.includeBoundaryPeaks = true;
        QMap<int,QVector<int>> bindings;
        for (const auto& joint:selected) {
            options.jointIds.push_back(joint.jointId);
            if (!autoGenerate) continue;
            QVector<int> faces;
            if (auto* picker=ctx->jointFacePicks.value(joint.jointId,nullptr)) {
                const auto data=picker->getAllData();
                for (const auto& entry:data.pickedData) if (entry.first==MxFunctions::PickDataType::GeoFace)
                    for (const auto& face:entry.second) if (face.result_id>0 && !faces.contains(face.result_id))
                        faces.push_back(face.result_id);
            }
            if (faces.isEmpty()) {
                error=QStringLiteral("运动副 %1 尚未拾取几何面。").arg(joint.jointName);
                return false;
            }
            bindings.insert(joint.jointId,faces);
        }
        QJsonObject data;
#ifdef MX_MOTION_OCC_COMPAT
        if (!getCVM->buildMotionLoadCases(m_scenarioId,options,data,error)) return false;
#else
        MxMotionExt::MotionModelRecord::Run run;
        if (!solvedRun(m_scenarioId,run,error) ||
            !MotionOcc::buildNativeLoadCases(*run.input,*run.result,options,data,error)) return false;
#endif
        if (!MotionOcc::normalizeNativeCaseDocument(data,error)) return false;
        QSaveFile pending(fileName);
        if (writeJson) {
            const auto payload=QJsonDocument(data).toJson(QJsonDocument::Indented);
            if (!pending.open(QIODevice::WriteOnly) || pending.write(payload)!=payload.size()) {
                error=QStringLiteral("无法写入工况文件。%1").arg(pending.errorString());
                return false;
            }
        }
        if (autoGenerate) {
#ifdef MX_MOTION_OCC_COMPAT
            if (!getCVM->generateMotionStaticCases(data,bindings,error,genCases,genLoads,genRbe3)) return false;
#else
            using Gen=mMotionLoadCaseGenerator;
            QVector<Gen::GenJoint> joints;
            QVector<Gen::GenCase> cases;
            for (const auto& value:data["joints"].toArray()) {
                const auto j=value.toObject();
                const auto p=j["actionPoint"].toArray();
                joints.push_back({j["id"].toInt(),j["name"].toString(),
                                  QVector3D(p.at(0).toDouble(),p.at(1).toDouble(),p.at(2).toDouble())});
            }
            for (const auto& value:data["cases"].toArray()) {
                const auto c=value.toObject();
                Gen::GenCase lc{c["name"].toString(),c["timeSeconds"].toDouble(),{}};
                for (const auto& load:c["loads"].toArray()) {
                    const auto l=load.toObject();
                    const auto q=l["components"].toObject();
                    lc.loads.push_back({l["jointId"].toInt(),
                        QVector3D(q["FX"].toDouble(),q["FY"].toDouble(),q["FZ"].toDouble()),
                        QVector3D(q["TX"].toDouble(),q["TY"].toDouble(),q["TZ"].toDouble())});
                }
                cases.push_back(lc);
            }
            if (!Gen::generate(joints,cases,bindings,error,genCases,genLoads,genRbe3)) return false;
#endif
        }
        if (writeJson && !pending.commit()) {
            error=(autoGenerate?QStringLiteral("已创建静力工况，文件未保存。"):QStringLiteral("工况文件未保存。"))+
                  pending.errorString();
            return false;
        }
        return true;
    }

    void mMotionLoadExportPanel::reportToPlatform(const QString& filePath)
    {
        // 仅平台模式下桥接才真正发消息；独立运行时桥接内部 no-op。
        emit MxMotionExt::MotionWorkbenchSignals::instance()->mpcommLoadCaseExported(filePath);
    }
}
