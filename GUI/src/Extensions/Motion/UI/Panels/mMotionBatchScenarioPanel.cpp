#pragma execution_character_set("utf-8")

#include "mMotionBatchScenarioPanel.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionSolver.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mCurveWindow.h"
#include "mDockLayoutManager.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mPlotView.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>

using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        ModelData::mModelData* activeBatchModel()
        {
            auto* mgr = MechPreData::mViewportModelManager::getInstance();
            auto* vm = mgr ? mgr->getCurrentViewportModel() : nullptr;
            return vm ? vm->getModelData() : nullptr;
        }

        bool isSilentBatchUi()
        {
            return qApp && qApp->property("mxmotion_silent_ui").toBool();
        }

        void logBatchMsg(const QString& msg, bool isErr = false)
        {
            emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(msg, isErr);
        }

        void styleBatchCompactButton(QPushButton* btn, bool primary = false, int minW = 36)
        {
            if (!btn)
                return;
            const int h = UiMetrics::controlHeight();
            const int r = UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minW);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            if (primary)
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width: auto; min-width: 0px; background-color: %1; color: #FFFFFF; border: 1px solid %1; "
                    "border-radius: %2px; padding: 0px 6px; font-weight: 600; min-height: %3px; max-height: %3px; }"
                    "QPushButton:hover { opacity: 0.92; }"
                    "QPushButton:disabled { background-color: %4; color: %5; border-color: %4; }")
                    .arg(UiPalette::focusHex()).arg(r).arg(h)
                    .arg(UiPalette::borderHex(), UiPalette::disabledHex()));
            }
            else
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width: auto; min-width: 0px; background-color: %1; color: %2; border: 1px solid %3; "
                    "border-radius: %4px; padding: 0px 4px; min-height: %5px; max-height: %5px; }"
                    "QPushButton:hover { background-color: %6; border-color: %7; }"
                    "QPushButton:disabled { color: %8; border-color: %3; }")
                    .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex())
                    .arg(r).arg(h)
                    .arg(UiPalette::hoverHex(), UiPalette::focusHex(), UiPalette::disabledHex()));
            }
        }

        void styleBatchTable(QTableWidget* tbl, int minH, int maxH)
        {
            const int rowH = UiMetrics::controlHeight();
            tbl->setMinimumWidth(56);
            tbl->setMinimumHeight(minH);
            tbl->setMaximumHeight(maxH);
            tbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            tbl->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            tbl->setSelectionMode(QAbstractItemView::SingleSelection);
            tbl->verticalHeader()->setVisible(false);
            tbl->verticalHeader()->setDefaultSectionSize(rowH);
            tbl->horizontalHeader()->setFixedHeight(rowH);
            tbl->horizontalHeader()->setHighlightSections(false);
            tbl->horizontalHeader()->setStretchLastSection(true);
            tbl->setStyleSheet(QStringLiteral(
                "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; gridline-color: %3; }"
                "QHeaderView::section { background-color: %4; color: %2; border: none; border-right: 1px solid %3; "
                "border-bottom: 1px solid %3; padding: 0px 4px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiPalette::headerHex()));
        }

        QString analysisTypeCnLabel(const QString& code)
        {
            if (code == QLatin1String("Kinematic")) return QStringLiteral("运动学");
            if (code == QLatin1String("QuasiStatic")) return QStringLiteral("准静态");
            if (code == QLatin1String("Static")) return QStringLiteral("静力平衡");
            if (code == QLatin1String("PreloadedDynamics")) return QStringLiteral("预载动力学");
            return QStringLiteral("动力学");
        }

        QString friendlyEntityLabel(const MxMotionExt::MotionModelRecord& rec, const QString& sourceType, int sourceId)
        {
            const QJsonObject ent = rec.extDoc.entity(sourceType, sourceId);
            const QString nm = ent.value(QStringLiteral("name")).toString().trimmed();
            QString prefix = sourceType;
            if (sourceType == QLatin1String("bodies")) prefix = QStringLiteral("构件");
            else if (sourceType == QLatin1String("joints")) prefix = QStringLiteral("运动副");
            else if (sourceType == QLatin1String("drives")) prefix = QStringLiteral("驱动");
            else if (sourceType == QLatin1String("sensors")) prefix = QStringLiteral("传感器");
            else if (sourceType == QLatin1String("springs")) prefix = QStringLiteral("弹簧");
            else if (sourceType == QLatin1String("electricMotors")) prefix = QStringLiteral("伺服电机");
            else if (sourceType == QLatin1String("inverters")) prefix = QStringLiteral("驱动器");
            else if (sourceType == QLatin1String("hydraulicCylinders")) prefix = QStringLiteral("液压缸");
            else if (sourceType == QLatin1String("ehaActuators")) prefix = QStringLiteral("电液EHA");
            else if (sourceType == QLatin1String("emaActuators")) prefix = QStringLiteral("机电EMA");
            else if (sourceType == QLatin1String("cosimInputs")) prefix = QStringLiteral("协同输入");
            else if (sourceType == QLatin1String("cosimOutputs")) prefix = QStringLiteral("协同输出");
            return nm.isEmpty()
                ? QStringLiteral("%1 %2").arg(prefix).arg(sourceId)
                : QStringLiteral("[%1 %2] %3").arg(prefix).arg(sourceId).arg(nm);
        }

        QColor paletteColorForIndex(int idx)
        {
            static const QColor kColors[] = {
                QColor(37, 99, 235),
                QColor(220, 38, 38),
                QColor(22, 163, 74),
                QColor(217, 119, 6),
                QColor(147, 51, 234),
                QColor(8, 145, 178),
                QColor(190, 24, 93),
                QColor(79, 70, 229)
            };
            return kColors[std::abs(idx) % 8];
        }
    } // namespace

    mMotionBatchScenarioPanel::mMotionBatchScenarioPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setMinimumWidth(48);
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        // ==================== 1. 工况库与批量排队求解 ====================
        FoldSection* foldQueue = new FoldSection(QStringLiteral("工况库与批量求解队列"), this);

        m_cmbCloneMode = new QComboBox(foldQueue);
        m_cmbCloneMode->addItem(QStringLiteral("运动学分析工况"), QStringLiteral("Kinematic"));
        m_cmbCloneMode->addItem(QStringLiteral("动力学瞬态工况"), QStringLiteral("Dynamic"));
        m_cmbCloneMode->addItem(QStringLiteral("准静态序列工况"), QStringLiteral("QuasiStatic"));
        m_cmbCloneMode->addItem(QStringLiteral("预载后动力学工况"), QStringLiteral("PreloadedDynamics"));
        m_cmbCloneMode->addItem(QStringLiteral("静力平衡校核工况"), QStringLiteral("Static"));
        MxMotionExt::makeComboCompactShrinkable(m_cmbCloneMode, 4);
        m_cmbCloneMode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbCloneMode->setMinimumWidth(48);
        m_cmbCloneMode->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldQueue->addRow(new PanelLabel(QStringLiteral("派生类型:")), m_cmbCloneMode);

        auto* topRowHost = new QWidget(foldQueue);
        topRowHost->setMinimumWidth(0);
        topRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* topRow = new QHBoxLayout(topRowHost);
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->setSpacing(4);
        m_btnSelectAll = new QPushButton(QStringLiteral("全选"), topRowHost);
        m_btnCloneKinematic = new QPushButton(QStringLiteral("派生新工况"), topRowHost);
        styleBatchCompactButton(m_btnSelectAll, false, 34);
        styleBatchCompactButton(m_btnCloneKinematic, false, 48);
        m_btnCloneKinematic->setToolTip(QStringLiteral("基于当前所选方案复制生成一套新的对比工况方案"));
        topRow->addWidget(m_btnSelectAll, 1);
        topRow->addWidget(m_btnCloneKinematic, 2);
        foldQueue->addRow(topRowHost);

        m_tblScenarios = new QTableWidget(0, 4, foldQueue);
        m_tblScenarios->setToolTip(QStringLiteral("勾选多个工况后可批量求解并同屏对比。"));
        styleBatchTable(m_tblScenarios, 138, 195);
        m_tblScenarios->setHorizontalHeaderLabels({
            QStringLiteral("工况方案"),
            QStringLiteral("模式"),
            QStringLiteral("时长/步长"),
            QStringLiteral("状态")
        });
        m_tblScenarios->setColumnWidth(0, 96);
        m_tblScenarios->setColumnWidth(1, 56);
        m_tblScenarios->setColumnWidth(2, 68);
        foldQueue->addRow(m_tblScenarios);

        m_btnRunBatch = new QPushButton(QStringLiteral("批量排队求解勾选工况"), foldQueue);
        styleBatchCompactButton(m_btnRunBatch, true, 48);
        m_btnRunBatch->setToolTip(QStringLiteral("对所有已勾选工况方案依次执行求解并将各自完整结果归档至模型记录"));
        foldQueue->addRow(m_btnRunBatch);

        m_barBatch = new QProgressBar(foldQueue);
        m_barBatch->setRange(0, 100);
        m_barBatch->setValue(0);
        m_barBatch->setFixedHeight(14);
        m_barBatch->setMinimumWidth(48);
        m_barBatch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_barBatch->setVisible(false);
        foldQueue->addRow(m_barBatch);

        m_lblBatchStatus = new QLabel(QStringLiteral("就绪"), foldQueue);
        m_lblBatchStatus->setMinimumWidth(44);
        m_lblBatchStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblBatchStatus->setStyleSheet(QStringLiteral("color: %1;").arg(UiPalette::mutedHex()));
        foldQueue->addRow(m_lblBatchStatus);

        m_mainLayout->addWidget(foldQueue);

        // ==================== 2. 多工况结果曲线同屏叠加对比 ====================
        m_foldCompare = new FoldSection(QStringLiteral("多工况结果对比与极值统计"), this);

        m_cmbCompareChannel = new QComboBox(m_foldCompare);
        MxMotionExt::makeComboCompactShrinkable(m_cmbCompareChannel, 4);
        m_cmbCompareChannel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbCompareChannel->setMinimumWidth(48);
        m_cmbCompareChannel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_foldCompare->addRow(new PanelLabel(QStringLiteral("对比通道:")), m_cmbCompareChannel);

        m_btnPlotOverlay = new QPushButton(QStringLiteral("同屏叠加对比所选工况曲线"), m_foldCompare);
        styleBatchCompactButton(m_btnPlotOverlay, true, 48);
        m_foldCompare->addRow(m_btnPlotOverlay);

        m_tblCompareStats = new QTableWidget(0, 5, m_foldCompare);
        styleBatchTable(m_tblCompareStats, 124, 180);
        m_tblCompareStats->setHorizontalHeaderLabels({
            QStringLiteral("工况"),
            QStringLiteral("最小值"),
            QStringLiteral("最大值"),
            QStringLiteral("均值"),
            QStringLiteral("有效值RMS")
        });
        m_tblCompareStats->setColumnWidth(0, 82);
        m_tblCompareStats->setColumnWidth(1, 56);
        m_tblCompareStats->setColumnWidth(2, 56);
        m_tblCompareStats->setColumnWidth(3, 54);
        m_foldCompare->addRow(m_tblCompareStats);

        auto* expRowHost = new QWidget(m_foldCompare);
        expRowHost->setMinimumWidth(0);
        expRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* expRow = new QHBoxLayout(expRowHost);
        expRow->setContentsMargins(0, 0, 0, 0);
        expRow->setSpacing(4);
        m_btnExportChart = new QPushButton(QStringLiteral("导出对比图..."), expRowHost);
        m_btnExportCsv = new QPushButton(QStringLiteral("导出统计CSV..."), expRowHost);
        styleBatchCompactButton(m_btnExportChart, false, 40);
        styleBatchCompactButton(m_btnExportCsv, false, 40);
        expRow->addWidget(m_btnExportChart, 1);
        expRow->addWidget(m_btnExportCsv, 1);
        m_foldCompare->addRow(expRowHost);

        m_mainLayout->addWidget(m_foldCompare);
        m_mainLayout->addStretch();

        connect(m_btnSelectAll, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_selectAllScenarios);
        connect(m_btnCloneKinematic, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_cloneQuickVariant);
        connect(m_btnRunBatch, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_runBatchSolveClicked);
        connect(m_btnPlotOverlay, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_overlayComparisonClicked);
        connect(m_btnExportChart, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_exportComparisonChartClicked);
        connect(m_btnExportCsv, &QPushButton::clicked, this, &mMotionBatchScenarioPanel::slot_exportSummaryCsvClicked);
    }

    void mMotionBatchScenarioPanel::openBatchPanel(int modePage)
    {
        setEditing(true);
        refreshFromActiveModel();
        if (m_foldCompare)
            m_foldCompare->setExpanded(true);
        if (modePage == 1 && m_cmbCompareChannel && m_cmbCompareChannel->count() > 0)
            compareChannelAcrossScenarios();
    }

    void mMotionBatchScenarioPanel::refreshFromActiveModel()
    {
        if (!m_tblScenarios)
            return;
        ModelData::mModelData* md = activeBatchModel();
        if (!md)
        {
            m_tblScenarios->setRowCount(0);
            return;
        }
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        QSet<int> prevChecked;
        for (int r = 0; r < m_tblScenarios->rowCount(); ++r)
        {
            if (auto* it = m_tblScenarios->item(r, 0))
            {
                if (it->checkState() == Qt::Checked && it->data(Qt::UserRole).isValid())
                    prevChecked.insert(it->data(Qt::UserRole).toInt());
            }
        }

        const auto ids = rec.scenarios.getAllIDs();
        m_tblScenarios->setRowCount(static_cast<int>(ids.size()));
        int row = 0;
        for (int sid : ids)
        {
            const auto* sc = rec.scenarios.getData(sid);
            const QJsonObject scJson = rec.extDoc.entity(QStringLiteral("scenarios"), sid);
            const QString nm = sc ? sc->getName() : QStringLiteral("求解方案_%1").arg(sid);
            const QString aType = scJson.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
            const double endT = sc ? sc->getEndTime() : scJson.value(QStringLiteral("endTime")).toDouble(1.0);
            const double dt = sc ? sc->getStepSize() : scJson.value(QStringLiteral("stepSize")).toDouble(0.01);

            auto* nameIt = new QTableWidgetItem(nm);
            nameIt->setData(Qt::UserRole, sid);
            nameIt->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            nameIt->setCheckState((prevChecked.isEmpty() || prevChecked.contains(sid)) ? Qt::Checked : Qt::Unchecked);
            m_tblScenarios->setItem(row, 0, nameIt);

            auto* modeIt = new QTableWidgetItem(analysisTypeCnLabel(aType));
            modeIt->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_tblScenarios->setItem(row, 1, modeIt);

            auto* timeIt = new QTableWidgetItem(QStringLiteral("%1s / %2s").arg(endT, 0, 'g', 4).arg(dt, 0, 'g', 4));
            timeIt->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_tblScenarios->setItem(row, 2, timeIt);

            QString stStr = QStringLiteral("待求解");
            if (rec.solvedResults.count(sid) && rec.solvedResults.at(sid) && !rec.solvedResults.at(sid)->frames.empty())
            {
                const int nF = static_cast<int>(rec.solvedResults.at(sid)->frames.size());
                if (m_lastSolveMs.count(sid))
                    stStr = QStringLiteral("已解(%1帧,%2ms)").arg(nF).arg(m_lastSolveMs.at(sid));
                else
                    stStr = QStringLiteral("已解(%1帧)").arg(nF);
            }
            auto* stIt = new QTableWidgetItem(stStr);
            stIt->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_tblScenarios->setItem(row, 3, stIt);
            ++row;
        }

        rebuildChannelCandidates();
    }

    void mMotionBatchScenarioPanel::rebuildChannelCandidates()
    {
        if (!m_cmbCompareChannel)
            return;
        const QString prevKey = m_cmbCompareChannel->currentData().toString();
        m_cmbCompareChannel->clear();

        ModelData::mModelData* md = activeBatchModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);

        QSet<QString> seenKeys;
        auto scanScenario = [&](const MotionOcc::RigidResult& sr, bool sensorsFirst) {
            for (const auto& ch : sr.channels)
            {
                const bool isPriority = (ch.sourceType == QLatin1String("sensors")
                                         || ch.sourceType == QLatin1String("electricMotors")
                                         || ch.sourceType == QLatin1String("drives")
                                         || ch.sourceType == QLatin1String("joints")
                                         || ch.sourceType == QLatin1String("cosimOutputs"));
                if (sensorsFirst != isPriority)
                    continue;
                const int compCnt = std::max(1, ch.components);
                for (int c = 0; c < compCnt; ++c)
                {
                    if (ch.values.size() < static_cast<std::size_t>((c + 1)))
                        continue;
                    const QString key = QStringLiteral("%1:%2:%3:%4")
                                            .arg(ch.sourceType).arg(ch.sourceId).arg(ch.variable).arg(c);
                    if (seenKeys.contains(key))
                        continue;
                    seenKeys.insert(key);

                    static const char* const kAxis[] = {"X", "Y", "Z", "W"};
                    const QString compSuffix = (compCnt > 1 && c < 4)
                        ? QStringLiteral(".%1").arg(QLatin1String(kAxis[c]))
                        : (compCnt > 1 ? QStringLiteral("[%1]").arg(c) : QString());
                    const QString unitPart = ch.unit.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(ch.unit);
                    const QString label = QStringLiteral("%1 - %2%3%4")
                                              .arg(friendlyEntityLabel(rec, ch.sourceType, ch.sourceId),
                                                   ch.variable, compSuffix, unitPart);
                    m_cmbCompareChannel->addItem(label, key);
                }
            }
        };

        for (const auto& kv : rec.solvedResults)
            if (kv.second) scanScenario(*kv.second, true);
        for (const auto& kv : rec.solvedResults)
            if (kv.second) scanScenario(*kv.second, false);

        const int restoreIdx = m_cmbCompareChannel->findData(prevKey);
        if (restoreIdx >= 0)
            m_cmbCompareChannel->setCurrentIndex(restoreIdx);
    }

    QVector<int> mMotionBatchScenarioPanel::checkedScenarioIds() const
    {
        QVector<int> out;
        if (!m_tblScenarios)
            return out;
        for (int r = 0; r < m_tblScenarios->rowCount(); ++r)
        {
            if (const auto* it = m_tblScenarios->item(r, 0))
            {
                if (it->checkState() == Qt::Checked && it->data(Qt::UserRole).isValid())
                {
                    const int sid = it->data(Qt::UserRole).toInt();
                    if (sid > 0)
                        out.push_back(sid);
                }
            }
        }
        return out;
    }

    int mMotionBatchScenarioPanel::cloneScenarioWithOverrides(int baseScenarioId,
                                                              const QString& newName,
                                                              const QString& analysisType,
                                                              double endTimeSec,
                                                              double stepSizeSec)
    {
        ModelData::mModelData* md = activeBatchModel();
        if (!md)
            return -1;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        if (baseScenarioId <= 0 || !rec.scenarios.getData(baseScenarioId))
        {
            const auto all = rec.scenarios.getAllIDs();
            if (all.empty())
                return -1;
            baseScenarioId = all.front();
        }

        const auto* src = rec.scenarios.getData(baseScenarioId);
        const QJsonObject srcJson = rec.extDoc.entity(QStringLiteral("scenarios"), baseScenarioId);
        const int newId = rec.scenarios.createID();
        const QString finalName = newName.trimmed().isEmpty()
            ? rec.createMotionName(Physical_MotionScenario, QStringLiteral("%1_%2").arg(src->getName(), analysisTypeCnLabel(analysisType)))
            : rec.createMotionName(Physical_MotionScenario, newName.trimmed());

        auto* cloned = new mMotionScenario(newId, finalName);
        cloned->setEndTime(endTimeSec > 0.0 ? endTimeSec : src->getEndTime());
        cloned->setStepSize(stepSizeSec > 0.0 ? stepSizeSec : src->getStepSize());
        cloned->setGravity(src->getGravity());
        cloned->setUsePreset(src->getUsePreset());
        cloned->setPresetMode(src->getPresetMode());
        cloned->setIntegratorType(src->getIntegratorType());
        cloned->setSolverType(src->getSolverType());
        for (const auto& req : src->getCurveRequests())
            cloned->addCurveRequest(req);
        rec.scenarios.addData(cloned);

        MxMotionExt::syncRecordToDocument(md, rec);
        QJsonObject extPatch = srcJson;
        extPatch.remove(QStringLiteral("id"));
        extPatch.insert(QStringLiteral("name"), finalName);
        if (!analysisType.trimmed().isEmpty())
            extPatch.insert(QStringLiteral("analysisType"), analysisType.trimmed());
        if (endTimeSec > 0.0)
            extPatch.insert(QStringLiteral("endTime"), endTimeSec);
        if (stepSizeSec > 0.0)
            extPatch.insert(QStringLiteral("stepSize"), stepSizeSec);
        MxMotionExt::setRecordExtensionFields(md, rec, QStringLiteral("scenarios"), newId, extPatch);

        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, newId);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
        refreshFromActiveModel();
        return newId;
    }

    bool mMotionBatchScenarioPanel::runBatchSolve(const QVector<int>& explicitScenarioIds,
                                                  int* outSolvedCount,
                                                  QString* outError)
    {
        QString localErr;
        QString& err = outError ? *outError : localErr;
        err.clear();
        if (outSolvedCount)
            *outSolvedCount = 0;

        if (m_busy.load())
        {
            err = QStringLiteral("当前已有批量求解任务正在运行。");
            return false;
        }

        ModelData::mModelData* md = activeBatchModel();
        if (!md)
        {
            err = QStringLiteral("当前没有活动视口模型。");
            return false;
        }
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        QVector<int> targets = explicitScenarioIds.isEmpty() ? checkedScenarioIds() : explicitScenarioIds;
        if (targets.isEmpty())
        {
            for (int sid : rec.scenarios.getAllIDs())
                targets.push_back(sid);
        }
        if (targets.isEmpty())
        {
            err = QStringLiteral("当前模型没有可求解的工况方案。");
            return false;
        }

        m_busy.store(true);
        if (m_barBatch)
        {
            m_barBatch->setValue(0);
            m_barBatch->setVisible(true);
        }

        int solvedCnt = 0;
        QStringList failedDetails;

        for (int idx = 0; idx < targets.size(); ++idx)
        {
            const int sid = targets[idx];
            const auto* sc = rec.scenarios.getData(sid);
            const QString scName = sc ? sc->getName() : QStringLiteral("方案_%1").arg(sid);
            if (m_lblBatchStatus)
                m_lblBatchStatus->setText(QStringLiteral("正在批量求解 (%1/%2)：%3...")
                                              .arg(idx + 1).arg(targets.size()).arg(scName));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

            QElapsedTimer timer;
            timer.start();

            MotionOcc::NativeMotionInput prepared;
            QString stepErr;
            if (!MxMotionExt::prepareBaseNativeMotion(md, rec, sid, prepared, stepErr))
            {
                failedDetails.append(QStringLiteral("%1：%2").arg(scName, stepErr));
                continue;
            }

            MotionOcc::RigidResult result;
            MotionOcc::SolverCallbacks cb;
            cb.progress = [this, idx, total = targets.size()](double subFrac) {
                if (m_barBatch)
                {
                    const double globalPct = ((static_cast<double>(idx) + std::clamp(subFrac, 0.0, 1.0)) / std::max(1, total)) * 100.0;
                    m_barBatch->setValue(std::clamp(static_cast<int>(globalPct), 0, 100));
                }
            };

            const auto st = MotionOcc::solveNativeMotion(prepared, result, stepErr, cb);
            if (st != MotionOcc::SolveStatus::Completed)
            {
                failedDetails.append(QStringLiteral("%1：%2").arg(scName, stepErr));
                continue;
            }

            m_lastSolveMs[sid] = timer.elapsed();
            MxMotionExt::syncSolvedResultToScenario(md, rec, sid, prepared, result);
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, sid);
            emit MxMotionExt::MotionWorkbenchSignals::instance()->solveFinishedSig(sid, true);
            ++solvedCnt;
            logBatchMsg(QStringLiteral("[批量工况] 工况 %1 求解完成：%2 帧，耗时 %3 ms。")
                            .arg(scName).arg(result.frames.size()).arg(m_lastSolveMs[sid]));
        }

        if (m_barBatch)
        {
            m_barBatch->setValue(100);
            m_barBatch->setVisible(false);
        }
        m_busy.store(false);
        refreshFromActiveModel();

        if (outSolvedCount)
            *outSolvedCount = solvedCnt;

        if (!failedDetails.isEmpty())
        {
            err = failedDetails.join(QStringLiteral("；"));
            if (m_lblBatchStatus)
                m_lblBatchStatus->setText(QStringLiteral("批量完成 %1/%2 个工况（部分未通过）").arg(solvedCnt).arg(targets.size()));
            return solvedCnt > 0 && explicitScenarioIds.isEmpty() ? false : false;
        }

        if (m_lblBatchStatus)
            m_lblBatchStatus->setText(QStringLiteral("批量求解全部完成：共 %1 个工况就绪").arg(solvedCnt));
        return solvedCnt == targets.size();
    }

    bool mMotionBatchScenarioPanel::compareChannelAcrossScenarios(const QString& channelKey,
                                                                  const QVector<int>& explicitScenarioIds,
                                                                  int* outPlottedCount,
                                                                  QString* outError)
    {
        QString localErr;
        QString& err = outError ? *outError : localErr;
        err.clear();
        if (outPlottedCount)
            *outPlottedCount = 0;

        ModelData::mModelData* md = activeBatchModel();
        if (!md)
        {
            err = QStringLiteral("当前没有活动视口模型。");
            return false;
        }
        auto& rec = MxMotionExt::mxMotionRecord(md);

        QString key = channelKey.trimmed();
        if (key.isEmpty() && m_cmbCompareChannel && m_cmbCompareChannel->currentIndex() >= 0)
            key = m_cmbCompareChannel->currentData().toString();
        if (key.isEmpty())
        {
            rebuildChannelCandidates();
            if (m_cmbCompareChannel && m_cmbCompareChannel->count() > 0)
                key = m_cmbCompareChannel->itemData(0).toString();
        }
        const QStringList parts = key.split(QLatin1Char(':'));
        if (parts.size() < 4)
        {
            err = QStringLiteral("未找到可对比的求解结果通道，请先完成至少一个工况求解。");
            return false;
        }
        const QString wantSource = parts[0];
        const int wantId = parts[1].toInt();
        const QString wantVar = parts[2];
        const int wantComp = parts[3].toInt();

        QVector<int> targets = explicitScenarioIds.isEmpty() ? checkedScenarioIds() : explicitScenarioIds;
        if (targets.isEmpty())
        {
            for (int sid : rec.scenarios.getAllIDs())
                targets.push_back(sid);
        }

        QVector<QVector<double>> xs;
        QVector<QVector<double>> ys;
        QStringList titles;
        QVector<QColor> colors;
        QString yUnit;

        struct RowStat {
            QString scenName;
            double minV = 0.0;
            double maxV = 0.0;
            double meanV = 0.0;
            double rmsV = 0.0;
        };
        QVector<RowStat> statRows;

        for (int sid : targets)
        {
            if (!rec.solvedResults.count(sid) || !rec.solvedResults.at(sid))
                continue;
            const auto& sr = *rec.solvedResults.at(sid);
            if (sr.frames.empty())
                continue;

            const MotionOcc::ResultChannel* matched = nullptr;
            for (const auto& ch : sr.channels)
            {
                if (ch.sourceType == wantSource && ch.sourceId == wantId && ch.variable == wantVar)
                {
                    matched = &ch;
                    break;
                }
            }
            if (!matched)
                continue;

            const int compCnt = std::max(1, matched->components);
            if (wantComp < 0 || wantComp >= compCnt)
                continue;

            const std::size_t nFrames = sr.frames.size();
            const std::size_t avail = matched->values.size() / static_cast<std::size_t>(compCnt);
            const std::size_t count = std::min(nFrames, avail);
            if (count == 0)
                continue;

            QVector<double> tVec;
            QVector<double> yVec;
            tVec.reserve(static_cast<int>(count));
            yVec.reserve(static_cast<int>(count));

            double minV = 1.0e300, maxV = -1.0e300, sumV = 0.0, sumSq = 0.0;
            for (std::size_t k = 0; k < count; ++k)
            {
                const double tv = sr.frames[k].seconds;
                const double yv = matched->values[k * static_cast<std::size_t>(compCnt) + static_cast<std::size_t>(wantComp)];
                if (!std::isfinite(tv) || !std::isfinite(yv))
                    continue;
                tVec.push_back(tv);
                yVec.push_back(yv);
                minV = std::min(minV, yv);
                maxV = std::max(maxV, yv);
                sumV += yv;
                sumSq += yv * yv;
            }
            if (tVec.isEmpty())
                continue;

            if (yUnit.isEmpty() && !matched->unit.isEmpty())
                yUnit = matched->unit;

            const auto* sc = rec.scenarios.getData(sid);
            const QJsonObject scJson = rec.extDoc.entity(QStringLiteral("scenarios"), sid);
            const QString aType = analysisTypeCnLabel(scJson.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic")));
            const QString scName = sc ? sc->getName() : QStringLiteral("方案_%1").arg(sid);
            const QString curveTitle = QStringLiteral("[%1|%2] %3").arg(scName, aType, wantVar);

            const QColor col = paletteColorForIndex(xs.size());
            xs.push_back(tVec);
            ys.push_back(yVec);
            titles.push_back(curveTitle);
            colors.push_back(col);

            const double denom = static_cast<double>(yVec.size());
            statRows.push_back({
                QStringLiteral("%1 (%2)").arg(scName, aType),
                minV,
                maxV,
                sumV / denom,
                std::sqrt(sumSq / denom)
            });
        }

        if (xs.isEmpty())
        {
            err = QStringLiteral("所选已解工况中均未包含通道 %1。").arg(key);
            return false;
        }

        if (m_tblCompareStats)
        {
            m_tblCompareStats->setRowCount(statRows.size());
            for (int r = 0; r < statRows.size(); ++r)
            {
                const auto& st = statRows[r];
                m_tblCompareStats->setItem(r, 0, new QTableWidgetItem(st.scenName));
                m_tblCompareStats->setItem(r, 1, new QTableWidgetItem(QString::number(st.minV, 'g', 5)));
                m_tblCompareStats->setItem(r, 2, new QTableWidgetItem(QString::number(st.maxV, 'g', 5)));
                m_tblCompareStats->setItem(r, 3, new QTableWidgetItem(QString::number(st.meanV, 'g', 5)));
                m_tblCompareStats->setItem(r, 4, new QTableWidgetItem(QString::number(st.rmsV, 'g', 5)));
            }
        }

        const QString yLabel = yUnit.isEmpty() ? wantVar : QStringLiteral("%1 (%2)").arg(wantVar, yUnit);

        m_lastOverlaySeries = {};
        m_lastOverlaySeries.chartTitle = QStringLiteral("多工况响应对比 - %1").arg(yLabel);
        m_lastOverlaySeries.xAxisTitle = QStringLiteral("时间 (s)");
        m_lastOverlaySeries.yAxisTitle = yLabel;
        m_lastOverlaySeries.xs = xs;
        m_lastOverlaySeries.ys = ys;
        m_lastOverlaySeries.titles = titles;
        m_lastOverlaySeries.colors = colors;
        m_lastOverlaySeries.showPeakAnnotations = true;

        if (auto* curveWin = mCurveWindow::getInstance())
        {
            curveWin->updateMultiCurves(xs, ys, PlotView::LineChart, titles, true, true);
            if (auto* plotView = curveWin->getPlotView())
            {
                for (int i = 0; i < titles.size(); ++i)
                {
                    PlotView::CurveSettings cs = plotView->getCurveSettings(titles[i]);
                    cs.lineColor = colors[i];
                    cs.symbolColor = colors[i];
                    plotView->setCurveStyle(titles[i], cs);
                }
                PlotView::AxisSettings xAxis = plotView->getAxisSettings(PlotView::X_Bottom);
                xAxis.title = QStringLiteral("时间 (s)");
                plotView->setAxisSettings(PlotView::X_Bottom, xAxis);

                PlotView::AxisSettings yAxis = plotView->getAxisSettings(PlotView::Y_Left);
                yAxis.title = yLabel;
                plotView->setAxisSettings(PlotView::Y_Left, yAxis);
                plotView->rescaleAxes();
            }
            if (auto* dockMgr = mDockLayoutManager::getInstance())
                dockMgr->activateDock("Curve");
        }

        if (outPlottedCount)
            *outPlottedCount = xs.size();
        return true;
    }

    bool mMotionBatchScenarioPanel::exportComparisonImage(const QString& filePath,
                                                          QSize pixelSize,
                                                          QString* outError) const
    {
        if (m_lastOverlaySeries.xs.isEmpty())
        {
            if (outError)
                *outError = QStringLiteral("请先执行一次多工况曲线同屏对比。");
            return false;
        }
        return MxMotionExt::MotionMediaExporter::exportPublicationSeriesToFile(filePath, m_lastOverlaySeries, pixelSize, outError);
    }

    bool mMotionBatchScenarioPanel::exportComparisonSummaryCsv(const QString& filePath, QString* outError) const
    {
        if (!m_tblCompareStats || m_tblCompareStats->rowCount() == 0)
        {
            if (outError)
                *outError = QStringLiteral("当前尚无多工况对比统计数据。");
            return false;
        }
        QDir().mkpath(QFileInfo(filePath).absolutePath());
        QSaveFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            if (outError)
                *outError = QStringLiteral("无法写入 CSV 文件：%1").arg(filePath);
            return false;
        }
        QString csv = QStringLiteral("\xEF\xBB\xBF工况方案,最小值,最大值,均值,有效值RMS\n");
        for (int r = 0; r < m_tblCompareStats->rowCount(); ++r)
        {
            QStringList cols;
            for (int c = 0; c < 5; ++c)
            {
                QString cell = m_tblCompareStats->item(r, c) ? m_tblCompareStats->item(r, c)->text() : QString();
                cell.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                cols << QStringLiteral("\"%1\"").arg(cell);
            }
            csv += cols.join(QLatin1Char(',')) + QLatin1Char('\n');
        }
        const QByteArray utf8 = csv.toUtf8();
        if (f.write(utf8) != utf8.size() || !f.commit())
        {
            if (outError)
                *outError = QStringLiteral("保存多工况统计 CSV 失败：%1").arg(filePath);
            return false;
        }
        return true;
    }

    void mMotionBatchScenarioPanel::slot_selectAllScenarios()
    {
        if (!m_tblScenarios)
            return;
        for (int r = 0; r < m_tblScenarios->rowCount(); ++r)
        {
            if (auto* it = m_tblScenarios->item(r, 0))
                it->setCheckState(Qt::Checked);
        }
    }

    void mMotionBatchScenarioPanel::slot_cloneQuickVariant()
    {
        int baseId = -1;
        if (m_tblScenarios && m_tblScenarios->currentRow() >= 0)
        {
            if (const auto* it = m_tblScenarios->item(m_tblScenarios->currentRow(), 0))
                baseId = it->data(Qt::UserRole).isValid() ? it->data(Qt::UserRole).toInt() : -1;
        }
        const QString targetMode = m_cmbCloneMode ? m_cmbCloneMode->currentData().toString() : QStringLiteral("Kinematic");
        const int newId = cloneScenarioWithOverrides(baseId, QString(), targetMode);
        if (newId > 0)
            logBatchMsg(QStringLiteral("[工况库] 已派生新对比工况（ID=%1，模式=%2）。").arg(newId).arg(analysisTypeCnLabel(targetMode)));
    }

    void mMotionBatchScenarioPanel::slot_runBatchSolveClicked()
    {
        int solved = 0;
        QString err;
        if (!runBatchSolve({}, &solved, &err) && !err.isEmpty())
        {
            logBatchMsg(QStringLiteral("[批量工况] 部分工况求解提示：%1").arg(err), true);
            if (!isSilentBatchUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("批量工况求解"), err);
        }
        if (solved > 0)
            compareChannelAcrossScenarios();
    }

    void mMotionBatchScenarioPanel::slot_overlayComparisonClicked()
    {
        int cnt = 0;
        QString err;
        if (!compareChannelAcrossScenarios({}, {}, &cnt, &err))
        {
            logBatchMsg(QStringLiteral("[多工况对比] %1").arg(err), true);
            if (!isSilentBatchUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("多工况结果对比"), err);
            return;
        }
        logBatchMsg(QStringLiteral("[多工况对比] 已同屏叠加 %1 个工况的结果曲线并生成极值/有效值对比表。").arg(cnt));
    }

    void mMotionBatchScenarioPanel::slot_exportComparisonChartClicked()
    {
        if (m_lastOverlaySeries.xs.isEmpty())
        {
            slot_overlayComparisonClicked();
            if (m_lastOverlaySeries.xs.isEmpty())
                return;
        }
        MxMotionExt::MotionMediaExporter::exportPublicationSeriesInteractive(
            this, m_lastOverlaySeries, QStringLiteral("multi_scenario_comparison"));
    }

    void mMotionBatchScenarioPanel::slot_exportSummaryCsvClicked()
    {
        const QString defaultPath = QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/multi_scenario_summary.csv");
        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出多工况对比统计 CSV"),
            defaultPath,
            QStringLiteral("CSV 统计报表 (*.csv)"));
        if (path.trimmed().isEmpty())
            return;
        QString err;
        if (!exportComparisonSummaryCsv(path, &err))
        {
            if (!isSilentBatchUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出失败"), err);
            return;
        }
        logBatchMsg(QStringLiteral("[多工况对比] 已导出统计报表：%1").arg(path));
    }
} // namespace MechMainWindow
