#pragma execution_character_set("utf-8")

#include "mMotionLinearizationPanel.h"
#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionMediaExporter.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mCalcLineEdit.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace MechMainWindow
{
    namespace
    {
        MechPreData::mViewportModel* currentViewportModel()
        {
            return MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        }

        ModelData::mModelData* currentModelData(int* outModelId = nullptr)
        {
            auto* vm = currentViewportModel();
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outModelId)
                *outModelId = md ? md->getModelDataID() : 0;
            return md;
        }

        void logWorkbenchMessage(const QString& text, bool isError = false)
        {
            emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(text, isError);
        }

        void styleCompactActionBtn(QPushButton* btn, int minWidthPx = 38, int maxWidthPx = 0)
        {
            if (!btn)
                return;
            const int h = MxFunctions::UiMetrics::controlHeight();
            const int r = MxFunctions::UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMinimumWidth(minWidthPx);
            if (maxWidthPx > 0)
                btn->setMaximumWidth(maxWidthPx);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                "border-radius: %4px; padding: 0px 5px; min-height: %5px; max-height: %5px; }"
                "QPushButton:hover { background-color: %6; border-color: %7; }"
                "QPushButton:disabled { color: %8; border-color: %3; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex())
                .arg(r)
                .arg(h)
                .arg(MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::focusHex(),
                     MxFunctions::UiPalette::disabledHex()));
        }

        QString compactListQss()
        {
            return QStringLiteral(
                "QListWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; padding: 1px; }"
                "QListWidget::item { min-height: 22px; padding: 1px 3px; }"
                "QListWidget::item:hover { background-color: %4; }"
                "QListWidget::item:selected { background-color: %5; color: %2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::selectedHex());
        }

        QString compactTableQss()
        {
            return QStringLiteral(
                "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; gridline-color: %3; }"
                "QHeaderView::section { background-color: %4; color: %2; border: none; border-right: 1px solid %3; border-bottom: 1px solid %3; padding: 0px 3px; min-height: %5px; max-height: %5px; }"
                "QTableWidget::item { padding: 0px 3px; }"
                "QTableWidget::item:selected { background-color: %6; color: %2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::headerHex())
                .arg(MxFunctions::UiMetrics::controlHeight())
                .arg(MxFunctions::UiPalette::selectedHex());
        }

        QColor stabilityForegroundColor(const QString& status)
        {
            if (status == QLatin1String("发散"))
                return MxFunctions::UiPalette::error();
            if (status == QLatin1String("临界"))
                return MxFunctions::UiPalette::warning();
            return MxFunctions::UiPalette::success();
        }

        // 复平面特征根分布绘图组件（含阻尼比射线与稳定性虚轴边界）
        class SPlaneEigenPlotWidget final : public QWidget
        {
        public:
            explicit SPlaneEigenPlotWidget(const MotionOcc::LinearizedStateSpaceResult& res, QWidget* parent = nullptr)
                : QWidget(parent)
                , m_result(res)
            {
                setMinimumSize(460, 320);
                setMouseTracking(true);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);

                const QRect full = rect();
                p.fillRect(full, QColor(MxFunctions::UiPalette::surfaceHex()));
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                p.drawRect(full.adjusted(0, 0, -1, -1));

                const int padL = 62, padR = 24, padT = 24, padB = 42;
                const QRect plot = full.adjusted(padL, padT, -padR, -padB);
                if (plot.width() < 40 || plot.height() < 40)
                    return;
                m_plotRect = plot;

                double minRe = -10.0, maxRe = 2.0, maxIm = 10.0;
                if (!m_result.modes.isEmpty()) {
                    minRe = -1.0;
                    maxRe = 0.5;
                    maxIm = 1.0;
                    for (const auto& m : m_result.modes) {
                        minRe = std::min(minRe, m.realPart);
                        maxRe = std::max(maxRe, m.realPart);
                        maxIm = std::max(maxIm, std::abs(m.imagPart));
                    }
                    const double spanRe = std::max(1.0, maxRe - minRe);
                    minRe -= 0.15 * spanRe;
                    maxRe = std::max(0.08 * spanRe, maxRe + 0.12 * spanRe);
                    maxIm = std::max(1.0, maxIm * 1.18);
                }
                m_minRe = minRe;
                m_maxRe = maxRe;
                m_maxIm = maxIm;

                const auto mapPt = [&](double re, double im) -> QPointF {
                    const double x = plot.left() + (re - minRe) / std::max(1e-9, maxRe - minRe) * plot.width();
                    const double y = plot.center().y() - (im / std::max(1e-9, maxIm)) * (0.5 * plot.height());
                    return QPointF(x, y);
                };

                // Shaded unstable right-half plane (Re > 0)
                if (maxRe > 0.0 && minRe < maxRe) {
                    const double zeroX = std::clamp(mapPt(0.0, 0.0).x(),
                                                    static_cast<double>(plot.left()),
                                                    static_cast<double>(plot.right()));
                    QColor unstableTint = MxFunctions::UiPalette::error();
                    unstableTint.setAlpha(18);
                    p.fillRect(QRectF(zeroX, plot.top(), plot.right() - zeroX, plot.height()), unstableTint);
                }

                // Grid lines
                QPen gridPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine);
                p.setPen(gridPen);
                for (int i = 1; i <= 4; ++i) {
                    const double gx = plot.left() + (plot.width() * i) / 5.0;
                    p.drawLine(QPointF(gx, plot.top()), QPointF(gx, plot.bottom()));
                    const double gy = plot.top() + (plot.height() * i) / 5.0;
                    p.drawLine(QPointF(plot.left(), gy), QPointF(plot.right(), gy));
                }

                // Constant damping ratio rays from origin into LHP (zeta = 0.1, 0.3, 0.5, 0.707)
                if (minRe < 0.0 && maxRe >= 0.0) {
                    const QPointF origin = mapPt(0.0, 0.0);
                    QPen rayPen(QColor(MxFunctions::UiPalette::mutedHex()), 1, Qt::DashLine);
                    rayPen.setColor(QColor(150, 158, 170, 110));
                    p.setPen(rayPen);
                    p.save();
                    p.setClipRect(plot);
                    const double zetas[] = {0.1, 0.3, 0.5, 0.707};
                    const double rDiag = std::hypot(minRe, maxIm) * 1.5;
                    for (double z : zetas) {
                        const double sinPhi = std::sqrt(std::max(0.0, 1.0 - z * z));
                        p.drawLine(origin, mapPt(-z * rDiag, +sinPhi * rDiag));
                        p.drawLine(origin, mapPt(-z * rDiag, -sinPhi * rDiag));
                    }
                    p.restore();
                }

                // Real & Imaginary axes
                QPen axisPen(QColor(MxFunctions::UiPalette::mutedHex()), 1.2);
                p.setPen(axisPen);
                const QPointF zeroPt = mapPt(0.0, 0.0);
                p.drawLine(QPointF(plot.left(), zeroPt.y()), QPointF(plot.right(), zeroPt.y()));
                if (zeroPt.x() >= plot.left() && zeroPt.x() <= plot.right()) {
                    QPen jwPen(MxFunctions::UiPalette::warning(), 1.3, Qt::DashDotLine);
                    p.setPen(jwPen);
                    p.drawLine(QPointF(zeroPt.x(), plot.top()), QPointF(zeroPt.x(), plot.bottom()));
                }

                // Border & axis labels
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                p.drawRect(plot);

                p.setPen(QColor(MxFunctions::UiPalette::textHex()));
                p.drawText(QRect(plot.left(), full.bottom() - 24, plot.width(), 20),
                           Qt::AlignCenter, QStringLiteral("实部 σ (1/s)"));
                p.save();
                p.translate(16, plot.center().y());
                p.rotate(-90.0);
                p.drawText(QRect(-90, -10, 180, 20), Qt::AlignCenter, QStringLiteral("虚部 jω (rad/s)"));
                p.restore();

                p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                p.drawText(QRect(plot.left(), plot.bottom() + 3, 90, 16),
                           Qt::AlignLeft | Qt::AlignVCenter, QString::number(minRe, 'g', 4));
                p.drawText(QRect(plot.right() - 90, plot.bottom() + 3, 90, 16),
                           Qt::AlignRight | Qt::AlignVCenter, QString::number(maxRe, 'g', 4));
                p.drawText(QRect(4, plot.top() - 4, padL - 8, 16),
                           Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("+%1").arg(maxIm, 0, 'g', 4));
                p.drawText(QRect(4, plot.bottom() - 12, padL - 8, 16),
                           Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("-%1").arg(maxIm, 0, 'g', 4));

                // Draw complex poles as crisp 'x' markers
                m_screenPoles.clear();
                const double arm = 4.5;
                for (const auto& m : m_result.modes) {
                    const QColor col = stabilityForegroundColor(m.stabilityStatus);
                    p.setPen(QPen(col, 2.0));
                    const auto drawCross = [&](const QPointF& pt) {
                        p.drawLine(QPointF(pt.x() - arm, pt.y() - arm), QPointF(pt.x() + arm, pt.y() + arm));
                        p.drawLine(QPointF(pt.x() - arm, pt.y() + arm), QPointF(pt.x() + arm, pt.y() - arm));
                        m_screenPoles.push_back({pt, m});
                    };
                    if (m.isComplexPair && m.imagPart > 1e-9) {
                        drawCross(mapPt(m.realPart, +m.imagPart));
                        drawCross(mapPt(m.realPart, -m.imagPart));
                    } else {
                        drawCross(mapPt(m.realPart, 0.0));
                    }
                }
            }

            void mouseMoveEvent(QMouseEvent* ev) override
            {
                const QPointF pos = ev->pos();
                for (const auto& sp : m_screenPoles) {
                    if (std::hypot(pos.x() - sp.first.x(), pos.y() - sp.first.y()) <= 9.0) {
                        const auto& m = sp.second;
                        const QString tip = QStringLiteral(
                            "模态 #%1 (%2)\n特征根: %3 %4 j%5 (1/s)\n有阻尼频率: %6 Hz | 无阻尼频率: %7 Hz\n阻尼比: %8 %\n主导状态: %9 (%10 %)")
                            .arg(m.modeIndex)
                            .arg(m.stabilityStatus)
                            .arg(m.realPart, 0, 'g', 5)
                            .arg(QStringLiteral("±"))
                            .arg(m.imagPart, 0, 'g', 5)
                            .arg(m.dampedFreqHz, 0, 'f', 3)
                            .arg(m.undampedFreqHz, 0, 'f', 3)
                            .arg(m.dampingRatioPct, 0, 'f', 2)
                            .arg(m.dominantStateName)
                            .arg(m.participationPct, 0, 'f', 1);
                        QToolTip::showText(ev->globalPos(), tip, this);
                        return;
                    }
                }
                QWidget::mouseMoveEvent(ev);
            }

        private:
            const MotionOcc::LinearizedStateSpaceResult& m_result;
            QRect m_plotRect;
            double m_minRe = -10.0, m_maxRe = 2.0, m_maxIm = 10.0;
            QVector<QPair<QPointF, MotionOcc::SystemEigenMode>> m_screenPoles;
        };

        // 构件/元件级模态能量分布分组水平条形图组件（动能 / 应变能 / 耗散能 %）
        class ModalEnergyBarWidget final : public QWidget
        {
        public:
            explicit ModalEnergyBarWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(460, 210);
            }

            void setModeEnergy(const MotionOcc::SystemEigenMode& mode)
            {
                m_mode = mode;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);

                const QRect full = rect();
                p.fillRect(full, QColor(MxFunctions::UiPalette::surfaceHex()));
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                p.drawRect(full.adjusted(0, 0, -1, -1));

                const QColor cKe(37, 99, 235);   // #2563EB 动能
                const QColor cSe(13, 148, 136);  // #0D9488 应变能
                const QColor cDe(217, 119, 6);   // #D97706 耗散能

                // Top legend row
                const int legendY = 8;
                int lx = 14;
                const auto drawLegend = [&](const QColor& col, const QString& txt) {
                    p.fillRect(QRect(lx, legendY + 3, 12, 10), col);
                    p.setPen(QColor(MxFunctions::UiPalette::textHex()));
                    p.drawText(QRect(lx + 16, legendY, 108, 16), Qt::AlignLeft | Qt::AlignVCenter, txt);
                    lx += 126;
                };
                drawLegend(cKe, QStringLiteral("动能占比 (%)"));
                drawLegend(cSe, QStringLiteral("应变能占比 (%)"));
                drawLegend(cDe, QStringLiteral("阻尼耗散占比 (%)"));

                if (m_mode.energyBreakdown.isEmpty()) {
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(full.adjusted(12, 28, -12, -12), Qt::AlignCenter,
                               QStringLiteral("当前模态无可分解的机械/弹性元件能量分布"));
                    return;
                }

                const int maxRows = std::min(7, m_mode.energyBreakdown.size());
                const int padL = 136, padR = 54, padT = 32, padB = 22;
                const QRect area = full.adjusted(padL, padT, -padR, -padB);
                if (area.width() < 60 || area.height() < 40)
                    return;

                // Vertical percentage gridlines (0%, 25%, 50%, 75%, 100%)
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                for (int g = 0; g <= 4; ++g) {
                    const double gx = area.left() + (area.width() * g) / 4.0;
                    p.drawLine(QPointF(gx, area.top()), QPointF(gx, area.bottom()));
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(QRectF(gx - 20, area.bottom() + 2, 40, 16), Qt::AlignCenter,
                               QStringLiteral("%1%").arg(g * 25));
                    p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                }

                const double rowStep = static_cast<double>(area.height()) / std::max(1, maxRows);
                const double barH = std::clamp((rowStep - 6.0) / 3.0, 3.5, 9.0);

                for (int i = 0; i < maxRows; ++i) {
                    const auto& eb = m_mode.energyBreakdown[i];
                    const double yTop = area.top() + i * rowStep + 2.0;

                    p.setPen(QColor(MxFunctions::UiPalette::textHex()));
                    const QString lbl = p.fontMetrics().elidedText(
                        QStringLiteral("%1 [%2]").arg(eb.componentName, eb.category), Qt::ElideRight, padL - 14);
                    p.drawText(QRectF(8, yTop, padL - 14, rowStep - 2.0), Qt::AlignRight | Qt::AlignVCenter, lbl);

                    const double vals[3] = {eb.kineticEnergyPct, eb.strainEnergyPct, eb.dampingEnergyPct};
                    const QColor cols[3] = {cKe, cSe, cDe};
                    for (int b = 0; b < 3; ++b) {
                        const double pct = std::clamp(vals[b], 0.0, 100.0);
                        const double w = (pct / 100.0) * area.width();
                        const double by = yTop + b * (barH + 1.0);
                        if (w >= 0.8) {
                            p.fillRect(QRectF(area.left(), by, w, barH), cols[b]);
                        }
                        if (pct >= 3.0) {
                            p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                            p.drawText(QRectF(area.left() + w + 4.0, by - 2.0, padR - 6.0, barH + 4.0),
                                       Qt::AlignLeft | Qt::AlignVCenter,
                                       QStringLiteral("%1%").arg(pct, 0, 'f', 1));
                        }
                    }
                }
            }

        private:
            MotionOcc::SystemEigenMode m_mode;
        };

        // 多工作状态频域强迫振动 Bode / FRF 传递率绘图组件
        class ForcedVibrationBodePlotWidget final : public QWidget
        {
        public:
            enum class DisplayMode : int
            {
                BodeDbAndPhase = 0,       // 双子图：幅频增益 (dB) + 相频 (°)
                ForcedLinearAmp = 1,      // 强迫稳态响应幅值 |Y(jω)| = |H(jω)|·U0
                TransmissibilityLin = 2   // 隔振传递率 |H(jω)| (线性，含 T=1 隔振阈值线)
            };

            explicit ForcedVibrationBodePlotWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(500, 320);
                setMouseTracking(true);
            }

            void setSeries(const QVector<MotionOcc::FrequencyResponseResult>& frfList,
                           int inputIndex,
                           int outputIndex,
                           DisplayMode mode,
                           bool logFreqAxis)
            {
                m_frfs = frfList;
                m_inputIdx = inputIndex;
                m_outputIdx = outputIndex;
                m_mode = mode;
                m_logX = logFreqAxis;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);

                const QRect full = rect();
                p.fillRect(full, QColor(MxFunctions::UiPalette::surfaceHex()));
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                p.drawRect(full.adjusted(0, 0, -1, -1));

                m_hoverCurves.clear();
                if (m_frfs.isEmpty()) {
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(full, Qt::AlignCenter,
                               QStringLiteral("至少勾选 1 个激励输入 u 与 1 个响应输出 y 后点击“计算”即可生成频域强迫振动频响曲线"));
                    return;
                }

                const auto& primary = m_frfs.back();
                const QString targetUKey = (m_inputIdx >= 0 && m_inputIdx < primary.inputKeys.size())
                                               ? primary.inputKeys[m_inputIdx]
                                               : QString();
                const QString targetYKey = (m_outputIdx >= 0 && m_outputIdx < primary.outputKeys.size())
                                               ? primary.outputKeys[m_outputIdx]
                                               : QString();

                struct CurveData {
                    QString label;
                    QColor color;
                    std::vector<double> freq;
                    std::vector<double> magPlot;
                    std::vector<double> phaseDeg;
                    double peakFreq = 0.0;
                    double peakVal = -1.0e18;
                };

                const QColor paletteCols[5] = {
                    QColor(29, 78, 216),   // #1D4ED8 主蓝
                    QColor(220, 38, 38),   // #DC2626 绯红
                    QColor(5, 150, 105),   // #059669 翠绿
                    QColor(217, 119, 6),   // #D97706 琥珀
                    QColor(124, 58, 237)   // #7C3AED 靛紫
                };

                std::vector<CurveData> curves;
                double fMin = 1.0e18, fMax = 0.0;
                double yMin = 1.0e18, yMax = -1.0e18;

                for (int s = 0; s < m_frfs.size(); ++s) {
                    const auto& frf = m_frfs[s];
                    if (!frf.valid || frf.frequenciesHz.empty() || frf.H.size() != frf.frequenciesHz.size())
                        continue;
                    int uIdx = (!targetUKey.isEmpty()) ? frf.inputKeys.indexOf(targetUKey) : -1;
                    if (uIdx < 0)
                        uIdx = m_inputIdx;
                    int yIdx = (!targetYKey.isEmpty()) ? frf.outputKeys.indexOf(targetYKey) : -1;
                    if (yIdx < 0)
                        yIdx = m_outputIdx;
                    if (uIdx < 0 || yIdx < 0 || yIdx >= frf.H.front().rows() || uIdx >= frf.H.front().cols())
                        continue;

                    CurveData cd;
                    cd.label = frf.operatingLabel.isEmpty()
                                   ? QStringLiteral("工况 #%1 (t=%2 s)").arg(s + 1).arg(frf.operatingTimeSec, 0, 'g', 4)
                                   : frf.operatingLabel;
                    cd.color = paletteCols[curves.size() % 5];
                    const std::size_t n = frf.frequenciesHz.size();
                    cd.freq.reserve(n);
                    cd.magPlot.reserve(n);
                    cd.phaseDeg.reserve(n);
                    for (std::size_t k = 0; k < n; ++k) {
                        const double f = frf.frequenciesHz[k];
                        if (f <= 0.0)
                            continue;
                        const std::complex<double> h = frf.H[k](yIdx, uIdx);
                        const double mag = std::abs(h);
                        double plotY = 0.0;
                        if (m_mode == DisplayMode::BodeDbAndPhase)
                            plotY = 20.0 * std::log10(std::max(1.0e-9, mag));
                        else if (m_mode == DisplayMode::ForcedLinearAmp)
                            plotY = mag * std::max(1.0e-12, frf.excitationAmplitude);
                        else
                            plotY = mag;
                        const double ph = std::atan2(h.imag(), h.real()) * (180.0 / 3.14159265358979323846);

                        cd.freq.push_back(f);
                        cd.magPlot.push_back(plotY);
                        cd.phaseDeg.push_back(ph);
                        fMin = std::min(fMin, f);
                        fMax = std::max(fMax, f);
                        yMin = std::min(yMin, plotY);
                        yMax = std::max(yMax, plotY);
                        if (plotY > cd.peakVal) {
                            cd.peakVal = plotY;
                            cd.peakFreq = f;
                        }
                    }
                    if (!cd.freq.empty())
                        curves.push_back(std::move(cd));
                }

                if (curves.empty() || !(fMax > fMin)) {
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(full, Qt::AlignCenter, QStringLiteral("所选输入/输出通道暂无有效频响数据"));
                    return;
                }

                if (m_mode == DisplayMode::BodeDbAndPhase) {
                    yMin = std::min(yMin, -6.0);
                    yMax = std::max(yMax, 3.0);
                    const double span = std::max(6.0, yMax - yMin);
                    yMin -= 0.08 * span;
                    yMax += 0.12 * span;
                } else {
                    yMin = 0.0;
                    if (m_mode == DisplayMode::TransmissibilityLin)
                        yMax = std::max(yMax, 1.2);
                    yMax = std::max(1.0e-9, yMax * 1.15);
                }

                const int padL = 66, padR = 20, padT = 28, padB = 38;
                const bool dualPane = (m_mode == DisplayMode::BodeDbAndPhase);
                const int availH = full.height() - padT - padB;
                if (full.width() - padL - padR < 50 || availH < 60)
                    return;

                const int magH = dualPane ? static_cast<int>(availH * 0.64) : availH;
                const QRect magRect(padL, padT, full.width() - padL - padR, magH);
                const QRect phRect(padL, magRect.bottom() + 14, magRect.width(), std::max(40, availH - magH - 14));
                m_magRect = magRect;

                // Legend bar at top
                int lx = padL;
                for (const auto& c : curves) {
                    p.setPen(QPen(c.color, 2.2));
                    p.drawLine(QPoint(lx, 14), QPoint(lx + 18, 14));
                    p.setPen(QColor(MxFunctions::UiPalette::textHex()));
                    const QString tag = p.fontMetrics().elidedText(c.label, Qt::ElideRight, 165);
                    const int tw = std::min(168, p.fontMetrics().horizontalAdvance(tag) + 8);
                    p.drawText(QRect(lx + 22, 5, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, tag);
                    lx += tw + 30;
                    if (lx > full.right() - 120)
                        break;
                }

                const bool useLog = m_logX && (fMin > 0.0) && (fMax / fMin > 1.2);
                const double x0 = useLog ? std::log10(fMin) : fMin;
                const double x1 = useLog ? std::log10(fMax) : fMax;
                const auto mapX = [&](double f) -> double {
                    const double xv = useLog ? std::log10(std::max(1.0e-12, f)) : f;
                    return magRect.left() + (xv - x0) / std::max(1.0e-12, x1 - x0) * magRect.width();
                };
                const auto mapMagY = [&](double y) -> double {
                    return magRect.bottom() - (y - yMin) / std::max(1.0e-12, yMax - yMin) * magRect.height();
                };
                const auto mapPhY = [&](double deg) -> double {
                    return phRect.bottom() - (deg + 180.0) / 360.0 * phRect.height();
                };

                // Grid & axes for Magnitude pane
                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                for (int i = 0; i <= 4; ++i) {
                    const double gy = magRect.top() + (magRect.height() * i) / 4.0;
                    p.drawLine(QPointF(magRect.left(), gy), QPointF(magRect.right(), gy));
                    const double val = yMax - (yMax - yMin) * (i / 4.0);
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(QRectF(4, gy - 8, padL - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                               QString::number(val, m_mode == DisplayMode::BodeDbAndPhase ? 'f' : 'g',
                                               m_mode == DisplayMode::BodeDbAndPhase ? 1 : 4));
                    p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                }
                for (int i = 0; i <= 5; ++i) {
                    const double gx = magRect.left() + (magRect.width() * i) / 5.0;
                    p.drawLine(QPointF(gx, magRect.top()), QPointF(gx, magRect.bottom()));
                    if (dualPane)
                        p.drawLine(QPointF(gx, phRect.top()), QPointF(gx, phRect.bottom()));
                    const double xv = x0 + (x1 - x0) * (i / 5.0);
                    const double fTick = useLog ? std::pow(10.0, xv) : xv;
                    const int bottomY = (dualPane ? phRect.bottom() : magRect.bottom()) + 3;
                    p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                    p.drawText(QRectF(gx - 34, bottomY, 68, 16), Qt::AlignCenter, QString::number(fTick, 'g', 3));
                    p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                }

                // 0 dB / T = 1.0 vibration isolation threshold reference line
                if (m_mode == DisplayMode::BodeDbAndPhase && yMin <= 0.0 && yMax >= 0.0) {
                    const double yZero = mapMagY(0.0);
                    p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.2, Qt::DashLine));
                    p.drawLine(QPointF(magRect.left(), yZero), QPointF(magRect.right(), yZero));
                    p.drawText(QRectF(magRect.right() - 88, yZero - 16, 84, 15),
                               Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0 dB 隔振线"));
                } else if (m_mode == DisplayMode::TransmissibilityLin && yMax >= 1.0) {
                    const double yOne = mapMagY(1.0);
                    p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.2, Qt::DashLine));
                    p.drawLine(QPointF(magRect.left(), yOne), QPointF(magRect.right(), yOne));
                    p.drawText(QRectF(magRect.right() - 88, yOne - 16, 84, 15),
                               Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("T = 1 隔振线"));
                }

                p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                p.drawRect(magRect);

                // Phase pane grid
                if (dualPane) {
                    p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                    const double phTicks[5] = {180.0, 90.0, 0.0, -90.0, -180.0};
                    for (double deg : phTicks) {
                        const double py = mapPhY(deg);
                        p.drawLine(QPointF(phRect.left(), py), QPointF(phRect.right(), py));
                        p.setPen(QColor(MxFunctions::UiPalette::mutedHex()));
                        p.drawText(QRectF(4, py - 8, padL - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                                   QStringLiteral("%1°").arg(static_cast<int>(deg)));
                        p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1, Qt::DotLine));
                    }
                    p.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1));
                    p.drawRect(phRect);
                }

                // Draw curves
                p.save();
                p.setClipRect(magRect);
                for (const auto& c : curves) {
                    QPainterPath path;
                    HoverCurve hc;
                    hc.label = c.label;
                    for (std::size_t k = 0; k < c.freq.size(); ++k) {
                        const QPointF pt(mapX(c.freq[k]), mapMagY(c.magPlot[k]));
                        if (k == 0)
                            path.moveTo(pt);
                        else
                            path.lineTo(pt);
                        hc.pts.push_back(pt);
                        hc.freq.push_back(c.freq[k]);
                        hc.val.push_back(c.magPlot[k]);
                        hc.phase.push_back(c.phaseDeg[k]);
                    }
                    p.setPen(QPen(c.color, 1.8));
                    p.drawPath(path);

                    // Mark peak resonance dot
                    const QPointF pkPt(mapX(c.peakFreq), mapMagY(c.peakVal));
                    p.setBrush(c.color);
                    p.drawEllipse(pkPt, 3.2, 3.2);
                    p.setBrush(Qt::NoBrush);
                    m_hoverCurves.push_back(std::move(hc));
                }
                p.restore();

                if (dualPane) {
                    p.save();
                    p.setClipRect(phRect);
                    for (const auto& c : curves) {
                        QPainterPath phPath;
                        for (std::size_t k = 0; k < c.freq.size(); ++k) {
                            const QPointF pt(mapX(c.freq[k]), mapPhY(c.phaseDeg[k]));
                            if (k == 0) {
                                phPath.moveTo(pt);
                            } else {
                                // Avoid vertical wrap line across ±180° jump
                                if (std::abs(c.phaseDeg[k] - c.phaseDeg[k - 1]) > 220.0)
                                    phPath.moveTo(pt);
                                else
                                    phPath.lineTo(pt);
                            }
                        }
                        p.setPen(QPen(c.color, 1.5));
                        p.drawPath(phPath);
                    }
                    p.restore();
                }

                // Axis titles
                p.setPen(QColor(MxFunctions::UiPalette::textHex()));
                p.drawText(QRect(magRect.left(), full.bottom() - 20, magRect.width(), 18),
                           Qt::AlignCenter,
                           useLog ? QStringLiteral("激励频率 f (Hz, 对数坐标)") : QStringLiteral("激励频率 f (Hz)"));

                const QString yTitle = (m_mode == DisplayMode::BodeDbAndPhase)
                                           ? QStringLiteral("幅频增益 (dB)")
                                           : (m_mode == DisplayMode::ForcedLinearAmp
                                                  ? QStringLiteral("强迫幅值 |Y(jω)|")
                                                  : QStringLiteral("传递率 |H(jω)|"));
                p.save();
                p.translate(14, magRect.center().y());
                p.rotate(-90.0);
                p.drawText(QRect(-80, -10, 160, 18), Qt::AlignCenter, yTitle);
                p.restore();

                if (dualPane) {
                    p.save();
                    p.translate(14, phRect.center().y());
                    p.rotate(-90.0);
                    p.drawText(QRect(-60, -10, 120, 18), Qt::AlignCenter, QStringLiteral("相位 (°)"));
                    p.restore();
                }
            }

            void mouseMoveEvent(QMouseEvent* ev) override
            {
                const QPointF pos = ev->pos();
                double bestDist = 14.0;
                QString bestTip;
                for (const auto& hc : m_hoverCurves) {
                    for (std::size_t k = 0; k < hc.pts.size(); ++k) {
                        const double d = std::hypot(pos.x() - hc.pts[k].x(), pos.y() - hc.pts[k].y());
                        if (d < bestDist) {
                            bestDist = d;
                            const QString unitStr = (m_mode == DisplayMode::BodeDbAndPhase) ? QStringLiteral(" dB") : QString();
                            bestTip = QStringLiteral("%1\n频率: %2 Hz\n幅值: %3%4\n相位: %5°")
                                          .arg(hc.label)
                                          .arg(hc.freq[k], 0, 'g', 5)
                                          .arg(hc.val[k], 0, 'g', 5)
                                          .arg(unitStr)
                                          .arg(hc.phase[k], 0, 'f', 1);
                        }
                    }
                }
                if (!bestTip.isEmpty()) {
                    QToolTip::showText(ev->globalPos(), bestTip, this);
                    return;
                }
                QWidget::mouseMoveEvent(ev);
            }

        private:
            struct HoverCurve {
                QString label;
                std::vector<QPointF> pts;
                std::vector<double> freq;
                std::vector<double> val;
                std::vector<double> phase;
            };
            QVector<MotionOcc::FrequencyResponseResult> m_frfs;
            int m_inputIdx = 0;
            int m_outputIdx = 0;
            DisplayMode m_mode = DisplayMode::BodeDbAndPhase;
            bool m_logX = true;
            QRect m_magRect;
            std::vector<HoverCurve> m_hoverCurves;
        };

        void showLinearizationInspectorModal(QWidget* parent,
                                             const MotionOcc::LinearizedStateSpaceResult& res,
                                             const MotionOcc::FrequencyResponseResult& currentFrf,
                                             const QVector<MotionOcc::FrequencyResponseResult>& savedFrfs)
        {
            mFramelessDialog dlg(MxMotionExt::motionDialogParent(parent));
            dlg.setWindowTitle(QStringLiteral("工作点线性化、系统模态能量与频域强迫振动分析报告"));

            auto* rootLay = new QVBoxLayout();
            const int inset = MxFunctions::UiMetrics::windowInset();
            rootLay->setContentsMargins(inset, inset, inset, inset);
            rootLay->setSpacing(MxFunctions::UiMetrics::rowGap());

            int stableCnt = 0, criticalCnt = 0, unstableCnt = 0;
            for (const auto& m : res.modes) {
                if (m.stabilityStatus == QLatin1String("发散"))
                    ++unstableCnt;
                else if (m.stabilityStatus == QLatin1String("临界"))
                    ++criticalCnt;
                else
                    ++stableCnt;
            }

            const QString headerText = QStringLiteral(
                "工作点时刻: t = %1 s | 状态维数 nx = %2 (机械独立自由度 %3, 一阶机电液 %4, PID积分 %5) | 输入 nu = %6 | 输出 ny = %7 | 模态分布: 稳定 %8 / 临界 %9 / 发散 %10")
                .arg(res.operatingTimeSec, 0, 'g', 6)
                .arg(res.A.rows())
                .arg(res.independentMechanicalDofs)
                .arg(res.firstOrderStateCount)
                .arg(res.pidIntegralStateCount)
                .arg(res.B.cols())
                .arg(res.C.rows())
                .arg(stableCnt)
                .arg(criticalCnt)
                .arg(unstableCnt);

            auto* summaryLbl = new QLabel(headerText, &dlg);
            summaryLbl->setWordWrap(true);
            summaryLbl->setStyleSheet(QStringLiteral(
                "padding: 8px; background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px;")
                .arg(MxFunctions::UiPalette::panelHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex())
                .arg(MxFunctions::UiMetrics::zoneRadius()));
            rootLay->addWidget(summaryLbl);

            auto* tabs = new QTabWidget(&dlg);

            // --- Tab 1: Full System Mode Table ---
            auto* modePage = new QWidget(&dlg);
            auto* modeLay = new QVBoxLayout(modePage);
            modeLay->setContentsMargins(6, 6, 6, 6);
            auto* modeTable = new QTableWidget(res.modes.size(), 11, modePage);
            modeTable->setHorizontalHeaderLabels({
                QStringLiteral("阶次"),
                QStringLiteral("类型"),
                QStringLiteral("有阻尼频率 (Hz)"),
                QStringLiteral("无阻尼频率 (Hz)"),
                QStringLiteral("阻尼比 (%)"),
                QStringLiteral("实部 σ (1/s)"),
                QStringLiteral("虚部 ωd (rad/s)"),
                QStringLiteral("主导状态 (参与因子)"),
                QStringLiteral("主导动能构件"),
                QStringLiteral("主导应变能构件"),
                QStringLiteral("稳定性")
            });
            modeTable->verticalHeader()->hide();
            modeTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
            modeTable->setSelectionBehavior(QAbstractItemView::SelectRows);
            modeTable->setStyleSheet(compactTableQss());
            for (int c = 0; c < 11; ++c) {
                modeTable->horizontalHeader()->setSectionResizeMode(
                    c, (c >= 7 && c <= 9) ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
            }

            for (int r = 0; r < res.modes.size(); ++r) {
                const auto& m = res.modes[r];
                modeTable->setItem(r, 0, new QTableWidgetItem(QString::number(m.modeIndex)));
                modeTable->setItem(r, 1, new QTableWidgetItem(m.isComplexPair ? QStringLiteral("共轭复模态") : QStringLiteral("实特征模态")));
                modeTable->setItem(r, 2, new QTableWidgetItem(QString::number(m.dampedFreqHz, 'f', 4)));
                modeTable->setItem(r, 3, new QTableWidgetItem(QString::number(m.undampedFreqHz, 'f', 4)));
                modeTable->setItem(r, 4, new QTableWidgetItem(QString::number(m.dampingRatioPct, 'f', 2)));
                modeTable->setItem(r, 5, new QTableWidgetItem(QString::number(m.realPart, 'g', 6)));
                modeTable->setItem(r, 6, new QTableWidgetItem(QString::number(m.imagPart, 'g', 6)));
                modeTable->setItem(r, 7, new QTableWidgetItem(
                    QStringLiteral("%1 (%2%)").arg(m.dominantStateName).arg(m.participationPct, 0, 'f', 1)));
                modeTable->setItem(r, 8, new QTableWidgetItem(
                    m.dominantKineticComponent.isEmpty()
                        ? QStringLiteral("—")
                        : QStringLiteral("%1 (%2%)").arg(m.dominantKineticComponent).arg(m.dominantKineticPct, 0, 'f', 1)));
                modeTable->setItem(r, 9, new QTableWidgetItem(
                    m.dominantStrainComponent.isEmpty()
                        ? QStringLiteral("—")
                        : QStringLiteral("%1 (%2%)").arg(m.dominantStrainComponent).arg(m.dominantStrainPct, 0, 'f', 1)));
                auto* stabItem = new QTableWidgetItem(m.stabilityStatus);
                stabItem->setForeground(stabilityForegroundColor(m.stabilityStatus));
                modeTable->setItem(r, 10, stabItem);
            }
            modeLay->addWidget(modeTable, 1);
            tabs->addTab(modePage, QStringLiteral("系统复模态表"));

            // --- Tab 2: Modal Energy Distribution ---
            auto* energyPage = new QWidget(&dlg);
            auto* energyLay = new QVBoxLayout(energyPage);
            energyLay->setContentsMargins(6, 6, 6, 6);
            energyLay->setSpacing(MxFunctions::UiMetrics::rowGap());

            auto* energyTop = new QHBoxLayout();
            energyTop->addWidget(new QLabel(QStringLiteral("选择系统模态:"), energyPage));
            auto* cmbEnergyMode = new QComboBox(energyPage);
            for (int r = 0; r < res.modes.size(); ++r) {
                const auto& m = res.modes[r];
                cmbEnergyMode->addItem(
                    QStringLiteral("第 %1 阶 — fn=%2 Hz, ζ=%3% (%4)")
                        .arg(m.modeIndex)
                        .arg(m.undampedFreqHz, 0, 'f', 3)
                        .arg(m.dampingRatioPct, 0, 'f', 2)
                        .arg(m.dominantStateName),
                    r);
            }
            energyTop->addWidget(cmbEnergyMode, 1);
            auto* btnExpEnergyImg = new QPushButton(QStringLiteral("导出能量图"), energyPage);
            MxMotionExt::styleMotionSecondaryButton(btnExpEnergyImg, true);
            btnExpEnergyImg->setToolTip(QStringLiteral("将当前阶构件/弹簧/衬套模态能量分布柱状图导出为高清 PNG、SVG 矢量或 PDF"));
            energyTop->addWidget(btnExpEnergyImg);
            energyLay->addLayout(energyTop);

            auto* energyBarWidget = new ModalEnergyBarWidget(energyPage);
            energyLay->addWidget(energyBarWidget, 1);
            QObject::connect(btnExpEnergyImg, &QPushButton::clicked, &dlg, [&, energyBarWidget, cmbEnergyMode]() {
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    &dlg,
                    energyBarWidget,
                    QStringLiteral("modal_energy_distribution"),
                    QStringLiteral("系统模态能量分布 — %1").arg(cmbEnergyMode->currentText()));
            });

            auto* energyTable = new QTableWidget(0, 5, energyPage);
            energyTable->setHorizontalHeaderLabels({
                QStringLiteral("构件/元件名称"),
                QStringLiteral("物理类别"),
                QStringLiteral("模态动能占比 (%)"),
                QStringLiteral("模态应变能占比 (%)"),
                QStringLiteral("阻尼耗散能占比 (%)")
            });
            energyTable->verticalHeader()->hide();
            energyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
            energyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
            energyTable->setStyleSheet(compactTableQss());
            energyTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            for (int c = 1; c < 5; ++c)
                energyTable->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
            energyTable->setMaximumHeight(175);
            energyLay->addWidget(energyTable);

            const auto populateEnergyMode = [&, energyBarWidget, energyTable](int idx) {
                if (idx < 0 || idx >= res.modes.size()) {
                    energyTable->setRowCount(0);
                    return;
                }
                const auto& m = res.modes[idx];
                energyBarWidget->setModeEnergy(m);
                energyTable->setRowCount(m.energyBreakdown.size());
                for (int r = 0; r < m.energyBreakdown.size(); ++r) {
                    const auto& eb = m.energyBreakdown[r];
                    energyTable->setItem(r, 0, new QTableWidgetItem(eb.componentName));
                    energyTable->setItem(r, 1, new QTableWidgetItem(eb.category));
                    energyTable->setItem(r, 2, new QTableWidgetItem(QString::number(eb.kineticEnergyPct, 'f', 2)));
                    energyTable->setItem(r, 3, new QTableWidgetItem(QString::number(eb.strainEnergyPct, 'f', 2)));
                    energyTable->setItem(r, 4, new QTableWidgetItem(QString::number(eb.dampingEnergyPct, 'f', 2)));
                }
            };
            QObject::connect(cmbEnergyMode, qOverload<int>(&QComboBox::currentIndexChanged), energyPage, populateEnergyMode);
            if (!res.modes.isEmpty()) {
                int firstOsc = 0;
                for (int r = 0; r < res.modes.size(); ++r) {
                    if (res.modes[r].undampedFreqHz > 1.0e-3) {
                        firstOsc = r;
                        break;
                    }
                }
                cmbEnergyMode->setCurrentIndex(firstOsc);
                populateEnergyMode(firstOsc);
            }
            tabs->addTab(energyPage, QStringLiteral("模态能量分布"));

            // --- Tab 3: Multi-Operating-State Frequency-Domain Forced Vibration (FRF / Bode) ---
            auto* frfPage = new QWidget(&dlg);
            auto* frfLay = new QVBoxLayout(frfPage);
            frfLay->setContentsMargins(6, 6, 6, 6);
            frfLay->setSpacing(MxFunctions::UiMetrics::rowGap());

            QVector<MotionOcc::FrequencyResponseResult> allOverlayFrfs = savedFrfs;
            if (currentFrf.valid) {
                bool dup = false;
                for (const auto& s : allOverlayFrfs) {
                    if (s.operatingLabel == currentFrf.operatingLabel &&
                        std::abs(s.operatingTimeSec - currentFrf.operatingTimeSec) < 1e-9) {
                        dup = true;
                        break;
                    }
                }
                if (!dup)
                    allOverlayFrfs.push_back(currentFrf);
            }

            auto* frfCtrlRow = new QHBoxLayout();
            frfCtrlRow->addWidget(new QLabel(QStringLiteral("激励输入 u:"), frfPage));
            auto* cmbFrfU = new QComboBox(frfPage);
            for (int u = 0; u < currentFrf.inputNames.size(); ++u) {
                const QString uUnit = (u < currentFrf.inputUnits.size() && !currentFrf.inputUnits[u].isEmpty())
                                          ? QStringLiteral(" [%1]").arg(currentFrf.inputUnits[u])
                                          : QString();
                cmbFrfU->addItem(currentFrf.inputNames[u] + uUnit, u);
            }
            frfCtrlRow->addWidget(cmbFrfU, 1);

            frfCtrlRow->addWidget(new QLabel(QStringLiteral("响应输出 y:"), frfPage));
            auto* cmbFrfY = new QComboBox(frfPage);
            for (int y = 0; y < currentFrf.outputNames.size(); ++y) {
                const QString yUnit = (y < currentFrf.outputUnits.size() && !currentFrf.outputUnits[y].isEmpty())
                                          ? QStringLiteral(" [%1]").arg(currentFrf.outputUnits[y])
                                          : QString();
                cmbFrfY->addItem(currentFrf.outputNames[y] + yUnit, y);
            }
            frfCtrlRow->addWidget(cmbFrfY, 1);

            frfCtrlRow->addWidget(new QLabel(QStringLiteral("曲线视图:"), frfPage));
            auto* cmbFrfView = new QComboBox(frfPage);
            cmbFrfView->addItem(QStringLiteral("Bode 幅频(dB) + 相频(°)"), 0);
            cmbFrfView->addItem(QStringLiteral("强迫稳态响应幅值 |Y(jω)|"), 1);
            cmbFrfView->addItem(QStringLiteral("隔振传递率 |H(jω)|"), 2);
            frfCtrlRow->addWidget(cmbFrfView);

            auto* chkFrfLog = new QCheckBox(QStringLiteral("对数频轴"), frfPage);
            chkFrfLog->setChecked(true);
            frfCtrlRow->addWidget(chkFrfLog);

            auto* btnDlgExpFrf = new QPushButton(QStringLiteral("导出频响 CSV"), frfPage);
            auto* btnDlgExpFrfImg = new QPushButton(QStringLiteral("导出频响图"), frfPage);
            MxMotionExt::styleMotionSecondaryButton(btnDlgExpFrf, true);
            MxMotionExt::styleMotionPrimaryButton(btnDlgExpFrfImg, true);
            btnDlgExpFrf->setEnabled(currentFrf.valid);
            btnDlgExpFrfImg->setEnabled(!allOverlayFrfs.isEmpty());
            btnDlgExpFrfImg->setToolTip(QStringLiteral("将多工作状态频域强迫振动 Bode 幅相/传递率曲线导出为高清 PNG、SVG 矢量图或 PDF"));
            frfCtrlRow->addWidget(btnDlgExpFrfImg);
            frfCtrlRow->addWidget(btnDlgExpFrf);
            frfLay->addLayout(frfCtrlRow);

            auto* lblFrfMetricsBanner = new QLabel(frfPage);
            lblFrfMetricsBanner->setWordWrap(true);
            lblFrfMetricsBanner->setStyleSheet(QStringLiteral(
                "padding: 6px 8px; background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px;")
                .arg(MxFunctions::UiPalette::panelHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex())
                .arg(MxFunctions::UiMetrics::zoneRadius()));
            frfLay->addWidget(lblFrfMetricsBanner);

            auto* bodePlot = new ForcedVibrationBodePlotWidget(frfPage);
            frfLay->addWidget(bodePlot, 1);

            const auto refreshBodeView = [&, allOverlayFrfs, cmbFrfU, cmbFrfY, cmbFrfView, chkFrfLog, lblFrfMetricsBanner, bodePlot]() {
                const int uIdx = std::max(0, cmbFrfU->currentIndex());
                const int yIdx = std::max(0, cmbFrfY->currentIndex());
                const auto dm = static_cast<ForcedVibrationBodePlotWidget::DisplayMode>(cmbFrfView->currentData().toInt());
                bodePlot->setSeries(allOverlayFrfs, uIdx, yIdx, dm, chkFrfLog->isChecked());

                if (const auto* cm = currentFrf.findMetrics(uIdx, yIdx)) {
                    const QString isoStr = (cm->isolationStartFreqHz > 0.0)
                                               ? QStringLiteral("%1 Hz").arg(cm->isolationStartFreqHz, 0, 'f', 2)
                                               : QStringLiteral("频带内未进入 <0 dB 隔振区");
                    lblFrfMetricsBanner->setText(QStringLiteral(
                        "当前工况 [%1] | 共振峰频率: %2 Hz | 峰值传递增益: %3 dB (线性 %4) | 强迫稳态峰值幅值: %5 | 0 dB 隔振起始频率: %6 | 已叠加工作状态数: %7")
                        .arg(currentFrf.operatingLabel)
                        .arg(cm->peakFreqHz, 0, 'f', 3)
                        .arg(cm->peakGainDb, 0, 'f', 2)
                        .arg(cm->peakGainLinear, 0, 'g', 4)
                        .arg(cm->peakForcedAmplitude, 0, 'g', 5)
                        .arg(isoStr)
                        .arg(allOverlayFrfs.size()));
                } else {
                    lblFrfMetricsBanner->setText(QStringLiteral("请先勾选输入 u 与输出 y 通道并执行线性化计算，以提取频域强迫振动传递函数 H(jω)。"));
                }
            };

            QObject::connect(cmbFrfU, qOverload<int>(&QComboBox::currentIndexChanged), frfPage, [refreshBodeView](int) { refreshBodeView(); });
            QObject::connect(cmbFrfY, qOverload<int>(&QComboBox::currentIndexChanged), frfPage, [refreshBodeView](int) { refreshBodeView(); });
            QObject::connect(cmbFrfView, qOverload<int>(&QComboBox::currentIndexChanged), frfPage, [refreshBodeView](int) { refreshBodeView(); });
            QObject::connect(chkFrfLog, &QCheckBox::toggled, frfPage, [refreshBodeView](bool) { refreshBodeView(); });
            QObject::connect(btnDlgExpFrf, &QPushButton::clicked, &dlg, [&]() {
                if (!currentFrf.valid)
                    return;
                const QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("导出频域强迫振动频响 (CSV)"),
                                                                  QStringLiteral("forced_vibration_frf.csv"),
                                                                  QStringLiteral("CSV 文件 (*.csv)"));
                if (path.isEmpty())
                    return;
                QString err;
                if (!currentFrf.exportToCsv(path, err))
                    mFramelessMessageBox::warning(&dlg, QStringLiteral("导出失败"), err);
            });
            QObject::connect(btnDlgExpFrfImg, &QPushButton::clicked, &dlg, [&, bodePlot, cmbFrfU, cmbFrfY, cmbFrfView]() {
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    &dlg,
                    bodePlot,
                    QStringLiteral("forced_vibration_bode"),
                    QStringLiteral("%1 (%2 → %3)")
                        .arg(cmbFrfView->currentText(), cmbFrfU->currentText(), cmbFrfY->currentText()));
            });
            refreshBodeView();
            tabs->addTab(frfPage, QStringLiteral("频域强迫振动 (FRF / Bode)"));

            // Double-clicking a row in Mode Table jumps directly to its Modal Energy Distribution
            QObject::connect(modeTable, &QTableWidget::cellDoubleClicked, &dlg, [tabs, energyPage, cmbEnergyMode](int row, int) {
                if (row >= 0 && row < cmbEnergyMode->count()) {
                    cmbEnergyMode->setCurrentIndex(row);
                    tabs->setCurrentWidget(energyPage);
                }
            });

            // --- Tab 2: S-Plane Eigenvalue Plot ---
            auto* plotPage = new QWidget(&dlg);
            auto* plotLay = new QVBoxLayout(plotPage);
            plotLay->setContentsMargins(6, 6, 6, 6);
            auto* sPlanePlot = new SPlaneEigenPlotWidget(res, plotPage);
            plotLay->addWidget(sPlanePlot, 1);
            tabs->addTab(plotPage, QStringLiteral("复平面特征根 (S平面)"));

            // --- Tab 3: State-Space Matrices (A, B, C, D) ---
            auto* matPage = new QWidget(&dlg);
            auto* matLay = new QVBoxLayout(matPage);
            matLay->setContentsMargins(6, 6, 6, 6);
            matLay->setSpacing(MxFunctions::UiMetrics::rowGap());

            auto* matTopRow = new QHBoxLayout();
            matTopRow->addWidget(new QLabel(QStringLiteral("选择矩阵:"), matPage));
            auto* matSelector = new QComboBox(matPage);
            matSelector->addItem(QStringLiteral("状态矩阵 A (%1×%2)").arg(res.A.rows()).arg(res.A.cols()), 0);
            matSelector->addItem(QStringLiteral("输入矩阵 B (%1×%2)").arg(res.B.rows()).arg(res.B.cols()), 1);
            matSelector->addItem(QStringLiteral("输出矩阵 C (%1×%2)").arg(res.C.rows()).arg(res.C.cols()), 2);
            matSelector->addItem(QStringLiteral("直通矩阵 D (%1×%2)").arg(res.D.rows()).arg(res.D.cols()), 3);
            matTopRow->addWidget(matSelector);
            matTopRow->addStretch();
            auto* btnCopyMat = new QPushButton(QStringLiteral("复制当前矩阵"), matPage);
            MxMotionExt::styleMotionSecondaryButton(btnCopyMat, true);
            matTopRow->addWidget(btnCopyMat);
            matLay->addLayout(matTopRow);

            auto* matTable = new QTableWidget(matPage);
            matTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
            matTable->setStyleSheet(compactTableQss());
            matLay->addWidget(matTable, 1);

            const auto populateMatrixView = [&](int which) {
                const Eigen::MatrixXd* mat = &res.A;
                QStringList rLabels = res.stateNames;
                QStringList cLabels = res.stateNames;
                if (which == 1) {
                    mat = &res.B;
                    rLabels = res.stateNames;
                    cLabels = res.inputNames;
                } else if (which == 2) {
                    mat = &res.C;
                    rLabels = res.outputNames;
                    cLabels = res.stateNames;
                } else if (which == 3) {
                    mat = &res.D;
                    rLabels = res.outputNames;
                    cLabels = res.inputNames;
                }
                matTable->clear();
                matTable->setRowCount(static_cast<int>(mat->rows()));
                matTable->setColumnCount(static_cast<int>(mat->cols()));
                QStringList hHeaders, vHeaders;
                for (int c = 0; c < mat->cols(); ++c)
                    hHeaders << (c < cLabels.size() ? cLabels[c] : QStringLiteral("Col %1").arg(c + 1));
                for (int r = 0; r < mat->rows(); ++r)
                    vHeaders << (r < rLabels.size() ? rLabels[r] : QStringLiteral("Row %1").arg(r + 1));
                matTable->setHorizontalHeaderLabels(hHeaders);
                matTable->setVerticalHeaderLabels(vHeaders);
                matTable->verticalHeader()->setVisible(true);
                for (int r = 0; r < mat->rows(); ++r) {
                    for (int c = 0; c < mat->cols(); ++c) {
                        auto* it = new QTableWidgetItem(QString::number((*mat)(r, c), 'g', 8));
                        it->setToolTip(QString::number((*mat)(r, c), 'g', 16));
                        matTable->setItem(r, c, it);
                    }
                }
            };
            QObject::connect(matSelector, qOverload<int>(&QComboBox::currentIndexChanged), matPage, populateMatrixView);
            QObject::connect(btnCopyMat, &QPushButton::clicked, matPage, [&]() {
                QString tsv;
                for (int r = 0; r < matTable->rowCount(); ++r) {
                    QStringList rowCells;
                    for (int c = 0; c < matTable->columnCount(); ++c) {
                        const auto* it = matTable->item(r, c);
                        rowCells << (it ? it->toolTip() : QStringLiteral("0"));
                    }
                    tsv += rowCells.join(QLatin1Char('\t')) + QLatin1Char('\n');
                }
                if (auto* cb = QApplication::clipboard())
                    cb->setText(tsv);
            });
            populateMatrixView(0);

            tabs->addTab(matPage, QStringLiteral("状态空间矩阵 (A/B/C/D)"));
            rootLay->addWidget(tabs, 1);

            // Footer buttons
            auto* footerRow = new QHBoxLayout();
            auto* btnExpChartImg = new QPushButton(QStringLiteral("导出当前图表"), &dlg);
            auto* btnExpCsv = new QPushButton(QStringLiteral("导出 CSV"), &dlg);
            auto* btnExpM = new QPushButton(QStringLiteral("导出 MATLAB (.m)"), &dlg);
            auto* btnExpJson = new QPushButton(QStringLiteral("导出 JSON"), &dlg);
            auto* btnClose = new QPushButton(QStringLiteral("关闭"), &dlg);
            MxMotionExt::styleMotionSecondaryButton(btnExpChartImg, true);
            MxMotionExt::styleMotionSecondaryButton(btnExpCsv, true);
            MxMotionExt::styleMotionSecondaryButton(btnExpM, true);
            MxMotionExt::styleMotionSecondaryButton(btnExpJson, true);
            MxMotionExt::styleMotionPrimaryButton(btnClose, true);

            QObject::connect(btnExpChartImg, &QPushButton::clicked, &dlg, [&, tabs, energyPage, energyBarWidget, frfPage, bodePlot, plotPage, sPlanePlot]() {
                QWidget* cur = tabs->currentWidget();
                if (cur == energyPage) {
                    MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                        &dlg, energyBarWidget, QStringLiteral("modal_energy_distribution"), QStringLiteral("系统模态能量分布"));
                } else if (cur == plotPage) {
                    MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                        &dlg, sPlanePlot, QStringLiteral("s_plane_eigenvalues"), QStringLiteral("系统复平面特征根分布"));
                } else {
                    tabs->setCurrentWidget(frfPage);
                    MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                        &dlg, bodePlot, QStringLiteral("forced_vibration_bode"), QStringLiteral("频域强迫振动频响曲线"));
                }
            });

            QObject::connect(btnExpCsv, &QPushButton::clicked, &dlg, [&]() {
                const QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("导出状态空间与模态表 (CSV)"),
                                                                  QStringLiteral("state_space_modes.csv"),
                                                                  QStringLiteral("CSV 文件 (*.csv)"));
                if (path.isEmpty()) return;
                QString err;
                if (!res.exportToCsv(path, err))
                    mFramelessMessageBox::warning(&dlg, QStringLiteral("导出失败"), err);
            });
            QObject::connect(btnExpM, &QPushButton::clicked, &dlg, [&]() {
                const QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("导出 MATLAB 状态空间脚本"),
                                                                  QStringLiteral("state_space_model.m"),
                                                                  QStringLiteral("MATLAB 脚本 (*.m)"));
                if (path.isEmpty()) return;
                QString err;
                if (!res.exportToMatlabScript(path, err))
                    mFramelessMessageBox::warning(&dlg, QStringLiteral("导出失败"), err);
            });
            QObject::connect(btnExpJson, &QPushButton::clicked, &dlg, [&]() {
                const QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("导出状态空间 JSON"),
                                                                  QStringLiteral("state_space_model.json"),
                                                                  QStringLiteral("JSON 文件 (*.json)"));
                if (path.isEmpty()) return;
                QString err;
                if (!res.exportToJson(path, err))
                    mFramelessMessageBox::warning(&dlg, QStringLiteral("导出失败"), err);
            });
            QObject::connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);

            footerRow->addWidget(btnExpChartImg);
            footerRow->addWidget(btnExpCsv);
            footerRow->addWidget(btnExpM);
            footerRow->addWidget(btnExpJson);
            footerRow->addStretch();
            footerRow->addWidget(btnClose);
            rootLay->addLayout(footerRow);

            dlg.setExternalLayout(rootLay, true);
            dlg.resize(940, 620);
            dlg.exec();
        }
    } // namespace

    mMotionLinearizationPanel::mMotionLinearizationPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setObjectName(QStringLiteral("mMotionLinearizationPanel"));

        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        // ==================== 1. 工作点设置 ====================
        m_foldOperatingPoint = new FoldSection(QStringLiteral("工作点设置"), this);

        m_cmbScenario = new QComboBox(this);
        m_cmbScenario->setObjectName(QStringLiteral("mxLinScenarioCombo"));
        m_cmbScenario->setMinimumWidth(48);
        m_foldOperatingPoint->addRow(new PanelLabel(QStringLiteral("求解方案:")), m_cmbScenario);

        m_cmbOpMode = new QComboBox(this);
        m_cmbOpMode->setObjectName(QStringLiteral("mxLinOpModeCombo"));
        m_cmbOpMode->setMinimumWidth(48);
        m_cmbOpMode->addItem(QStringLiteral("静力平衡点"),
                             static_cast<int>(MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium));
        m_cmbOpMode->addItem(QStringLiteral("已求解时刻帧"),
                             static_cast<int>(MotionOcc::LinearizationOperatingPointMode::SolvedFrame));
        m_cmbOpMode->addItem(QStringLiteral("初始装配态"),
                             static_cast<int>(MotionOcc::LinearizationOperatingPointMode::InitialAssembled));
        m_foldOperatingPoint->addRow(new PanelLabel(QStringLiteral("工作点:")), m_cmbOpMode);

        m_lblOpTime = new PanelLabel(QStringLiteral("工作时刻:"), this);
        m_spbOpTime = new MxFunctions::mCalcLineEdit(
            QStringLiteral("0"), MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
        m_spbOpTime->setObjectName(QStringLiteral("mxLinOpTimeEdit"));
        m_spbOpTime->setUnit(QStringLiteral("s"));
        m_spbOpTime->setMinimumWidth(48);
        m_foldOperatingPoint->addRow(m_lblOpTime, m_spbOpTime);

        m_lblSolvedFrame = new PanelLabel(QStringLiteral("结果帧:"), this);
        m_cmbSolvedFrame = new QComboBox(this);
        m_cmbSolvedFrame->setObjectName(QStringLiteral("mxLinSolvedFrameCombo"));
        m_cmbSolvedFrame->setMinimumWidth(48);
        m_foldOperatingPoint->addRow(m_lblSolvedFrame, m_cmbSolvedFrame);

        m_lblOpHint = new QLabel(QStringLiteral("自动消去约束冗余并耦合机电液状态"), this);
        m_lblOpHint->setWordWrap(false);
        m_lblOpHint->setMinimumWidth(40);
        m_lblOpHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblOpHint->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
        m_lblOpHint->setToolTip(QStringLiteral("基于约束雅可比 C_q 奇异值分解构造独立广义坐标切空间基 N，联合一阶液压腔压、电机电流、母线电压与控制器积分状态计算连续时间状态空间矩阵 (A, B, C, D)"));
        m_foldOperatingPoint->addRow(m_lblOpHint);

        m_mainLayout->addWidget(m_foldOperatingPoint);

        // ==================== 2. 输入与输出 ====================
        m_foldChannels = new FoldSection(QStringLiteral("输入与输出"), this);

        {
            auto* rowHdrU = new QHBoxLayout();
            rowHdrU->setContentsMargins(0, 0, 0, 0);
            rowHdrU->setSpacing(4);
            m_lblInputCount = new QLabel(QStringLiteral("输入 u (0)"), this);
            m_lblInputCount->setMinimumWidth(36);
            m_lblInputCount->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            auto* btnAllU = new QPushButton(QStringLiteral("全选"), this);
            auto* btnClrU = new QPushButton(QStringLiteral("清空"), this);
            styleCompactActionBtn(btnAllU, 42, 46);
            styleCompactActionBtn(btnClrU, 42, 46);
            rowHdrU->addWidget(m_lblInputCount, 1);
            rowHdrU->addWidget(btnAllU);
            rowHdrU->addWidget(btnClrU);
            m_foldChannels->addRow(rowHdrU);

            connect(btnAllU, &QPushButton::clicked, this, [this]() {
                for (int i = 0; i < m_listInputs->count(); ++i)
                    m_listInputs->item(i)->setCheckState(Qt::Checked);
            });
            connect(btnClrU, &QPushButton::clicked, this, [this]() {
                for (int i = 0; i < m_listInputs->count(); ++i)
                    m_listInputs->item(i)->setCheckState(Qt::Unchecked);
            });
        }

        m_listInputs = new QListWidget(this);
        m_listInputs->setObjectName(QStringLiteral("mxLinInputsList"));
        m_listInputs->setFixedHeight(76);
        m_listInputs->setMinimumWidth(64);
        m_listInputs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_listInputs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listInputs->setTextElideMode(Qt::ElideRight);
        m_listInputs->setStyleSheet(compactListQss());
        m_foldChannels->addRow(m_listInputs);

        {
            auto* rowHdrY = new QHBoxLayout();
            rowHdrY->setContentsMargins(0, 0, 0, 0);
            rowHdrY->setSpacing(4);
            m_lblOutputCount = new QLabel(QStringLiteral("输出 y (0)"), this);
            m_lblOutputCount->setMinimumWidth(36);
            m_lblOutputCount->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            auto* btnAllY = new QPushButton(QStringLiteral("全选"), this);
            auto* btnClrY = new QPushButton(QStringLiteral("清空"), this);
            styleCompactActionBtn(btnAllY, 42, 46);
            styleCompactActionBtn(btnClrY, 42, 46);
            rowHdrY->addWidget(m_lblOutputCount, 1);
            rowHdrY->addWidget(btnAllY);
            rowHdrY->addWidget(btnClrY);
            m_foldChannels->addRow(rowHdrY);

            connect(btnAllY, &QPushButton::clicked, this, [this]() {
                for (int i = 0; i < m_listOutputs->count(); ++i)
                    m_listOutputs->item(i)->setCheckState(Qt::Checked);
            });
            connect(btnClrY, &QPushButton::clicked, this, [this]() {
                for (int i = 0; i < m_listOutputs->count(); ++i)
                    m_listOutputs->item(i)->setCheckState(Qt::Unchecked);
            });
        }

        m_listOutputs = new QListWidget(this);
        m_listOutputs->setObjectName(QStringLiteral("mxLinOutputsList"));
        m_listOutputs->setFixedHeight(86);
        m_listOutputs->setMinimumWidth(64);
        m_listOutputs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_listOutputs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listOutputs->setTextElideMode(Qt::ElideRight);
        m_listOutputs->setStyleSheet(compactListQss());
        m_foldChannels->addRow(m_listOutputs);

        m_mainLayout->addWidget(m_foldChannels);

        // ==================== 3. 频域强迫振动与多工况频响 ====================
        m_foldFreqResponse = new FoldSection(QStringLiteral("频域强迫振动"), this);

        m_spbFreqMin = new MxFunctions::mCalcLineEdit(
            QStringLiteral("0.5"), MxFunctions::mCalcLineEdit::CalcMode::Positive, this);
        m_spbFreqMin->setObjectName(QStringLiteral("mxLinFreqMinEdit"));
        m_spbFreqMin->setUnit(QStringLiteral("Hz"));
        m_spbFreqMin->setMinimumWidth(48);
        m_foldFreqResponse->addRow(new PanelLabel(QStringLiteral("起始频率:")), m_spbFreqMin);

        m_spbFreqMax = new MxFunctions::mCalcLineEdit(
            QStringLiteral("200"), MxFunctions::mCalcLineEdit::CalcMode::Positive, this);
        m_spbFreqMax->setObjectName(QStringLiteral("mxLinFreqMaxEdit"));
        m_spbFreqMax->setUnit(QStringLiteral("Hz"));
        m_spbFreqMax->setMinimumWidth(48);
        m_foldFreqResponse->addRow(new PanelLabel(QStringLiteral("终止频率:")), m_spbFreqMax);

        m_spbFreqPoints = new QSpinBox(this);
        m_spbFreqPoints->setObjectName(QStringLiteral("mxLinFreqPointsSpin"));
        m_spbFreqPoints->setRange(32, 4000);
        m_spbFreqPoints->setValue(240);
        m_spbFreqPoints->setSuffix(QStringLiteral(" 点"));
        m_spbFreqPoints->setMinimumWidth(48);
        m_foldFreqResponse->addRow(new PanelLabel(QStringLiteral("基础频点:")), m_spbFreqPoints);

        m_spbExcitationAmp = new MxFunctions::mCalcLineEdit(
            QStringLiteral("1.0"), MxFunctions::mCalcLineEdit::CalcMode::Positive, this);
        m_spbExcitationAmp->setObjectName(QStringLiteral("mxLinExcitationAmpEdit"));
        m_spbExcitationAmp->setMinimumWidth(48);
        m_foldFreqResponse->addRow(new PanelLabel(QStringLiteral("激励幅值:")), m_spbExcitationAmp);

        m_chkLogSweep = new QCheckBox(QStringLiteral("对数扫频与共振峰自适应加密"), this);
        m_chkLogSweep->setObjectName(QStringLiteral("mxLinLogSweepCheck"));
        m_chkLogSweep->setChecked(true);
        m_foldFreqResponse->addRow(m_chkLogSweep);

        m_lblFrfSummary = new QLabel(QStringLiteral("频响摘要: 待计算"), this);
        m_lblFrfSummary->setWordWrap(false);
        m_lblFrfSummary->setMinimumWidth(40);
        m_lblFrfSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblFrfSummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
        m_foldFreqResponse->addRow(m_lblFrfSummary);

        {
            auto* frfActRow = new QHBoxLayout();
            frfActRow->setContentsMargins(0, 0, 0, 0);
            frfActRow->setSpacing(4);
            m_btnPinOperatingFrf = new QPushButton(QStringLiteral("加入工况对比"), this);
            m_btnClearOperatingFrfs = new QPushButton(QStringLiteral("清空"), this);
            m_btnExportFrfCsv = new QPushButton(QStringLiteral("频响CSV"), this);
            m_btnPinOperatingFrf->setObjectName(QStringLiteral("mxLinPinFrfBtn"));
            m_btnClearOperatingFrfs->setObjectName(QStringLiteral("mxLinClearFrfsBtn"));
            m_btnExportFrfCsv->setObjectName(QStringLiteral("mxLinExportFrfCsvBtn"));
            styleCompactActionBtn(m_btnPinOperatingFrf, 52);
            styleCompactActionBtn(m_btnClearOperatingFrfs, 36);
            styleCompactActionBtn(m_btnExportFrfCsv, 44);
            m_btnPinOperatingFrf->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnClearOperatingFrfs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnExportFrfCsv->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnPinOperatingFrf->setToolTip(QStringLiteral("将当前工作点下的频响曲线锁定至多工作状态叠加对比列表，切换工作点再次计算后可在 Bode 图中同屏对比"));
            m_btnClearOperatingFrfs->setToolTip(QStringLiteral("清空已锁定的多工作状态频响对比曲线"));
            m_btnExportFrfCsv->setToolTip(QStringLiteral("导出当前工作状态频域强迫振动传递函数与稳态幅相响应 CSV"));
            m_btnPinOperatingFrf->setEnabled(false);
            m_btnClearOperatingFrfs->setEnabled(false);
            m_btnExportFrfCsv->setEnabled(false);
            frfActRow->addWidget(m_btnPinOperatingFrf, 2);
            frfActRow->addWidget(m_btnClearOperatingFrfs, 1);
            frfActRow->addWidget(m_btnExportFrfCsv, 1);
            m_foldFreqResponse->addRow(frfActRow);
        }

        m_mainLayout->addWidget(m_foldFreqResponse);

        // ==================== 4. 系统复模态摘要 ====================
        m_foldModes = new FoldSection(QStringLiteral("系统复模态"), this);

        m_lblDimensionSummary = new QLabel(QStringLiteral("尚未执行线性化计算"), this);
        m_lblDimensionSummary->setWordWrap(false);
        m_lblDimensionSummary->setMinimumWidth(40);
        m_lblDimensionSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_foldModes->addRow(m_lblDimensionSummary);

        m_lblStabilitySummary = new QLabel(QStringLiteral("稳定性: —"), this);
        m_lblStabilitySummary->setWordWrap(false);
        m_lblStabilitySummary->setMinimumWidth(40);
        m_lblStabilitySummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblStabilitySummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
        m_foldModes->addRow(m_lblStabilitySummary);

        m_tblModesCompact = new QTableWidget(0, 4, this);
        m_tblModesCompact->setObjectName(QStringLiteral("mxLinCompactModesTable"));
        m_tblModesCompact->setHorizontalHeaderLabels({
            QStringLiteral("#"),
            QStringLiteral("频率(Hz)"),
            QStringLiteral("阻尼(%)"),
            QStringLiteral("状态")
        });
        m_tblModesCompact->verticalHeader()->hide();
        m_tblModesCompact->setFixedHeight(148);
        m_tblModesCompact->setMinimumWidth(64);
        m_tblModesCompact->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_tblModesCompact->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tblModesCompact->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblModesCompact->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tblModesCompact->setStyleSheet(compactTableQss());
        m_tblModesCompact->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_tblModesCompact->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_tblModesCompact->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_tblModesCompact->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_foldModes->addRow(m_tblModesCompact);

        m_mainLayout->addWidget(m_foldModes);

        // ==================== 4. 状态矩阵导出 ====================
        m_foldExport = new FoldSection(QStringLiteral("矩阵与报告导出"), this);

        {
            auto* expRow = new QHBoxLayout();
            expRow->setContentsMargins(0, 0, 0, 0);
            expRow->setSpacing(4);
            m_btnExportCsv = new QPushButton(QStringLiteral("CSV"), this);
            m_btnExportMatlab = new QPushButton(QStringLiteral("MATLAB"), this);
            m_btnExportJson = new QPushButton(QStringLiteral("JSON"), this);
            m_btnExportCsv->setObjectName(QStringLiteral("mxLinExportCsvBtn"));
            m_btnExportMatlab->setObjectName(QStringLiteral("mxLinExportMatlabBtn"));
            m_btnExportJson->setObjectName(QStringLiteral("mxLinExportJsonBtn"));
            styleCompactActionBtn(m_btnExportCsv, 36);
            styleCompactActionBtn(m_btnExportMatlab, 44);
            styleCompactActionBtn(m_btnExportJson, 36);
            m_btnExportCsv->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnExportMatlab->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnExportJson->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnExportCsv->setToolTip(QStringLiteral("导出复模态特征表与状态空间矩阵 (A, B, C, D) 到 CSV 文件"));
            m_btnExportMatlab->setToolTip(QStringLiteral("导出可直接运行的 MATLAB .m 状态空间脚本 (ss(A,B,C,D))"));
            m_btnExportJson->setToolTip(QStringLiteral("导出完整结构化状态空间与复特征值 JSON 文件"));
            m_btnExportCsv->setEnabled(false);
            m_btnExportMatlab->setEnabled(false);
            m_btnExportJson->setEnabled(false);
            expRow->addWidget(m_btnExportCsv, 1);
            expRow->addWidget(m_btnExportMatlab, 1);
            expRow->addWidget(m_btnExportJson, 1);
            m_foldExport->addRow(expRow);
        }

        m_mainLayout->addWidget(m_foldExport);

        // ==================== 5. 底部操作栏 ====================
        {
            auto* actionWrap = new QWidget(this);
            auto* actionRow = new QHBoxLayout(actionWrap);
            actionRow->setContentsMargins(4, 2, 4, 4);
            actionRow->setSpacing(MxFunctions::UiMetrics::rowGap());

            m_btnInspect = new QPushButton(QStringLiteral("详情与矩阵…"), actionWrap);
            m_btnInspect->setObjectName(QStringLiteral("mxLinInspectBtn"));
            MxMotionExt::styleMotionSecondaryButton(m_btnInspect, false);
            m_btnInspect->setMinimumWidth(56);
            m_btnInspect->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_btnInspect->setEnabled(false);

            m_btnCompute = new QPushButton(QStringLiteral("计算线性化"), actionWrap);
            m_btnCompute->setObjectName(QStringLiteral("mxLinComputeBtn"));
            MxMotionExt::styleMotionPrimaryButton(m_btnCompute, false);
            m_btnCompute->setMinimumWidth(56);
            m_btnCompute->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

            actionRow->addWidget(m_btnInspect, 1);
            actionRow->addWidget(m_btnCompute, 1);
            m_mainLayout->addWidget(actionWrap);
        }

        m_mainLayout->addStretch();

        // ==================== 信号绑定 ====================
        connect(m_cmbScenario, qOverload<int>(&QComboBox::currentIndexChanged), this, &mMotionLinearizationPanel::onScenarioChanged);
        connect(m_cmbOpMode, qOverload<int>(&QComboBox::currentIndexChanged), this, &mMotionLinearizationPanel::onOperatingModeChanged);
        connect(m_cmbSolvedFrame, qOverload<int>(&QComboBox::currentIndexChanged), this, &mMotionLinearizationPanel::onSolvedFrameChanged);
        connect(m_btnCompute, &QPushButton::clicked, this, &mMotionLinearizationPanel::onComputeClicked);
        connect(m_btnInspect, &QPushButton::clicked, this, &mMotionLinearizationPanel::onInspectClicked);
        connect(m_btnExportCsv, &QPushButton::clicked, this, &mMotionLinearizationPanel::onExportCsvClicked);
        connect(m_btnExportMatlab, &QPushButton::clicked, this, &mMotionLinearizationPanel::onExportMatlabClicked);
        connect(m_btnExportJson, &QPushButton::clicked, this, &mMotionLinearizationPanel::onExportJsonClicked);
        connect(m_btnExportFrfCsv, &QPushButton::clicked, this, &mMotionLinearizationPanel::onExportFrfCsvClicked);
        connect(m_btnPinOperatingFrf, &QPushButton::clicked, this, [this]() { addCurrentFrfToMultiStateComparison(); });
        connect(m_btnClearOperatingFrfs, &QPushButton::clicked, this, [this]() { clearMultiStateComparison(); });

        connect(m_tblModesCompact, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
            if (m_lastResult.valid)
                showInspectorDialog();
        });

        auto updateCheckedCounters = [this]() {
            int selU = 0, selY = 0;
            for (int i = 0; i < m_listInputs->count(); ++i)
                if (m_listInputs->item(i)->checkState() == Qt::Checked)
                    ++selU;
            for (int i = 0; i < m_listOutputs->count(); ++i)
                if (m_listOutputs->item(i)->checkState() == Qt::Checked)
                    ++selY;
            m_lblInputCount->setText(QStringLiteral("输入 u (%1/%2)").arg(selU).arg(m_listInputs->count()));
            m_lblOutputCount->setText(QStringLiteral("输出 y (%1/%2)").arg(selY).arg(m_listOutputs->count()));
        };
        connect(m_listInputs, &QListWidget::itemChanged, this, [updateCheckedCounters](QListWidgetItem*) { updateCheckedCounters(); });
        connect(m_listOutputs, &QListWidget::itemChanged, this, [updateCheckedCounters](QListWidgetItem*) { updateCheckedCounters(); });

        onOperatingModeChanged(0);
    }

    mMotionLinearizationPanel::~mMotionLinearizationPanel() = default;

    void mMotionLinearizationPanel::openLinearizationPanel(int scenarioId)
    {
        openWithMode(EntryMode::Linearization, scenarioId);
    }

    void mMotionLinearizationPanel::openSystemModalPanel(int scenarioId)
    {
        openWithMode(EntryMode::SystemModal, scenarioId);
    }

    void mMotionLinearizationPanel::openWithMode(EntryMode mode, int scenarioId)
    {
        m_entryMode = mode;
        setEditing(true);
        applyEntryModeLayout();
        refreshScenarioCombo(scenarioId);
        refreshSolvedFramesCombo();
        refreshChannelLists();
    }

    void mMotionLinearizationPanel::uneditLinearizationPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
    }

    void mMotionLinearizationPanel::onScenarioDataAboutToBeDestroyed(int scenarioId)
    {
        Q_UNUSED(scenarioId);
        refreshScenarioCombo(-1);
        refreshSolvedFramesCombo();
    }

    void mMotionLinearizationPanel::applyEntryModeLayout()
    {
        if (m_entryMode == EntryMode::SystemModal) {
            m_btnCompute->setText(QStringLiteral("计算模态"));
            m_btnCompute->setToolTip(QStringLiteral("在选定工作点提取系统矩阵 A 的复特征值、固有频率、阻尼比与模态参与因子"));
            if (m_foldChannels)
                m_foldChannels->setVisible(true);
        } else {
            m_btnCompute->setText(QStringLiteral("计算线性化"));
            m_btnCompute->setToolTip(QStringLiteral("在选定工作点计算状态空间四元组 (A, B, C, D) 与系统复模态特征"));
            if (m_foldChannels)
                m_foldChannels->setVisible(true);
        }
    }

    int mMotionLinearizationPanel::currentScenarioId() const
    {
        if (!m_cmbScenario || m_cmbScenario->currentIndex() < 0)
            return -1;
        return m_cmbScenario->currentData().toInt();
    }

    void mMotionLinearizationPanel::setOperatingPointMode(MotionOcc::LinearizationOperatingPointMode mode)
    {
        if (!m_cmbOpMode)
            return;
        const int idx = m_cmbOpMode->findData(static_cast<int>(mode));
        if (idx >= 0)
            m_cmbOpMode->setCurrentIndex(idx);
    }

    MotionOcc::LinearizationOperatingPointMode mMotionLinearizationPanel::operatingPointMode() const
    {
        if (!m_cmbOpMode || m_cmbOpMode->currentIndex() < 0)
            return MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium;
        return static_cast<MotionOcc::LinearizationOperatingPointMode>(m_cmbOpMode->currentData().toInt());
    }

    void mMotionLinearizationPanel::setOperatingTimeSec(double timeSec)
    {
        if (m_spbOpTime)
            m_spbOpTime->setExpression(QString::number(std::max(0.0, timeSec), 'g', 8));
    }

    double mMotionLinearizationPanel::operatingTimeSec() const
    {
        return m_spbOpTime ? std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbOpTime, 0.0)) : 0.0;
    }

    void mMotionLinearizationPanel::refreshScenarioCombo(int preferredScenarioId)
    {
        if (!m_cmbScenario)
            return;
        const QSignalBlocker blocker(m_cmbScenario);
        m_cmbScenario->clear();

        ModelData::mModelData* md = currentModelData();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        const auto ids = rec.scenarios.getAllIDs();
        int selectIdx = 0;
        int row = 0;
        for (int id : ids) {
            auto* sc = rec.scenarios.getData(id);
            const QString nm = sc ? sc->getName() : QStringLiteral("方案 %1").arg(id);
            m_cmbScenario->addItem(nm, id);
            if (id == preferredScenarioId)
                selectIdx = row;
            ++row;
        }
        if (m_cmbScenario->count() > 0)
            m_cmbScenario->setCurrentIndex(selectIdx);
    }

    void mMotionLinearizationPanel::refreshSolvedFramesCombo()
    {
        if (!m_cmbSolvedFrame)
            return;
        const QSignalBlocker blocker(m_cmbSolvedFrame);
        m_cmbSolvedFrame->clear();

        ModelData::mModelData* md = currentModelData();
        const int scId = currentScenarioId();
        if (md && scId > 0) {
            auto& rec = MxMotionExt::mxMotionRecord(md);
            auto it = rec.solvedResults.find(scId);
            if (it != rec.solvedResults.end() && it->second && !it->second->frames.empty()) {
                const auto& frames = it->second->frames;
                const int total = static_cast<int>(frames.size());
                // Keep combo items responsive even for multi-thousand-frame trajectories
                const int stride = std::max(1, total / 200);
                for (int i = 0; i < total; i += stride) {
                    m_cmbSolvedFrame->addItem(
                        QStringLiteral("#%1 (t=%2 s)").arg(i).arg(frames[static_cast<std::size_t>(i)].seconds, 0, 'f', 3),
                        i);
                }
                if ((total - 1) % stride != 0) {
                    m_cmbSolvedFrame->addItem(
                        QStringLiteral("#%1 (t=%2 s)").arg(total - 1).arg(frames.back().seconds, 0, 'f', 3),
                        total - 1);
                }
            }
        }
        if (m_cmbSolvedFrame->count() == 0)
            m_cmbSolvedFrame->addItem(QStringLiteral("(尚无已求解帧)"), -1);
    }

    void mMotionLinearizationPanel::refreshChannelLists()
    {
        m_discoveredInputs.clear();
        m_discoveredOutputs.clear();
        if (!m_listInputs || !m_listOutputs)
            return;

        ModelData::mModelData* md = currentModelData();
        if (md) {
            auto& rec = MxMotionExt::mxMotionRecord(md);
            MxMotionExt::syncRecordToDocument(md, rec);
            MotionOcc::MotionLinearizationEngine::discoverChannels(rec.extDoc, m_discoveredInputs, m_discoveredOutputs);
        }

        {
            const QSignalBlocker bU(m_listInputs);
            m_listInputs->clear();
            for (int i = 0; i < m_discoveredInputs.size(); ++i) {
                const auto& sp = m_discoveredInputs[i];
                const QString unitTag = sp.unit.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(sp.unit);
                auto* item = new QListWidgetItem(sp.label + unitTag, m_listInputs);
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(sp.defaultSelected ? Qt::Checked : Qt::Unchecked);
                item->setData(Qt::UserRole, i);
                item->setToolTip(sp.label + unitTag);
            }
        }
        {
            const QSignalBlocker bY(m_listOutputs);
            m_listOutputs->clear();
            for (int i = 0; i < m_discoveredOutputs.size(); ++i) {
                const auto& sp = m_discoveredOutputs[i];
                const QString unitTag = sp.unit.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(sp.unit);
                auto* item = new QListWidgetItem(sp.label + unitTag, m_listOutputs);
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(sp.defaultSelected ? Qt::Checked : Qt::Unchecked);
                item->setData(Qt::UserRole, i);
                item->setToolTip(sp.label + unitTag);
            }
        }

        int selU = 0, selY = 0;
        for (int i = 0; i < m_listInputs->count(); ++i)
            if (m_listInputs->item(i)->checkState() == Qt::Checked)
                ++selU;
        for (int i = 0; i < m_listOutputs->count(); ++i)
            if (m_listOutputs->item(i)->checkState() == Qt::Checked)
                ++selY;
        m_lblInputCount->setText(QStringLiteral("输入 u (%1/%2)").arg(selU).arg(m_listInputs->count()));
        m_lblOutputCount->setText(QStringLiteral("输出 y (%1/%2)").arg(selY).arg(m_listOutputs->count()));
    }

    void mMotionLinearizationPanel::onScenarioChanged(int)
    {
        refreshSolvedFramesCombo();
    }

    void mMotionLinearizationPanel::onOperatingModeChanged(int)
    {
        const auto mode = operatingPointMode();
        const bool isStaticEq = (mode == MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium);
        const bool isSolved = (mode == MotionOcc::LinearizationOperatingPointMode::SolvedFrame);

        if (m_lblOpTime)
            m_lblOpTime->setVisible(!isSolved);
        if (m_spbOpTime) {
            m_spbOpTime->setVisible(!isSolved);
            m_spbOpTime->setEnabled(isStaticEq);
            if (!isStaticEq)
                m_spbOpTime->setExpression(QStringLiteral("0"));
        }
        if (m_lblSolvedFrame)
            m_lblSolvedFrame->setVisible(isSolved);
        if (m_cmbSolvedFrame)
            m_cmbSolvedFrame->setVisible(isSolved);

        if (m_foldOperatingPoint)
            QTimer::singleShot(0, m_foldOperatingPoint, [f = m_foldOperatingPoint]() { f->refreshLayout(); });
    }

    void mMotionLinearizationPanel::onSolvedFrameChanged(int index)
    {
        if (index < 0 || !m_cmbSolvedFrame)
            return;
        ModelData::mModelData* md = currentModelData();
        const int scId = currentScenarioId();
        const int fIdx = m_cmbSolvedFrame->currentData().toInt();
        if (md && scId > 0 && fIdx >= 0) {
            auto& rec = MxMotionExt::mxMotionRecord(md);
            auto it = rec.solvedResults.find(scId);
            if (it != rec.solvedResults.end() && it->second &&
                fIdx < static_cast<int>(it->second->frames.size())) {
                m_spbOpTime->setExpression(
                    QString::number(it->second->frames[static_cast<std::size_t>(fIdx)].seconds, 'g', 8));
            }
        }
    }

    MotionOcc::LinearizationConfig mMotionLinearizationPanel::collectConfig() const
    {
        MotionOcc::LinearizationConfig cfg;
        cfg.operatingPointMode = operatingPointMode();
        cfg.operatingTimeSec = operatingTimeSec();
        if (cfg.operatingPointMode == MotionOcc::LinearizationOperatingPointMode::SolvedFrame && m_cmbSolvedFrame) {
            cfg.solvedFrameIndex = m_cmbSolvedFrame->currentData().toInt();
        }
        for (int i = 0; i < m_listInputs->count(); ++i) {
            auto* item = m_listInputs->item(i);
            const int idx = item->data(Qt::UserRole).toInt();
            if (item->checkState() == Qt::Checked && idx >= 0 && idx < m_discoveredInputs.size())
                cfg.selectedInputs.push_back(m_discoveredInputs[idx]);
        }
        for (int i = 0; i < m_listOutputs->count(); ++i) {
            auto* item = m_listOutputs->item(i);
            const int idx = item->data(Qt::UserRole).toInt();
            if (item->checkState() == Qt::Checked && idx >= 0 && idx < m_discoveredOutputs.size())
                cfg.selectedOutputs.push_back(m_discoveredOutputs[idx]);
        }
        return cfg;
    }

    MotionOcc::FrequencyResponseConfig mMotionLinearizationPanel::collectFrfConfig() const
    {
        MotionOcc::FrequencyResponseConfig fcfg;
        fcfg.freqMinHz = m_spbFreqMin ? std::max(1.0e-4, MxMotionExt::evalMotionCalcOrDefault(m_spbFreqMin, 0.5)) : 0.5;
        fcfg.freqMaxHz = m_spbFreqMax ? std::max(fcfg.freqMinHz * 1.01, MxMotionExt::evalMotionCalcOrDefault(m_spbFreqMax, 200.0)) : 200.0;
        fcfg.numPoints = m_spbFreqPoints ? m_spbFreqPoints->value() : 240;
        fcfg.excitationAmplitude = m_spbExcitationAmp ? std::max(1.0e-9, MxMotionExt::evalMotionCalcOrDefault(m_spbExcitationAmp, 1.0)) : 1.0;
        fcfg.logScale = m_chkLogSweep ? m_chkLogSweep->isChecked() : true;
        fcfg.adaptiveResonanceGrid = true;
        return fcfg;
    }

    bool mMotionLinearizationPanel::runLinearization(bool showModalWarning)
    {
        ModelData::mModelData* md = currentModelData();
        if (!md) {
            if (showModalWarning)
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("线性化分析"),
                                              QStringLiteral("当前没有活动视口模型。"));
            return false;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        int scId = currentScenarioId();
        if (scId <= 0) {
            const auto ids = rec.scenarios.getAllIDs();
            if (ids.empty()) {
                const int newId = rec.scenarios.createID();
                auto* sc = new MechMotionData::mMotionScenario(
                    newId, rec.createMotionName(MxFunctions::Physical_MotionScenario, QStringLiteral("求解方案")));
                sc->setEndTime(1.0);
                sc->setStepSize(0.01);
                sc->setGravity(QVector3D(0.0f, 0.0f, -9810.0f));
                rec.scenarios.addData(sc);
                scId = newId;
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, scId);
                refreshScenarioCombo(scId);
            } else {
                scId = *ids.begin();
            }
        }

        MotionOcc::NativeMotionInput prepared;
        QString prepErr;
        if (!MxMotionExt::prepareBaseNativeMotion(md, rec, scId, prepared, prepErr)) {
            logWorkbenchMessage(QStringLiteral("线性化前处理未通过：%1").arg(prepErr), true);
            if (showModalWarning)
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("线性化前处理校验"), prepErr);
            return false;
        }

        const MotionOcc::RigidResult* solvedPtr = nullptr;
        auto itSolved = rec.solvedResults.find(scId);
        if (itSolved != rec.solvedResults.end() && itSolved->second)
            solvedPtr = itSolved->second.get();

        const auto cfg = collectConfig();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        MotionOcc::LinearizedStateSpaceResult computed;
        QString err;
        const bool ok = MotionOcc::MotionLinearizationEngine::compute(prepared, cfg, computed, err, solvedPtr);
        QApplication::restoreOverrideCursor();

        if (!ok) {
            logWorkbenchMessage(QStringLiteral("线性化计算失败：%1").arg(err), true);
            if (showModalWarning)
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("线性化与复模态分析"), err);
            return false;
        }

        m_lastResult = std::move(computed);
        m_lastFrfResult = MotionOcc::FrequencyResponseResult{};
        if (m_lastResult.B.cols() > 0 && m_lastResult.C.rows() > 0) {
            QString frfErr;
            if (MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(
                    m_lastResult, collectFrfConfig(), m_lastFrfResult, frfErr)) {
                if (!m_lastFrfResult.channelMetrics.isEmpty()) {
                    const auto& cm = m_lastFrfResult.channelMetrics.front();
                    logWorkbenchMessage(
                        QStringLiteral("[频域强迫振动] %1 主通道共振峰 f=%2 Hz，峰值增益 %3 dB，扫频点 %4 个。")
                            .arg(m_lastFrfResult.operatingLabel)
                            .arg(cm.peakFreqHz, 0, 'f', 3)
                            .arg(cm.peakGainDb, 0, 'f', 2)
                            .arg(m_lastFrfResult.frequenciesHz.size()),
                        false);
                }
            } else {
                logWorkbenchMessage(QStringLiteral("[频域强迫振动] %1").arg(frfErr), true);
            }
        }
        for (const auto& d : m_lastResult.diagnostics)
            logWorkbenchMessage(QStringLiteral("[线性化] %1").arg(d), false);

        populateResultSummary();
        return true;
    }

    void mMotionLinearizationPanel::populateResultSummary()
    {
        const bool ok = m_lastResult.valid;
        m_btnInspect->setEnabled(ok);
        m_btnExportCsv->setEnabled(ok);
        m_btnExportMatlab->setEnabled(ok);
        m_btnExportJson->setEnabled(ok);

        const bool hasFrf = m_lastFrfResult.valid && !m_lastFrfResult.channelMetrics.isEmpty();
        if (m_btnPinOperatingFrf)
            m_btnPinOperatingFrf->setEnabled(hasFrf);
        if (m_btnClearOperatingFrfs)
            m_btnClearOperatingFrfs->setEnabled(!m_savedOperatingFrfs.isEmpty());
        if (m_btnExportFrfCsv)
            m_btnExportFrfCsv->setEnabled(hasFrf);
        if (m_lblFrfSummary) {
            if (hasFrf) {
                const auto& cm = m_lastFrfResult.channelMetrics.front();
                const QString cmpTag = m_savedOperatingFrfs.isEmpty()
                                           ? QString()
                                           : QStringLiteral(" | 对比%1工况").arg(m_savedOperatingFrfs.size());
                const QString frfText = QStringLiteral("共振峰 %1 Hz (%2 dB)%3")
                                            .arg(cm.peakFreqHz, 0, 'f', 2)
                                            .arg(cm.peakGainDb, 0, 'f', 1)
                                            .arg(cmpTag);
                m_lblFrfSummary->setText(frfText);
                m_lblFrfSummary->setToolTip(QStringLiteral(
                    "当前工况: %1\n主通道: %2 -> %3\n共振峰频率: %4 Hz | 峰值传递增益: %5 dB (线性 %6)\n0 dB 隔振起始频率: %7")
                    .arg(m_lastFrfResult.operatingLabel)
                    .arg(m_lastFrfResult.inputNames.value(cm.inputIndex))
                    .arg(m_lastFrfResult.outputNames.value(cm.outputIndex))
                    .arg(cm.peakFreqHz, 0, 'f', 3)
                    .arg(cm.peakGainDb, 0, 'f', 2)
                    .arg(cm.peakGainLinear, 0, 'g', 4)
                    .arg(cm.isolationStartFreqHz > 0.0
                             ? QStringLiteral("%1 Hz").arg(cm.isolationStartFreqHz, 0, 'f', 2)
                             : QStringLiteral("无")));
                m_lblFrfSummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::textHex()));
            } else if (ok) {
                m_lblFrfSummary->setText(QStringLiteral("频响: 需勾选至少1个输入u与输出y"));
                m_lblFrfSummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
            } else {
                m_lblFrfSummary->setText(QStringLiteral("频响摘要: 待计算"));
                m_lblFrfSummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
            }
        }

        m_tblModesCompact->setRowCount(0);
        if (!ok) {
            m_lblDimensionSummary->setText(QStringLiteral("尚未执行线性化计算"));
            m_lblStabilitySummary->setText(QStringLiteral("稳定性: —"));
            return;
        }

        const QString dimText = QStringLiteral("nx=%1 | nu=%2 | ny=%3 (模态 %4 阶)")
                                    .arg(m_lastResult.A.rows())
                                    .arg(m_lastResult.B.cols())
                                    .arg(m_lastResult.C.rows())
                                    .arg(m_lastResult.modes.size());
        m_lblDimensionSummary->setText(dimText);
        m_lblDimensionSummary->setToolTip(m_lastResult.diagnostics.join(QLatin1Char('\n')));

        int unstableCnt = 0, criticalCnt = 0;
        for (const auto& m : m_lastResult.modes) {
            if (m.stabilityStatus == QLatin1String("发散"))
                ++unstableCnt;
            else if (m.stabilityStatus == QLatin1String("临界"))
                ++criticalCnt;
        }

        if (unstableCnt > 0) {
            m_lblStabilitySummary->setText(QStringLiteral("系统判定: 发散 (%1 阶右半平面极点)").arg(unstableCnt));
            m_lblStabilitySummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::error().name()));
        } else if (criticalCnt > 0) {
            m_lblStabilitySummary->setText(QStringLiteral("系统判定: 临界稳定 (%1 阶零实部模态)").arg(criticalCnt));
            m_lblStabilitySummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::warning().name()));
        } else {
            m_lblStabilitySummary->setText(QStringLiteral("系统判定: 渐近稳定 (全部极点实部 < 0)"));
            m_lblStabilitySummary->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::success().name()));
        }

        m_tblModesCompact->setRowCount(m_lastResult.modes.size());
        for (int r = 0; r < m_lastResult.modes.size(); ++r) {
            const auto& m = m_lastResult.modes[r];
            const QString tip = QStringLiteral(
                "模态 #%1 (%2)\n有阻尼频率: %3 Hz | 无阻尼频率: %4 Hz\n阻尼比: %5 % | 实部 σ: %6 1/s\n主导状态: %7 (%8 %)\n主导动能: %9 (%10 %) | 主导应变能: %11 (%12 %)")
                .arg(m.modeIndex)
                .arg(m.isComplexPair ? QStringLiteral("共轭复模态") : QStringLiteral("实根模态"))
                .arg(m.dampedFreqHz, 0, 'f', 3)
                .arg(m.undampedFreqHz, 0, 'f', 3)
                .arg(m.dampingRatioPct, 0, 'f', 2)
                .arg(m.realPart, 0, 'g', 5)
                .arg(m.dominantStateName)
                .arg(m.participationPct, 0, 'f', 1)
                .arg(m.dominantKineticComponent.isEmpty() ? QStringLiteral("—") : m.dominantKineticComponent)
                .arg(m.dominantKineticPct, 0, 'f', 1)
                .arg(m.dominantStrainComponent.isEmpty() ? QStringLiteral("—") : m.dominantStrainComponent)
                .arg(m.dominantStrainPct, 0, 'f', 1);

            auto* c0 = new QTableWidgetItem(QString::number(m.modeIndex));
            auto* c1 = new QTableWidgetItem(QString::number(m.undampedFreqHz, 'f', 2));
            auto* c2 = new QTableWidgetItem(QString::number(m.dampingRatioPct, 'f', 1));
            auto* c3 = new QTableWidgetItem(m.stabilityStatus);
            c3->setForeground(stabilityForegroundColor(m.stabilityStatus));
            for (auto* cell : {c0, c1, c2, c3})
                cell->setToolTip(tip);

            m_tblModesCompact->setItem(r, 0, c0);
            m_tblModesCompact->setItem(r, 1, c1);
            m_tblModesCompact->setItem(r, 2, c2);
            m_tblModesCompact->setItem(r, 3, c3);
        }
    }

    void mMotionLinearizationPanel::onComputeClicked()
    {
        const bool silent = qApp && qApp->property("mxmotion_silent_ui").toBool();
        runLinearization(!silent);
    }

    void mMotionLinearizationPanel::onInspectClicked()
    {
        showInspectorDialog();
    }

    void mMotionLinearizationPanel::showInspectorDialog()
    {
        if (!m_lastResult.valid)
            return;
        showLinearizationInspectorModal(this, m_lastResult, m_lastFrfResult, m_savedOperatingFrfs);
    }

    bool mMotionLinearizationPanel::exportFrfCsv(const QString& filePath) const
    {
        QString err;
        return m_lastFrfResult.exportToCsv(filePath, err);
    }

    void mMotionLinearizationPanel::addCurrentFrfToMultiStateComparison()
    {
        if (!m_lastFrfResult.valid)
            return;
        for (int i = 0; i < m_savedOperatingFrfs.size(); ++i) {
            if (m_savedOperatingFrfs[i].operatingLabel == m_lastFrfResult.operatingLabel &&
                std::abs(m_savedOperatingFrfs[i].operatingTimeSec - m_lastFrfResult.operatingTimeSec) < 1e-9) {
                m_savedOperatingFrfs[i] = m_lastFrfResult;
                populateResultSummary();
                return;
            }
        }
        m_savedOperatingFrfs.push_back(m_lastFrfResult);
        logWorkbenchMessage(
            QStringLiteral("[频域强迫振动] 已将工况“%1”加入多工作状态频响对比（共 %2 组工况）。")
                .arg(m_lastFrfResult.operatingLabel)
                .arg(m_savedOperatingFrfs.size()),
            false);
        populateResultSummary();
    }

    void mMotionLinearizationPanel::clearMultiStateComparison()
    {
        m_savedOperatingFrfs.clear();
        populateResultSummary();
    }

    bool mMotionLinearizationPanel::exportCsv(const QString& filePath) const
    {
        QString err;
        return m_lastResult.exportToCsv(filePath, err);
    }

    bool mMotionLinearizationPanel::exportMatlab(const QString& filePath) const
    {
        QString err;
        return m_lastResult.exportToMatlabScript(filePath, err);
    }

    bool mMotionLinearizationPanel::exportJson(const QString& filePath) const
    {
        QString err;
        return m_lastResult.exportToJson(filePath, err);
    }

    void mMotionLinearizationPanel::onExportCsvClicked()
    {
        if (!m_lastResult.valid)
            return;
        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出状态空间与模态表 (CSV)"),
            QStringLiteral("state_space_modes.csv"),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_lastResult.exportToCsv(path, err))
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出失败"), err);
        else
            logWorkbenchMessage(QStringLiteral("已导出状态空间 CSV：%1").arg(path), false);
    }

    void mMotionLinearizationPanel::onExportMatlabClicked()
    {
        if (!m_lastResult.valid)
            return;
        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出 MATLAB 状态空间脚本 (.m)"),
            QStringLiteral("state_space_model.m"),
            QStringLiteral("MATLAB 脚本 (*.m)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_lastResult.exportToMatlabScript(path, err))
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出失败"), err);
        else
            logWorkbenchMessage(QStringLiteral("已导出 MATLAB 状态空间脚本：%1").arg(path), false);
    }

    void mMotionLinearizationPanel::onExportJsonClicked()
    {
        if (!m_lastResult.valid)
            return;
        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出状态空间 JSON"),
            QStringLiteral("state_space_model.json"),
            QStringLiteral("JSON 文件 (*.json)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_lastResult.exportToJson(path, err))
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出失败"), err);
        else
            logWorkbenchMessage(QStringLiteral("已导出状态空间 JSON：%1").arg(path), false);
    }

    void mMotionLinearizationPanel::onExportFrfCsvClicked()
    {
        if (!m_lastFrfResult.valid)
            return;
        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出频域强迫振动频响 (CSV)"),
            QStringLiteral("forced_vibration_frf.csv"),
            QStringLiteral("CSV 文件 (*.csv)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_lastFrfResult.exportToCsv(path, err))
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出失败"), err);
        else
            logWorkbenchMessage(QStringLiteral("已导出频域强迫振动 CSV：%1").arg(path), false);
    }
} // namespace MechMainWindow
