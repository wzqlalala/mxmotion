#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "MxMotionFlexReview.h"

#include "MotionCurveSelector.h"
#include "MotionMediaExporter.h"
#include "MotionWorkbench/MxMotionResultLabels.h"
#include "MotionPostSignalAnalyzer.h"
#include "MotionResultIdentity.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include "MotionSeriesSpectrum.h"
#include <QColorDialog>
#include <QComboBox>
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
#include <QToolButton>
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
        // 与绘图窗的通道约定一致。只拆开已存在的后缀，保留标量名称和原始 flatIndex。
        CurveChoice plotCurveChoice(const DiscoveredChannelInfo& ch)
        {
            CurveChoice choice{ch.variableKey, ch.variableLabel, {}, ch.unit, ch.flatIndex};
            const int bracket = ch.variableKey.lastIndexOf('[');
            if (ch.variableKey.endsWith(".Mag") && ch.variableLabel.endsWith(QStringLiteral("幅值"))) {
                choice.variable.chop(4);
                choice.label.chop(2);
                choice.component = QStringLiteral("幅值");
            } else if (ch.variableKey.size() > 2 && ch.variableKey.endsWith(ch.variableLabel.right(2))
                       && ch.variableKey.at(ch.variableKey.size() - 2) == '.'
                       && QStringLiteral("XYZ").contains(ch.variableKey.back())) {
                choice.variable.chop(2);
                choice.label.chop(2);
                choice.component = ch.variableKey.right(1);
            } else if (bracket > 0 && ch.variableKey.endsWith(']')) {
                const auto suffix = ch.variableKey.mid(bracket);
                const int number = suffix.mid(1, suffix.size() - 2).toInt();
                if (number > 0 && ch.variableLabel.endsWith(suffix)) {
                    choice.variable.chop(suffix.size());
                    choice.label.chop(suffix.size());
                    choice.component = QStringLiteral("分量 %1").arg(number);
                }
            }
            return choice;
        }

        QJsonObject curveRequest(const MotionOcc::NativeMotionDocument& doc,int scenarioId,
                                 const DiscoveredChannelInfo& ch,int id,const QString& title,bool visible)
        {
            // 分组和显示名可以变，通道所属的集合与方案不能根据同号对象猜测。
            const QString source=ch.sourceType;
            if (!resultDomainNames().contains(source) ||
                MotionOcc::resultEntity(doc,scenarioId,source,ch.entityId).isEmpty())
                return {};
        const auto choice = plotCurveChoice(ch);
            QJsonValue component(0);
            if (choice.component == QStringLiteral("幅值"))
                component = QStringLiteral("Magnitude");
            else if (choice.component.size() == 1)
                component = choice.component;
            else if (choice.variable != ch.variableKey)
                component = ch.variableKey.mid(choice.variable.size() + 1).chopped(1).toInt() - 1;

            return {{"requestId", id}, {"sourceType", source}, {"sourceId", ch.entityId},
                    {"sourceName", ch.entityLabel}, {"variable", choice.variable}, {"component", component},
                    {"title", title}, {"name", title}, {"unit", ch.unit}, {"visible", visible}};
        }
    } // namespace

    void MxMotionWorkbench::setVirtualStrainGaugeProbeOverlay(bool visible,
                                                              int flexBodyIndex,
                                                              int nodeIdx,
                                                              const QVector3D& worldPos)
    {
        m_strainProbeVisible    = visible;
        m_strainProbeFlexBodyId = flexBodyIndex;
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

        if (scenarioId>=0 && (!m_hasSolvedResult || m_activeScenarioId!=scenarioId ||
            m_lastResult.scenarioId!=scenarioId || m_lastPreparedInput.scenario.id!=scenarioId) &&
            !ensureScenarioResult(scenarioId))
            return;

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
            btn->setAttribute(Qt::WA_LayoutUsesWidgetRect);
            btn->setStyleSheet(btn->styleSheet() +
                               QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            btn->setMinimumWidth(minW);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        };

        auto persistRequestsToScenario = [this] {
            if (!m_plotWidget)
                return;
            const int targetSc=m_plotWidget->displayedScenarioId();
            if (!m_hasSolvedResult || targetSc<0 || m_activeScenarioId!=targetSc ||
                m_lastResult.scenarioId!=targetSc || m_lastPreparedInput.scenario.id!=targetSc ||
                m_lastResult.runId!=m_plotWidget->displayedRun() || isHistoricalResult()) {
                if (m_host.setStatusBanner) m_host.setStatusBanner(QStringLiteral("曲线仅在当前视图中调整。请先求解当前方案，再保存曲线设置。"));
                return;
            }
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
                auto request = curveRequest(m_motionDoc, targetSc, ch, reqArr.size() + 1, ov.title, ov.visible);
                if (request.isEmpty())
                    continue;
                request["color"] = ov.color.name();
                reqArr.append(request);
            }
            // 横轴可取自任意已求解通道。保存为独立请求，读取时不混入纵轴曲线。
            const int x = m_plotWidget->xAxisChannelIndex();
            scRow.remove(QStringLiteral("xAxisCurveRequestId"));
            if (!reqArr.isEmpty() && x >= 0 && x < chs.size()) {
                auto axis = curveRequest(m_motionDoc, targetSc, chs[x], reqArr.size() + 1, chs[x].label, false);
                if (!axis.isEmpty()) {
                    scRow["xAxisCurveRequestId"] = axis.value("requestId");
                    reqArr.append(axis);
                }
            }
            scRow[QStringLiteral("curveRequests")] = reqArr;
            MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("scenarios"), scRow);
        };

        // =====================================================================
        // 1. 曲线配置
        // =====================================================================
        auto* foldConfig = new FoldSection(QStringLiteral("曲线配置"), panel->bodyWidget());
        auto* cmbDomain = addCurveCombo(foldConfig, QStringLiteral("源类型"), QStringLiteral("motionCurveSourceCombo"));
        auto* cmbEntity = addCurveCombo(foldConfig, QStringLiteral("对象"), QStringLiteral("motionCurveObjectCombo"));
        auto* selector = new MotionCurveSelector(foldConfig);


        auto* btnClearCurves = new QPushButton(QStringLiteral("清空"), foldConfig);
        auto* btnAddCurve    = new QPushButton(QStringLiteral("添加曲线"), foldConfig);
        btnAddCurve->setObjectName(QStringLiteral("motionCurveAddButton"));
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
            const QString bName = FlexReview::name(m_lastPreparedInput.document,fb.bodyId);
            cmbFlexBody->addItem(QStringLiteral("%1 · %2 节点").arg(bName).arg(nNodes), static_cast<int>(fi));
        }
        if (cmbFlexBody->count() == 0)
            cmbFlexBody->addItem(QStringLiteral("当前方案无柔性体结果"), -1);
        if (m_latestHotspotReport.valid && m_latestHotspotReport.flexIndex>=0)
            cmbFlexBody->setCurrentIndex(cmbFlexBody->findData(m_latestHotspotReport.flexIndex));
        foldVirtualGauge->addRow(QStringLiteral("构件:"), cmbFlexBody);

        auto* cmbFlexQty = new QComboBox(foldVirtualGauge);
        cmbFlexQty->setObjectName(QStringLiteral("motionGaugeQtyCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbFlexQty, 4);
        auto* cmbGaugeGroup=new QComboBox(foldVirtualGauge);
        cmbGaugeGroup->setObjectName("motionGaugeGroupCombo");
        MxMotionExt::makeComboCompactShrinkable(cmbGaugeGroup,4);
        foldVirtualGauge->addRow(QStringLiteral("类别:"),cmbGaugeGroup);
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
        spnFlexNode->setEnabled(false);
        spnFlexNode->setToolTip(QStringLiteral("按当前网格顺序从 1 开始。若保留源节点号，结果中另显示该编号。"));
        foldVirtualGauge->addRow(QStringLiteral("节点序号:"), spnFlexNode);
        auto refreshGaugeOptions=[=](int group=-1) {
            const int index=cmbFlexBody->currentData().toInt();
            const QSignalBlocker freeze(spnFlexNode);
            const bool valid=index>=0 && index<int(m_flexEvaluators.size());
            spnFlexNode->setRange(1,valid?std::max(1,m_flexEvaluators[index].nodeCount()):1);
            auto field=cmbFlexQty->currentIndex()<0 ? m_contourQuantity :
                static_cast<FlexReview::Q>(cmbFlexQty->currentData().toInt());
            FlexReview::populate(cmbGaugeGroup,cmbFlexQty,m_lastResult,m_flexEvaluators,valid?index:-5,field,group);
            foldVirtualGauge->setRowVisible(cmbGaugeGroup,cmbGaugeGroup->count()>1);
            foldVirtualGauge->refreshLayout();
        };
        refreshGaugeOptions();

        auto* gaugePicker = new MxUi::MxPointPickerWidget(
            QStringLiteral("测点拾取"), QStringLiteral("拾取"), foldVirtualGauge);
        foldVirtualGauge->addRow(gaugePicker);

        auto* lblGaugeSummary = new QLabel(foldVirtualGauge);
        lblGaugeSummary->setObjectName(QStringLiteral("motionGaugeSummaryLabel"));
        lblGaugeSummary->setMinimumWidth(0);
        lblGaugeSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lblGaugeSummary->setWordWrap(true);
        lblGaugeSummary->setTextFormat(Qt::PlainText);
        lblGaugeSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lblGaugeSummary->setText(m_lastResult.flexBodies.empty()
            ? QStringLiteral("待求解含柔性体方案")
            : QStringLiteral("未选定测点"));
        foldVirtualGauge->addRow(lblGaugeSummary);

        auto* btnJumpGaugePeak = new QPushButton(QStringLiteral("跳至峰值帧"), foldVirtualGauge);
        btnJumpGaugePeak->setObjectName(QStringLiteral("motionGaugeJumpPeakBtn"));
        btnJumpGaugePeak->setToolTip(QStringLiteral("将三维动画时间轴跳转至该虚拟测点的全程峰值时刻"));
        auto* btnAddGaugeCurve = new QPushButton(QStringLiteral("添加测点"), foldVirtualGauge);
        btnAddGaugeCurve->setObjectName(QStringLiteral("motionGaugeAddCurveBtn"));
        btnAddGaugeCurve->setToolTip(QStringLiteral("将所选构件热点或节点的位移、应力或应变曲线加入绘图窗口。"));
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
        listCurves->setObjectName(QStringLiteral("motionCurveList"));
        listCurves->setItemDelegate(new CurveListDelegate(listCurves));
        listCurves->setProperty("mxSurface", true);
        listCurves->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        listCurves->setResizeMode(QListView::Adjust);
        listCurves->setSelectionMode(QAbstractItemView::NoSelection);
        listCurves->setMinimumWidth(80);
        listCurves->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldList->addRow(listCurves);
        panel->addSection(foldList);

        // =====================================================================
        // 3. 显示设置（1:1 横轴变量 / 起始时间 / 结束时间 + 信号滤波折叠项）
        // =====================================================================
        auto* foldDisplay = new FoldSection(QStringLiteral("显示设置"), panel->bodyWidget());

        auto* cmbXAxis = addCurveCombo(foldDisplay, QStringLiteral("横轴变量"), QStringLiteral("motionCurveXAxisCombo"));

        const double initT0 = m_plotWidget ? m_plotWidget->timeWindowStart() : 0.0;
        const double initT1 = m_plotWidget ? m_plotWidget->timeWindowEnd() : activeScenarioEndTimeSec(10.0);
        auto* edtTimeStart = Detail::makeCalcEdit(initT0, QStringLiteral("s"), false, foldDisplay);
        edtTimeStart->setPlaceholderText(QStringLiteral("0"));
        foldDisplay->addRow(QStringLiteral("起始时间:"), edtTimeStart);

        auto* edtTimeEnd = Detail::makeCalcEdit(initT1, QStringLiteral("s"), false, foldDisplay);
        edtTimeEnd->setPlaceholderText(QStringLiteral("总时长"));
        foldDisplay->addRow(QStringLiteral("结束时间:"), edtTimeEnd);

        auto* cmbSignalMode = new CurveCombo(foldDisplay);
        cmbSignalMode->setObjectName("mxSignalProcessingMode");
        cmbSignalMode->addItem(QStringLiteral("时域曲线"),               static_cast<int>(SignalProcessMode::TimeDomain));
        cmbSignalMode->addItem(QStringLiteral("FFT 单边幅值谱"),         static_cast<int>(SignalProcessMode::FftAmplitude));
        cmbSignalMode->addItem(QStringLiteral("FFT 分贝谱 dB"),     static_cast<int>(SignalProcessMode::FftDb));
        cmbSignalMode->addItem(QStringLiteral("功率谱密度 PSD"),        static_cast<int>(SignalProcessMode::Psd));
        cmbSignalMode->addItem(QStringLiteral("一阶导数 dy/dt"),        static_cast<int>(SignalProcessMode::FirstDerivative));
        cmbSignalMode->addItem(QStringLiteral("二阶导数 d²y/dt²"),      static_cast<int>(SignalProcessMode::SecondDerivative));
        cmbSignalMode->addItem(QStringLiteral("累积时间积分 ∫y dt"),    static_cast<int>(SignalProcessMode::CumulativeIntegral));
        cmbSignalMode->addItem(QStringLiteral("巴特沃斯零相位低通"),     static_cast<int>(SignalProcessMode::LowPassButterworth));
        cmbSignalMode->addItem(QStringLiteral("移动平均"),       static_cast<int>(SignalProcessMode::MovingAverage));
        if (m_plotWidget)
        {
            const int mi = cmbSignalMode->findData(static_cast<int>(m_plotWidget->signalProcessMode()));
            if (mi >= 0) cmbSignalMode->setCurrentIndex(mi);
        }
        foldDisplay->addRow(QStringLiteral("信号处理:"), cmbSignalMode);

        auto* cmbFftWin = new CurveCombo(foldDisplay);
        cmbFftWin->addItem(QStringLiteral("Hann 汉宁窗"),        static_cast<int>(FftWindowKind::Hann));
        cmbFftWin->addItem(QStringLiteral("Hamming 海明窗"),     static_cast<int>(FftWindowKind::Hamming));
        cmbFftWin->addItem(QStringLiteral("Blackman 布莱克曼窗"),static_cast<int>(FftWindowKind::Blackman));
        cmbFftWin->addItem(QStringLiteral("Rectangular 矩形窗"), static_cast<int>(FftWindowKind::Rectangular));
        if (m_plotWidget)
        {
            const int wi = cmbFftWin->findData(static_cast<int>(m_plotWidget->fftWindowKind()));
            if (wi >= 0) cmbFftWin->setCurrentIndex(wi);
        }
        cmbFftWin->setObjectName("mxSignalWindow");
        foldDisplay->addRow(QStringLiteral("窗函数:"), cmbFftWin);
        auto* regularOnly=new QCheckBox(QStringLiteral("仅常规帧"),foldDisplay);
        regularOnly->setObjectName("mxSignalRegularFrames");
        regularOnly->setChecked(m_plotWidget && m_plotWidget->regularFramesOnly());
        regularOnly->setToolTip(QStringLiteral("按本次求解的输出步长选取原始帧，跳过额外的事件帧。缺少常规帧时停止计算，不作插值。"));
        foldDisplay->addRow(regularOnly);

        auto* edtCutoff = Detail::makeCalcEdit(m_plotWidget ? m_plotWidget->filterCutoffHz() : 25.0, QStringLiteral("Hz"), true, foldDisplay);
        foldDisplay->addRow(QStringLiteral("截止频率:"), edtCutoff);

        auto* spnSmooth = new QSpinBox(foldDisplay);
        spnSmooth->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spnSmooth->setRange(2, 201);
        spnSmooth->setSingleStep(1);
        spnSmooth->setObjectName("mxSignalMovingSamples");
        spnSmooth->setToolTip(QStringLiteral("按实际采样点数平均。偶数窗口以当前点和前一点之间为中心，首尾用可用点数计算。"));
        edtCutoff->setObjectName("mxSignalLowPassHz");
        edtCutoff->setToolTip(QStringLiteral("截止频率为二阶单程滤波的半功率点。正向和反向各计算一次，截止处最终幅值为原值的一半。"));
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
            foldDisplay->setRowVisible(regularOnly,isSpec);
            if(m_plotWidget) {
                const QSignalBlocker blocker(regularOnly);
                regularOnly->setChecked(m_plotWidget->regularFramesOnly());
                regularOnly->setEnabled(m_plotWidget->recordedStepSizeSec()>0. || regularOnly->isChecked());
            }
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
        tblStats->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        tblStats->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblStats->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblStats->setSelectionMode(QAbstractItemView::SingleSelection);
        tblStats->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 6; ++c)
            tblStats->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
        tblStats->setMinimumWidth(64);
        tblStats->setFixedHeight(4 * UiMetrics::controlHeight());
        tblStats->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldSignalAnalysis->addRow(tblStats);

        auto* cmbSignalTarget = addCurveCombo(foldSignalAnalysis, QStringLiteral("目标曲线"), QStringLiteral("motionSignalTargetCombo"));

        auto* btnFftSpectrum     = new QPushButton(QStringLiteral("FFT频谱"), foldSignalAnalysis);
        btnFftSpectrum->setObjectName(QStringLiteral("motionCurveFftBtn"));
        btnFftSpectrum->setToolTip(QStringLiteral("对当前可见时域响应曲线执行加窗 FFT 变换并绘制幅频频谱"));
        auto* btnRestoreTimePlot = new QPushButton(QStringLiteral("返回时域"), foldSignalAnalysis);
        btnRestoreTimePlot->setObjectName(QStringLiteral("motionCurveRestoreTimeBtn"));
        btnRestoreTimePlot->setToolTip(QStringLiteral("清除试验对比，恢复原始时间历程。"));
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
        lblSignalDiagnostics->setMinimumWidth(0);
        lblSignalDiagnostics->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lblSignalDiagnostics->setWordWrap(true);
        lblSignalDiagnostics->setStyleSheet(QStringLiteral(
            "QLabel { color: %1; background-color: %2; border: 1px solid %3; "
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
        configureCurveLayout(panel->bodyWidget()->layout());

        // =====================================================================
        // 数据刷新与双向绑定
        // =====================================================================
        auto refreshGaugeSummaryPreview = [=] {
            btnJumpGaugePeak->setEnabled(false);
            btnAddGaugeCurve->setEnabled(false);
            const int fi = cmbFlexBody->currentData().toInt();
            if (fi < 0 || fi >= static_cast<int>(m_flexEvaluators.size()) ||
                fi >= static_cast<int>(m_lastResult.flexBodies.size()))
            {
                lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
                return;
            }
            const auto q = static_cast<MxMotionCore::FlexDynamicQuantity>(cmbFlexQty->currentData().toInt());
            const bool autoPeak = (cmbGaugeMode->currentData().toInt() < 0);
            const int reqNode = autoPeak ? -1 : spnFlexNode->value()-1;
            const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(fi)];
            const auto rep = m_flexEvaluators[static_cast<std::size_t>(fi)].evaluateVirtualGauge(
                fb, m_lastResult.frames, q, reqNode);
            if (!rep.valid)
            {
                lblGaugeSummary->setText(QStringLiteral("该节点缺少所选物理量的数据。"));
                return;
            }
            if (autoPeak)
            {
                QSignalBlocker b(spnFlexNode);
                spnFlexNode->setValue(rep.resolvedNodeIndex+1);
            }
            btnJumpGaugePeak->setEnabled(true);
            btnAddGaugeCurve->setEnabled(rep.timeSeriesSec.size()>1);
            lblGaugeSummary->setText(QStringLiteral("节点 #%1    峰值 %2 %3\n第 %4 帧    %5 s")
                .arg(rep.nodeNumber).arg(rep.peakAbsSignedValue,0,'g',6)
                .arg(rep.unit=="-"?QString():rep.unit).arg(rep.peakFrameIndex+1).arg(rep.peakTimeSec,0,'g',8));
        };

        auto rebuildHierarchySelectors = [=] {
            if (!m_plotWidget)
                return;
            const auto& chs = m_plotWidget->discoveredChannels();
            QSignalBlocker b1(cmbDomain);
            cmbDomain->clear();
            QStringList seenDomains;
            for (const auto& c : chs)
            {
                if (!seenDomains.contains(c.domainKey))
                {
                    seenDomains.push_back(c.domainKey);
                    static const QMap<QString, QString> groups{
                        {"joints", "运动副与约束"}, {"drives", "驱动"}, {"control", "传感与控制"},
                        {"springs", "弹簧与绳索"}, {"forces", "力元"}, {"multiphysics", "机电液系统"}, {"flex", "柔性体"}};
                    cmbDomain->addItem(groups.value(c.domainKey, c.domainLabel), c.domainKey);
                }
            }
            if (!m_lastResult.flexBodies.empty() && !seenDomains.contains(QStringLiteral("__virtual_gauge__")))
            {
                cmbDomain->addItem(QStringLiteral("柔性体应变片测点"), QStringLiteral("__virtual_gauge__"));
            }
        };

        constexpr int typeRole = Qt::UserRole + 1;
        constexpr int nameRole = Qt::UserRole + 2;
        auto rebuildEntitiesForDomain = [=] {
            if (!m_plotWidget)
                return;
            const QString dom = cmbDomain->currentData().toString();
            const bool isGaugeDom = dom == QLatin1String("__virtual_gauge__");
            foldVirtualGauge->setVisible(!m_lastResult.flexBodies.empty() || dom == QLatin1String("flex") || isGaugeDom);
            cmbDomain->setToolTip(cmbDomain->currentText());

            const QSignalBlocker block(cmbEntity);
            cmbEntity->clear();
            if (isGaugeDom)
                cmbEntity->addItem(QStringLiteral("动应力/应变测点"), -1);

            QSet<QString> subTypes;
            for (const auto& c : m_plotWidget->discoveredChannels())
                if (c.domainKey == dom)
                    subTypes.insert(c.domainLabel);

            QSet<QString> seen;
            for (const auto& c : m_plotWidget->discoveredChannels()) {
                if (c.domainKey != dom)
                    continue;
                const QString key = QStringLiteral("%1:%2:%3").arg(c.entityId).arg(c.domainLabel, c.entityLabel);
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                const QString label = subTypes.size() > 1
                    ? QStringLiteral("[%1] %2").arg(c.domainLabel, c.entityLabel) : c.entityLabel;
                const int i = cmbEntity->count();
                cmbEntity->addItem(label, c.entityId);
                cmbEntity->setItemData(i, c.domainLabel, typeRole);
                cmbEntity->setItemData(i, c.entityLabel, nameRole);
                cmbEntity->setItemData(i, label, Qt::ToolTipRole);
            }
            cmbEntity->setEnabled(cmbEntity->count() > 1);
        };

        // 横轴保留时间、图中各通道和上方分级选择。旧工程的独立横轴始终可回读。
        auto refreshXAxis = [=] {
            if (!m_plotWidget)
                return;
            const QSignalBlocker block(cmbXAxis);
            const auto& channels = m_plotWidget->discoveredChannels();
            const int current = m_plotWidget->xAxisChannelIndex();
            cmbXAxis->clear();
            cmbXAxis->addItem(QStringLiteral("时间 / s"), -1);
            auto append = [&](int index, const QString& label) {
                if (index < 0 || index >= channels.size() || cmbXAxis->findData(index) >= 0)
                    return;
                const QString name = label.isEmpty() ? channels[index].label : label;
                cmbXAxis->addItem(name, index);
                cmbXAxis->setItemData(cmbXAxis->count() - 1, channels[index].label, Qt::ToolTipRole);
            };
            for (const auto& ov : m_plotWidget->overlayCurves())
                if (!ov.isExternalTest)
                    append(ov.channelIndex, {});
            append(current, {});
            append(selector->channel(), {});
            cmbXAxis->setCurrentIndex(qMax(0, cmbXAxis->findData(current)));
            cmbXAxis->setToolTip(cmbXAxis->currentText() + QStringLiteral("\n可选时间、已添加曲线或上方选定的物理量。"));
        };
        selector->onChanged = refreshXAxis;
        auto rebuildVarsForEntity = [=](int preferredChannel = -1) {
            const QString dom = cmbDomain->currentData().toString();
            const bool isGauge = dom == QLatin1String("__virtual_gauge__");
            cmbEntity->setToolTip(cmbEntity->currentText());
            QVector<CurveChoice> choices;
            if (m_plotWidget && !isGauge) {
                for (const auto& c : m_plotWidget->discoveredChannels()) {
                    if (c.domainKey == dom && c.entityId == cmbEntity->currentData().toInt()
                        && c.domainLabel == cmbEntity->currentData(typeRole).toString()
                        && c.entityLabel == cmbEntity->currentData(nameRole).toString())
                        choices.append(plotCurveChoice(c));
                }
            }
            selector->setChoices(std::move(choices), preferredChannel,
                                 isGauge ? QStringLiteral("在测点中选择") : QStringLiteral("无可用物理量"));
            btnAddCurve->setEnabled(isGauge || selector->channel() >= 0);
            refreshXAxis();
        };

        auto rebuildCurveListAndStats = [=] {
            if (!m_plotWidget)
                return;
            refreshXAxis();
            const auto& ovs = m_plotWidget->overlayCurves();

            // 1:1 曲线列表 QListWidget 行（色块钮 + 曲线名 + 显示复选框 + 删除钮）
            listCurves->clear();
            {
                QSignalBlocker bt(cmbSignalTarget);
                cmbSignalTarget->clear();
            }

            for (int i = 0; i < ovs.size(); ++i)
            {
                const auto& ov = ovs[i];
                const bool xOnly = m_plotWidget->isHorizontalSource(ov.channelIndex);
                if (ov.visible && !ov.isExternalTest && !xOnly)
                {
                    QSignalBlocker bt(cmbSignalTarget);
                    cmbSignalTarget->addItem(ov.title, ov.uid);
                    cmbSignalTarget->setItemData(cmbSignalTarget->count() - 1, ov.title, Qt::ToolTipRole);
                }

                auto* item = new QListWidgetItem(listCurves);

                auto* rowW = new QWidget(listCurves);
                rowW->setMinimumWidth(0);
                auto* rowLay = new QHBoxLayout(rowW);
                rowLay->setContentsMargins(4, 2, 4, 2);
                rowLay->setSpacing(5);

                auto* btnSwatch = new QToolButton(rowW);
                btnSwatch->setProperty("mxBtnNoTheme", true);
                btnSwatch->setProperty("mxBtnNoMinCap", true);
                const int swatch = UiMetrics::choiceSize();
                btnSwatch->setFixedSize(swatch, swatch);
                btnSwatch->setCursor(Qt::PointingHandCursor);
                btnSwatch->setToolTip(QStringLiteral("点击修改曲线颜色"));
                btnSwatch->setStyleSheet(QStringLiteral(
                    "QToolButton { background-color:%1; border:1px solid %2; border-radius:2px; padding:0px; }")
                    .arg(ov.color.name(), UiPalette::borderHex()));

                auto* lblTitle = new CurveRowLabel(ov.title, rowW);

                auto* chkVis = new QCheckBox(QStringLiteral("显示"), rowW);
                chkVis->setChecked(ov.visible);
                if (xOnly) {
                    chkVis->hide();
                    auto* axisLabel = new QLabel(QStringLiteral("横轴"), rowW);
                    axisLabel->setToolTip(QStringLiteral("在显示设置中切换横轴变量，可将此通道恢复为纵轴曲线。"));
                    rowLay->addWidget(btnSwatch);
                    rowLay->addWidget(lblTitle, 1);
                    rowLay->addWidget(axisLabel);
                }

                auto* btnDel = new QPushButton(QStringLiteral("删除"), rowW);
                btnDel->setToolTip(QStringLiteral("从当前曲线列表中移除该响应曲线"));
                styleCompactActionBtn(btnDel, false, 36);
                btnDel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

                if (!xOnly) {
                    rowLay->addWidget(btnSwatch, 0);
                    rowLay->addWidget(lblTitle, 1);
                    rowLay->addWidget(chkVis, 0);
                }
                rowLay->addWidget(btnDel, 0);
                item->setSizeHint(QSize(0, rowW->sizeHint().height()));
                listCurves->setItemWidget(item, rowW);

                QObject::connect(btnSwatch, &QToolButton::clicked, panel, [this, i, persistRequestsToScenario] {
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

            resizeCurveList(listCurves);
            {
                QSignalBlocker bt(cmbSignalTarget);
                const int idx = cmbSignalTarget->findData(m_plotWidget->analysisTargetUid());
                cmbSignalTarget->setCurrentIndex(idx);
                cmbSignalTarget->setToolTip(cmbSignalTarget->currentText());
                cmbSignalTarget->setEnabled(idx >= 0);
                const bool continuous=idx>=0 && !m_plotWidget->targetIsState();
                btnFftSpectrum->setEnabled(continuous);
                btnImportTestCsv->setEnabled(continuous);
                btnFftSpectrum->setToolTip(m_plotWidget->targetIsState()?QStringLiteral("动作状态只支持时域查看。"):
                    QStringLiteral("按当前时段及窗函数计算目标曲线的单边幅值谱。"));
                const bool xy = m_plotWidget->xAxisChannelIndex() >= 0;
                btnRestoreTimePlot->setText(xy ? QStringLiteral("返回原图") : QStringLiteral("返回时域"));
                btnRestoreTimePlot->setToolTip(xy
                    ? QStringLiteral("清除试验对比，恢复原来的 X-Y 曲线。")
                    : QStringLiteral("清除试验对比，恢复原始时间历程。"));
            }

            // 1:1 六列统计表（曲线 | 最小 | 最大 | 均值 | RMS | 峰峰）
            auto fmtCompact = [](double v) -> QString {
                return std::isfinite(v)?QString::number(v,'g',5):QStringLiteral("—");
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

            const auto tc=m_plotWidget->currentTestComparison();
            const auto fft=m_plotWidget->currentFftResult();
            const auto st=m_plotWidget->currentStats();
            QString diagnostics=m_plotWidget->processingIssue(),full;
            if (diagnostics.isEmpty()) {
                if (m_plotWidget->targetIsState()) diagnostics=m_plotWidget->targetStateText();
                else if (m_plotWidget->isSpectrumMode() && fft.valid) {
                    diagnostics=MxMotionExt::MotionSpectrum::concise(fft);
                    full=fft.summaryLine();
                } else if (tc.valid && m_plotWidget->signalProcessMode()==SignalProcessMode::TimeDomain &&
                           m_plotWidget->xAxisChannelIndex()<0) {
                    diagnostics=tc.summaryLine();
                } else if (st.sampleCount>0) {
                    diagnostics=QStringLiteral("极值 %1 ～ %2    RMS %3")
                        .arg(fmtCompact(st.minVal),fmtCompact(st.maxVal),fmtCompact(st.rmsVal));
                    full=st.seriesTitle+"\n"+diagnostics;
                }
            }
            lblSignalDiagnostics->setTextFormat(Qt::PlainText);
            lblSignalDiagnostics->setText(diagnostics);
            lblSignalDiagnostics->setToolTip(full.isEmpty()?diagnostics:full);
            lblSignalDiagnostics->setVisible(!diagnostics.isEmpty());

            if (m_plotWidget)
            {
                QSignalBlocker bm(cmbSignalMode);
                const int mi = cmbSignalMode->findData(static_cast<int>(m_plotWidget->signalProcessMode()));
                if (mi >= 0) cmbSignalMode->setCurrentIndex(mi);
                syncSignalAuxRows();
            }
        };

        rebuildHierarchySelectors();
        // 再打开面板时定位最近一条可见曲线，不改动叠加列表或横轴。
        const DiscoveredChannelInfo* selected = nullptr;
        if (m_plotWidget) {
            const auto& channels = m_plotWidget->discoveredChannels();
            for (const auto& ov : m_plotWidget->overlayCurves())
                if (ov.visible && !ov.isExternalTest && !m_plotWidget->isHorizontalSource(ov.channelIndex) &&
                    ov.channelIndex >= 0 && ov.channelIndex < channels.size())
                    selected = &channels[ov.channelIndex];
        }
        if (selected)
            cmbDomain->setCurrentIndex(cmbDomain->findData(selected->domainKey));
        cmbDomain->setEnabled(cmbDomain->count() > 1);
        rebuildEntitiesForDomain();
        if (selected) {
            for (int i = 0; i < cmbEntity->count(); ++i) {
                if (cmbEntity->itemData(i).toInt() == selected->entityId
                    && cmbEntity->itemData(i, typeRole).toString() == selected->domainLabel
                    && cmbEntity->itemData(i, nameRole).toString() == selected->entityLabel) {
                    cmbEntity->setCurrentIndex(i);
                    break;
                }
            }
        }
        rebuildVarsForEntity(selected ? selected->flatIndex : -1);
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
            const int chIdx = selector->channel();
            if (chIdx < 0 || chIdx >= m_plotWidget->discoveredChannels().size())
                return;
            m_plotWidget->addOverlayChannel(chIdx, {});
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
        QObject::connect(cmbGaugeGroup,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] {
            refreshGaugeOptions(cmbGaugeGroup->currentData().toInt());
            refreshGaugeSummaryPreview();
        });
        QObject::connect(cmbFlexBody, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            refreshGaugeOptions();
            setVirtualStrainGaugeProbeOverlay(false);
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
                spnFlexNode->setValue(bestNode+1);
            }
            gaugePicker->setCoordinate(bestPos);
            setVirtualStrainGaugeProbeOverlay(true, fi, bestNode, bestPos);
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
                fb, m_lastResult.frames, q, autoPeak ? -1 : spnFlexNode->value()-1);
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
            setVirtualStrainGaugeProbeOverlay(true, fi, node0, probePos);
            const QString title = QStringLiteral("%1 · 节点 #%2 · %3").arg(FlexReview::name(m_lastPreparedInput.document,fb.bodyId))
                .arg(rep.nodeNumber).arg(MxMotionCore::flexQuantityDisplayName(q));
            m_plotWidget->addCustomOverlaySeries(title, rep.unit, rep.timeSeriesSec, rep.valueSeries, QColor(230, 36, 92));
            showCurvePlotDock(m_plotWidget->isSpectrumMode());
            refreshGaugeSummaryPreview();
        });

        QObject::connect(btnJumpGaugePeak, &QPushButton::clicked, panel, [=] {
            const int fi=cmbFlexBody->currentData().toInt();
            if (fi<0 || fi>=int(m_flexEvaluators.size()) || fi>=int(m_lastResult.flexBodies.size())) return;
            const auto& fb=m_lastResult.flexBodies[fi];
            const auto q=static_cast<FlexReview::Q>(cmbFlexQty->currentData().toInt());
            const auto rep=m_flexEvaluators[fi].evaluateVirtualGauge(fb,m_lastResult.frames,q,
                cmbGaugeMode->currentData().toInt()<0 ? -1 : spnFlexNode->value()-1);
            if (!rep.valid) return;
            setAnimationPlaying(false);
            setContourFlexScope(fi);
            setContourQuantity(q);
            seekAnimationFrame(rep.peakFrameIndex);
            setVirtualStrainGaugeProbeOverlay(true,fi,rep.resolvedNodeIndex,rep.restPositionMm);
        });

        // 显示设置联动
        QObject::connect(cmbXAxis, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            if (m_plotWidget)
                m_plotWidget->setXAxisChannelIndex(cmbXAxis->currentData().toInt());
            persistRequestsToScenario();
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
        QObject::connect(regularOnly,&QCheckBox::toggled,panel,[=](bool checked){
            if(m_plotWidget)m_plotWidget->setRegularFramesOnly(checked);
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
        QObject::connect(cmbSignalTarget, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int i) {
            if (m_plotWidget && i >= 0)
                m_plotWidget->setAnalysisTargetUid(cmbSignalTarget->currentData().toInt());
        });
        QObject::connect(btnFftSpectrum, &QPushButton::clicked, panel, [=] {
            if (!m_plotWidget)
                return;
            m_plotWidget->setSignalProcessMode(SignalProcessMode::FftAmplitude, true);
            showCurvePlotDock(true);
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
                m_plotWidget->setSignalProcessMode(SignalProcessMode::TimeDomain);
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

            QString error;
            if (!m_plotWidget->exportCurrentCsv(path, &error, 0.0, spnExportInterval->value()))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("曲线导出失败"), error);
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
