#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MotionWorkbench/MxMotionWorkbench.h"

#include "MotionMediaExporter.h"
#include "MotionPostSignalAnalyzer.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

using MechMainWindow::FoldSection;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxMotionUi
{
    namespace
    {
        QString resolveValidCurveSourceCollection(const MotionOcc::NativeMotionDocument& doc,
                                                  const DiscoveredChannelInfo& ch)
        {
            static const QStringList kAllCollections = {
                QStringLiteral("bodies"), QStringLiteral("markers"), QStringLiteral("joints"),
                QStringLiteral("couplings"), QStringLiteral("drives"), QStringLiteral("bodyDrives"),
                QStringLiteral("springs"), QStringLiteral("softStops"), QStringLiteral("tensionCables"),
                QStringLiteral("vectorForces"), QStringLiteral("scalarForces"), QStringLiteral("scalarTorques"),
                QStringLiteral("threePointForces"), QStringLiteral("threePointTorques"), QStringLiteral("contacts"),
                QStringLiteral("sensors"), QStringLiteral("controllers"), QStringLiteral("autoFlexBodies"),
                QStringLiteral("importedMnfBodies"), QStringLiteral("hydraulicCylinders"),
                QStringLiteral("hydraulicMotors"), QStringLiteral("hydraulicNodes"),
                QStringLiteral("hydraulicComponents"), QStringLiteral("powerSupplies"),
                QStringLiteral("inverters"), QStringLiteral("electricMotors"),
                QStringLiteral("ehaActuators"), QStringLiteral("emaActuators")
            };
            if (kAllCollections.contains(ch.domainKey) && !doc.entity(ch.domainKey, ch.entityId).isEmpty())
                return ch.domainKey;

            auto tryList = [&](const QStringList& cols) -> QString {
                for (const QString& col : cols)
                {
                    const QJsonObject ent = doc.entity(col, ch.entityId);
                    if (!ent.isEmpty())
                    {
                        const QString nm = ent.value(QStringLiteral("name")).toString();
                        if (!nm.isEmpty() && ch.entityLabel.contains(nm))
                            return col;
                    }
                }
                for (const QString& col : cols)
                {
                    if (!doc.entity(col, ch.entityId).isEmpty())
                        return col;
                }
                return {};
            };

            if (ch.domainKey == QLatin1String("forces"))
                return tryList({QStringLiteral("vectorForces"), QStringLiteral("scalarForces"),
                                QStringLiteral("scalarTorques"), QStringLiteral("threePointForces"),
                                QStringLiteral("threePointTorques")});
            if (ch.domainKey == QLatin1String("springs"))
                return tryList({QStringLiteral("springs"), QStringLiteral("softStops"), QStringLiteral("tensionCables")});
            if (ch.domainKey == QLatin1String("joints"))
                return tryList({QStringLiteral("joints"), QStringLiteral("couplings")});
            if (ch.domainKey == QLatin1String("drives"))
                return tryList({QStringLiteral("drives"), QStringLiteral("bodyDrives")});
            if (ch.domainKey == QLatin1String("control"))
                return tryList({QStringLiteral("sensors"), QStringLiteral("controllers")});
            if (ch.domainKey == QLatin1String("flex"))
                return tryList({QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies"), QStringLiteral("bodies")});
            if (ch.domainKey == QLatin1String("multiphysics"))
                return tryList({QStringLiteral("hydraulicCylinders"), QStringLiteral("hydraulicMotors"),
                                QStringLiteral("hydraulicNodes"), QStringLiteral("hydraulicComponents"),
                                QStringLiteral("powerSupplies"), QStringLiteral("inverters"),
                                QStringLiteral("electricMotors"), QStringLiteral("ehaActuators"),
                                QStringLiteral("emaActuators")});
            return tryList(kAllCollections);
        }
    } // namespace

    void MxMotionWorkbench::setVirtualStrainGaugeProbeOverlay(bool visible,
                                                              int flexBodyId,
                                                              int nodeIdx,
                                                              const QVector3D& worldPos)
    {
        m_strainProbeVisible    = visible;
        m_strainProbeFlexBodyId = flexBodyId;
        m_strainProbeNodeIdx    = nodeIdx;
        m_strainProbeWorldPos   = worldPos;
        syncViewportSymbolsAndPostFrame();
    }

    bool MxMotionWorkbench::evaluateFlexNodeTimeSeries(int flexBodyIndex,
                                                       int zeroBasedNodeIndex,
                                                       MxMotionCore::FlexDynamicQuantity quantity,
                                                       QVector<double>& outTimesSec,
                                                       QVector<double>& outValues,
                                                       QString* outUnit,
                                                       int* outPeakFrame) const
    {
        if (!m_hasSolvedResult ||
            flexBodyIndex < 0 ||
            flexBodyIndex >= static_cast<int>(m_lastResult.flexBodies.size()) ||
            flexBodyIndex >= static_cast<int>(m_flexEvaluators.size()))
        {
            return false;
        }
        const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(flexBodyIndex)];
        const auto& ev = m_flexEvaluators[static_cast<std::size_t>(flexBodyIndex)];
        if (!ev.isValid())
            return false;

        const auto rep = ev.evaluateVirtualGauge(fb, m_lastResult.frames, quantity, zeroBasedNodeIndex);
        if (!rep.valid || rep.timeSeriesSec.size() < 2)
            return false;

        outTimesSec = rep.timeSeriesSec;
        outValues   = rep.valueSeries;
        if (outUnit)
            *outUnit = rep.unit;
        if (outPeakFrame)
            *outPeakFrame = rep.peakFrameIndex;
        return true;
    }

    void MxMotionWorkbench::openCurveConfigPanel(int scenarioId)
    {
        auto* host = MechCommon::panelHostRef();
        if (!host)
            return;

        if (scenarioId >= 0 && scenarioId != m_activeScenarioId && hasScenarioSolvedResult(scenarioId))
            activateScenarioResult(scenarioId);

        ensurePlotDockCreated();
        showCurvePlotDock(m_plotWidget ? m_plotWidget->isSpectrumMode() : false);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("函数与曲线"), false, m_host.mainWindow);
        panel->setObjectName(QStringLiteral("mMotionCurvePanel"));
        panel->setCommitBarVisible(false);

        auto wrapNarrowRow = [panel](QHBoxLayout* rowLayout) -> QWidget* {
            auto* rowHost = new QWidget(panel->bodyWidget());
            rowHost->setMinimumWidth(0);
            rowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            rowHost->setLayout(rowLayout);
            return rowHost;
        };

        auto styleCompactActionBtn = [](QPushButton* btn, bool primary, int minW = 42) {
            if (!btn)
                return;
            if (primary)
                MxMotionExt::styleMotionPrimaryButton(btn);
            else
                MxMotionExt::styleMotionSecondaryButton(btn);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            btn->setStyleSheet(btn->styleSheet() +
                               QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            btn->setMinimumWidth(minW);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        };

        auto persistRequestsToScenario = [this] {
            if (!m_plotWidget)
                return;
            int targetSc = m_activeScenarioId;
            if (targetSc < 0 && !m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
                targetSc = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject().value(QStringLiteral("id")).toInt(0);
            if (targetSc < 0)
                return;
            QJsonObject scRow = m_motionDoc.entity(QStringLiteral("scenarios"), targetSc);
            if (scRow.isEmpty())
                return;

            const auto& chs = m_plotWidget->discoveredChannels();
            QJsonArray reqArr;
            for (const auto& ov : m_plotWidget->overlayCurves())
            {
                if (ov.isExternalTest || ov.channelIndex < 0 || ov.channelIndex >= chs.size())
                    continue;
                const auto& ch = chs[ov.channelIndex];
                const QString validCol = resolveValidCurveSourceCollection(m_motionDoc, ch);
                if (validCol.isEmpty())
                    continue;
                QJsonObject r;
                r[QStringLiteral("sourceType")]   = validCol;
                r[QStringLiteral("sourceId")]     = ch.entityId;
                r[QStringLiteral("variable")]     = ch.variableKey;
                r[QStringLiteral("component")]    = QStringLiteral("Magnitude");
                r[QStringLiteral("title")]        = ov.title;
                r[QStringLiteral("name")]         = ov.title;
                r[QStringLiteral("unit")]         = ov.unit;
                r[QStringLiteral("color")]        = ov.color.name();
                r[QStringLiteral("visible")]      = ov.visible;
                r[QStringLiteral("channelIndex")] = ov.channelIndex;
                reqArr.append(r);
            }
            scRow[QStringLiteral("curveRequests")] = reqArr;
            MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("scenarios"), scRow);
        };

        // =====================================================================
        // 1. 曲线配置（1:1 对齐 mMotionCurvePanel：源类型 / 对象 / 变量分量 / 曲线名称 / [清空][添加曲线]）
        // =====================================================================
        auto* foldConfig = new FoldSection(QStringLiteral("曲线配置"), panel->bodyWidget());

        auto* cmbDomain = new QComboBox(foldConfig);
        cmbDomain->setMaxVisibleItems(12);
        MxMotionExt::makeComboCompactShrinkable(cmbDomain, 4);
        foldConfig->addRow(QStringLiteral("源类型:"), cmbDomain);

        auto* cmbEntity = new QComboBox(foldConfig);
        cmbEntity->setMaxVisibleItems(16);
        MxMotionExt::makeComboCompactShrinkable(cmbEntity, 4);
        foldConfig->addRow(QStringLiteral("对象:"), cmbEntity);

        auto* cmbVar = new QComboBox(foldConfig);
        cmbVar->setMaxVisibleItems(16);
        MxMotionExt::makeComboCompactShrinkable(cmbVar, 4);
        foldConfig->addRow(QStringLiteral("变量分量:"), cmbVar);

        auto* edtCurveName = new QLineEdit(foldConfig);
        edtCurveName->setMinimumWidth(40);
        edtCurveName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        edtCurveName->setPlaceholderText(QStringLiteral("留空使用默认名称"));
        foldConfig->addRow(QStringLiteral("曲线名称:"), edtCurveName);

        auto* btnClearCurves = new QPushButton(QStringLiteral("清空"), foldConfig);
        auto* btnAddCurve    = new QPushButton(QStringLiteral("添加曲线"), foldConfig);
        btnClearCurves->setToolTip(QStringLiteral("清空当前绘图窗中的全部已添加曲线"));
        btnAddCurve->setToolTip(QStringLiteral("将当前所选对象、物理量与分量的响应曲线添加至绘图窗"));
        styleCompactActionBtn(btnClearCurves, false, 42);
        styleCompactActionBtn(btnAddCurve, true, 42);
        auto* addRow = new QHBoxLayout();
        addRow->setContentsMargins(0, 0, 0, 0);
        addRow->setSpacing(UiMetrics::rowGap());
        addRow->addWidget(btnClearCurves, 1);
        addRow->addWidget(btnAddCurve, 2);
        foldConfig->addRow(wrapNarrowRow(addRow));
        panel->addSection(foldConfig);

        // =====================================================================
        // 1.5 虚拟应变片测点（无柔性体结果且未选柔性体类别时自动隐藏，保持窄面板紧凑度）
        // =====================================================================
        auto* foldVirtualGauge = new FoldSection(QStringLiteral("虚拟应变片测点"), panel->bodyWidget());
        foldVirtualGauge->setObjectName(QStringLiteral("motionVirtualStrainGaugeSection"));

        auto* cmbFlexBody = new QComboBox(foldVirtualGauge);
        cmbFlexBody->setObjectName(QStringLiteral("motionGaugeBodyCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbFlexBody, 4);
        for (std::size_t fi = 0; fi < m_lastResult.flexBodies.size(); ++fi)
        {
            const auto& fb = m_lastResult.flexBodies[fi];
            const int nNodes = static_cast<int>(fb.referenceNodes.size() / 3);
            const QString bName = m_motionDoc.entity(QStringLiteral("bodies"), fb.bodyId)
                                      .value(QStringLiteral("name"))
                                      .toString(QStringLiteral("柔性体 #%1").arg(fi + 1));
            cmbFlexBody->addItem(QStringLiteral("%1 · %2 节点").arg(bName).arg(nNodes), static_cast<int>(fi));
        }
        if (cmbFlexBody->count() == 0)
            cmbFlexBody->addItem(QStringLiteral("当前方案无柔性体结果"), -1);
        foldVirtualGauge->addRow(QStringLiteral("柔性体:"), cmbFlexBody);

        auto* cmbFlexQty = new QComboBox(foldVirtualGauge);
        cmbFlexQty->setObjectName(QStringLiteral("motionGaugeQtyCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbFlexQty, 4);
        for (const auto& qm : MxMotionCore::allFlexQuantities())
        {
            const int idx = cmbFlexQty->count();
            cmbFlexQty->addItem(qm.displayName, static_cast<int>(qm.quantity));
            cmbFlexQty->setItemData(idx, qm.displayName, Qt::ToolTipRole);
        }
        foldVirtualGauge->addRow(QStringLiteral("物理分量:"), cmbFlexQty);

        auto* cmbGaugeMode = new QComboBox(foldVirtualGauge);
        cmbGaugeMode->setObjectName(QStringLiteral("motionGaugeModeCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbGaugeMode, 4);
        cmbGaugeMode->addItem(QStringLiteral("自动热点"), -1);
        cmbGaugeMode->addItem(QStringLiteral("指定网格节点"), 0);
        foldVirtualGauge->addRow(QStringLiteral("测点模式:"), cmbGaugeMode);

        auto* spnFlexNode = new QSpinBox(foldVirtualGauge);
        spnFlexNode->setObjectName(QStringLiteral("motionGaugeNodeSpin"));
        spnFlexNode->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spnFlexNode->setRange(0, 999999);
        spnFlexNode->setValue(m_latestHotspotReport.valid ? std::max(0, m_latestHotspotReport.resolvedNodeIndex) : 0);
        spnFlexNode->setEnabled(false);
        spnFlexNode->setToolTip(QStringLiteral("柔性体网格 0 基节点索引，自动热点模式下自动定位全场峰值危险节点"));
        foldVirtualGauge->addRow(QStringLiteral("节点索引:"), spnFlexNode);

        auto* gaugePicker = new MxUi::MxPointPickerWidget(
            QStringLiteral("测点拾取"), QStringLiteral("拾取"), foldVirtualGauge);
        foldVirtualGauge->addRow(gaugePicker);

        auto* lblGaugeSummary = new QLabel(foldVirtualGauge);
        lblGaugeSummary->setObjectName(QStringLiteral("motionGaugeSummaryLabel"));
        lblGaugeSummary->setWordWrap(true);
        lblGaugeSummary->setMinimumWidth(0);
        lblGaugeSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lblGaugeSummary->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 12px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(UiPalette::textHex(), UiPalette::panelHex(), UiPalette::borderHex()));
        lblGaugeSummary->setText(m_lastResult.flexBodies.empty()
            ? QStringLiteral("待求解含柔性体方案")
            : QStringLiteral("未选定测点"));
        foldVirtualGauge->addRow(lblGaugeSummary);

        auto* btnJumpGaugePeak = new QPushButton(QStringLiteral("跳至峰值帧"), foldVirtualGauge);
        btnJumpGaugePeak->setObjectName(QStringLiteral("motionGaugeJumpPeakBtn"));
        btnJumpGaugePeak->setToolTip(QStringLiteral("将三维动画时间轴跳转至该虚拟测点的全程峰值时刻"));
        auto* btnAddGaugeCurve = new QPushButton(QStringLiteral("添加测点"), foldVirtualGauge);
        btnAddGaugeCurve->setObjectName(QStringLiteral("motionGaugeAddCurveBtn"));
        btnAddGaugeCurve->setToolTip(QStringLiteral("提取所选柔性体热点或指定节点的动态应力/应变时程曲线并加入绘图窗"));
        styleCompactActionBtn(btnJumpGaugePeak, false, 44);
        styleCompactActionBtn(btnAddGaugeCurve, true, 44);
        auto* gaugeBtnRow = new QHBoxLayout();
        gaugeBtnRow->setContentsMargins(0, 0, 0, 0);
        gaugeBtnRow->setSpacing(UiMetrics::rowGap());
        gaugeBtnRow->addWidget(btnJumpGaugePeak, 1);
        gaugeBtnRow->addWidget(btnAddGaugeCurve, 1);
        foldVirtualGauge->addRow(wrapNarrowRow(gaugeBtnRow));

        foldVirtualGauge->setVisible(!m_lastResult.flexBodies.empty());
        panel->addSection(foldVirtualGauge);

        // =====================================================================
        // 2. 曲线列表（1:1 QListWidget：颜色块按钮 + 缩略曲线名 + 显示复选框 + 删除按钮）
        // =====================================================================
        auto* foldList = new FoldSection(QStringLiteral("曲线列表"), panel->bodyWidget());
        auto* listCurves = new QListWidget(foldList);
        listCurves->setProperty("mxSurface", true);
        listCurves->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        listCurves->setResizeMode(QListView::Adjust);
        listCurves->setSelectionMode(QAbstractItemView::NoSelection);
        listCurves->setMinimumWidth(80);
        listCurves->setMinimumHeight(88);
        listCurves->setMaximumHeight(164);
        listCurves->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldList->addRow(listCurves);
        panel->addSection(foldList);

        // =====================================================================
        // 3. 显示设置（1:1 横轴变量 / 起始时间 / 结束时间 + 信号滤波折叠项）
        // =====================================================================
        auto* foldDisplay = new FoldSection(QStringLiteral("显示设置"), panel->bodyWidget());

        auto* cmbXAxis = new QComboBox(foldDisplay);
        cmbXAxis->setObjectName(QStringLiteral("motionCurveXAxisCombo"));
        cmbXAxis->addItem(QStringLiteral("时间 / s"), -1);
        cmbXAxis->setToolTip(QStringLiteral(
            "默认以时间为横轴；也可选择列表中的任意结果通道作为横轴绘制载荷—行程 F-s 功量图等 X-Y 关系曲线"));
        MxMotionExt::makeComboCompactShrinkable(cmbXAxis, 4);
        foldDisplay->addRow(QStringLiteral("横轴变量:"), cmbXAxis);

        const double initT0 = m_plotWidget ? m_plotWidget->timeWindowStart() : 0.0;
        const double initT1 = m_plotWidget ? m_plotWidget->timeWindowEnd() : activeScenarioEndTimeSec(10.0);
        auto* edtTimeStart = Detail::makeCalcEdit(initT0, QStringLiteral("s"), false, foldDisplay);
        edtTimeStart->setPlaceholderText(QStringLiteral("0"));
        foldDisplay->addRow(QStringLiteral("起始时间:"), edtTimeStart);

        auto* edtTimeEnd = Detail::makeCalcEdit(initT1, QStringLiteral("s"), false, foldDisplay);
        edtTimeEnd->setPlaceholderText(QStringLiteral("总时长"));
        foldDisplay->addRow(QStringLiteral("结束时间:"), edtTimeEnd);

        auto* cmbSignalMode = new QComboBox(foldDisplay);
        MxMotionExt::makeComboCompactShrinkable(cmbSignalMode, 4);
        cmbSignalMode->addItem(QStringLiteral("时域曲线"),               static_cast<int>(SignalProcessMode::TimeDomain));
        cmbSignalMode->addItem(QStringLiteral("FFT 单边幅值谱"),         static_cast<int>(SignalProcessMode::FftAmplitude));
        cmbSignalMode->addItem(QStringLiteral("FFT 声振分贝谱 dB"),     static_cast<int>(SignalProcessMode::FftDb));
        cmbSignalMode->addItem(QStringLiteral("功率谱密度 PSD"),        static_cast<int>(SignalProcessMode::Psd));
        cmbSignalMode->addItem(QStringLiteral("一阶导数 dy/dt"),        static_cast<int>(SignalProcessMode::FirstDerivative));
        cmbSignalMode->addItem(QStringLiteral("二阶导数 d²y/dt²"),      static_cast<int>(SignalProcessMode::SecondDerivative));
        cmbSignalMode->addItem(QStringLiteral("累积时间积分 ∫y dt"),    static_cast<int>(SignalProcessMode::CumulativeIntegral));
        cmbSignalMode->addItem(QStringLiteral("巴特沃斯零相位低通"),     static_cast<int>(SignalProcessMode::LowPassButterworth));
        cmbSignalMode->addItem(QStringLiteral("对称滑动平均平滑"),       static_cast<int>(SignalProcessMode::MovingAverage));
        if (m_plotWidget)
        {
            const int mi = cmbSignalMode->findData(static_cast<int>(m_plotWidget->signalProcessMode()));
            if (mi >= 0) cmbSignalMode->setCurrentIndex(mi);
        }
        foldDisplay->addRow(QStringLiteral("信号处理:"), cmbSignalMode);

        auto* cmbFftWin = new QComboBox(foldDisplay);
        MxMotionExt::makeComboCompactShrinkable(cmbFftWin, 4);
        cmbFftWin->addItem(QStringLiteral("Hann 汉宁窗"),        static_cast<int>(FftWindowKind::Hann));
        cmbFftWin->addItem(QStringLiteral("Hamming 海明窗"),     static_cast<int>(FftWindowKind::Hamming));
        cmbFftWin->addItem(QStringLiteral("Blackman 布莱克曼窗"),static_cast<int>(FftWindowKind::Blackman));
        cmbFftWin->addItem(QStringLiteral("Rectangular 矩形窗"), static_cast<int>(FftWindowKind::Rectangular));
        if (m_plotWidget)
        {
            const int wi = cmbFftWin->findData(static_cast<int>(m_plotWidget->fftWindowKind()));
            if (wi >= 0) cmbFftWin->setCurrentIndex(wi);
        }
        foldDisplay->addRow(QStringLiteral("窗函数:"), cmbFftWin);

        auto* edtCutoff = Detail::makeCalcEdit(m_plotWidget ? m_plotWidget->filterCutoffHz() : 25.0, QStringLiteral("Hz"), true, foldDisplay);
        foldDisplay->addRow(QStringLiteral("截止频率:"), edtCutoff);

        auto* spnSmooth = new QSpinBox(foldDisplay);
        spnSmooth->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spnSmooth->setRange(3, 199);
        spnSmooth->setSingleStep(2);
        spnSmooth->setValue(m_plotWidget ? m_plotWidget->movingAverageWindow() : 5);
        foldDisplay->addRow(QStringLiteral("平滑窗口:"), spnSmooth);

        auto syncSignalAuxRows = [=] {
            const int m = cmbSignalMode->currentData().toInt();
            const bool isSpec = (m == static_cast<int>(SignalProcessMode::FftAmplitude) ||
                                 m == static_cast<int>(SignalProcessMode::FftDb) ||
                                 m == static_cast<int>(SignalProcessMode::Psd));
            const bool isLp = (m == static_cast<int>(SignalProcessMode::LowPassButterworth));
            const bool isMa = (m == static_cast<int>(SignalProcessMode::MovingAverage));
            foldDisplay->setRowVisible(cmbFftWin, isSpec);
            foldDisplay->setRowVisible(edtCutoff, isLp);
            foldDisplay->setRowVisible(spnSmooth, isMa);
            foldDisplay->refreshLayout();
        };
        syncSignalAuxRows();
        panel->addSection(foldDisplay);

        // =====================================================================
        // 4. 统计、频谱与试验对比（1:1 六列表 + 目标曲线 + [FFT频谱][返回时域] / [试验对比][分析报告]）
        // =====================================================================
        auto* foldSignalAnalysis = new FoldSection(QStringLiteral("统计、频谱与试验对比"), panel->bodyWidget());
        foldSignalAnalysis->setObjectName(QStringLiteral("motionSignalAnalysisSection"));

        auto* tblStats = new QTableWidget(0, 6, foldSignalAnalysis);
        tblStats->setObjectName(QStringLiteral("motionCurveStatsTable"));
        tblStats->setHorizontalHeaderLabels({
            QStringLiteral("曲线"),
            QStringLiteral("最小"),
            QStringLiteral("最大"),
            QStringLiteral("均值"),
            QStringLiteral("RMS"),
            QStringLiteral("峰峰")
        });
        tblStats->verticalHeader()->setVisible(false);
        tblStats->verticalHeader()->setDefaultSectionSize(22);
        tblStats->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblStats->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblStats->setSelectionMode(QAbstractItemView::SingleSelection);
        tblStats->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 6; ++c)
            tblStats->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
        tblStats->setMinimumWidth(64);
        tblStats->setMinimumHeight(78);
        tblStats->setMaximumHeight(128);
        tblStats->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldSignalAnalysis->addRow(tblStats);

        auto* cmbSignalTarget = new QComboBox(foldSignalAnalysis);
        cmbSignalTarget->setObjectName(QStringLiteral("motionSignalTargetCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbSignalTarget, 4);
        cmbSignalTarget->setToolTip(QStringLiteral("选择开展 FFT 频谱与噪声评估或外部试验 CSV 对齐比较的目标可见曲线"));
        foldSignalAnalysis->addRow(QStringLiteral("目标曲线:"), cmbSignalTarget);

        auto* btnFftSpectrum     = new QPushButton(QStringLiteral("FFT频谱"), foldSignalAnalysis);
        btnFftSpectrum->setObjectName(QStringLiteral("motionCurveFftBtn"));
        btnFftSpectrum->setToolTip(QStringLiteral("对当前可见时域响应曲线执行加窗 FFT 变换并绘制幅频频谱"));
        auto* btnRestoreTimePlot = new QPushButton(QStringLiteral("返回时域"), foldSignalAnalysis);
        btnRestoreTimePlot->setObjectName(QStringLiteral("motionCurveRestoreTimeBtn"));
        btnRestoreTimePlot->setToolTip(QStringLiteral("由频谱视图切回时间历程响应曲线视图"));
        auto* btnImportTestCsv   = new QPushButton(QStringLiteral("试验对比"), foldSignalAnalysis);
        btnImportTestCsv->setObjectName(QStringLiteral("motionCurveTestCsvBtn"));
        btnImportTestCsv->setToolTip(QStringLiteral("导入外部试验实测 CSV 数据，自动时间对齐并计算误差与相关性指标"));
        auto* btnAnalysisReport  = new QPushButton(QStringLiteral("分析报告"), foldSignalAnalysis);
        btnAnalysisReport->setObjectName(QStringLiteral("motionCurveReportBtn"));
        btnAnalysisReport->setToolTip(QStringLiteral("打开后处理图文分析报告生成对话框"));

        styleCompactActionBtn(btnFftSpectrum, true, 42);
        styleCompactActionBtn(btnRestoreTimePlot, false, 42);
        styleCompactActionBtn(btnImportTestCsv, false, 42);
        styleCompactActionBtn(btnAnalysisReport, true, 42);

        auto* sigRow1 = new QHBoxLayout();
        sigRow1->setContentsMargins(0, 0, 0, 0);
        sigRow1->setSpacing(4);
        sigRow1->addWidget(btnFftSpectrum, 1);
        sigRow1->addWidget(btnRestoreTimePlot, 1);
        foldSignalAnalysis->addRow(wrapNarrowRow(sigRow1));

        auto* sigRow2 = new QHBoxLayout();
        sigRow2->setContentsMargins(0, 0, 0, 0);
        sigRow2->setSpacing(4);
        sigRow2->addWidget(btnImportTestCsv, 1);
        sigRow2->addWidget(btnAnalysisReport, 1);
        foldSignalAnalysis->addRow(wrapNarrowRow(sigRow2));

        auto* lblSignalDiagnostics = new QLabel(foldSignalAnalysis);
        lblSignalDiagnostics->setObjectName(QStringLiteral("motionSignalDiagnosticsLabel"));
        lblSignalDiagnostics->setWordWrap(true);
        lblSignalDiagnostics->setMinimumWidth(0);
        lblSignalDiagnostics->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lblSignalDiagnostics->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 12px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(UiPalette::textHex(), UiPalette::panelHex(), UiPalette::borderHex()));
        lblSignalDiagnostics->setVisible(false);
        foldSignalAnalysis->addRow(lblSignalDiagnostics);
        panel->addSection(foldSignalAnalysis);

        // =====================================================================
        // 5. 导出（1:1 整数抽样间隔 QSpinBox + [导出图片][导出数据]）
        // =====================================================================
        auto* foldExport = new FoldSection(QStringLiteral("导出"), panel->bodyWidget());
        auto* spnExportInterval = new QSpinBox(foldExport);
        spnExportInterval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spnExportInterval->setRange(0, 999999);
        spnExportInterval->setValue(0);
        spnExportInterval->setToolTip(QStringLiteral("0 表示全部导出；N 表示每隔 N 个点取一个"));
        foldExport->addRow(QStringLiteral("抽样间隔:"), spnExportInterval);

        auto* btnExportImage = new QPushButton(QStringLiteral("导出图片"), foldExport);
        btnExportImage->setObjectName(QStringLiteral("motionExportCurveImageBtn"));
        auto* btnExportData  = new QPushButton(QStringLiteral("导出数据"), foldExport);
        btnExportData->setObjectName(QStringLiteral("motionExportCurveCsvBtn"));
        styleCompactActionBtn(btnExportImage, true, 46);
        styleCompactActionBtn(btnExportData, false, 46);
        btnExportImage->setToolTip(QStringLiteral("将当前可见曲线导出为高清白底 PNG、无损矢量 SVG 或 PDF 报告插图"));
        btnExportData->setToolTip(QStringLiteral("将当前可见曲线导出为 UTF-8 BOM CSV 或 TXT 数据表"));

        auto* exportRow = new QHBoxLayout();
        exportRow->setContentsMargins(0, 0, 0, 0);
        exportRow->setSpacing(4);
        exportRow->addWidget(btnExportImage, 1);
        exportRow->addWidget(btnExportData, 1);
        foldExport->addRow(wrapNarrowRow(exportRow));
        panel->addSection(foldExport);

        // =====================================================================
        // 数据刷新与双向绑定
        // =====================================================================
        auto refreshGaugeSummaryPreview = [=] {
            const int fi = cmbFlexBody->currentData().toInt();
            if (fi < 0 || fi >= static_cast<int>(m_flexEvaluators.size()) ||
                fi >= static_cast<int>(m_lastResult.flexBodies.size()))
            {
                lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
                return;
            }
            const auto q = static_cast<MxMotionCore::FlexDynamicQuantity>(cmbFlexQty->currentData().toInt());
            const bool autoPeak = (cmbGaugeMode->currentData().toInt() < 0);
            const int reqNode = autoPeak ? -1 : std::max(0, spnFlexNode->value());
            const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(fi)];
            const auto rep = m_flexEvaluators[static_cast<std::size_t>(fi)].evaluateVirtualGauge(
                fb, m_lastResult.frames, q, reqNode);
            if (!rep.valid)
            {
                lblGaugeSummary->setText(QStringLiteral("当前柔性体暂无可评估模态应力场"));
                return;
            }
            if (autoPeak)
            {
                QSignalBlocker b(spnFlexNode);
                spnFlexNode->setValue(std::max(0, rep.resolvedNodeIndex));
            }
            lblGaugeSummary->setText(
                QStringLiteral("节点 #%1 · 峰值 %2 %3 @ t=%4 s · 帧 #%5")
                    .arg(rep.resolvedNodeIndex)
                    .arg(rep.peakAbsSignedValue, 0, 'g', 4)
                    .arg(rep.unit)
                    .arg(rep.peakTimeSec, 0, 'f', 4)
                    .arg(rep.peakFrameIndex));
        };

        auto rebuildHierarchySelectors = [=] {
            if (!m_plotWidget)
                return;
            const auto& chs = m_plotWidget->discoveredChannels();
            QSignalBlocker b1(cmbDomain), b2(cmbXAxis);
            cmbDomain->clear();
            cmbXAxis->clear();
            cmbXAxis->addItem(QStringLiteral("时间 / s"), -1);

            QStringList seenDomains;
            for (const auto& c : chs)
            {
                cmbXAxis->addItem(c.label, c.flatIndex);
                if (!seenDomains.contains(c.domainKey))
                {
                    seenDomains.push_back(c.domainKey);
                    cmbDomain->addItem(c.domainLabel, c.domainKey);
                }
            }
            if (!m_lastResult.flexBodies.empty() && !seenDomains.contains(QStringLiteral("__virtual_gauge__")))
            {
                cmbDomain->addItem(QStringLiteral("柔性体应变片测点"), QStringLiteral("__virtual_gauge__"));
            }
            const int xi = cmbXAxis->findData(m_plotWidget->xAxisChannelIndex());
            if (xi >= 0) cmbXAxis->setCurrentIndex(xi);
        };

        auto rebuildEntitiesForDomain = [=] {
            if (!m_plotWidget)
                return;
            const QString dom = cmbDomain->currentData().toString();
            const bool isGaugeDom = (dom == QLatin1String("__virtual_gauge__") || dom == QLatin1String("flex"));
            foldVirtualGauge->setVisible(!m_lastResult.flexBodies.empty() || isGaugeDom);

            QSignalBlocker b(cmbEntity);
            cmbEntity->clear();
            if (dom == QLatin1String("__virtual_gauge__"))
            {
                cmbEntity->addItem(QStringLiteral("动应力/应变测点"), -1);
                return;
            }
            QStringList seenEnts;
            for (const auto& c : m_plotWidget->discoveredChannels())
            {
                if (c.domainKey != dom) continue;
                const QString key = QStringLiteral("%1:%2").arg(c.entityId).arg(c.entityLabel);
                if (!seenEnts.contains(key))
                {
                    seenEnts.push_back(key);
                    cmbEntity->addItem(c.entityLabel, c.entityId);
                }
            }
        };

        auto rebuildVarsForEntity = [=] {
            if (!m_plotWidget)
                return;
            const QString dom = cmbDomain->currentData().toString();
            QSignalBlocker b(cmbVar);
            cmbVar->clear();
            if (dom == QLatin1String("__virtual_gauge__"))
            {
                cmbVar->addItem(QStringLiteral("在下方虚拟应变片测点中选取物理量与节点"), -1);
                return;
            }
            const int eid = cmbEntity->currentData().toInt();
            const QString elbl = cmbEntity->currentText();
            for (const auto& c : m_plotWidget->discoveredChannels())
            {
                if (c.domainKey == dom && c.entityId == eid && c.entityLabel == elbl)
                {
                    const QString uPart = c.unit.isEmpty() ? QString() : QStringLiteral(" · %1").arg(c.unit);
                    cmbVar->addItem(c.variableLabel + uPart, c.flatIndex);
                }
            }
        };

        auto rebuildCurveListAndStats = [=] {
            if (!m_plotWidget)
                return;
            const auto& ovs = m_plotWidget->overlayCurves();

            // 1:1 曲线列表 QListWidget 行（色块钮 + 曲线名 + 显示复选框 + 删除钮）
            listCurves->clear();
            const int prevTargetOverlay = cmbSignalTarget->currentData().toInt();
            {
                QSignalBlocker bt(cmbSignalTarget);
                cmbSignalTarget->clear();
            }

            for (int i = 0; i < ovs.size(); ++i)
            {
                const auto& ov = ovs[i];
                if (ov.visible)
                {
                    QSignalBlocker bt(cmbSignalTarget);
                    cmbSignalTarget->addItem(ov.title, i);
                }

                auto* item = new QListWidgetItem(listCurves);
                item->setSizeHint(QSize(0, 26));

                auto* rowW = new QWidget(listCurves);
                rowW->setMinimumWidth(0);
                auto* rowLay = new QHBoxLayout(rowW);
                rowLay->setContentsMargins(4, 2, 4, 2);
                rowLay->setSpacing(5);

                auto* btnSwatch = new QPushButton(rowW);
                btnSwatch->setProperty("mxBtnNoTheme", true);
                btnSwatch->setProperty("mxBtnNoMinCap", true);
                btnSwatch->setFixedSize(16, 16);
                btnSwatch->setCursor(Qt::PointingHandCursor);
                btnSwatch->setToolTip(QStringLiteral("点击修改曲线颜色"));
                btnSwatch->setStyleSheet(QStringLiteral(
                    "QPushButton { background-color:%1; border:1px solid %2; border-radius:2px; min-width:16px; max-width:16px; padding:0px; }")
                    .arg(ov.color.name(), UiPalette::borderHex()));

                auto* lblTitle = new QLabel(ov.title, rowW);
                lblTitle->setMinimumWidth(24);
                lblTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                lblTitle->setToolTip(ov.unit.isEmpty()
                    ? ov.title
                    : QStringLiteral("%1 · %2").arg(ov.title, ov.unit));

                auto* chkVis = new QCheckBox(QStringLiteral("显示"), rowW);
                chkVis->setChecked(ov.visible);

                auto* btnDel = new QPushButton(QStringLiteral("删除"), rowW);
                btnDel->setToolTip(QStringLiteral("从当前曲线列表中移除该响应曲线"));
                styleCompactActionBtn(btnDel, false, 36);
                btnDel->setFixedHeight(20);

                rowLay->addWidget(btnSwatch, 0);
                rowLay->addWidget(lblTitle, 1);
                rowLay->addWidget(chkVis, 0);
                rowLay->addWidget(btnDel, 0);
                listCurves->setItemWidget(item, rowW);

                QObject::connect(btnSwatch, &QPushButton::clicked, panel, [this, i, persistRequestsToScenario] {
                    if (!m_plotWidget || i >= m_plotWidget->overlayCurves().size())
                        return;
                    const QColor picked = QColorDialog::getColor(
                        m_plotWidget->overlayCurves()[i].color, m_host.mainWindow, QStringLiteral("选择曲线颜色"));
                    if (picked.isValid())
                    {
                        m_plotWidget->setOverlayCurveColor(i, picked);
                        persistRequestsToScenario();
                    }
                });
                QObject::connect(chkVis, &QCheckBox::toggled, panel, [this, i, persistRequestsToScenario](bool vis) {
                    if (m_plotWidget)
                    {
                        m_plotWidget->setOverlayCurveVisible(i, vis);
                        persistRequestsToScenario();
                    }
                });
                QObject::connect(btnDel, &QPushButton::clicked, panel, [this, i, persistRequestsToScenario] {
                    if (m_plotWidget)
                    {
                        m_plotWidget->removeOverlayCurve(i);
                        persistRequestsToScenario();
                    }
                });
            }

            {
                QSignalBlocker bt(cmbSignalTarget);
                const int restoredIdx = cmbSignalTarget->findData(prevTargetOverlay);
                if (restoredIdx >= 0)
                    cmbSignalTarget->setCurrentIndex(restoredIdx);
                else if (cmbSignalTarget->count() > 0)
                    cmbSignalTarget->setCurrentIndex(0);
            }

            // 1:1 六列统计表（曲线 | 最小 | 最大 | 均值 | RMS | 峰峰）
            auto fmtCompact = [](double v) -> QString {
                return (std::abs(v) < 1.0e-9) ? QStringLiteral("0") : QString::number(v, 'g', 3);
            };
            const auto& stats = m_plotWidget->allVisibleCurveStats();
            tblStats->setRowCount(stats.size());
            for (int r = 0; r < stats.size(); ++r)
            {
                const auto& s = stats[r];
                tblStats->setItem(r, 0, new QTableWidgetItem(s.seriesTitle));
                tblStats->setItem(r, 1, new QTableWidgetItem(fmtCompact(s.minVal)));
                tblStats->setItem(r, 2, new QTableWidgetItem(fmtCompact(s.maxVal)));
                tblStats->setItem(r, 3, new QTableWidgetItem(fmtCompact(s.meanVal)));
                tblStats->setItem(r, 4, new QTableWidgetItem(fmtCompact(s.rmsVal)));
                tblStats->setItem(r, 5, new QTableWidgetItem(fmtCompact(s.peakToPeak)));
                tblStats->item(r, 0)->setToolTip(
                    QStringLiteral("%1\n最小: %2 @ %3 s | 最大: %4 @ %5 s\n均值: %6 | 标准差: %7 | RMS: %8 | 峰峰: %9")
                        .arg(s.seriesTitle)
                        .arg(s.minVal, 0, 'g', 4).arg(s.minTime, 0, 'f', 3)
                        .arg(s.maxVal, 0, 'g', 4).arg(s.maxTime, 0, 'f', 3)
                        .arg(s.meanVal, 0, 'g', 4).arg(s.stdDev, 0, 'g', 4)
                        .arg(s.rmsVal, 0, 'g', 4).arg(s.peakToPeak, 0, 'g', 4));
            }

            // 同步诊断摘要（试验 CSV 对比指标 或 FFT 主频/声振级）
            const auto tc = m_plotWidget->currentTestComparison();
            const auto fft = m_plotWidget->currentFftResult();
            if (tc.valid)
            {
                lblSignalDiagnostics->setText(tc.summaryLine());
                lblSignalDiagnostics->setVisible(true);
            }
            else if (m_plotWidget->isSpectrumMode() && fft.valid)
            {
                lblSignalDiagnostics->setText(fft.summaryLine());
                lblSignalDiagnostics->setVisible(true);
            }
            else if (!stats.isEmpty())
            {
                const auto& s0 = stats.front();
                lblSignalDiagnostics->setText(
                    QStringLiteral("当前可见 %1 条曲线 · 首条 %2 极值 %3 ~ %4，RMS=%5")
                        .arg(stats.size())
                        .arg(s0.seriesTitle)
                        .arg(fmtCompact(s0.minVal), fmtCompact(s0.maxVal), fmtCompact(s0.rmsVal)));
                lblSignalDiagnostics->setVisible(true);
            }
            else
            {
                lblSignalDiagnostics->clear();
                lblSignalDiagnostics->setVisible(false);
            }

            if (m_plotWidget)
            {
                QSignalBlocker bm(cmbSignalMode);
                const int mi = cmbSignalMode->findData(static_cast<int>(m_plotWidget->signalProcessMode()));
                if (mi >= 0) cmbSignalMode->setCurrentIndex(mi);
                syncSignalAuxRows();
            }
        };

        rebuildHierarchySelectors();
        rebuildEntitiesForDomain();
        rebuildVarsForEntity();
        refreshGaugeSummaryPreview();
        rebuildCurveListAndStats();

        QObject::connect(cmbDomain, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            rebuildEntitiesForDomain();
            rebuildVarsForEntity();
        });
        QObject::connect(cmbEntity, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            rebuildVarsForEntity();
        });

        QObject::connect(btnAddCurve, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            if (cmbDomain->currentData().toString() == QLatin1String("__virtual_gauge__"))
            {
                btnAddGaugeCurve->click();
                return;
            }
            if (cmbVar->count() == 0)
                return;
            const int chIdx = cmbVar->currentData().toInt();
            if (chIdx < 0)
                return;
            const QString customTitle = edtCurveName->text().trimmed();
            m_plotWidget->addOverlayChannel(chIdx, customTitle);
            edtCurveName->clear();
            showCurvePlotDock(m_plotWidget->isSpectrumMode());
            persistRequestsToScenario();
        });

        QObject::connect(btnClearCurves, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            m_plotWidget->clearOverlayCurves();
            persistRequestsToScenario();
        });

        // 虚拟应变片联动
        QObject::connect(cmbFlexBody, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            refreshGaugeSummaryPreview();
        });
        QObject::connect(cmbFlexQty, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            refreshGaugeSummaryPreview();
        });
        QObject::connect(cmbGaugeMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            const bool manual = (cmbGaugeMode->currentData().toInt() >= 0);
            spnFlexNode->setEnabled(manual);
            refreshGaugeSummaryPreview();
        });
        QObject::connect(spnFlexNode, qOverload<int>(&QSpinBox::valueChanged), panel, [=] {
            if (cmbGaugeMode->currentData().toInt() >= 0)
                refreshGaugeSummaryPreview();
        });

        auto snapPointToNearestFlexNode = [=](const QVector3D& worldPt) {
            const int fi = cmbFlexBody->currentData().toInt();
            if (fi < 0 || fi >= static_cast<int>(m_lastResult.flexBodies.size()))
                return;
            const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(fi)];
            const int nNodes = static_cast<int>(fb.referenceNodes.size() / 3);
            if (nNodes <= 0)
                return;
            const int curF = std::clamp(currentAnimationFrameIndex(), 0,
                                        std::max(0, static_cast<int>(fb.nodePositions.size()) - 1));
            const auto& coords = (!fb.nodePositions.empty() &&
                                  static_cast<int>(fb.nodePositions[static_cast<std::size_t>(curF)].size()) == nNodes * 3)
                ? fb.nodePositions[static_cast<std::size_t>(curF)]
                : fb.referenceNodes;

            int bestNode = 0;
            float bestD2 = std::numeric_limits<float>::max();
            QVector3D bestPos(0, 0, 0);
            for (int n = 0; n < nNodes; ++n)
            {
                const QVector3D np(static_cast<float>(coords[static_cast<std::size_t>(n * 3 + 0)]),
                                   static_cast<float>(coords[static_cast<std::size_t>(n * 3 + 1)]),
                                   static_cast<float>(coords[static_cast<std::size_t>(n * 3 + 2)]));
                const float d2 = (np - worldPt).lengthSquared();
                if (d2 < bestD2)
                {
                    bestD2 = d2;
                    bestNode = n;
                    bestPos = np;
                }
            }
            {
                QSignalBlocker bm(cmbGaugeMode), bn(spnFlexNode);
                const int manualIdx = cmbGaugeMode->findData(0);
                if (manualIdx >= 0) cmbGaugeMode->setCurrentIndex(manualIdx);
                spnFlexNode->setEnabled(true);
                spnFlexNode->setValue(bestNode);
            }
            gaugePicker->setCoordinate(bestPos);
            setVirtualStrainGaugeProbeOverlay(true, fb.bodyId, bestNode, bestPos);
            refreshGaugeSummaryPreview();
        };

        QObject::connect(gaugePicker, &MxUi::MxPointPickerWidget::pointPicked, panel,
                         [=](const MxGeo::SmartPickHit&, const QVector3D& worldPt) {
                             snapPointToNearestFlexNode(worldPt);
                         });

        QObject::connect(btnAddGaugeCurve, &QPushButton::clicked, panel, [=] {
            const int fi = cmbFlexBody->currentData().toInt();
            if (fi < 0 || !m_plotWidget || fi >= static_cast<int>(m_flexEvaluators.size()))
                return;
            const auto q = static_cast<MxMotionCore::FlexDynamicQuantity>(cmbFlexQty->currentData().toInt());
            const bool autoPeak = (cmbGaugeMode->currentData().toInt() < 0);
            const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(fi)];
            const auto rep = m_flexEvaluators[static_cast<std::size_t>(fi)].evaluateVirtualGauge(
                fb, m_lastResult.frames, q, autoPeak ? -1 : std::max(0, spnFlexNode->value()));
            if (!rep.valid || rep.timeSeriesSec.size() < 2)
                return;

            const int node0 = std::max(0, rep.resolvedNodeIndex);
            QVector3D probePos(0, 0, 0);
            const auto& coords = (!fb.nodePositions.empty() && rep.peakFrameIndex < static_cast<int>(fb.nodePositions.size()))
                ? fb.nodePositions[static_cast<std::size_t>(rep.peakFrameIndex)]
                : fb.referenceNodes;
            if (node0 * 3 + 2 < static_cast<int>(coords.size()))
            {
                probePos = QVector3D(static_cast<float>(coords[static_cast<std::size_t>(node0 * 3 + 0)]),
                                     static_cast<float>(coords[static_cast<std::size_t>(node0 * 3 + 1)]),
                                     static_cast<float>(coords[static_cast<std::size_t>(node0 * 3 + 2)]));
            }
            setVirtualStrainGaugeProbeOverlay(true, fb.bodyId, node0, probePos);
            const QString customTitle = edtCurveName->text().trimmed();
            const QString title = customTitle.isEmpty()
                ? QStringLiteral("应变片 节点#%1 · %2").arg(node0).arg(MxMotionCore::flexQuantityDisplayName(q))
                : customTitle;
            m_plotWidget->addCustomOverlaySeries(title, rep.unit, rep.timeSeriesSec, rep.valueSeries, QColor(230, 36, 92));
            edtCurveName->clear();
            showCurvePlotDock(m_plotWidget->isSpectrumMode());
            refreshGaugeSummaryPreview();
        });

        QObject::connect(btnJumpGaugePeak, &QPushButton::clicked, panel, [this] {
            jumpToPeakFlexHotspotFrame();
        });

        // 显示设置联动
        QObject::connect(cmbXAxis, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            if (m_plotWidget)
                m_plotWidget->setXAxisChannelIndex(cmbXAxis->currentData().toInt());
        });

        auto applyTimeRange = [=] {
            if (!m_plotWidget)
                return;
            const double t0 = edtTimeStart->value();
            const double t1 = edtTimeEnd->value();
            const double fullEnd = !m_lastResult.frames.empty() ? m_lastResult.frames.back().seconds : activeScenarioEndTimeSec(10.0);
            const double fullStart = !m_lastResult.frames.empty() ? m_lastResult.frames.front().seconds : 0.0;
            const bool customWin = (t1 > t0 + 1.0e-9) &&
                                   (std::abs(t0 - fullStart) > 1.0e-6 || std::abs(t1 - fullEnd) > 1.0e-6);
            m_plotWidget->setTimeWindow(customWin, t0, std::max(t0 + 1.0e-6, t1));
        };
        QObject::connect(edtTimeStart, &QLineEdit::editingFinished, panel, applyTimeRange);
        QObject::connect(edtTimeEnd,   &QLineEdit::editingFinished, panel, applyTimeRange);

        QObject::connect(cmbSignalMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            syncSignalAuxRows();
            if (m_plotWidget)
                m_plotWidget->setSignalProcessMode(static_cast<SignalProcessMode>(cmbSignalMode->currentData().toInt()));
        });
        QObject::connect(cmbFftWin, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            if (m_plotWidget)
                m_plotWidget->setFftWindowKind(static_cast<FftWindowKind>(cmbFftWin->currentData().toInt()));
        });
        auto applyFilterParams = [=] {
            if (m_plotWidget)
                m_plotWidget->setFilterParameters(edtCutoff->value(), spnSmooth->value());
        };
        QObject::connect(edtCutoff, &QLineEdit::editingFinished, panel, applyFilterParams);
        QObject::connect(spnSmooth, qOverload<int>(&QSpinBox::valueChanged), panel, applyFilterParams);

        // 统计、频谱与试验对比按钮联动
        QObject::connect(btnFftSpectrum, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            m_plotWidget->setSignalProcessMode(SignalProcessMode::FftAmplitude);
            showCurvePlotDock(true);
            rebuildCurveListAndStats();
        });
        QObject::connect(btnRestoreTimePlot, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            m_plotWidget->clearExternalTestComparison();
            m_plotWidget->setSignalProcessMode(SignalProcessMode::TimeDomain);
            showCurvePlotDock(false);
            rebuildCurveListAndStats();
        });
        QObject::connect(btnImportTestCsv, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            const QString path = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("导入外部试验数据 CSV / TXT"), QString(),
                QStringLiteral("试验曲线表格 (*.csv *.txt *.tsv)"));
            if (path.isEmpty())
                return;
            QString err;
            if (!m_plotWidget->importAndCompareExternalCsv(path, 1, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("试验数据关联失败"), err);
            else
                rebuildCurveListAndStats();
        });
        QObject::connect(btnAnalysisReport, &QPushButton::clicked, panel, [this] {
            openReportBuilderDialog();
        });

        // 导出图片 / 导出数据（支持整数抽样间隔 stride = N + 1）
        QObject::connect(btnExportImage, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            MxMotionExt::MotionMediaExporter::exportPublicationSeriesInteractive(
                m_host.mainWindow, m_plotWidget->buildPublicationSeries(), QStringLiteral("motion_curve"));
        });

        QObject::connect(btnExportData, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            const QString path = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出响应曲线数据"), QStringLiteral("motion_curves.csv"),
                QStringLiteral("CSV 数据表 (*.csv);;制表符文本 (*.txt)"));
            if (path.isEmpty())
                return;

            const int skipN = std::max(0, spnExportInterval->value());
            if (skipN == 0)
            {
                m_plotWidget->exportCurrentCsv(path, nullptr, 0.0);
                return;
            }
            const auto pub = m_plotWidget->buildPublicationSeries();
            if (!pub.isValid())
                return;
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                return;
            const QChar sep = path.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive) ? QLatin1Char('\t') : QLatin1Char(',');
            f.write("\xEF\xBB\xBF");
            QTextStream ts(&f);
            ts.setCodec("UTF-8");

            QStringList headers;
            headers << pub.xAxisTitle;
            int maxLen = 0;
            const int nCurves = pub.titles.size();
            for (int ci = 0; ci < nCurves; ++ci)
            {
                headers << pub.titles[ci];
                maxLen = std::max(maxLen, std::min(pub.xs[ci].size(), pub.ys[ci].size()));
            }
            ts << headers.join(sep) << "\n";
            const int stride = skipN + 1;
            for (int r = 0; r < maxLen; r += stride)
            {
                QStringList cols;
                const double xRef = (r < pub.xs.front().size()) ? pub.xs.front()[r] : 0.0;
                cols << QString::number(xRef, 'g', 10);
                for (int ci = 0; ci < nCurves; ++ci)
                {
                    const int n = std::min(pub.xs[ci].size(), pub.ys[ci].size());
                    cols << ((r < n) ? QString::number(pub.ys[ci][r], 'g', 10) : QString());
                }
                ts << cols.join(sep) << "\n";
            }
        });

        if (m_plotWidget)
        {
            QObject::connect(m_plotWidget, &MxMotionPlotDockWidget::curvesUpdated, panel, rebuildCurveListAndStats);
        }

        panel->setTeardownCallback([this, gaugePicker] {
            MxUi::MxPickTargetHub::instance().deactivateReceiver(gaugePicker);
            setVirtualStrainGaugeProbeOverlay(false);
        });

        host->setMainWidget(panel);
        host->activatePanelDock();
    }
} // namespace MxMotionUi
