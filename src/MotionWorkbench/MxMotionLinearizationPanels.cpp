#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "UiShell/MxAsyncTaskRunner.h"

#include "MotionLinearizationEngine.h"
#include "MotionMediaExporter.h"
#include "mFramelessDialog.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        // 多工作点频域强迫振动对比快照缓存（供面板“加入工况对比”与 5 页签检视器同屏叠加共享）
        QVector<MotionOcc::FrequencyResponseResult>& savedOperatingFrfSnapshots()
        {
            static QVector<MotionOcc::FrequencyResponseResult> s_snapshots;
            return s_snapshots;
        }

        void styleCompactLinButton(QPushButton* btn, bool primary = false, int minWidthPx = 38)
        {
            if (!btn)
                return;
            const int h = MxFunctions::UiMetrics::controlHeight();
            const int r = MxFunctions::UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minWidthPx);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            if (primary)
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width:auto; min-width:0px; background-color:%1; color:%2; border:1px solid %1; "
                    "border-radius:%3px; padding:0px 6px; font-weight:600; min-height:%4px; max-height:%4px; }"
                    "QPushButton:hover { background-color:%5; border-color:%5; }"
                    "QPushButton:disabled { background-color:%6; color:%7; border-color:%8; }")
                    .arg(MxFunctions::UiPalette::actionHex(),
                         MxFunctions::UiPalette::onActionHex())
                    .arg(r)
                    .arg(h)
                    .arg(MxFunctions::UiPalette::actionHoverHex(),
                         MxFunctions::UiPalette::panelHex(),
                         MxFunctions::UiPalette::disabledHex(),
                         MxFunctions::UiPalette::borderHex()));
            }
            else
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width:auto; min-width:0px; background-color:%1; color:%2; border:1px solid %3; "
                    "border-radius:%4px; padding:0px 5px; min-height:%5px; max-height:%5px; }"
                    "QPushButton:hover { background-color:%6; border-color:%7; }"
                    "QPushButton:disabled { color:%8; border-color:%3; }")
                    .arg(MxFunctions::UiPalette::surfaceHex(),
                         MxFunctions::UiPalette::textHex(),
                         MxFunctions::UiPalette::borderHex())
                    .arg(r)
                    .arg(h)
                    .arg(MxFunctions::UiPalette::hoverHex(),
                         MxFunctions::UiPalette::focusHex(),
                         MxFunctions::UiPalette::disabledHex()));
            }
        }

        QString compactLinListQss()
        {
            return QStringLiteral(
                "QListWidget { background-color:%1; color:%2; border:1px solid %3; border-radius:0px; padding:1px; }"
                "QListWidget::item { min-height:22px; padding:1px 3px; }"
                "QListWidget::item:hover { background-color:%4; }"
                "QListWidget::item:selected { background-color:%5; color:%2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::selectedHex());
        }

        QString compactLinTableQss()
        {
            return QStringLiteral(
                "QTableWidget { background-color:%1; color:%2; border:1px solid %3; border-radius:0px; gridline-color:%3; }"
                "QHeaderView::section { background-color:%4; color:%2; border:none; border-right:1px solid %3; "
                "border-bottom:1px solid %3; padding:0px 4px; min-height:%5px; max-height:%5px; }"
                "QTableWidget::item { padding:0px 4px; }"
                "QTableWidget::item:selected { background-color:%6; color:%2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::headerHex())
                .arg(MxFunctions::UiMetrics::controlHeight())
                .arg(MxFunctions::UiPalette::selectedHex());
        }

        QColor modeStabilityColor(const MotionOcc::SystemEigenMode& m)
        {
            if (m.stabilityStatus.contains(QStringLiteral("发散")) || m.realPart > 1.0e-5)
                return MxFunctions::UiPalette::error();
            if (m.stabilityStatus.contains(QStringLiteral("临界")) || std::abs(m.realPart) <= 1.0e-5)
                return MxFunctions::UiPalette::warning();
            return MxFunctions::UiPalette::success();
        }

        // 1. 模态动能 / 应变能 / 阻尼耗散能水平分组柱状图控件
        class ModalEnergyBarChartWidget final : public QWidget
        {
        public:
            QVector<MotionOcc::ModalEnergyComponent> components;
            QString modeTitle;

            explicit ModalEnergyBarChartWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(460, 210);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                const QRect r = rect().adjusted(2, 2, -2, -2);
                p.fillRect(r, MxFunctions::UiPalette::surface());
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
                p.drawRoundedRect(r, 4, 4);

                const QColor cKin(37, 99, 235);
                const QColor cStr(13, 148, 136);
                const QColor cDmp(217, 119, 6);

                if (components.isEmpty())
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(r, Qt::AlignCenter, QStringLiteral("暂无模态能量数据"));
                    return;
                }

                p.setPen(MxFunctions::UiPalette::text());
                QFont tf = font();
                tf.setBold(true);
                p.setFont(tf);
                p.drawText(QRect(r.left() + 12, r.top() + 6, r.width() - 320, 20),
                           Qt::AlignLeft | Qt::AlignVCenter, modeTitle);

                QFont nf = font();
                nf.setPixelSize(std::max(12, MxFunctions::UiMetrics::bodyFontSize()));
                p.setFont(nf);

                int lx = std::max(r.left() + 12, r.right() - 310);
                const int ly = r.top() + 8;
                auto drawLegendItem = [&](const QColor& c, const QString& txt) {
                    p.fillRect(QRect(lx, ly + 3, 12, 10), c);
                    p.setPen(MxFunctions::UiPalette::text());
                    p.drawText(QRect(lx + 16, ly, 84, 16), Qt::AlignLeft | Qt::AlignVCenter, txt);
                    lx += 102;
                };
                drawLegendItem(cKin, QStringLiteral("动能 / %"));
                drawLegendItem(cStr, QStringLiteral("应变能 / %"));
                drawLegendItem(cDmp, QStringLiteral("阻尼耗散 / %"));

                const int maxRows = std::min(8, components.size());
                const int labelW = 148;
                const int chartLeft = r.left() + labelW + 10;
                const int chartRight = r.right() - 52;
                const int chartTop = r.top() + 34;
                const int chartH = std::max(60, r.bottom() - chartTop - 22);
                const int rowH = std::max(18, chartH / std::max(1, maxRows));

                for (int pct = 0; pct <= 100; pct += 25)
                {
                    const int gx = chartLeft + (chartRight - chartLeft) * pct / 100;
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0, Qt::DotLine));
                    p.drawLine(gx, chartTop, gx, chartTop + rowH * maxRows);
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(QRect(gx - 20, chartTop + rowH * maxRows + 3, 40, 16),
                               Qt::AlignCenter, QStringLiteral("%1%").arg(pct));
                }

                for (int i = 0; i < maxRows; ++i)
                {
                    const auto& comp = components[i];
                    const int y0 = chartTop + i * rowH;
                    const QString lbl = comp.category.isEmpty()
                        ? comp.componentName
                        : QStringLiteral("%1 · %2").arg(comp.componentName, comp.category);
                    p.setPen(MxFunctions::UiPalette::text());
                    p.drawText(QRect(r.left() + 8, y0, labelW - 4, rowH),
                               Qt::AlignRight | Qt::AlignVCenter,
                               p.fontMetrics().elidedText(lbl, Qt::ElideRight, labelW - 6));

                    const int barSpan = std::max(10, chartRight - chartLeft);
                    const int bh = std::max(4, (rowH - 6) / 3);
                    const double vals[3] = {
                        std::clamp(comp.kineticEnergyPct, 0.0, 100.0),
                        std::clamp(comp.strainEnergyPct,  0.0, 100.0),
                        std::clamp(comp.dampingEnergyPct, 0.0, 100.0)
                    };
                    const QColor cols[3] = {cKin, cStr, cDmp};
                    for (int k = 0; k < 3; ++k)
                    {
                        const int bw = static_cast<int>(std::round(barSpan * vals[k] / 100.0));
                        if (bw > 0)
                            p.fillRect(QRect(chartLeft, y0 + 2 + k * bh, bw, bh - 1), cols[k]);
                    }
                    const double dom = std::max({vals[0], vals[1], vals[2]});
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(QRect(chartRight + 4, y0, 44, rowH),
                               Qt::AlignLeft | Qt::AlignVCenter,
                               QStringLiteral("%1%").arg(dom, 0, 'f', 1));
                }
            }
        };

        // 2. 多工作点叠加频域强迫振动 Bode / 强迫幅值 / 隔振传递率绘图控件
        class ForcedVibrationBodePlotWidget final : public QWidget
        {
        public:
            enum class DisplayMode : int
            {
                BodeDbAndPhase = 0,     // Bode 幅相图 (dB / Phase)
                ForcedLinearAmp = 1,    // 强迫稳态响应幅值 |Y(jω)|
                TransmissibilityLin = 2 // 隔振传递率 |H(jω)| (含 T=1 基准线)
            };

            explicit ForcedVibrationBodePlotWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(500, 310);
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
                p.fillRect(full, MxFunctions::UiPalette::surface());
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
                p.drawRect(full.adjusted(0, 0, -1, -1));

                m_hoverCurves.clear();
                if (m_frfs.isEmpty())
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(full, Qt::AlignCenter, QStringLiteral("暂无频响曲线数据"));
                    return;
                }

                const auto& primary = m_frfs.back();
                const QString targetUKey = (m_inputIdx >= 0 && m_inputIdx < primary.inputKeys.size())
                    ? primary.inputKeys[m_inputIdx] : QString();
                const QString targetYKey = (m_outputIdx >= 0 && m_outputIdx < primary.outputKeys.size())
                    ? primary.outputKeys[m_outputIdx] : QString();

                struct CurveData
                {
                    QString label;
                    QColor color;
                    std::vector<double> freq;
                    std::vector<double> magPlot;
                    std::vector<double> phaseDeg;
                    double peakFreq = 0.0;
                    double peakVal = -1.0e18;
                };

                static const QColor kPaletteCols[6] = {
                    QColor(29, 78, 216),
                    QColor(220, 38, 38),
                    QColor(5, 150, 105),
                    QColor(217, 119, 6),
                    QColor(124, 58, 237),
                    QColor(14, 159, 178)
                };

                std::vector<CurveData> curves;
                double fMin = 1.0e18, fMax = 0.0;
                double yMin = 1.0e18, yMax = -1.0e18;

                for (int s = 0; s < m_frfs.size(); ++s)
                {
                    const auto& frf = m_frfs[s];
                    if (!frf.valid || frf.frequenciesHz.empty() || frf.H.size() != frf.frequenciesHz.size())
                        continue;
                    int uIdx = (!targetUKey.isEmpty()) ? frf.inputKeys.indexOf(targetUKey) : -1;
                    if (uIdx < 0) uIdx = m_inputIdx;
                    int yIdx = (!targetYKey.isEmpty()) ? frf.outputKeys.indexOf(targetYKey) : -1;
                    if (yIdx < 0) yIdx = m_outputIdx;
                    if (uIdx < 0 || yIdx < 0 || yIdx >= frf.H.front().rows() || uIdx >= frf.H.front().cols())
                        continue;

                    CurveData cd;
                    cd.label = frf.operatingLabel.isEmpty()
                        ? QStringLiteral("工况 #%1 · t=%2 s").arg(s + 1).arg(frf.operatingTimeSec, 0, 'g', 4)
                        : frf.operatingLabel;
                    cd.color = kPaletteCols[curves.size() % 6];
                    const std::size_t n = frf.frequenciesHz.size();
                    cd.freq.reserve(n);
                    cd.magPlot.reserve(n);
                    cd.phaseDeg.reserve(n);

                    for (std::size_t k = 0; k < n; ++k)
                    {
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
                        if (plotY > cd.peakVal)
                        {
                            cd.peakVal = plotY;
                            cd.peakFreq = f;
                        }
                    }
                    if (!cd.freq.empty())
                        curves.push_back(std::move(cd));
                }

                if (curves.empty() || !(fMax > fMin))
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(full, Qt::AlignCenter, QStringLiteral("所选输入/输出通道暂无有效频响数据"));
                    return;
                }

                if (m_mode == DisplayMode::BodeDbAndPhase)
                {
                    yMin = std::min(yMin, -6.0);
                    yMax = std::max(yMax, 3.0);
                    const double span = std::max(6.0, yMax - yMin);
                    yMin -= 0.08 * span;
                    yMax += 0.12 * span;
                }
                else
                {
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

                // 顶部多工况图例
                int lx = padL;
                for (const auto& c : curves)
                {
                    p.setPen(QPen(c.color, 2.2));
                    p.drawLine(QPoint(lx, 14), QPoint(lx + 18, 14));
                    p.setPen(MxFunctions::UiPalette::text());
                    const QString tag = p.fontMetrics().elidedText(c.label, Qt::ElideRight, 175);
                    const int tw = std::min(178, p.fontMetrics().horizontalAdvance(tag) + 8);
                    p.drawText(QRect(lx + 22, 5, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, tag);
                    lx += tw + 30;
                    if (lx > full.right() - 110)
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

                p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
                for (int i = 0; i <= 4; ++i)
                {
                    const double gy = magRect.top() + (magRect.height() * i) / 4.0;
                    p.drawLine(QPointF(magRect.left(), gy), QPointF(magRect.right(), gy));
                    const double val = yMax - (yMax - yMin) * (i / 4.0);
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(QRectF(4, gy - 8, padL - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                               QString::number(val, m_mode == DisplayMode::BodeDbAndPhase ? 'f' : 'g',
                                               m_mode == DisplayMode::BodeDbAndPhase ? 1 : 4));
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
                }
                for (int i = 0; i <= 5; ++i)
                {
                    const double gx = magRect.left() + (magRect.width() * i) / 5.0;
                    p.drawLine(QPointF(gx, magRect.top()), QPointF(gx, magRect.bottom()));
                    if (dualPane)
                        p.drawLine(QPointF(gx, phRect.top()), QPointF(gx, phRect.bottom()));
                    const double xv = x0 + (x1 - x0) * (i / 5.0);
                    const double fTick = useLog ? std::pow(10.0, xv) : xv;
                    const int bottomY = (dualPane ? phRect.bottom() : magRect.bottom()) + 3;
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(QRectF(gx - 34, bottomY, 68, 16), Qt::AlignCenter, QString::number(fTick, 'g', 3));
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
                }

                // 0 dB / T = 1.0 隔振基准阈值线
                if (m_mode == DisplayMode::BodeDbAndPhase && yMin <= 0.0 && yMax >= 0.0)
                {
                    const double yZero = mapMagY(0.0);
                    p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.2, Qt::DashLine));
                    p.drawLine(QPointF(magRect.left(), yZero), QPointF(magRect.right(), yZero));
                    p.drawText(QRectF(magRect.right() - 96, yZero - 16, 92, 15),
                               Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0 dB 隔振基准线"));
                }
                else if (m_mode == DisplayMode::TransmissibilityLin && yMax >= 1.0)
                {
                    const double yOne = mapMagY(1.0);
                    p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.2, Qt::DashLine));
                    p.drawLine(QPointF(magRect.left(), yOne), QPointF(magRect.right(), yOne));
                    p.drawText(QRectF(magRect.right() - 96, yOne - 16, 92, 15),
                               Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("T = 1 基准线"));
                }

                p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
                p.drawRect(magRect);

                if (dualPane)
                {
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
                    for (double deg : {180.0, 90.0, 0.0, -90.0, -180.0})
                    {
                        const double py = mapPhY(deg);
                        p.drawLine(QPointF(phRect.left(), py), QPointF(phRect.right(), py));
                        p.setPen(MxFunctions::UiPalette::muted());
                        p.drawText(QRectF(4, py - 8, padL - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                                   QStringLiteral("%1°").arg(static_cast<int>(deg)));
                        p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
                    }
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
                    p.drawRect(phRect);
                }

                p.save();
                p.setClipRect(magRect);
                for (const auto& c : curves)
                {
                    QPainterPath path;
                    HoverCurve hc;
                    hc.label = c.label;
                    for (std::size_t k = 0; k < c.freq.size(); ++k)
                    {
                        const QPointF pt(mapX(c.freq[k]), mapMagY(c.magPlot[k]));
                        if (k == 0) path.moveTo(pt);
                        else path.lineTo(pt);
                        hc.pts.push_back(pt);
                        hc.freq.push_back(c.freq[k]);
                        hc.val.push_back(c.magPlot[k]);
                        hc.phase.push_back(c.phaseDeg[k]);
                    }
                    p.setPen(QPen(c.color, 1.8));
                    p.drawPath(path);

                    const QPointF pkPt(mapX(c.peakFreq), mapMagY(c.peakVal));
                    p.setBrush(c.color);
                    p.drawEllipse(pkPt, 3.2, 3.2);
                    p.setBrush(Qt::NoBrush);
                    m_hoverCurves.push_back(std::move(hc));
                }
                p.restore();

                if (dualPane)
                {
                    p.save();
                    p.setClipRect(phRect);
                    for (const auto& c : curves)
                    {
                        QPainterPath phPath;
                        for (std::size_t k = 0; k < c.freq.size(); ++k)
                        {
                            const QPointF pt(mapX(c.freq[k]), mapPhY(c.phaseDeg[k]));
                            if (k == 0 || std::abs(c.phaseDeg[k] - c.phaseDeg[k - 1]) > 220.0)
                                phPath.moveTo(pt);
                            else
                                phPath.lineTo(pt);
                        }
                        p.setPen(QPen(c.color, 1.5));
                        p.drawPath(phPath);
                    }
                    p.restore();
                }

                p.setPen(MxFunctions::UiPalette::text());
                p.drawText(QRect(magRect.left(), full.bottom() - 20, magRect.width(), 18),
                           Qt::AlignCenter,
                           useLog ? QStringLiteral("激励频率 f / Hz · 对数坐标") : QStringLiteral("激励频率 f / Hz"));

                const QString yTitle = (m_mode == DisplayMode::BodeDbAndPhase)
                    ? QStringLiteral("幅频增益 / dB")
                    : (m_mode == DisplayMode::ForcedLinearAmp
                        ? QStringLiteral("强迫幅值")
                        : QStringLiteral("传递率"));
                p.save();
                p.translate(14, magRect.center().y());
                p.rotate(-90.0);
                p.drawText(QRect(-80, -10, 160, 18), Qt::AlignCenter, yTitle);
                p.restore();

                if (dualPane)
                {
                    p.save();
                    p.translate(14, phRect.center().y());
                    p.rotate(-90.0);
                    p.drawText(QRect(-60, -10, 120, 18), Qt::AlignCenter, QStringLiteral("相位 / °"));
                    p.restore();
                }
            }

            void mouseMoveEvent(QMouseEvent* ev) override
            {
                const QPointF pos = ev->pos();
                double bestDist = 14.0;
                QString bestTip;
                for (const auto& hc : m_hoverCurves)
                {
                    for (std::size_t k = 0; k < hc.pts.size(); ++k)
                    {
                        const double d = std::hypot(pos.x() - hc.pts[k].x(), pos.y() - hc.pts[k].y());
                        if (d < bestDist)
                        {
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
                if (!bestTip.isEmpty())
                {
                    QToolTip::showText(ev->globalPos(), bestTip, this);
                    return;
                }
                QWidget::mouseMoveEvent(ev);
            }

        private:
            struct HoverCurve
            {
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
            std::vector<HoverCurve> m_hoverCurves;
        };

        // 3. S 平面特征根极点分布图（带稳定性虚轴边界与等阻尼比射线）
        class SPlanePoleScatterWidget final : public QWidget
        {
        public:
            QVector<MotionOcc::SystemEigenMode> modes;

            explicit SPlanePoleScatterWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(460, 310);
                setMouseTracking(true);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                const QRect r = rect().adjusted(2, 2, -2, -2);
                p.fillRect(r, MxFunctions::UiPalette::surface());
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
                p.drawRoundedRect(r, 4, 4);

                const QRect pr = r.adjusted(62, 26, -24, -40);
                if (pr.width() < 40 || pr.height() < 40)
                    return;

                double minRe = -10.0, maxRe = 2.0, maxIm = 15.0;
                if (!modes.isEmpty())
                {
                    minRe = -1.0;
                    maxRe = 0.5;
                    maxIm = 1.0;
                    for (const auto& m : modes)
                    {
                        minRe = std::min(minRe, m.realPart);
                        maxRe = std::max(maxRe, m.realPart);
                        maxIm = std::max(maxIm, std::abs(m.imagPart));
                    }
                    const double spanRe = std::max(1.0, maxRe - minRe);
                    minRe -= 0.15 * spanRe;
                    maxRe = std::max(0.08 * spanRe, maxRe + 0.12 * spanRe);
                    maxIm = std::max(1.0, maxIm * 1.18);
                }

                auto mapPt = [&](double re, double im) -> QPointF {
                    const double ux = (re - minRe) / std::max(1.0e-9, maxRe - minRe);
                    const double uy = (im + maxIm) / std::max(1.0e-9, 2.0 * maxIm);
                    return QPointF(pr.left() + ux * pr.width(),
                                   pr.bottom() - uy * pr.height());
                };

                if (maxRe > 0.0)
                {
                    const QPointF pZero = mapPt(0.0, maxIm);
                    const qreal xStart = std::max<qreal>(pr.left(), pZero.x());
                    const QRectF unstableRect(xStart, pr.top(), std::max<qreal>(0.0, pr.right() - xStart), pr.height());
                    p.fillRect(unstableRect, QColor(220, 56, 56, 20));
                }

                p.save();
                p.setClipRect(pr);
                const QPointF origin = mapPt(0.0, 0.0);
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0, Qt::DotLine));
                const double radSpan = std::hypot(maxRe - minRe, maxIm) * 1.5;
                for (double zeta : {0.1, 0.3, 0.5, 0.707})
                {
                    const double sinZ = std::sqrt(std::max(0.0, 1.0 - zeta * zeta));
                    p.drawLine(origin, mapPt(-zeta * radSpan,  sinZ * radSpan));
                    p.drawLine(origin, mapPt(-zeta * radSpan, -sinZ * radSpan));
                }

                p.setPen(QPen(MxFunctions::UiPalette::muted(), 1.1));
                p.drawLine(QPointF(pr.left(), origin.y()), QPointF(pr.right(), origin.y()));
                p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.4, Qt::DashLine));
                p.drawLine(QPointF(origin.x(), pr.top()), QPointF(origin.x(), pr.bottom()));

                m_screenPoles.clear();
                for (const auto& m : modes)
                {
                    p.setPen(QPen(modeStabilityColor(m), 2.0));
                    auto drawCross = [&](const QPointF& pt) {
                        p.drawLine(pt + QPointF(-4.5, -4.5), pt + QPointF(4.5, 4.5));
                        p.drawLine(pt + QPointF(-4.5,  4.5), pt + QPointF(4.5, -4.5));
                        m_screenPoles.push_back({pt, m});
                    };
                    drawCross(mapPt(m.realPart, m.imagPart));
                    if (m.isComplexPair && std::abs(m.imagPart) > 1.0e-9)
                        drawCross(mapPt(m.realPart, -m.imagPart));
                }
                p.restore();

                p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
                p.drawRect(pr);
                p.setPen(MxFunctions::UiPalette::text());
                p.drawText(QRect(pr.left(), r.top() + 3, pr.width(), 20),
                           Qt::AlignCenter, QStringLiteral("S 平面极点分布 · 左半平面实部小于 0 稳定，虚线为稳定边界"));
                p.drawText(QRect(pr.left(), pr.bottom() + 16, pr.width(), 20),
                           Qt::AlignCenter, QStringLiteral("实部 σ · 1/s"));

                p.save();
                p.translate(r.left() + 16, pr.center().y());
                p.rotate(-90.0);
                p.drawText(QRect(-90, -10, 180, 20), Qt::AlignCenter, QStringLiteral("虚部 ωd · rad/s"));
                p.restore();
            }

            void mouseMoveEvent(QMouseEvent* ev) override
            {
                for (const auto& sp : m_screenPoles)
                {
                    if (QLineF(ev->pos(), sp.pt).length() <= 9.0)
                    {
                        QToolTip::showText(ev->globalPos(),
                            QStringLiteral("第 %1 阶: fn = %2 Hz, fd = %3 Hz, ζ = %4%\nλ = %5 ± j %6 · %7\n主导状态: %8 · %9%")
                                .arg(sp.mode.modeIndex)
                                .arg(sp.mode.undampedFreqHz, 0, 'f', 3)
                                .arg(sp.mode.dampedFreqHz, 0, 'f', 3)
                                .arg(sp.mode.dampingRatioPct, 0, 'f', 2)
                                .arg(sp.mode.realPart, 0, 'g', 4)
                                .arg(sp.mode.imagPart, 0, 'g', 4)
                                .arg(sp.mode.stabilityStatus)
                                .arg(sp.mode.dominantStateName)
                                .arg(sp.mode.participationPct, 0, 'f', 1),
                            this);
                        return;
                    }
                }
                QWidget::mouseMoveEvent(ev);
            }

        private:
            struct ScreenPole
            {
                QPointF pt;
                MotionOcc::SystemEigenMode mode;
            };
            QVector<ScreenPole> m_screenPoles;
        };
    } // namespace

    // =========================================================================
    // 1. 状态空间线性化与 MIMO 频域强迫振动 / 系统复模态参数面板（5 折叠组 + 底部操作栏）
    // =========================================================================
    void MxMotionWorkbench::openLinearizationAndFrfPanel(bool focusEigenModesOnly)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(
            focusEigenModesOnly ? QStringLiteral("系统复模态与状态空间线性化")
                                : QStringLiteral("状态空间线性化与频响函数 FRF"),
            false);
        panel->setObjectName(QStringLiteral("mMotionLinearizationPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // -------------------- 1. 工作点设置 --------------------
        auto* foldOp = new MechMainWindow::FoldSection(QStringLiteral("工作点设置"), panel->bodyWidget());

        auto* cmbScenario = new QComboBox(foldOp);
        cmbScenario->setObjectName(QStringLiteral("mxLinScenarioCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbScenario, 4);
        const auto scens = m_motionDoc.collection(QStringLiteral("scenarios"));
        for (const auto& sv : scens)
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            cmbScenario->addItem(so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1)), sid);
        }
        if (cmbScenario->count() == 0)
            cmbScenario->addItem(QStringLiteral("默认求解方案"), m_activeScenarioId >= 0 ? m_activeScenarioId : 0);
        else
        {
            const int sIdx = cmbScenario->findData(m_activeScenarioId);
            cmbScenario->setCurrentIndex(sIdx >= 0 ? sIdx : 0);
        }

        auto* cmbOpMode = new QComboBox(foldOp);
        cmbOpMode->setObjectName(QStringLiteral("mxLinOpPointCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbOpMode, 4);
        cmbOpMode->addItem(QStringLiteral("初始装配构型"),
                           static_cast<int>(MotionOcc::LinearizationOperatingPointMode::InitialAssembled));
        cmbOpMode->addItem(QStringLiteral("静力平衡工作点"),
                           static_cast<int>(MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium));
        cmbOpMode->addItem(QStringLiteral("已求解指定结果帧"),
                           static_cast<int>(MotionOcc::LinearizationOperatingPointMode::SolvedFrame));

        auto* leOpTime = makeCalcEdit(m_currentAnimTimeSec, QStringLiteral("s"), true, foldOp);
        leOpTime->setObjectName(QStringLiteral("mxLinOpTimeEdit"));

        auto* cmbSolvedFrame = new QComboBox(foldOp);
        cmbSolvedFrame->setObjectName(QStringLiteral("mxLinSolvedFrameCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbSolvedFrame, 4);

        foldOp->addRow(QStringLiteral("求解方案:"), cmbScenario);
        foldOp->addRow(QStringLiteral("工作点:"),   cmbOpMode);
        foldOp->addRow(QStringLiteral("工作时刻:"), leOpTime);
        foldOp->addRow(QStringLiteral("结果帧:"),   cmbSolvedFrame);
        panel->addSection(foldOp);

        auto resolveResultForScenario = [this](int scId) -> const MotionOcc::RigidResult* {
            if (const auto* r = solvedResultForScenario(scId))
                return r;
            return m_hasSolvedResult ? &m_lastResult : nullptr;
        };

        auto refreshSolvedFrameCombo = [=] {
            const QSignalBlocker blk(cmbSolvedFrame);
            cmbSolvedFrame->clear();
            const int scId = comboInt(cmbScenario, m_activeScenarioId);
            const auto* res = resolveResultForScenario(scId);
            if (res && !res->frames.empty())
            {
                const int total = static_cast<int>(res->frames.size());
                const int stride = std::max(1, total / 200);
                int selectComboIdx = 0;
                const int curAnimIdx = currentAnimationFrameIndex();
                for (int i = 0; i < total; i += stride)
                {
                    if (i <= curAnimIdx)
                        selectComboIdx = cmbSolvedFrame->count();
                    cmbSolvedFrame->addItem(
                        QStringLiteral("#%1 · t=%2 s").arg(i).arg(res->frames[static_cast<std::size_t>(i)].seconds, 0, 'f', 3),
                        i);
                }
                if ((total - 1) % stride != 0)
                {
                    cmbSolvedFrame->addItem(
                        QStringLiteral("#%1 · t=%2 s").arg(total - 1).arg(res->frames.back().seconds, 0, 'f', 3),
                        total - 1);
                }
                cmbSolvedFrame->setCurrentIndex(selectComboIdx);
            }
            else
            {
                cmbSolvedFrame->addItem(QStringLiteral("尚无已求解帧"), -1);
            }
        };

        auto syncOperatingPointRows = [=] {
            const auto mode = static_cast<MotionOcc::LinearizationOperatingPointMode>(cmbOpMode->currentData().toInt());
            const bool isSolved = (mode == MotionOcc::LinearizationOperatingPointMode::SolvedFrame);
            const bool isStatic = (mode == MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium);
            foldOp->setRowVisible(leOpTime, !isSolved);
            foldOp->setRowVisible(cmbSolvedFrame, isSolved);
            leOpTime->setEnabled(isStatic);
            if (!isStatic && !isSolved)
                leOpTime->setValue(0.0);
            foldOp->refreshLayout();
        };

        refreshSolvedFrameCombo();
        {
            const int initScId = comboInt(cmbScenario, m_activeScenarioId);
            const bool hasSolved = (resolveResultForScenario(initScId) != nullptr);
            const int targetMode = static_cast<int>(hasSolved
                ? MotionOcc::LinearizationOperatingPointMode::SolvedFrame
                : MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium);
            const int mIdx = cmbOpMode->findData(targetMode);
            cmbOpMode->setCurrentIndex(mIdx >= 0 ? mIdx : 1);
        }
        syncOperatingPointRows();

        connect(cmbScenario, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            refreshSolvedFrameCombo();
        });
        connect(cmbOpMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncOperatingPointRows();
        });
        connect(cmbSolvedFrame, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const int scId = comboInt(cmbScenario, m_activeScenarioId);
            const auto* res = resolveResultForScenario(scId);
            const int fIdx = cmbSolvedFrame->currentData().toInt();
            if (res && fIdx >= 0 && fIdx < static_cast<int>(res->frames.size()))
                leOpTime->setValue(res->frames[static_cast<std::size_t>(fIdx)].seconds);
        });

        // -------------------- 2. 输入与输出 --------------------
        QVector<MotionOcc::LinearizationChannelSpec> discIns, discOuts;
        MotionOcc::MotionLinearizationEngine::discoverChannels(m_motionDoc, discIns, discOuts);

        auto* foldIo = new MechMainWindow::FoldSection(QStringLiteral("输入与输出"), panel->bodyWidget());

        auto* hdrUWrap = new QWidget(foldIo);
        auto* hdrULay  = new QHBoxLayout(hdrUWrap);
        hdrULay->setContentsMargins(0, 0, 0, 0);
        hdrULay->setSpacing(4);
        auto* lblInputCount = new QLabel(QStringLiteral("输入 u · 0/0"), hdrUWrap);
        auto* btnAllU = new QPushButton(QStringLiteral("全选"), hdrUWrap);
        auto* btnClrU = new QPushButton(QStringLiteral("清空"), hdrUWrap);
        btnAllU->setToolTip(QStringLiteral("勾选全部激励输入通道 u"));
        btnClrU->setToolTip(QStringLiteral("取消勾选全部激励输入通道 u"));
        styleCompactLinButton(btnAllU, false, 38);
        styleCompactLinButton(btnClrU, false, 38);
        hdrULay->addWidget(lblInputCount, 1);
        hdrULay->addWidget(btnAllU);
        hdrULay->addWidget(btnClrU);

        auto* listInputs = new QListWidget(foldIo);
        listInputs->setObjectName(QStringLiteral("mxLinInputsList"));
        listInputs->setFixedHeight(78);
        listInputs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        listInputs->setTextElideMode(Qt::ElideRight);
        listInputs->setStyleSheet(compactLinListQss());

        auto* hdrYWrap = new QWidget(foldIo);
        auto* hdrYLay  = new QHBoxLayout(hdrYWrap);
        hdrYLay->setContentsMargins(0, 0, 0, 0);
        hdrYLay->setSpacing(4);
        auto* lblOutputCount = new QLabel(QStringLiteral("输出 y · 0/0"), hdrYWrap);
        auto* btnAllY = new QPushButton(QStringLiteral("全选"), hdrYWrap);
        auto* btnClrY = new QPushButton(QStringLiteral("清空"), hdrYWrap);
        btnAllY->setToolTip(QStringLiteral("勾选全部响应输出通道 y"));
        btnClrY->setToolTip(QStringLiteral("取消勾选全部响应输出通道 y"));
        styleCompactLinButton(btnAllY, false, 38);
        styleCompactLinButton(btnClrY, false, 38);
        hdrYLay->addWidget(lblOutputCount, 1);
        hdrYLay->addWidget(btnAllY);
        hdrYLay->addWidget(btnClrY);

        auto* listOutputs = new QListWidget(foldIo);
        listOutputs->setObjectName(QStringLiteral("mxLinOutputsList"));
        listOutputs->setFixedHeight(88);
        listOutputs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        listOutputs->setTextElideMode(Qt::ElideRight);
        listOutputs->setStyleSheet(compactLinListQss());

        auto populateSpecList = [](QListWidget* lw, const QVector<MotionOcc::LinearizationChannelSpec>& specs) {
            const QSignalBlocker blk(lw);
            lw->clear();
            bool anyChecked = false;
            for (int i = 0; i < specs.size(); ++i)
            {
                const auto& sp = specs[i];
                const QString txt = sp.unit.isEmpty() ? sp.label : QStringLiteral("%1 [%2]").arg(sp.label, sp.unit);
                auto* it = new QListWidgetItem(txt, lw);
                it->setToolTip(txt);
                it->setData(Qt::UserRole, i);
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                const bool chk = sp.defaultSelected || (i < 3);
                it->setCheckState(chk ? Qt::Checked : Qt::Unchecked);
                anyChecked = anyChecked || chk;
            }
            if (!anyChecked && lw->count() > 0)
                lw->item(0)->setCheckState(Qt::Checked);
        };
        populateSpecList(listInputs,  discIns);
        populateSpecList(listOutputs, discOuts);

        auto refreshChannelCounters = [=] {
            int selU = 0, selY = 0;
            for (int i = 0; i < listInputs->count(); ++i)
                if (listInputs->item(i)->checkState() == Qt::Checked) ++selU;
            for (int i = 0; i < listOutputs->count(); ++i)
                if (listOutputs->item(i)->checkState() == Qt::Checked) ++selY;
            lblInputCount->setText(QStringLiteral("输入 u · %1/%2").arg(selU).arg(listInputs->count()));
            lblOutputCount->setText(QStringLiteral("输出 y · %1/%2").arg(selY).arg(listOutputs->count()));
        };
        refreshChannelCounters();

        connect(btnAllU, &QPushButton::clicked, panel, [=] {
            for (int i = 0; i < listInputs->count(); ++i) listInputs->item(i)->setCheckState(Qt::Checked);
            refreshChannelCounters();
        });
        connect(btnClrU, &QPushButton::clicked, panel, [=] {
            for (int i = 0; i < listInputs->count(); ++i) listInputs->item(i)->setCheckState(Qt::Unchecked);
            refreshChannelCounters();
        });
        connect(btnAllY, &QPushButton::clicked, panel, [=] {
            for (int i = 0; i < listOutputs->count(); ++i) listOutputs->item(i)->setCheckState(Qt::Checked);
            refreshChannelCounters();
        });
        connect(btnClrY, &QPushButton::clicked, panel, [=] {
            for (int i = 0; i < listOutputs->count(); ++i) listOutputs->item(i)->setCheckState(Qt::Unchecked);
            refreshChannelCounters();
        });
        connect(listInputs,  &QListWidget::itemChanged, panel, [=](QListWidgetItem*) { refreshChannelCounters(); });
        connect(listOutputs, &QListWidget::itemChanged, panel, [=](QListWidgetItem*) { refreshChannelCounters(); });

        foldIo->addRow(hdrUWrap);
        foldIo->addRow(listInputs);
        foldIo->addRow(hdrYWrap);
        foldIo->addRow(listOutputs);
        panel->addSection(foldIo);

        // -------------------- 3. 频域强迫振动 --------------------
        auto* foldFrf = new MechMainWindow::FoldSection(
            QStringLiteral("频域强迫振动"), panel->bodyWidget(), QColor(), !focusEigenModesOnly);
        auto* leFMin = makeCalcEdit(0.5,   QStringLiteral("Hz"), true, foldFrf);
        auto* leFMax = makeCalcEdit(200.0, QStringLiteral("Hz"), true, foldFrf);
        auto* spPts  = new QSpinBox(foldFrf);
        spPts->setRange(32, 4000);
        spPts->setValue(240);
        spPts->setSuffix(QStringLiteral(" 点"));
        auto* leAmp  = makeCalcEdit(1.0, QString(), true, foldFrf);
        auto* chkLog = new QCheckBox(QStringLiteral("对数扫频与共振峰自适应加密"), foldFrf);
        chkLog->setChecked(true);

        auto* lblFrfSummary = new QLabel(QStringLiteral("频响摘要: --"), foldFrf);
        lblFrfSummary->setWordWrap(true);
        lblFrfSummary->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));

        auto* frfActWrap = new QWidget(foldFrf);
        auto* frfActLay  = new QHBoxLayout(frfActWrap);
        frfActLay->setContentsMargins(0, 0, 0, 0);
        frfActLay->setSpacing(4);
        auto* btnPinFrf    = new QPushButton(QStringLiteral("加入工况对比"), frfActWrap);
        auto* btnClearFrfs = new QPushButton(QStringLiteral("清空"), frfActWrap);
        auto* btnExpFrfCsv = new QPushButton(QStringLiteral("频响CSV"), frfActWrap);
        styleCompactLinButton(btnPinFrf,    false, 52);
        styleCompactLinButton(btnClearFrfs, false, 36);
        styleCompactLinButton(btnExpFrfCsv, false, 44);
        btnPinFrf->setToolTip(QStringLiteral("锁定当前工作点频响快照，切换工作点后可在检视器 Bode 图同屏叠加对比"));
        btnClearFrfs->setToolTip(QStringLiteral("清空已锁定的多工作点频响对比快照"));
        btnExpFrfCsv->setToolTip(QStringLiteral("导出当前工作点频域强迫振动传递函数与稳态响应 CSV"));
        frfActLay->addWidget(btnPinFrf, 2);
        frfActLay->addWidget(btnClearFrfs, 1);
        frfActLay->addWidget(btnExpFrfCsv, 1);

        foldFrf->addRow(QStringLiteral("起始频率:"), leFMin);
        foldFrf->addRow(QStringLiteral("终止频率:"), leFMax);
        foldFrf->addRow(QStringLiteral("基础频点:"), spPts);
        foldFrf->addRow(QStringLiteral("激励幅值:"), leAmp);
        foldFrf->addRow(chkLog);
        foldFrf->addRow(lblFrfSummary);
        foldFrf->addRow(frfActWrap);
        panel->addSection(foldFrf);

        // -------------------- 4. 系统复模态 --------------------
        auto* foldModes = new MechMainWindow::FoldSection(QStringLiteral("系统复模态"), panel->bodyWidget());
        auto* lblDimSummary = new QLabel(QStringLiteral("尚未执行线性化计算"), foldModes);
        lblDimSummary->setObjectName(QStringLiteral("mxLinSummaryLbl"));
        lblDimSummary->setWordWrap(true);

        auto* lblStabilityBadge = new QLabel(QStringLiteral("系统判定: —"), foldModes);
        lblStabilityBadge->setWordWrap(true);
        lblStabilityBadge->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::mutedHex()));

        auto* tblModesCompact = new QTableWidget(0, 4, foldModes);
        tblModesCompact->setObjectName(QStringLiteral("mxLinCompactModesTable"));
        tblModesCompact->setHorizontalHeaderLabels({
            QStringLiteral("#"), QStringLiteral("频率 / Hz"), QStringLiteral("阻尼 / %"), QStringLiteral("状态")
        });
        tblModesCompact->verticalHeader()->setVisible(false);
        tblModesCompact->setFixedHeight(148);
        tblModesCompact->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblModesCompact->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblModesCompact->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tblModesCompact->setStyleSheet(compactLinTableQss());
        tblModesCompact->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tblModesCompact->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        tblModesCompact->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        tblModesCompact->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

        foldModes->addRow(lblDimSummary);
        foldModes->addRow(lblStabilityBadge);
        foldModes->addRow(tblModesCompact);
        panel->addSection(foldModes);

        // -------------------- 5. 矩阵与报告导出 --------------------
        auto* foldExp = new MechMainWindow::FoldSection(QStringLiteral("矩阵与报告导出"), panel->bodyWidget());
        auto* expWrap = new QWidget(foldExp);
        auto* expLay  = new QHBoxLayout(expWrap);
        expLay->setContentsMargins(0, 0, 0, 0);
        expLay->setSpacing(4);
        auto* btnPanelCsv    = new QPushButton(QStringLiteral("CSV"), expWrap);
        auto* btnPanelMatlab = new QPushButton(QStringLiteral("MATLAB"), expWrap);
        auto* btnPanelJson   = new QPushButton(QStringLiteral("JSON"), expWrap);
        btnPanelCsv->setToolTip(QStringLiteral("导出系统特征模态与频响数据为 CSV 表格"));
        btnPanelMatlab->setToolTip(QStringLiteral("导出状态空间矩阵 A/B/C/D 为 MATLAB .m 脚本"));
        btnPanelJson->setToolTip(QStringLiteral("导出完整线性化状态空间、复模态与频响结果为 JSON 文件"));
        styleCompactLinButton(btnPanelCsv,    false, 36);
        styleCompactLinButton(btnPanelMatlab, false, 46);
        styleCompactLinButton(btnPanelJson,   false, 36);
        expLay->addWidget(btnPanelCsv, 1);
        expLay->addWidget(btnPanelMatlab, 1);
        expLay->addWidget(btnPanelJson, 1);
        foldExp->addRow(expWrap);
        panel->addSection(foldExp);

        // -------------------- 6. 底部操作栏 --------------------
        auto* actionRow = new QWidget(panel->bodyWidget());
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(4, 4, 4, 2);
        actionLay->setSpacing(6);
        auto* btnReopen = new QPushButton(QStringLiteral("详情与矩阵…"), actionRow);
        btnReopen->setObjectName(QStringLiteral("mxOpenLinInspectorBtn"));
        btnReopen->setToolTip(QStringLiteral("打开独立宽幅窗口查看模态能量分布、频响曲线与状态空间矩阵"));
        styleCompactLinButton(btnReopen, false, 56);

        auto* btnCompute = new QPushButton(
            focusEigenModesOnly ? QStringLiteral("计算模态") : QStringLiteral("计算线性化"), actionRow);
        btnCompute->setObjectName(QStringLiteral("mxRunLinearizationBtn"));
        btnCompute->setToolTip(QStringLiteral("在设定工作点执行系统线性化、复特征值分解与频响计算"));
        styleCompactLinButton(btnCompute, true, 56);

        actionLay->addWidget(btnReopen, 1);
        actionLay->addWidget(btnCompute, 1);
        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), actionRow);

        auto syncInlineSummaryFromState = [=] {
            const bool ok = m_lastStateSpace.valid;
            btnReopen->setEnabled(ok);
            btnPanelCsv->setEnabled(ok);
            btnPanelMatlab->setEnabled(ok);
            btnPanelJson->setEnabled(ok);

            const auto& snaps = savedOperatingFrfSnapshots();
            const bool hasFrf = m_lastFrf.valid && !m_lastFrf.channelMetrics.isEmpty();
            btnPinFrf->setEnabled(m_lastFrf.valid);
            btnClearFrfs->setEnabled(!snaps.isEmpty());
            btnExpFrfCsv->setEnabled(m_lastFrf.valid);

            if (hasFrf)
            {
                const auto& cm = m_lastFrf.channelMetrics.front();
                const QString cmpTag = snaps.isEmpty()
                    ? QString()
                    : QStringLiteral(" | 已存对比 %1 组").arg(snaps.size());
                lblFrfSummary->setText(QStringLiteral("频响摘要: 共振峰 %1 Hz · %2 dB%3")
                    .arg(cm.peakFreqHz, 0, 'f', 2)
                    .arg(cm.peakGainDb, 0, 'f', 1)
                    .arg(cmpTag));
                lblFrfSummary->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
            }
            else if (ok)
            {
                lblFrfSummary->setText(QStringLiteral("频响摘要: --%1")
                    .arg(snaps.isEmpty() ? QString() : QStringLiteral(" · 已存对比 %1 组").arg(snaps.size())));
                lblFrfSummary->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));
            }
            else
            {
                lblFrfSummary->setText(QStringLiteral("频响摘要: --"));
                lblFrfSummary->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));
            }

            tblModesCompact->setRowCount(0);
            if (!ok)
            {
                lblDimSummary->setText(QStringLiteral("尚未执行线性化计算"));
                lblStabilityBadge->setText(QStringLiteral("系统判定: —"));
                lblStabilityBadge->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::mutedHex()));
                return;
            }

            lblDimSummary->setText(QStringLiteral("nx=%1 | nu=%2 | ny=%3 · 模态 %4 阶，机械自由度 %5")
                .arg(m_lastStateSpace.A.rows())
                .arg(m_lastStateSpace.B.cols())
                .arg(m_lastStateSpace.C.rows())
                .arg(m_lastStateSpace.modes.size())
                .arg(m_lastStateSpace.independentMechanicalDofs));

            int unstableCnt = 0, criticalCnt = 0;
            for (const auto& m : m_lastStateSpace.modes)
            {
                if (m.stabilityStatus.contains(QStringLiteral("发散")) || m.realPart > 1.0e-5)
                    ++unstableCnt;
                else if (m.stabilityStatus.contains(QStringLiteral("临界")) || std::abs(m.realPart) <= 1.0e-5)
                    ++criticalCnt;
            }

            if (unstableCnt > 0)
            {
                lblStabilityBadge->setText(QStringLiteral("系统判定: 发散失稳 · %1 阶右半平面极点").arg(unstableCnt));
                lblStabilityBadge->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(220,38,38,18); border:1px solid rgba(220,38,38,90); border-radius:3px; padding:2px 6px; font-weight:600;")
                    .arg(MxFunctions::UiPalette::error().name()));
            }
            else if (criticalCnt > 0)
            {
                lblStabilityBadge->setText(QStringLiteral("系统判定: 临界稳定 · %1 阶零实部模态").arg(criticalCnt));
                lblStabilityBadge->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(217,119,6,18); border:1px solid rgba(217,119,6,90); border-radius:3px; padding:2px 6px; font-weight:600;")
                    .arg(MxFunctions::UiPalette::warning().name()));
            }
            else
            {
                lblStabilityBadge->setText(QStringLiteral("系统判定: 渐近稳定 · 全部极点实部小于 0"));
                lblStabilityBadge->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(22,163,74,18); border:1px solid rgba(22,163,74,90); border-radius:3px; padding:2px 6px; font-weight:600;")
                    .arg(MxFunctions::UiPalette::success().name()));
            }

            tblModesCompact->setRowCount(m_lastStateSpace.modes.size());
            for (int r = 0; r < m_lastStateSpace.modes.size(); ++r)
            {
                const auto& m = m_lastStateSpace.modes[r];
                const QString tip = QStringLiteral(
                    "第 %1 阶 · %2\n无阻尼 fn = %3 Hz | 有阻尼 fd = %4 Hz\n阻尼比 ζ = %5% | λ = %6 ± j%7\n主导状态: %8 · %9%")
                    .arg(m.modeIndex)
                    .arg(m.isComplexPair ? QStringLiteral("共轭复模态") : QStringLiteral("实特征模态"))
                    .arg(m.undampedFreqHz, 0, 'f', 3)
                    .arg(m.dampedFreqHz, 0, 'f', 3)
                    .arg(m.dampingRatioPct, 0, 'f', 2)
                    .arg(m.realPart, 0, 'g', 4)
                    .arg(m.imagPart, 0, 'g', 4)
                    .arg(m.dominantStateName)
                    .arg(m.participationPct, 0, 'f', 1);

                auto* c0 = new QTableWidgetItem(QString::number(m.modeIndex));
                auto* c1 = new QTableWidgetItem(QString::number(m.undampedFreqHz, 'f', 2));
                auto* c2 = new QTableWidgetItem(QString::number(m.dampingRatioPct, 'f', 1));
                auto* c3 = new QTableWidgetItem(m.stabilityStatus);
                c3->setForeground(modeStabilityColor(m));
                for (auto* cell : {c0, c1, c2, c3})
                    cell->setToolTip(tip);

                tblModesCompact->setItem(r, 0, c0);
                tblModesCompact->setItem(r, 1, c1);
                tblModesCompact->setItem(r, 2, c2);
                tblModesCompact->setItem(r, 3, c3);
            }
        };
        syncInlineSummaryFromState();

        connect(btnPinFrf, &QPushButton::clicked, panel, [=] {
            if (!m_lastFrf.valid)
                return;
            auto& snaps = savedOperatingFrfSnapshots();
            for (int i = 0; i < snaps.size(); ++i)
            {
                if (snaps[i].operatingLabel == m_lastFrf.operatingLabel &&
                    std::abs(snaps[i].operatingTimeSec - m_lastFrf.operatingTimeSec) < 1.0e-9)
                {
                    snaps[i] = m_lastFrf;
                    syncInlineSummaryFromState();
                    return;
                }
            }
            snaps.push_back(m_lastFrf);
            logMessage(QStringLiteral("[频域强迫振动] 已加入工作点 %1 至多工况频响对比 · 共 %2 组")
                .arg(m_lastFrf.operatingLabel).arg(snaps.size()));
            syncInlineSummaryFromState();
        });

        connect(btnClearFrfs, &QPushButton::clicked, panel, [=] {
            savedOperatingFrfSnapshots().clear();
            syncInlineSummaryFromState();
        });

        connect(btnExpFrfCsv, &QPushButton::clicked, panel, [this] {
            if (!m_lastFrf.valid) return;
            const QString p = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出频域强迫振动频响 CSV"),
                QStringLiteral("forced_vibration_frf.csv"), QStringLiteral("CSV 文件 (*.csv)"));
            if (p.isEmpty()) return;
            QString err;
            if (!m_lastFrf.exportToCsv(p, err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[频域强迫振动] 已导出频响 CSV：%1").arg(p));
        });

        connect(btnPanelCsv, &QPushButton::clicked, panel, [this] {
            if (!m_lastStateSpace.valid) return;
            const QString p = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出状态空间与模态表 CSV"),
                QStringLiteral("state_space_modes.csv"), QStringLiteral("CSV 文件 (*.csv)"));
            if (p.isEmpty()) return;
            QString err;
            if (!m_lastStateSpace.exportToCsv(p, err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[状态空间] 已导出 CSV：%1").arg(p));
        });

        connect(btnPanelMatlab, &QPushButton::clicked, panel, [this] {
            if (!m_lastStateSpace.valid) return;
            const QString p = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出 MATLAB 状态空间脚本"),
                QStringLiteral("state_space_model.m"), QStringLiteral("MATLAB 脚本 (*.m)"));
            if (p.isEmpty()) return;
            QString err;
            if (!m_lastStateSpace.exportToMatlabScript(p, err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[状态空间] 已导出 MATLAB 脚本：%1").arg(p));
        });

        connect(btnPanelJson, &QPushButton::clicked, panel, [this] {
            if (!m_lastStateSpace.valid) return;
            const QString p = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出状态空间 JSON"),
                QStringLiteral("state_space_model.json"), QStringLiteral("JSON 文件 (*.json)"));
            if (p.isEmpty()) return;
            QString err;
            if (!m_lastStateSpace.exportToJson(p, err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[状态空间] 已导出 JSON：%1").arg(p));
        });

        connect(tblModesCompact, &QTableWidget::cellDoubleClicked, panel, [this](int, int) {
            if (m_lastStateSpace.valid)
                showLinearizationInspectorDialog(m_lastStateSpace, m_lastFrf, 0);
        });

        connect(btnCompute, &QPushButton::clicked, panel, [=] {
            if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
                return;
            const int scId = comboInt(cmbScenario, m_activeScenarioId);
            const QString scText = cmbScenario->currentText();
            const QString opText = cmbOpMode->currentText();
            const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
            auto localMeshes     = *m_host.prototypeMeshes;
            auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
            const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
            const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;

            const auto* solvedPtrRaw = resolveResultForScenario(scId);
            const bool hasSolvedSnap = (solvedPtrRaw != nullptr);
            const MotionOcc::RigidResult solvedSnap = hasSolvedSnap ? *solvedPtrRaw : MotionOcc::RigidResult{};

            MotionOcc::LinearizationConfig cfg;
            cfg.operatingPointMode = static_cast<MotionOcc::LinearizationOperatingPointMode>(cmbOpMode->currentData().toInt());
            cfg.operatingTimeSec   = leOpTime->value();
            if (cfg.operatingPointMode == MotionOcc::LinearizationOperatingPointMode::SolvedFrame)
                cfg.solvedFrameIndex = cmbSolvedFrame->currentData().toInt();
            cfg.collapseConjugatePairs = true;

            for (int i = 0; i < listInputs->count(); ++i)
                if (listInputs->item(i)->checkState() == Qt::Checked)
                    cfg.selectedInputs.push_back(discIns[listInputs->item(i)->data(Qt::UserRole).toInt()]);
            for (int i = 0; i < listOutputs->count(); ++i)
                if (listOutputs->item(i)->checkState() == Qt::Checked)
                    cfg.selectedOutputs.push_back(discOuts[listOutputs->item(i)->data(Qt::UserRole).toInt()]);

            MotionOcc::FrequencyResponseConfig fCfg;
            fCfg.freqMinHz = std::max(1.0e-3, leFMin->value());
            fCfg.freqMaxHz = std::max(fCfg.freqMinHz + 0.1, leFMax->value());
            fCfg.numPoints = spPts->value();
            fCfg.excitationAmplitude = std::max(1.0e-9, leAmp->value());
            fCfg.logScale  = chkLog->isChecked();
            fCfg.adaptiveResonanceGrid = chkLog->isChecked();

            MotionOcc::LinearizedStateSpaceResult ss;
            MotionOcc::FrequencyResponseResult frf;
            QString err;
            bool prepFailed = false;

            MxUi::AsyncTaskOptions asyncOpts;
            asyncOpts.title = QStringLiteral("状态空间线性化与频响分析");
            asyncOpts.initialStage = QStringLiteral("正在后台准备线性化工作点模型...");
            asyncOpts.cancellable = false;
            asyncOpts.indeterminate = false;
            asyncOpts.parent = m_host.mainWindow;

            const bool ok = MxUi::runAsyncWithProgress(asyncOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                ctx.setProgress(12);
                MotionOcc::NativeMotionInput prepared;
                if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                        docSnap, localMeshes, motionDocSnap, scId, prepared, err, {}, &localInstMeshes, &localExcl))
                {
                    prepFailed = true;
                    return false;
                }
                ctx.setStage(QStringLiteral("正在后台提取状态空间矩阵 A, B, C, D 与特征值..."));
                ctx.setProgress(45);
                if (!MotionOcc::MotionLinearizationEngine::compute(
                        prepared, cfg, ss, err, hasSolvedSnap ? &solvedSnap : nullptr))
                {
                    return false;
                }
                if (!ss.inputKeys.isEmpty() && !ss.outputKeys.isEmpty())
                {
                    ctx.setStage(QStringLiteral("正在后台扫频计算频响传递函数 · %1 点...").arg(fCfg.numPoints));
                    ctx.setProgress(78);
                    if (MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(ss, fCfg, frf, err))
                    {
                        if (frf.operatingLabel.isEmpty())
                            frf.operatingLabel = QStringLiteral("%1 · %2, t=%3s")
                                .arg(scText, opText)
                                .arg(ss.operatingTimeSec, 0, 'f', 3);
                    }
                }
                ctx.setProgress(100);
                return true;
            });

            if (!ok)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow,
                    prepFailed ? QStringLiteral("线性化准备失败") : QStringLiteral("线性化求解提示"),
                    err);
                return;
            }

            m_lastStateSpace = std::move(ss);
            m_lastFrf = std::move(frf);
            syncInlineSummaryFromState();

            showLinearizationInspectorDialog(m_lastStateSpace, m_lastFrf,
                                             (focusEigenModesOnly || !m_lastFrf.valid) ? 0 : 2);
        });

        connect(btnReopen, &QPushButton::clicked, panel, [this, focusEigenModesOnly] {
            if (m_lastStateSpace.valid)
                showLinearizationInspectorDialog(m_lastStateSpace, m_lastFrf, focusEigenModesOnly ? 0 : 2);
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 2. 五页签无边框状态空间复模态、模态能量、多工况 Bode、S 平面极点与 ABCD 矩阵检视器 (940x620)
    // =========================================================================
    void MxMotionWorkbench::showLinearizationInspectorDialog(
        const MotionOcc::LinearizedStateSpaceResult& ss,
        const MotionOcc::FrequencyResponseResult& frf,
        int initialTab)
    {
        if (!ss.valid)
            return;

        if (m_host.mainWindow)
        {
            if (auto* prev = m_host.mainWindow->findChild<QDialog*>(QStringLiteral("mxLinearizationInspectorDialog")))
                prev->close();
        }

        auto* dlg = new MechMainWindow::mFramelessDialog(m_host.mainWindow);
        dlg->setObjectName(QStringLiteral("mxLinearizationInspectorDialog"));
        dlg->setAttribute(Qt::WA_DeleteOnClose, true);
        dlg->setWindowTitle(QStringLiteral("工作点线性化、系统模态能量与频域强迫振动分析报告"));

        auto* rootLay = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset();
        rootLay->setContentsMargins(inset, inset, inset, inset);
        rootLay->setSpacing(MxFunctions::UiMetrics::rowGap());

        int stableCnt = 0, criticalCnt = 0, unstableCnt = 0;
        for (const auto& m : ss.modes)
        {
            if (m.stabilityStatus.contains(QStringLiteral("发散")) || m.realPart > 1.0e-5) ++unstableCnt;
            else if (m.stabilityStatus.contains(QStringLiteral("临界")) || std::abs(m.realPart) <= 1.0e-5) ++criticalCnt;
            else ++stableCnt;
        }

        auto* kpiLbl = new QLabel(
            QStringLiteral("工作点 t = %1 s | 状态维数 nx = %2 · 机械独立自由度 %3, 一阶机电液 %4, PID积分 %5 | 输入 nu = %6 | 输出 ny = %7 | 模态: 稳定 %8 / 临界 %9 / 发散 %10")
                .arg(ss.operatingTimeSec, 0, 'f', 3)
                .arg(ss.A.rows())
                .arg(ss.independentMechanicalDofs)
                .arg(ss.firstOrderStateCount)
                .arg(ss.pidIntegralStateCount)
                .arg(ss.inputNames.size())
                .arg(ss.outputNames.size())
                .arg(stableCnt)
                .arg(criticalCnt)
                .arg(unstableCnt),
            dlg);
        kpiLbl->setWordWrap(true);
        kpiLbl->setStyleSheet(QStringLiteral(
            "padding:6px 8px; background-color:%1; color:%2; border:1px solid %3; border-radius:%4px; font-weight:600;")
            .arg(MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex())
            .arg(MxFunctions::UiMetrics::zoneRadius()));
        rootLay->addWidget(kpiLbl);

        auto* tabs = new QTabWidget(dlg);
        tabs->setObjectName(QStringLiteral("mxLinInspectorTabs"));
        rootLay->addWidget(tabs, 1);

        // --- Tab 0: 系统复模态总表 ---
        auto* tabModes = new QWidget(tabs);
        auto* tmLay = new QVBoxLayout(tabModes);
        tmLay->setContentsMargins(6, 6, 6, 6);
        auto* modeTbl = new QTableWidget(ss.modes.size(), 10, tabModes);
        modeTbl->setObjectName(QStringLiteral("mxLinEigenModesTable"));
        modeTbl->setHorizontalHeaderLabels({
            QStringLiteral("阶次"), QStringLiteral("无阻尼 fn / Hz"), QStringLiteral("有阻尼 fd / Hz"),
            QStringLiteral("阻尼比 ζ / %"), QStringLiteral("实部 σ / 1/s"), QStringLiteral("虚部 ωd / rad/s"),
            QStringLiteral("周期 / s"), QStringLiteral("主导状态"), QStringLiteral("主能量构件"), QStringLiteral("稳定性")
        });
        modeTbl->verticalHeader()->setVisible(false);
        modeTbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        modeTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        modeTbl->setStyleSheet(compactLinTableQss());
        for (int c = 0; c < 10; ++c)
        {
            modeTbl->horizontalHeader()->setSectionResizeMode(
                c, (c == 7 || c == 8) ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
        }

        for (int i = 0; i < ss.modes.size(); ++i)
        {
            const auto& m = ss.modes[i];
            const double periodSec = (m.dampedFreqHz > 1.0e-6) ? (1.0 / m.dampedFreqHz)
                : ((m.undampedFreqHz > 1.0e-6) ? (1.0 / m.undampedFreqHz) : 0.0);
            modeTbl->setItem(i, 0, new QTableWidgetItem(QStringLiteral("第 %1 阶").arg(m.modeIndex)));
            modeTbl->setItem(i, 1, new QTableWidgetItem(QString::number(m.undampedFreqHz, 'f', 4)));
            modeTbl->setItem(i, 2, new QTableWidgetItem(QString::number(m.dampedFreqHz, 'f', 4)));
            modeTbl->setItem(i, 3, new QTableWidgetItem(QString::number(m.dampingRatioPct, 'f', 2)));
            modeTbl->setItem(i, 4, new QTableWidgetItem(QString::number(m.realPart, 'g', 5)));
            modeTbl->setItem(i, 5, new QTableWidgetItem(QString::number(m.imagPart, 'g', 5)));
            modeTbl->setItem(i, 6, new QTableWidgetItem(periodSec > 0.0 ? QString::number(periodSec, 'f', 4) : QStringLiteral("—")));
            modeTbl->setItem(i, 7, new QTableWidgetItem(QStringLiteral("%1 · %2%").arg(m.dominantStateName).arg(m.participationPct, 0, 'f', 1)));
            const QString kinPart = m.dominantKineticComponent.isEmpty() ? QStringLiteral("—") : m.dominantKineticComponent;
            const QString strPart = m.dominantStrainComponent.isEmpty()  ? QStringLiteral("—") : m.dominantStrainComponent;
            modeTbl->setItem(i, 8, new QTableWidgetItem(QStringLiteral("%1 / %2").arg(kinPart, strPart)));
            auto* stIt = new QTableWidgetItem(m.stabilityStatus);
            stIt->setForeground(modeStabilityColor(m));
            modeTbl->setItem(i, 9, stIt);
        }
        tmLay->addWidget(modeTbl);
        tabs->addTab(tabModes, QStringLiteral("1. 系统复模态表"));

        // --- Tab 1: 模态动能 / 应变能 / 阻尼耗散分布 ---
        auto* tabEnergy = new QWidget(tabs);
        auto* teLay = new QVBoxLayout(tabEnergy);
        teLay->setContentsMargins(6, 6, 6, 6);
        auto* energyTopRow = new QHBoxLayout();
        auto* cmbEnergyMode = new QComboBox(tabEnergy);
        for (int i = 0; i < ss.modes.size(); ++i)
        {
            const auto& m = ss.modes[i];
            cmbEnergyMode->addItem(QStringLiteral("第 %1 阶 — fn=%2 Hz, ζ=%3% · %4")
                .arg(m.modeIndex).arg(m.undampedFreqHz, 0, 'f', 3).arg(m.dampingRatioPct, 0, 'f', 2).arg(m.dominantStateName), i);
        }
        auto* btnExpEnergyImg = new QPushButton(QStringLiteral("导出能量图"), tabEnergy);
        btnExpEnergyImg->setToolTip(QStringLiteral("将当前模态能量分布柱状图导出为图片"));
        MxMotionExt::styleMotionSecondaryButton(btnExpEnergyImg, true);
        energyTopRow->addWidget(new QLabel(QStringLiteral("选择系统模态:"), tabEnergy));
        energyTopRow->addWidget(cmbEnergyMode, 1);
        energyTopRow->addWidget(btnExpEnergyImg);
        teLay->addLayout(energyTopRow);

        auto* energyChart = new ModalEnergyBarChartWidget(tabEnergy);
        teLay->addWidget(energyChart, 1);

        auto* energyTbl = new QTableWidget(0, 5, tabEnergy);
        energyTbl->setHorizontalHeaderLabels({
            QStringLiteral("构件/元件名称"), QStringLiteral("物理类别"),
            QStringLiteral("模态动能 / %"), QStringLiteral("模态应变能 / %"), QStringLiteral("阻尼耗散 / %")
        });
        energyTbl->setStyleSheet(compactLinTableQss());
        energyTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 5; ++c)
            energyTbl->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
        energyTbl->verticalHeader()->setVisible(false);
        energyTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        energyTbl->setMaximumHeight(175);
        teLay->addWidget(energyTbl);

        auto refreshEnergyTab = [=](int modeIdx) {
            if (modeIdx < 0 || modeIdx >= ss.modes.size()) return;
            const auto& m = ss.modes[modeIdx];
            energyChart->modeTitle = QStringLiteral("第 %1 阶模态能量分布 · fn = %2 Hz, ζ = %3%")
                .arg(m.modeIndex).arg(m.undampedFreqHz, 0, 'f', 2).arg(m.dampingRatioPct, 0, 'f', 2);
            energyChart->components = m.energyBreakdown;
            energyChart->update();

            energyTbl->setRowCount(m.energyBreakdown.size());
            for (int r = 0; r < m.energyBreakdown.size(); ++r)
            {
                const auto& c = m.energyBreakdown[r];
                energyTbl->setItem(r, 0, new QTableWidgetItem(c.componentName));
                energyTbl->setItem(r, 1, new QTableWidgetItem(c.category));
                energyTbl->setItem(r, 2, new QTableWidgetItem(QString::number(c.kineticEnergyPct, 'f', 2)));
                energyTbl->setItem(r, 3, new QTableWidgetItem(QString::number(c.strainEnergyPct, 'f', 2)));
                energyTbl->setItem(r, 4, new QTableWidgetItem(QString::number(c.dampingEnergyPct, 'f', 2)));
            }
        };
        connect(cmbEnergyMode, qOverload<int>(&QComboBox::currentIndexChanged), dlg, refreshEnergyTab);
        connect(modeTbl, &QTableWidget::cellDoubleClicked, dlg, [=](int row, int) {
            if (row >= 0 && row < cmbEnergyMode->count())
            {
                cmbEnergyMode->setCurrentIndex(row);
                tabs->setCurrentWidget(tabEnergy);
            }
        });
        connect(btnExpEnergyImg, &QPushButton::clicked, dlg, [=] {
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                dlg, energyChart, QStringLiteral("modal_energy_distribution"),
                QStringLiteral("系统模态能量分布 — %1").arg(cmbEnergyMode->currentText()));
        });
        if (!ss.modes.isEmpty())
            refreshEnergyTab(0);
        tabs->addTab(tabEnergy, QStringLiteral("2. 模态能量分布"));

        // --- Tab 2: 频域强迫振动 Bode / 强迫幅值 / 隔振传递率 + 多工作点叠加对比 ---
        auto* tabBode = new QWidget(tabs);
        auto* tbLay = new QVBoxLayout(tabBode);
        tbLay->setContentsMargins(6, 6, 6, 6);

        QVector<MotionOcc::FrequencyResponseResult> allOverlayFrfs = savedOperatingFrfSnapshots();
        if (frf.valid)
        {
            bool dup = false;
            for (const auto& s : allOverlayFrfs)
            {
                if (s.operatingLabel == frf.operatingLabel &&
                    std::abs(s.operatingTimeSec - frf.operatingTimeSec) < 1.0e-9)
                {
                    dup = true;
                    break;
                }
            }
            if (!dup)
                allOverlayFrfs.push_back(frf);
        }

        auto* bodeCtrlLay = new QHBoxLayout();
        auto* cmbBodeIn = new QComboBox(tabBode);
        for (int j = 0; j < frf.inputNames.size(); ++j)
        {
            const QString uTag = frf.inputUnits.value(j).isEmpty() ? QString() : QStringLiteral(" [%1]").arg(frf.inputUnits.value(j));
            cmbBodeIn->addItem(frf.inputNames[j] + uTag, j);
        }
        auto* cmbBodeOut = new QComboBox(tabBode);
        for (int i = 0; i < frf.outputNames.size(); ++i)
        {
            const QString yTag = frf.outputUnits.value(i).isEmpty() ? QString() : QStringLiteral(" [%1]").arg(frf.outputUnits.value(i));
            cmbBodeOut->addItem(frf.outputNames[i] + yTag, i);
        }
        auto* cmbBodeView = new QComboBox(tabBode);
        cmbBodeView->addItem(QStringLiteral("Bode 幅相图 · dB 与相位"),       0);
        cmbBodeView->addItem(QStringLiteral("强迫稳态响应幅值"),              1);
        cmbBodeView->addItem(QStringLiteral("隔振传递率 · T=1 基准线"),       2);

        auto* chkBodeLog = new QCheckBox(QStringLiteral("对数频轴"), tabBode);
        chkBodeLog->setChecked(true);

        bodeCtrlLay->addWidget(new QLabel(QStringLiteral("输入 u:"), tabBode));
        bodeCtrlLay->addWidget(cmbBodeIn, 1);
        bodeCtrlLay->addWidget(new QLabel(QStringLiteral("输出 y:"), tabBode));
        bodeCtrlLay->addWidget(cmbBodeOut, 1);
        bodeCtrlLay->addWidget(new QLabel(QStringLiteral("视图:"), tabBode));
        bodeCtrlLay->addWidget(cmbBodeView);
        bodeCtrlLay->addWidget(chkBodeLog);
        tbLay->addLayout(bodeCtrlLay);

        auto* lblBodeMetrics = new QLabel(tabBode);
        lblBodeMetrics->setObjectName(QStringLiteral("mxBodeMetricsReadoutLbl"));
        lblBodeMetrics->setWordWrap(true);
        lblBodeMetrics->setStyleSheet(QStringLiteral(
            "padding:5px 8px; background-color:%1; color:%2; border:1px solid %3; border-radius:%4px;")
            .arg(MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex())
            .arg(MxFunctions::UiMetrics::zoneRadius()));
        tbLay->addWidget(lblBodeMetrics);

        auto* bodeCanvas = new ForcedVibrationBodePlotWidget(tabBode);
        bodeCanvas->setObjectName(QStringLiteral("mxBodeMagCanvas"));
        tbLay->addWidget(bodeCanvas, 1);

        auto refreshBodeView = [=] {
            const int uIdx = std::max(0, cmbBodeIn->currentIndex());
            const int yIdx = std::max(0, cmbBodeOut->currentIndex());
            const auto dm = static_cast<ForcedVibrationBodePlotWidget::DisplayMode>(cmbBodeView->currentData().toInt());
            bodeCanvas->setSeries(allOverlayFrfs, uIdx, yIdx, dm, chkBodeLog->isChecked());

            if (const auto* cm = frf.findMetrics(uIdx, yIdx))
            {
                const QString isoTxt = (cm->isolationStartFreqHz > 0.0)
                    ? QStringLiteral("%1 Hz").arg(cm->isolationStartFreqHz, 0, 'f', 2)
                    : QStringLiteral("频带内未进入低于 0 dB 隔振区");
                lblBodeMetrics->setText(
                    QStringLiteral("主共振峰: %1 dB · 线性 %2 @ %3 Hz · 相位 %4° | 强迫稳态幅值: %5 | 隔振起始频率: %6 | 同屏叠加工况: %7 组")
                        .arg(cm->peakGainDb, 0, 'f', 2)
                        .arg(cm->peakGainLinear, 0, 'g', 4)
                        .arg(cm->peakFreqHz, 0, 'f', 2)
                        .arg(cm->peakPhaseDeg, 0, 'f', 1)
                        .arg(cm->peakForcedAmplitude, 0, 'g', 4)
                        .arg(isoTxt)
                        .arg(allOverlayFrfs.size()));
            }
            else
            {
                lblBodeMetrics->setText(QStringLiteral("当前未配置可用输入/输出频响通道"));
            }
        };
        connect(cmbBodeIn,   qOverload<int>(&QComboBox::currentIndexChanged), dlg, [=](int) { refreshBodeView(); });
        connect(cmbBodeOut,  qOverload<int>(&QComboBox::currentIndexChanged), dlg, [=](int) { refreshBodeView(); });
        connect(cmbBodeView, qOverload<int>(&QComboBox::currentIndexChanged), dlg, [=](int) { refreshBodeView(); });
        connect(chkBodeLog,  &QCheckBox::toggled, dlg, [=](bool) { refreshBodeView(); });
        refreshBodeView();
        tabs->addTab(tabBode, QStringLiteral("3. 频响 Bode 图"));

        // --- Tab 3: S 平面特征根极点图 ---
        auto* tabSPlane = new QWidget(tabs);
        auto* tsLay = new QVBoxLayout(tabSPlane);
        tsLay->setContentsMargins(6, 6, 6, 6);
        auto* poleScatter = new SPlanePoleScatterWidget(tabSPlane);
        poleScatter->setObjectName(QStringLiteral("mxSPlaneScatterCanvas"));
        poleScatter->modes = ss.modes;
        tsLay->addWidget(poleScatter, 1);
        tabs->addTab(tabSPlane, QStringLiteral("4. S 平面极点图"));

        // --- Tab 4: 状态空间矩阵 (A / B / C / D) 检视器 + TSV 剪贴板复制 ---
        auto* tabMat = new QWidget(tabs);
        auto* tmatLay = new QVBoxLayout(tabMat);
        tmatLay->setContentsMargins(6, 6, 6, 6);
        auto* matTopLay = new QHBoxLayout();
        auto* cmbMatKind = new QComboBox(tabMat);
        cmbMatKind->addItem(QStringLiteral("系统状态矩阵 A · %1×%2").arg(ss.A.rows()).arg(ss.A.cols()), 0);
        cmbMatKind->addItem(QStringLiteral("控制输入矩阵 B · %1×%2").arg(ss.B.rows()).arg(ss.B.cols()), 1);
        cmbMatKind->addItem(QStringLiteral("观测输出矩阵 C · %1×%2").arg(ss.C.rows()).arg(ss.C.cols()), 2);
        cmbMatKind->addItem(QStringLiteral("直接前馈矩阵 D · %1×%2").arg(ss.D.rows()).arg(ss.D.cols()), 3);
        auto* btnCopyMat = new QPushButton(QStringLiteral("复制当前矩阵"), tabMat);
        btnCopyMat->setToolTip(QStringLiteral("将当前显示的状态空间矩阵复制到系统剪贴板"));
        MxMotionExt::styleMotionSecondaryButton(btnCopyMat, true);
        matTopLay->addWidget(new QLabel(QStringLiteral("检视状态空间矩阵:"), tabMat));
        matTopLay->addWidget(cmbMatKind, 1);
        matTopLay->addWidget(btnCopyMat);
        tmatLay->addLayout(matTopLay);

        auto* matTbl = new QTableWidget(tabMat);
        matTbl->setObjectName(QStringLiteral("mxLinStateMatrixTable"));
        matTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        matTbl->setStyleSheet(compactLinTableQss());
        tmatLay->addWidget(matTbl, 1);

        auto populateMatrixTable = [=](int kind) {
            const Eigen::MatrixXd* M = &ss.A;
            QStringList rLabels = ss.stateNames, cLabels = ss.stateNames;
            if (kind == 1) { M = &ss.B; rLabels = ss.stateNames;  cLabels = ss.inputNames; }
            if (kind == 2) { M = &ss.C; rLabels = ss.outputNames; cLabels = ss.stateNames; }
            if (kind == 3) { M = &ss.D; rLabels = ss.outputNames; cLabels = ss.inputNames; }

            const int nr = static_cast<int>(M->rows());
            const int nc = static_cast<int>(M->cols());
            matTbl->clear();
            matTbl->setRowCount(nr);
            matTbl->setColumnCount(nc);
            if (rLabels.size() == nr) matTbl->setVerticalHeaderLabels(rLabels);
            if (cLabels.size() == nc) matTbl->setHorizontalHeaderLabels(cLabels);
            matTbl->verticalHeader()->setVisible(true);

            double maxAbs = 1.0e-12;
            for (int r = 0; r < nr; ++r)
                for (int c = 0; c < nc; ++c)
                    maxAbs = std::max(maxAbs, std::abs((*M)(r, c)));

            for (int r = 0; r < nr; ++r)
            {
                for (int c = 0; c < nc; ++c)
                {
                    const double v = (*M)(r, c);
                    auto* it = new QTableWidgetItem(QString::number(v, 'g', 6));
                    it->setToolTip(QString::number(v, 'g', 16));
                    const int alpha = static_cast<int>(std::round(88.0 * std::sqrt(std::abs(v) / maxAbs)));
                    if (std::abs(v) > 1.0e-12)
                        it->setBackground(v > 0.0 ? QColor(36, 132, 240, alpha) : QColor(232, 82, 64, alpha));
                    matTbl->setItem(r, c, it);
                }
            }
        };
        connect(cmbMatKind, qOverload<int>(&QComboBox::currentIndexChanged), dlg, populateMatrixTable);
        connect(btnCopyMat, &QPushButton::clicked, dlg, [=] {
            QString tsv;
            for (int r = 0; r < matTbl->rowCount(); ++r)
            {
                QStringList rowCells;
                for (int c = 0; c < matTbl->columnCount(); ++c)
                {
                    const auto* it = matTbl->item(r, c);
                    rowCells << (it ? it->toolTip() : QStringLiteral("0"));
                }
                tsv += rowCells.join(QLatin1Char('\t')) + QLatin1Char('\n');
            }
            if (auto* cb = QApplication::clipboard())
                cb->setText(tsv);
            logMessage(QStringLiteral("[状态空间] 已将当前矩阵复制为制表符分隔文本 TSV"));
        });
        populateMatrixTable(0);
        tabs->addTab(tabMat, QStringLiteral("5. 状态空间矩阵 A/B/C/D"));

        tabs->setCurrentIndex(std::clamp(initialTab, 0, tabs->count() - 1));

        // --- 底部多格式导出栏 ---
        auto* expLay = new QHBoxLayout();
        expLay->setSpacing(6);
        auto* btnExpMatlab = new QPushButton(QStringLiteral("导出 .m"), dlg);
        auto* btnExpCsv    = new QPushButton(QStringLiteral("导出 .csv"), dlg);
        auto* btnExpJson   = new QPushButton(QStringLiteral("导出 .json"), dlg);
        auto* btnExpChart  = new QPushButton(QStringLiteral("导出当前图表"), dlg);
        auto* btnClose     = new QPushButton(QStringLiteral("关闭"), dlg);
        btnExpMatlab->setToolTip(QStringLiteral("导出状态空间矩阵 A/B/C/D 为 MATLAB .m 脚本"));
        btnExpCsv->setToolTip(QStringLiteral("导出特征值模态与频响数据为 CSV 文件"));
        btnExpJson->setToolTip(QStringLiteral("导出线性化完整结果数据为 JSON 文件"));
        btnExpChart->setToolTip(QStringLiteral("将当前激活页签的统计图表导出为图片或 PDF"));
        btnClose->setToolTip(QStringLiteral("关闭系统线性化与频响分析详情窗口"));
        for (auto* b : {btnExpMatlab, btnExpCsv, btnExpJson, btnExpChart})
            MxMotionExt::styleMotionSecondaryButton(b, true);
        MxMotionExt::styleMotionPrimaryButton(btnClose, true);

        expLay->addWidget(btnExpMatlab);
        expLay->addWidget(btnExpCsv);
        expLay->addWidget(btnExpJson);
        expLay->addWidget(btnExpChart);
        expLay->addStretch(1);
        expLay->addWidget(btnClose);
        rootLay->addLayout(expLay);

        connect(btnExpMatlab, &QPushButton::clicked, dlg, [=] {
            const QString p = QFileDialog::getSaveFileName(
                dlg, QStringLiteral("导出 MATLAB 状态空间脚本"), QStringLiteral("mxsim_statespace.m"),
                QStringLiteral("MATLAB 脚本 (*.m)"));
            if (p.isEmpty()) return;
            QString err;
            if (!ss.exportToMatlabScript(p, err))
                MechMainWindow::mFramelessMessageBox::warning(dlg, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[状态空间] 已导出 MATLAB 脚本：%1").arg(p));
        });
        connect(btnExpCsv, &QPushButton::clicked, dlg, [=] {
            const QString p = QFileDialog::getSaveFileName(
                dlg, QStringLiteral("导出状态空间与频响 CSV"), QStringLiteral("mxsim_statespace.csv"),
                QStringLiteral("CSV 表格 (*.csv)"));
            if (p.isEmpty()) return;
            QString err;
            ss.exportToCsv(p, err);
            if (frf.valid)
            {
                QString frfPath = p;
                if (frfPath.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
                    frfPath.chop(4);
                frf.exportToCsv(frfPath + QStringLiteral("_frf.csv"), err);
            }
            logMessage(QStringLiteral("[状态空间] 已导出 CSV 数据：%1").arg(p));
        });
        connect(btnExpJson, &QPushButton::clicked, dlg, [=] {
            const QString p = QFileDialog::getSaveFileName(
                dlg, QStringLiteral("导出状态空间 JSON"), QStringLiteral("mxsim_statespace.json"),
                QStringLiteral("JSON 文件 (*.json)"));
            if (p.isEmpty()) return;
            QString err;
            ss.exportToJson(p, err);
            logMessage(QStringLiteral("[状态空间] 已导出 JSON 数据：%1").arg(p));
        });
        connect(btnExpChart, &QPushButton::clicked, dlg, [=] {
            QWidget* targetChart = tabs->currentWidget();
            if (targetChart == tabEnergy) targetChart = energyChart;
            else if (targetChart == tabBode) targetChart = bodeCanvas;
            else if (targetChart == tabSPlane) targetChart = poleScatter;
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                dlg, targetChart, QStringLiteral("motion_linearization_chart"),
                QStringLiteral("MxSim 多体系统状态空间与频响特性"));
        });
        connect(btnClose, &QPushButton::clicked, dlg, &QDialog::close);

        dlg->setExternalLayout(rootLay, true);
        dlg->resize(940, 620);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
    }
} // namespace MxMotionUi
