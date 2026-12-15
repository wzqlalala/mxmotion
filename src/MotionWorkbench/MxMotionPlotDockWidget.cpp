#include "MotionWorkbench/MxMotionPlotDockWidget.h"

#include "UiMetrics.h"
#include "UiPalette.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QQuaternion>
#include <QSignalBlocker>
#include <QTextStream>
#include <QVBoxLayout>
#include <QVector3D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace MxMotionUi
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        static const QColor kCurvePalette[8] = {
            QColor(24, 132, 242),
            QColor(226, 66, 58),
            QColor(34, 172, 104),
            QColor(232, 138, 24),
            QColor(138, 78, 222),
            QColor(14, 159, 178),
            QColor(208, 56, 132),
            QColor(102, 158, 22)
        };

        QString formatAxisNumber(double v)
        {
            const double av = std::abs(v);
            if (av < 1.0e-12)
                return QStringLiteral("0");
            if (av >= 1.0e4 || av < 1.0e-2)
                return QString::number(v, 'e', 1);
            if (av >= 100.0)
                return QString::number(v, 'f', 1);
            return QString::number(v, 'f', 2);
        }

        QVector3D rotateVecByQuat(const MotionOcc::Quaterniond& q, const QVector3D& v)
        {
            const QQuaternion qq(static_cast<float>(q[0]),
                                 static_cast<float>(q[1]),
                                 static_cast<float>(q[2]),
                                 static_cast<float>(q[3]));
            return qq.rotatedVector(v);
        }

        double interpLinearSorted(const QVector<double>& xs, const QVector<double>& ys, double xQuery)
        {
            const int n = std::min(xs.size(), ys.size());
            if (n <= 0)
                return 0.0;
            if (n == 1 || xQuery <= xs.front())
                return ys.front();
            if (xQuery >= xs.back())
                return ys.back();
            auto it = std::lower_bound(xs.begin(), xs.begin() + n, xQuery);
            int idx = static_cast<int>(it - xs.begin());
            if (idx <= 0)
                return ys.front();
            if (idx >= n)
                return ys.back();
            const double x0 = xs[idx - 1];
            const double x1 = xs[idx];
            const double span = x1 - x0;
            if (std::abs(span) < 1.0e-15)
                return ys[idx];
            const double u = (xQuery - x0) / span;
            return ys[idx - 1] + u * (ys[idx] - ys[idx - 1]);
        }

        // 支持任意窗函数的单边相干幅值谱与功率谱密度 (PSD) 计算
        void computeWindowedSpectrum(const QVector<double>& inT,
                                     const QVector<double>& inY,
                                     FftWindowKind winKind,
                                     QVector<double>& outFreqHz,
                                     QVector<double>& outAmp,
                                     QVector<double>& outDb,
                                     QVector<double>& outPsd)
        {
            outFreqHz.clear();
            outAmp.clear();
            outDb.clear();
            outPsd.clear();
            const int rawN = std::min(inT.size(), inY.size());
            if (rawN < 4)
                return;

            const double t0 = inT.front();
            const double t1 = inT.back();
            if (t1 <= t0 + 1.0e-12)
                return;

            const int N = std::clamp(rawN, 8, 2048);
            const double dt = (t1 - t0) / static_cast<double>(N - 1);
            const double fs = 1.0 / dt;

            QVector<double> yEq(N, 0.0);
            double meanVal = 0.0;
            for (int i = 0; i < N; ++i)
            {
                yEq[i] = interpLinearSorted(inT, inY, t0 + i * dt);
                meanVal += yEq[i];
            }
            meanVal /= static_cast<double>(N);

            QVector<double> w(N, 1.0);
            double sumW = 0.0;
            double sumW2 = 0.0;
            for (int i = 0; i < N; ++i)
            {
                const double phase = (2.0 * kPi * i) / static_cast<double>(std::max(1, N - 1));
                double wi = 1.0;
                switch (winKind)
                {
                case FftWindowKind::Hann:
                    wi = 0.5 * (1.0 - std::cos(phase));
                    break;
                case FftWindowKind::Hamming:
                    wi = 0.54 - 0.46 * std::cos(phase);
                    break;
                case FftWindowKind::Blackman:
                    wi = 0.42 - 0.50 * std::cos(phase) + 0.08 * std::cos(2.0 * phase);
                    break;
                case FftWindowKind::Rectangular:
                default:
                    wi = 1.0;
                    break;
                }
                w[i] = wi;
                sumW += wi;
                sumW2 += wi * wi;
            }
            if (sumW < 1.0e-12) sumW = 1.0;
            if (sumW2 < 1.0e-12) sumW2 = 1.0;

            const int nBins = N / 2 + 1;
            outFreqHz.reserve(nBins);
            outAmp.reserve(nBins);
            outDb.reserve(nBins);
            outPsd.reserve(nBins);

            for (int k = 0; k < nBins; ++k)
            {
                double re = 0.0;
                double im = 0.0;
                const double wBase = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(N);
                for (int n = 0; n < N; ++n)
                {
                    const double sample = (yEq[n] - meanVal) * w[n];
                    const double ang = wBase * static_cast<double>(n);
                    re += sample * std::cos(ang);
                    im += sample * std::sin(ang);
                }
                const double mag2 = re * re + im * im;
                const double mag = std::sqrt(mag2);
                const double singleSideFactor = (k == 0 || (N % 2 == 0 && k == N / 2)) ? 1.0 : 2.0;
                const double amp = singleSideFactor * mag / sumW;
                const double psd = singleSideFactor * mag2 / (fs * sumW2);
                const double db = 20.0 * std::log10(std::max(1.0e-9, amp));

                outFreqHz.push_back(static_cast<double>(k) * fs / static_cast<double>(N));
                outAmp.push_back(amp);
                outDb.push_back(db);
                outPsd.push_back(psd);
            }
        }

        // 二阶巴特沃斯零相位双向低通滤波 (filtfilt)
        QVector<double> applyZeroPhaseButterworthLowPass(const QVector<double>& inT,
                                                         const QVector<double>& inY,
                                                         double cutoffHz)
        {
            const int n = std::min(inT.size(), inY.size());
            if (n < 5 || cutoffHz <= 0.0)
                return inY;
            const double dt = (inT.back() - inT.front()) / static_cast<double>(n - 1);
            if (dt <= 1.0e-12)
                return inY;
            const double fs = 1.0 / dt;
            const double fc = std::clamp(cutoffHz, 1.0e-4, 0.48 * fs);
            const double ita = 1.0 / std::tan(kPi * fc / fs);
            const double q = std::sqrt(2.0);
            const double b0 = 1.0 / (1.0 + q * ita + ita * ita);
            const double b1 = 2.0 * b0;
            const double b2 = b0;
            const double a1 = -2.0 * (ita * ita - 1.0) * b0;
            const double a2 = (1.0 - q * ita + ita * ita) * b0;

            auto runBiquad = [&](const QVector<double>& src) -> QVector<double> {
                QVector<double> dst(n, 0.0);
                dst[0] = src[0];
                dst[1] = src[1];
                for (int i = 2; i < n; ++i)
                {
                    dst[i] = b0 * src[i] + b1 * src[i - 1] + b2 * src[i - 2]
                           - a1 * dst[i - 1] - a2 * dst[i - 2];
                }
                return dst;
            };

            QVector<double> fwd = runBiquad(inY);
            std::reverse(fwd.begin(), fwd.end());
            QVector<double> rev = runBiquad(fwd);
            std::reverse(rev.begin(), rev.end());
            return rev;
        }
    } // namespace

    // =========================================================================
    // MxScientificPlotCanvas
    // =========================================================================
    MxScientificPlotCanvas::MxScientificPlotCanvas(QWidget* parent)
        : QWidget(parent)
    {
        setMinimumHeight(124);
        setMouseTracking(true);
    }

    QRect MxScientificPlotCanvas::computePlotRect() const
    {
        const int leftPad = 80;
        const int rightPad = 24;
        const int topPad = 14;
        const int bottomPad = 45;
        return QRect(leftPad, topPad,
                     std::max(40, width() - leftPad - rightPad),
                     std::max(40, height() - topPad - bottomPad));
    }

    void MxScientificPlotCanvas::setSeries(const QVector<PlotSeriesData>& series,
                                           const QString& xAxisTitle,
                                           const QString& yAxisTitle)
    {
        const bool axisChanged = (m_xTitle != xAxisTitle || m_yTitle != yAxisTitle);
        m_series = series;
        m_xTitle = xAxisTitle;
        m_yTitle = yAxisTitle;
        if (axisChanged && m_hasCustomView)
        {
            m_hasCustomView = false;
            emit viewZoomChanged(false);
        }
        update();
    }

    void MxScientificPlotCanvas::setTimeCursor(double timeSec, bool visible)
    {
        m_cursorX = timeSec;
        m_showCursor = visible;
        update();
    }

    void MxScientificPlotCanvas::setShowPeakAnnotations(bool show)
    {
        m_showPeakPins = show;
        update();
    }

    void MxScientificPlotCanvas::resetZoomView()
    {
        if (m_hasCustomView)
        {
            m_hasCustomView = false;
            emit viewZoomChanged(false);
            update();
        }
    }

    void MxScientificPlotCanvas::computeAutoBounds(double& outXMin, double& outXMax, double& outYMin, double& outYMax) const
    {
        outXMin = std::numeric_limits<double>::max();
        outXMax = std::numeric_limits<double>::lowest();
        outYMin = std::numeric_limits<double>::max();
        outYMax = std::numeric_limits<double>::lowest();

        for (const auto& s : m_series)
        {
            const int n = std::min(s.x.size(), s.y.size());
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i]))
                    continue;
                outXMin = std::min(outXMin, s.x[i]);
                outXMax = std::max(outXMax, s.x[i]);
                outYMin = std::min(outYMin, s.y[i]);
                outYMax = std::max(outYMax, s.y[i]);
            }
        }
        if (outXMin >= outXMax) { outXMin = 0.0; outXMax = 1.0; }
        if (outYMin > outYMax)  { outYMin = -1.0; outYMax = 1.0; }
        if (std::abs(outYMax - outYMin) < 1.0e-9)
        {
            const double pad = std::max(1.0, std::abs(outYMax) * 0.1);
            outYMin -= pad;
            outYMax += pad;
        }
        else
        {
            const double pad = (outYMax - outYMin) * 0.08;
            outYMin -= pad;
            outYMax += pad;
        }
    }

    void MxScientificPlotCanvas::activeBounds(double& outXMin, double& outXMax, double& outYMin, double& outYMax) const
    {
        if (m_hasCustomView && m_viewXMax > m_viewXMin + 1.0e-12 && m_viewYMax > m_viewYMin + 1.0e-12)
        {
            outXMin = m_viewXMin;
            outXMax = m_viewXMax;
            outYMin = m_viewYMin;
            outYMax = m_viewYMax;
            return;
        }
        computeAutoBounds(outXMin, outXMax, outYMin, outYMax);
    }

    void MxScientificPlotCanvas::handleScrubAt(int px)
    {
        if (m_series.isEmpty() || m_series.front().x.size() < 2)
            return;
        const QRect plotRect = computePlotRect();
        double xMin = 0.0, xMax = 1.0, yMin = 0.0, yMax = 1.0;
        activeBounds(xMin, xMax, yMin, yMax);
        if (xMax <= xMin)
            return;
        const double ratio = std::clamp(static_cast<double>(px - plotRect.left()) / static_cast<double>(std::max(1, plotRect.width())), 0.0, 1.0);
        emit cursorScrubRequested(xMin + ratio * (xMax - xMin));
    }

    void MxScientificPlotCanvas::mousePressEvent(QMouseEvent* ev)
    {
        const QRect plotRect = computePlotRect();
        if ((ev->button() == Qt::MiddleButton) ||
            (ev->button() == Qt::LeftButton && (ev->modifiers() & Qt::ShiftModifier)))
        {
            if (plotRect.contains(ev->pos()) && !m_series.isEmpty())
            {
                m_boxZoomDragging = true;
                m_boxZoomStart = ev->pos();
                m_boxZoomCurrent = ev->pos();
                update();
                return;
            }
        }
        if (ev->button() == Qt::RightButton && plotRect.contains(ev->pos()) && !m_series.isEmpty())
        {
            if (!m_hasCustomView)
                computeAutoBounds(m_viewXMin, m_viewXMax, m_viewYMin, m_viewYMax);
            m_hasCustomView = true;
            m_panDragging = true;
            m_panLastPos = ev->pos();
            emit viewZoomChanged(true);
            return;
        }
        if (ev->button() == Qt::LeftButton && m_showCursor)
            handleScrubAt(ev->pos().x());
        QWidget::mousePressEvent(ev);
    }

    void MxScientificPlotCanvas::mouseMoveEvent(QMouseEvent* ev)
    {
        const QRect plotRect = computePlotRect();
        m_hoverPos = ev->pos();
        m_hoverInside = plotRect.contains(ev->pos());

        if (m_boxZoomDragging)
        {
            m_boxZoomCurrent = ev->pos();
            update();
            return;
        }
        if (m_panDragging)
        {
            const QPoint delta = ev->pos() - m_panLastPos;
            m_panLastPos = ev->pos();
            const double dx = -static_cast<double>(delta.x()) / std::max(1, plotRect.width()) * (m_viewXMax - m_viewXMin);
            const double dy =  static_cast<double>(delta.y()) / std::max(1, plotRect.height()) * (m_viewYMax - m_viewYMin);
            m_viewXMin += dx; m_viewXMax += dx;
            m_viewYMin += dy; m_viewYMax += dy;
            update();
            return;
        }
        if ((ev->buttons() & Qt::LeftButton) && m_showCursor)
            handleScrubAt(ev->pos().x());
        update();
        QWidget::mouseMoveEvent(ev);
    }

    void MxScientificPlotCanvas::mouseReleaseEvent(QMouseEvent* ev)
    {
        if (m_boxZoomDragging)
        {
            m_boxZoomDragging = false;
            const QRect plotRect = computePlotRect();
            const QRect sel = QRect(m_boxZoomStart, m_boxZoomCurrent).normalized().intersected(plotRect);
            if (sel.width() >= 12 && sel.height() >= 12)
            {
                double xMin = 0.0, xMax = 1.0, yMin = 0.0, yMax = 1.0;
                activeBounds(xMin, xMax, yMin, yMax);
                const double nx0 = xMin + (static_cast<double>(sel.left() - plotRect.left()) / plotRect.width()) * (xMax - xMin);
                const double nx1 = xMin + (static_cast<double>(sel.right() - plotRect.left()) / plotRect.width()) * (xMax - xMin);
                const double ny1 = yMax - (static_cast<double>(sel.top() - plotRect.top()) / plotRect.height()) * (yMax - yMin);
                const double ny0 = yMax - (static_cast<double>(sel.bottom() - plotRect.top()) / plotRect.height()) * (yMax - yMin);
                if (nx1 > nx0 + 1.0e-12 && ny1 > ny0 + 1.0e-12)
                {
                    m_viewXMin = nx0; m_viewXMax = nx1;
                    m_viewYMin = ny0; m_viewYMax = ny1;
                    m_hasCustomView = true;
                    emit viewZoomChanged(true);
                }
            }
            update();
            return;
        }
        if (m_panDragging && ev->button() == Qt::RightButton)
        {
            m_panDragging = false;
            update();
            return;
        }
        QWidget::mouseReleaseEvent(ev);
    }

    void MxScientificPlotCanvas::mouseDoubleClickEvent(QMouseEvent* ev)
    {
        if (ev->button() == Qt::LeftButton || ev->button() == Qt::RightButton)
        {
            resetZoomView();
            return;
        }
        QWidget::mouseDoubleClickEvent(ev);
    }

    void MxScientificPlotCanvas::wheelEvent(QWheelEvent* ev)
    {
        const QRect plotRect = computePlotRect();
        if (m_series.isEmpty() || !plotRect.contains(ev->position().toPoint()))
        {
            QWidget::wheelEvent(ev);
            return;
        }
        double xMin = 0.0, xMax = 1.0, yMin = 0.0, yMax = 1.0;
        activeBounds(xMin, xMax, yMin, yMax);

        const double factor = (ev->angleDelta().y() > 0) ? 0.82 : 1.22;
        const double rx = std::clamp((ev->position().x() - plotRect.left()) / std::max(1, plotRect.width()), 0.0, 1.0);
        const double ry = std::clamp((plotRect.bottom() - ev->position().y()) / std::max(1, plotRect.height()), 0.0, 1.0);
        const double anchorX = xMin + rx * (xMax - xMin);
        const double anchorY = yMin + ry * (yMax - yMin);

        const double newSpanX = std::max(1.0e-9, (xMax - xMin) * factor);
        const double newSpanY = std::max(1.0e-9, (yMax - yMin) * factor);
        m_viewXMin = anchorX - rx * newSpanX;
        m_viewXMax = m_viewXMin + newSpanX;
        m_viewYMin = anchorY - ry * newSpanY;
        m_viewYMax = m_viewYMin + newSpanY;
        m_hasCustomView = true;
        emit viewZoomChanged(true);
        update();
        ev->accept();
    }

    void MxScientificPlotCanvas::leaveEvent(QEvent* ev)
    {
        m_hoverInside = false;
        update();
        QWidget::leaveEvent(ev);
    }

    void MxScientificPlotCanvas::paintEvent(QPaintEvent* /*ev*/)
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

        const bool dark = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);
        const QColor bgCol   = dark ? QColor(32, 39, 49)   : QColor(255, 255, 255);
        const QColor plotBg  = dark ? QColor(26, 32, 41)   : QColor(255, 255, 255);
        const QColor gridCol = dark ? QColor(58, 70, 86)   : QColor(220, 226, 233);
        const QColor axisCol = dark ? QColor(186, 198, 214): QColor(42, 50, 60);
        const QColor textCol = dark ? QColor(236, 242, 248): QColor(0, 0, 0);

        p.fillRect(rect(), bgCol);

        const QRect plotRect = computePlotRect();
        p.fillRect(plotRect, plotBg);
        p.setPen(QPen(axisCol, 1.0));
        p.drawRect(plotRect);

        // 1:1 对齐原版 mCurveWindow.cpp:376 QFont(UiMetrics::uiFontFamily(), 10) (~13px 清晰黑字刻度)
        QFont tickFont(MxFunctions::UiMetrics::uiFontFamily());
        tickFont.setPixelSize(13);
        tickFont.setWeight(QFont::Normal);
        tickFont.setStyleStrategy(QFont::PreferAntialias);

        QFont axisTitleFont = tickFont;
        axisTitleFont.setWeight(QFont::DemiBold);

        QFont legendFont(MxFunctions::UiMetrics::uiFontFamily());
        legendFont.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
        legendFont.setWeight(QFont::Normal);
        legendFont.setStyleStrategy(QFont::PreferAntialias);

        p.setFont(tickFont);

        if (m_series.isEmpty() || m_series.front().x.isEmpty())
        {
            p.setPen(dark ? QColor(148, 163, 184) : QColor(112, 126, 144));
            p.setFont(legendFont);
            p.drawText(plotRect, Qt::AlignCenter,
                       QStringLiteral("暂无结果曲线"));
            return;
        }

        double xMin = 0.0, xMax = 1.0, yMin = -1.0, yMax = 1.0;
        activeBounds(xMin, xMax, yMin, yMax);

        const int xTicks = 5;
        const int yTicks = 4;
        for (int i = 0; i <= xTicks; ++i)
        {
            const double fx = static_cast<double>(i) / static_cast<double>(xTicks);
            const int px = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(px, plotRect.top(), px, plotRect.bottom());
            p.setPen(QPen(axisCol, 1.0));
            p.drawLine(px, plotRect.bottom(), px, plotRect.bottom() + 4);

            p.setPen(textCol);
            const double xv = xMin + fx * (xMax - xMin);
            p.drawText(QRect(px - 40, plotRect.bottom() + 5, 80, 18), Qt::AlignCenter, formatAxisNumber(xv));
        }

        for (int j = 0; j <= yTicks; ++j)
        {
            const double fy = static_cast<double>(j) / static_cast<double>(yTicks);
            const int py = plotRect.bottom() - static_cast<int>(std::lround(fy * plotRect.height()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(plotRect.left(), py, plotRect.right(), py);
            p.setPen(QPen(axisCol, 1.0));
            p.drawLine(plotRect.left() - 4, py, plotRect.left(), py);

            p.setPen(textCol);
            const double yv = yMin + fy * (yMax - yMin);
            p.drawText(QRect(18, py - 10, plotRect.left() - 24, 20), Qt::AlignRight | Qt::AlignVCenter, formatAxisNumber(yv));
        }

        if (yMin < 0.0 && yMax > 0.0)
        {
            const double f0 = (0.0 - yMin) / (yMax - yMin);
            const int py0 = plotRect.bottom() - static_cast<int>(std::lround(f0 * plotRect.height()));
            p.setPen(QPen(axisCol, 1.0, Qt::DashLine));
            p.drawLine(plotRect.left(), py0, plotRect.right(), py0);
        }

        // 绘制多条曲线与峰值锚点
        p.save();
        p.setClipRect(plotRect);
        for (const auto& s : m_series)
        {
            const int n = std::min(s.x.size(), s.y.size());
            if (n < 2)
                continue;
            QPainterPath path;
            bool started = false;
            int peakIdx = -1;
            double peakAbs = -1.0;

            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i]))
                {
                    started = false;
                    continue;
                }
                const double fx = (s.x[i] - xMin) / (xMax - xMin);
                const double fy = (s.y[i] - yMin) / (yMax - yMin);
                const QPointF pt(plotRect.left() + fx * plotRect.width(),
                                 plotRect.bottom() - fy * plotRect.height());
                if (!started) { path.moveTo(pt); started = true; }
                else          { path.lineTo(pt); }

                if (std::abs(s.y[i]) > peakAbs)
                {
                    peakAbs = std::abs(s.y[i]);
                    peakIdx = i;
                }
            }
            QPen curvePen(s.color, s.dashed ? 1.75 : 1.95, s.dashed ? Qt::DashLine : Qt::SolidLine);
            p.setPen(curvePen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);

            if ((m_showPeakPins || s.showPeakPin) && peakIdx >= 0 && m_series.size() <= 4)
            {
                const double fx = (s.x[peakIdx] - xMin) / (xMax - xMin);
                const double fy = (s.y[peakIdx] - yMin) / (yMax - yMin);
                const QPointF pkPt(plotRect.left() + fx * plotRect.width(),
                                   plotRect.bottom() - fy * plotRect.height());
                p.setBrush(s.color);
                p.setPen(QPen(Qt::white, 1.2));
                p.drawEllipse(pkPt, 3.6, 3.6);
            }
        }

        // 同步三维动画回放红线游标
        if (m_showCursor && m_cursorX >= xMin && m_cursorX <= xMax)
        {
            const double fx = (m_cursorX - xMin) / (xMax - xMin);
            const int cx = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(QColor(232, 54, 68), 1.6));
            p.drawLine(cx, plotRect.top(), cx, plotRect.bottom());

            for (const auto& s : m_series)
            {
                const int n0 = std::min(s.x.size(), s.y.size());
                if (n0 >= 2 && s.x.front() <= s.x.back())
                {
                    const double yVal = interpLinearSorted(s.x, s.y, m_cursorX);
                    const double fy = (yVal - yMin) / (yMax - yMin);
                    const QPointF dot(cx, plotRect.bottom() - fy * plotRect.height());
                    p.setBrush(s.color);
                    p.setPen(QPen(Qt::white, 1.2));
                    p.drawEllipse(dot, 3.6, 3.6);
                }
            }
        }

        // 框选放大虚线橡皮筋
        if (m_boxZoomDragging)
        {
            const QRect sel = QRect(m_boxZoomStart, m_boxZoomCurrent).normalized();
            p.setPen(QPen(QColor(24, 132, 242), 1.2, Qt::DashLine));
            p.setBrush(QColor(24, 132, 242, 34));
            p.drawRect(sel);
        }

        // 鼠标悬停十字准星与最近采样点悬浮读数卡片
        if (m_hoverInside && !m_boxZoomDragging && !m_panDragging)
        {
            p.setPen(QPen(axisCol, 1.0, Qt::DotLine));
            p.drawLine(m_hoverPos.x(), plotRect.top(), m_hoverPos.x(), plotRect.bottom());
            p.drawLine(plotRect.left(), m_hoverPos.y(), plotRect.right(), m_hoverPos.y());

            const double hoverX = xMin + (static_cast<double>(m_hoverPos.x() - plotRect.left()) / plotRect.width()) * (xMax - xMin);
            QStringList tipLines;
            tipLines << QStringLiteral("X = %1").arg(hoverX, 0, 'g', 5);
            const int maxReadouts = std::min<int>(m_series.size(), 5);
            for (int si = 0; si < maxReadouts; ++si)
            {
                const auto& s = m_series[si];
                const int ns = std::min(s.x.size(), s.y.size());
                if (ns < 1) continue;
                int bestIdx = 0;
                double bestDx = std::numeric_limits<double>::max();
                for (int k = 0; k < ns; ++k)
                {
                    const double dx = std::abs(s.x[k] - hoverX);
                    if (dx < bestDx) { bestDx = dx; bestIdx = k; }
                }
                const double fx = (s.x[bestIdx] - xMin) / (xMax - xMin);
                const double fy = (s.y[bestIdx] - yMin) / (yMax - yMin);
                const QPointF pt(plotRect.left() + fx * plotRect.width(),
                                 plotRect.bottom() - fy * plotRect.height());
                p.setBrush(s.color);
                p.setPen(QPen(Qt::white, 1.0));
                p.drawEllipse(pt, 3.2, 3.2);

                const QString shortName = p.fontMetrics().elidedText(s.title, Qt::ElideRight, 155);
                tipLines << QStringLiteral("%1: %2").arg(shortName).arg(s.y[bestIdx], 0, 'g', 5);
            }

            int maxW = 0;
            for (const QString& ln : tipLines)
                maxW = std::max(maxW, p.fontMetrics().horizontalAdvance(ln));
            const int boxW = maxW + 16;
            const int lineH = p.fontMetrics().height() + 2;
            const int boxH = tipLines.size() * lineH + 8;
            int bx = m_hoverPos.x() + 12;
            int by = m_hoverPos.y() + 12;
            if (bx + boxW > plotRect.right() - 4) bx = m_hoverPos.x() - boxW - 12;
            if (by + boxH > plotRect.bottom() - 4) by = m_hoverPos.y() - boxH - 12;

            const QRect card(bx, by, boxW, boxH);
            p.setPen(QPen(gridCol, 1.0));
            p.setBrush(dark ? QColor(20, 26, 36, 228) : QColor(255, 255, 255, 236));
            p.drawRoundedRect(card, 4, 4);
            p.setPen(textCol);
            for (int i = 0; i < tipLines.size(); ++i)
                p.drawText(QRect(card.left() + 8, card.top() + 4 + i * lineH, boxW - 16, lineH),
                           Qt::AlignLeft | Qt::AlignVCenter, tipLines[i]);
        }
        p.restore();

        // 右上角多曲线图例条（12px 规范 UI 字体）
        p.setFont(legendFont);
        int lx = plotRect.right() - 10;
        for (int si = m_series.size() - 1; si >= 0; --si)
        {
            const QString t = p.fontMetrics().elidedText(m_series[si].title, Qt::ElideRight, 180);
            const int tw = p.fontMetrics().horizontalAdvance(t);
            lx -= (tw + 22);
            if (lx < plotRect.left() + 8)
                break;
            p.setPen(QPen(m_series[si].color, 2.3, m_series[si].dashed ? Qt::DashLine : Qt::SolidLine));
            p.drawLine(lx, plotRect.top() + 12, lx + 14, plotRect.top() + 12);
            p.setPen(textCol);
            p.drawText(lx + 18, plotRect.top() + 16, t);
            lx -= 12;
        }

        // X 轴标题与左侧竖排旋转 Y 轴标题（13px DemiBold 黑字，对齐原版 QwtPlot 坐标轴标题）
        p.setFont(axisTitleFont);
        p.setPen(textCol);
        p.drawText(QRect(plotRect.left(), plotRect.bottom() + 23, plotRect.width(), 18),
                   Qt::AlignCenter, m_xTitle);

        if (!m_yTitle.trimmed().isEmpty())
        {
            p.save();
            p.translate(13, plotRect.center().y());
            p.rotate(-90.0);
            p.drawText(QRect(-plotRect.height() / 2, -9, plotRect.height(), 18),
                       Qt::AlignCenter, m_yTitle);
            p.restore();
        }
    }

    // =========================================================================
    // MxMotionPlotDockWidget
    // =========================================================================
    MxMotionPlotDockWidget::MxMotionPlotDockWidget(QWidget* parent)
        : QWidget(parent)
    {
        setProperty("mxSurface", true);
        auto* rootLay = new QVBoxLayout(this);
        rootLay->setContentsMargins(8, 4, 8, 4);
        rootLay->setSpacing(4);

        auto* topBar = new QHBoxLayout();
        topBar->setSpacing(5);

        auto* chLbl = new QLabel(QStringLiteral("通道:"), this);
        m_channelCombo = new QComboBox(this);
        m_channelCombo->setMinimumWidth(180);
        m_channelCombo->setMaximumWidth(310);
        m_channelCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

        const QString compactBtnCss = QStringLiteral("QPushButton { min-width: 0px; padding: 0 8px; }");

        m_btnAddOverlay = new QPushButton(QStringLiteral("+ 叠加"), this);
        m_btnAddOverlay->setToolTip(QStringLiteral("将当前下拉框选中的响应通道叠加至同屏对比"));
        m_btnAddOverlay->setFixedHeight(23);
        m_btnAddOverlay->setStyleSheet(compactBtnCss);

        m_modeCombo = new QComboBox(this);
        m_modeCombo->setFixedHeight(23);
        m_modeCombo->addItem(QStringLiteral("时程响应"),           static_cast<int>(SignalProcessMode::TimeDomain));
        m_modeCombo->addItem(QStringLiteral("FFT 幅值谱"),         static_cast<int>(SignalProcessMode::FftAmplitude));
        m_modeCombo->addItem(QStringLiteral("FFT 分贝谱 dB"),     static_cast<int>(SignalProcessMode::FftDb));
        m_modeCombo->addItem(QStringLiteral("功率谱密度 PSD"),     static_cast<int>(SignalProcessMode::Psd));
        m_modeCombo->addItem(QStringLiteral("一阶导数 dy/dt"),     static_cast<int>(SignalProcessMode::FirstDerivative));
        m_modeCombo->addItem(QStringLiteral("二阶导数 d²y/dt²"),   static_cast<int>(SignalProcessMode::SecondDerivative));
        m_modeCombo->addItem(QStringLiteral("累积积分 ∫y dt"),     static_cast<int>(SignalProcessMode::CumulativeIntegral));
        m_modeCombo->addItem(QStringLiteral("巴特沃斯低通滤波"),   static_cast<int>(SignalProcessMode::LowPassButterworth));
        m_modeCombo->addItem(QStringLiteral("滑动平均平滑"),       static_cast<int>(SignalProcessMode::MovingAverage));

        m_btnResetZoom = new QPushButton(QStringLiteral("重置视图"), this);
        m_btnResetZoom->setToolTip(QStringLiteral("恢复曲线自动全幅缩放，支持滚轮缩放、Shift+左键框选放大、右键拖拽平移与双击复位"));
        m_btnResetZoom->setFixedHeight(23);
        m_btnResetZoom->setStyleSheet(compactBtnCss);
        m_btnResetZoom->setEnabled(false);

        m_btnConfigPanel = new QPushButton(QStringLiteral("曲线配置…"), this);
        m_btnConfigPanel->setToolTip(QStringLiteral("打开结果响应曲线、信号处理、滤波与试验数据对比配置面板"));
        m_btnConfigPanel->setFixedHeight(23);
        m_btnConfigPanel->setStyleSheet(compactBtnCss);

        m_btnExportCsv = new QPushButton(QStringLiteral("导出 CSV"), this);
        m_btnExportCsv->setToolTip(QStringLiteral("将当前绘图窗中的全部可见曲线数据导出为 UTF-8 BOM CSV 文件"));
        m_btnExportCsv->setFixedHeight(23);
        m_btnExportCsv->setStyleSheet(compactBtnCss);

        m_btnExportImg = new QPushButton(QStringLiteral("导出图表"), this);
        m_btnExportImg->setToolTip(QStringLiteral("导出出版级 PNG / SVG 矢量图 / PDF 曲线图表"));
        m_btnExportImg->setFixedHeight(23);
        m_btnExportImg->setStyleSheet(compactBtnCss);

        m_statsLabel = new QLabel(QStringLiteral("就绪"), this);

        topBar->addWidget(chLbl);
        topBar->addWidget(m_channelCombo, 1);
        topBar->addWidget(m_btnAddOverlay);
        topBar->addWidget(m_modeCombo);
        topBar->addWidget(m_btnResetZoom);
        topBar->addWidget(m_btnConfigPanel);
        topBar->addWidget(m_btnExportCsv);
        topBar->addWidget(m_btnExportImg);
        topBar->addSpacing(6);
        topBar->addWidget(m_statsLabel, 1);

        m_canvas = new MxScientificPlotCanvas(this);
        rootLay->addLayout(topBar);
        rootLay->addWidget(m_canvas, 1);

        connect(m_channelCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (idx < 0 || idx >= m_channels.size())
                return;
            if (m_overlays.isEmpty())
            {
                addOverlayChannel(idx);
            }
            else if (m_overlays.front().channelIndex >= 0)
            {
                m_overlays[0].channelIndex = idx;
                m_overlays[0].title = m_channels[idx].label;
                m_overlays[0].unit  = m_channels[idx].unit;
                rebuildActivePlot();
            }
        });

        connect(m_btnAddOverlay, &QPushButton::clicked, this, [this] {
            const int idx = m_channelCombo->currentIndex();
            if (idx >= 0 && idx < m_channels.size())
                addOverlayChannel(idx);
        });

        connect(m_modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
            m_processMode = static_cast<SignalProcessMode>(m_modeCombo->currentData().toInt());
            m_canvas->resetZoomView();
            rebuildActivePlot();
        });

        connect(m_btnResetZoom, &QPushButton::clicked, m_canvas, &MxScientificPlotCanvas::resetZoomView);
        connect(m_canvas, &MxScientificPlotCanvas::viewZoomChanged, m_btnResetZoom, &QWidget::setEnabled);
        connect(m_btnConfigPanel, &QPushButton::clicked, this, [this] { emit openConfigPanelRequested(); });

        connect(m_btnExportCsv, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出结果曲线 CSV · UTF-8 BOM"), QStringLiteral("motion_curves.csv"),
                QStringLiteral("CSV 数据 (*.csv)"));
            if (!path.isEmpty())
                exportCurrentCsv(path);
        });

        connect(m_btnExportImg, &QPushButton::clicked, this, [this] {
            MxMotionExt::MotionMediaExporter::exportPublicationSeriesInteractive(
                const_cast<MxMotionPlotDockWidget*>(this),
                buildPublicationSeries(),
                QStringLiteral("motion_curve"));
        });

        connect(m_canvas, &MxScientificPlotCanvas::cursorScrubRequested, this, [this](double xVal) {
            if (m_processMode == SignalProcessMode::TimeDomain && m_xAxisChannelIdx < 0)
                emit timeScrubRequested(xVal);
        });
    }

    void MxMotionPlotDockWidget::clearPlot()
    {
        m_channels.clear();
        m_overlays.clear();
        m_renderedSeries.clear();
        m_allStats.clear();
        m_lastTestComp = {};
        m_channelCombo->clear();
        m_canvas->resetZoomView();
        m_canvas->setSeries({}, QStringLiteral("时间 / s"), QStringLiteral("幅值"));
        m_statsLabel->setText(QStringLiteral("暂无曲线数据"));
        emit curvesUpdated();
    }

    void MxMotionPlotDockWidget::setResultData(
        const MotionOcc::RigidResult& result,
        const QString& hotspotTitle,
        const QString& hotspotUnit,
        const QVector<double>& hotspotTimes,
        const QVector<double>& hotspotValues)
    {
        m_channels.clear();
        m_overlays.clear();
        m_xAxisChannelIdx = -1;
        m_lastTestComp = {};
        QSignalBlocker blk(m_channelCombo);
        m_channelCombo->clear();

        int colorIdx = 0;
        auto nextColor = [&]() -> QColor { return kCurvePalette[(colorIdx++) % 8]; };

        auto lookupEntityName = [this](const QString& col, int id, const QString& fallbackPrefix) -> QString {
            if (m_namedDoc)
            {
                const QJsonObject o = m_namedDoc->entity(col, id);
                const QString n = o.value(QStringLiteral("name")).toString().trimmed();
                if (!n.isEmpty())
                    return n;
            }
            return QStringLiteral("%1 #%2").arg(fallbackPrefix).arg(id + 1);
        };

        auto pushChannel = [&](const QString& domKey,
                               const QString& domLbl,
                               int entId,
                               const QString& entLbl,
                               const QString& varKey,
                               const QString& varLbl,
                               const QString& unit,
                               const QVector<double>& tVec,
                               const QVector<double>& yVec,
                               const QColor& col = QColor()) {
            if (tVec.size() < 2 || tVec.size() != yVec.size())
                return;
            DiscoveredChannelInfo info;
            info.flatIndex     = m_channels.size();
            info.domainKey     = domKey;
            info.domainLabel   = domLbl;
            info.entityId      = entId;
            info.entityLabel   = entLbl;
            info.variableKey   = varKey;
            info.variableLabel = varLbl;
            info.unit          = unit;
            info.defaultColor  = col.isValid() ? col : nextColor();
            const QString unitPart = unit.isEmpty() ? QString() : QStringLiteral(" · %1").arg(unit);
            info.label = QStringLiteral("%1 · %2%3").arg(entLbl, varLbl, unitPart);
            info.t = tVec;
            info.y = yVec;
            m_channels.push_back(std::move(info));
            m_channelCombo->addItem(m_channels.back().label);
        };

        // 0. 柔性体危险热点置顶曲线
        if (!hotspotTitle.isEmpty() && hotspotTimes.size() >= 2 && hotspotTimes.size() == hotspotValues.size())
        {
            pushChannel(QStringLiteral("flex"), QStringLiteral("柔性体应变片"), 0,
                        QStringLiteral("柔性体热点"), QStringLiteral("Hotspot"),
                        hotspotTitle, hotspotUnit, hotspotTimes, hotspotValues, QColor(220, 42, 62));
        }

        QVector<double> frameTimes;
        frameTimes.reserve(static_cast<int>(result.frames.size()));
        for (const auto& f : result.frames)
            frameTimes.push_back(f.seconds);

        if (!frameTimes.isEmpty())
        {
            m_timeWinStart = frameTimes.front();
            m_timeWinEnd   = frameTimes.back();
        }

        // 1. 提取底层原生结果通道（运动副 I/J 端约束反力/反力矩、驱动力、弹簧力、接触力、传感器、PID 控制器、机电液压力流量电流等）
        static const QMap<QString, QPair<QString, QString>> kDomainMap{
            {QStringLiteral("bodies"),              {QStringLiteral("bodies"),       QStringLiteral("运动体")}},
            {QStringLiteral("joints"),              {QStringLiteral("joints"),       QStringLiteral("运动副")}},
            {QStringLiteral("couplings"),           {QStringLiteral("joints"),       QStringLiteral("耦合副")}},
            {QStringLiteral("drives"),              {QStringLiteral("drives"),       QStringLiteral("驱动")}},
            {QStringLiteral("bodyDrives"),          {QStringLiteral("drives"),       QStringLiteral("运动体驱动")}},
            {QStringLiteral("springs"),             {QStringLiteral("springs"),      QStringLiteral("弹簧")}},
            {QStringLiteral("tensionCables"),       {QStringLiteral("springs"),      QStringLiteral("绳索滑轮")}},
            {QStringLiteral("softStops"),           {QStringLiteral("springs"),      QStringLiteral("单向软限位")}},
            {QStringLiteral("vectorForces"),        {QStringLiteral("forces"),       QStringLiteral("力元")}},
            {QStringLiteral("scalarForces"),        {QStringLiteral("forces"),       QStringLiteral("单向力")}},
            {QStringLiteral("scalarTorques"),       {QStringLiteral("forces"),       QStringLiteral("单向力矩")}},
            {QStringLiteral("threePointForces"),    {QStringLiteral("forces"),       QStringLiteral("三点力")}},
            {QStringLiteral("threePointTorques"),   {QStringLiteral("forces"),       QStringLiteral("三点力矩")}},
            {QStringLiteral("contacts"),            {QStringLiteral("contacts"),     QStringLiteral("接触对")}},
            {QStringLiteral("autoFlexBodies"),      {QStringLiteral("flex"),         QStringLiteral("自动柔性体")}},
            {QStringLiteral("importedMnfBodies"),   {QStringLiteral("flex"),         QStringLiteral("模态柔性体")}},
            {QStringLiteral("markers"),             {QStringLiteral("markers"),      QStringLiteral("标记点")}},
            {QStringLiteral("sensors"),             {QStringLiteral("control"),      QStringLiteral("传感器")}},
            {QStringLiteral("controllers"),         {QStringLiteral("control"),      QStringLiteral("PID控制器")}},
            {QStringLiteral("controlInputs"),       {QStringLiteral("control"),      QStringLiteral("控制输入")}},
            {QStringLiteral("hydraulicCylinders"),  {QStringLiteral("multiphysics"), QStringLiteral("液压缸")}},
            {QStringLiteral("hydraulicMotors"),     {QStringLiteral("multiphysics"), QStringLiteral("液压马达")}},
            {QStringLiteral("hydraulicNodes"),      {QStringLiteral("multiphysics"), QStringLiteral("液压节点")}},
            {QStringLiteral("hydraulicComponents"), {QStringLiteral("multiphysics"), QStringLiteral("液压元件")}},
            {QStringLiteral("electricMotors"),      {QStringLiteral("multiphysics"), QStringLiteral("伺服电机")}},
            {QStringLiteral("inverters"),           {QStringLiteral("multiphysics"), QStringLiteral("伺服逆变器")}},
            {QStringLiteral("powerSupplies"),       {QStringLiteral("multiphysics"), QStringLiteral("直流电源")}},
            {QStringLiteral("ehaActuators"),        {QStringLiteral("multiphysics"), QStringLiteral("电液EHA")}},
            {QStringLiteral("emaActuators"),        {QStringLiteral("multiphysics"), QStringLiteral("机电EMA")}}
        };
        static const QMap<QString, QString> kVarNames{
            {QStringLiteral("Position"),            QStringLiteral("质心位置")},
            {QStringLiteral("Displacement"),        QStringLiteral("质心位移")},
            {QStringLiteral("Rotation"),            QStringLiteral("姿态欧拉角")},
            {QStringLiteral("Velocity"),            QStringLiteral("线速度")},
            {QStringLiteral("Acceleration"),        QStringLiteral("线加速度")},
            {QStringLiteral("AngularVelocity"),     QStringLiteral("角速度")},
            {QStringLiteral("AngularAcceleration"), QStringLiteral("角加速度")},
            {QStringLiteral("Coordinate"),          QStringLiteral("广义位移/转角")},
            {QStringLiteral("Speed"),               QStringLiteral("广义速度")},
            {QStringLiteral("ReactionForce"),       QStringLiteral("全局系基本体反力")},
            {QStringLiteral("ReactionTorque"),      QStringLiteral("全局系基本体反力矩")},
            {QStringLiteral("JointReactionForce"),  QStringLiteral("副参考系动作体反力")},
            {QStringLiteral("JointReactionTorque"), QStringLiteral("副参考系动作体反力矩")},
            {QStringLiteral("ActuationForce"),      QStringLiteral("驱动力")},
            {QStringLiteral("ActuationTorque"),     QStringLiteral("驱动力矩")},
            {QStringLiteral("ImposedValue"),        QStringLiteral("给定驱动量")},
            {QStringLiteral("SpringForce"),         QStringLiteral("弹簧恢复力")},
            {QStringLiteral("Deformation"),         QStringLiteral("变形量")},
            {QStringLiteral("Magnitude"),           QStringLiteral("力元幅值")},
            {QStringLiteral("Engaged"),             QStringLiteral("限位接触标志")},
            {QStringLiteral("NormalForce"),         QStringLiteral("接触法向力")},
            {QStringLiteral("FrictionForce"),       QStringLiteral("接触切向摩擦力")},
            {QStringLiteral("Pressure"),            QStringLiteral("腔室压力")},
            {QStringLiteral("FlowRate"),            QStringLiteral("体积流量")},
            {QStringLiteral("CylinderForce"),       QStringLiteral("液压缸推力")},
            {QStringLiteral("Target"),              QStringLiteral("设定目标")},
            {QStringLiteral("Feedback"),            QStringLiteral("测量反馈")},
            {QStringLiteral("Error"),               QStringLiteral("控制跟踪误差")},
            {QStringLiteral("Output"),              QStringLiteral("控制输出")},
            {QStringLiteral("KineticEnergy"),       QStringLiteral("总动能")},
            {QStringLiteral("PotentialEnergy"),     QStringLiteral("重力势能变化")}
        };

        for (const auto& ch : result.channels)
        {
            const int comps = std::max(1, ch.components);
            const int nFrames = static_cast<int>(ch.values.size()) / comps;
            if (nFrames < 2 || nFrames > frameTimes.size())
                continue;

            QVector<double> tSub(nFrames);
            for (int f = 0; f < nFrames; ++f)
                tSub[f] = frameTimes[f];

            const auto domPair = kDomainMap.value(ch.sourceType, {ch.sourceType, ch.sourceType});
            const QString entName = lookupEntityName(ch.sourceType, ch.sourceId, domPair.second);
            const QString baseVar = kVarNames.value(ch.variable, ch.variable);

            for (int c = 0; c < comps; ++c)
            {
                QString compSuffix;
                if (comps == 3)
                {
                    const char* axes[3] = {".X", ".Y", ".Z"};
                    compSuffix = QString::fromLatin1(axes[c]);
                }
                else if (comps > 1)
                {
                    compSuffix = QStringLiteral("[%1]").arg(c + 1);
                }
                QVector<double> yVec(nFrames);
                for (int f = 0; f < nFrames; ++f)
                    yVec[f] = ch.values[static_cast<std::size_t>(f * comps + c)];
                pushChannel(domPair.first, domPair.second, ch.sourceId, entName,
                            ch.variable + compSuffix, baseVar + compSuffix, ch.unit, tSub, yVec);
            }

            // 对三维矢量反力/反力矩自动补齐合成幅值与 J 端反作用力幅值
            if (comps == 3)
            {
                QVector<double> magVec(nFrames);
                for (int f = 0; f < nFrames; ++f)
                {
                    const double vx = ch.values[static_cast<std::size_t>(f * 3 + 0)];
                    const double vy = ch.values[static_cast<std::size_t>(f * 3 + 1)];
                    const double vz = ch.values[static_cast<std::size_t>(f * 3 + 2)];
                    magVec[f] = std::sqrt(vx * vx + vy * vy + vz * vz);
                }
                pushChannel(domPair.first, domPair.second, ch.sourceId, entName,
                            ch.variable + QStringLiteral(".Mag"), baseVar + QStringLiteral("幅值"), ch.unit, tSub, magVec);

                if (ch.sourceType == QLatin1String("joints") &&
                    (ch.variable == QLatin1String("ReactionForce") || ch.variable == QLatin1String("ReactionTorque")))
                {
                    const QString jVarName = (ch.variable == QLatin1String("ReactionForce"))
                        ? QStringLiteral("全局系动作体反力")
                        : QStringLiteral("全局系动作体反力矩");
                    for (int c = 0; c < 3; ++c)
                    {
                        const char* axes[3] = {".X", ".Y", ".Z"};
                        QVector<double> jComp(nFrames);
                        for (int f = 0; f < nFrames; ++f)
                            jComp[f] = -ch.values[static_cast<std::size_t>(f * 3 + c)];
                        pushChannel(domPair.first, domPair.second, ch.sourceId, entName,
                                    ch.variable + QStringLiteral("_J") + QString::fromLatin1(axes[c]),
                                    jVarName + QString::fromLatin1(axes[c]), ch.unit, tSub, jComp);
                    }
                }
            }

            // 对关节驱动自动计算瞬时输出机械功率 P = T·ω 或 P = F·v (W)，支持三维驱动力矩/驱动力矢量沿运动副轴向投影
            if (ch.sourceType == QLatin1String("drives") && m_namedDoc && !result.frames.empty() &&
                (comps == 1 || comps == 3))
            {
                const QJsonObject drvObj = m_namedDoc->entity(QStringLiteral("drives"), ch.sourceId);
                const int targetJid = drvObj.value(QStringLiteral("targetJointId")).toInt(-1);
                const QString mType = drvObj.value(QStringLiteral("motionType")).toString(QStringLiteral("Rotation"));
                const bool isMatchingEffortChan =
                    (mType == QLatin1String("Rotation") && ch.variable == QLatin1String("ActuationTorque")) ||
                    (mType != QLatin1String("Rotation") && ch.variable == QLatin1String("ActuationForce"));
                if (targetJid >= 0 && isMatchingEffortChan)
                {
                    const QJsonObject jObj = m_namedDoc->entity(QStringLiteral("joints"), targetJid);
                    const QJsonObject axObj = jObj.value(QStringLiteral("axis")).toObject();
                    QVector3D axis0(float(axObj.value(QStringLiteral("x")).toDouble(0.0)),
                                    float(axObj.value(QStringLiteral("y")).toDouble(0.0)),
                                    float(axObj.value(QStringLiteral("z")).toDouble(1.0)));
                    if (axis0.lengthSquared() < 1.0e-8f) axis0 = QVector3D(0, 0, 1);
                    axis0.normalize();
                    const int baseBid = jObj.value(QStringLiteral("baseBodyId")).toInt(-1);

                    QVector<double> pwrW(nFrames, 0.0);
                    bool foundJ = false;
                    for (int f = 0; f < nFrames && f < static_cast<int>(result.frames.size()); ++f)
                    {
                        const auto& fr = result.frames[static_cast<std::size_t>(f)];
                        QVector3D axisW = axis0;
                        if (baseBid >= 0)
                        {
                            for (const auto& bs : fr.bodies)
                            {
                                if (bs.bodyId == baseBid)
                                {
                                    QQuaternion qb(float(bs.rotation[0]), float(bs.rotation[1]),
                                                   float(bs.rotation[2]), float(bs.rotation[3]));
                                    if (qb.lengthSquared() > 1.0e-6f)
                                        axisW = qb.normalized().rotatedVector(axis0).normalized();
                                    break;
                                }
                            }
                        }

                        double axialEffort = 0.0;
                        if (comps == 1)
                        {
                            axialEffort = ch.values[static_cast<std::size_t>(f)];
                        }
                        else
                        {
                            const QVector3D effVec(float(ch.values[static_cast<std::size_t>(f * 3 + 0)]),
                                                   float(ch.values[static_cast<std::size_t>(f * 3 + 1)]),
                                                   float(ch.values[static_cast<std::size_t>(f * 3 + 2)]));
                            axialEffort = static_cast<double>(QVector3D::dotProduct(effVec, axisW));
                        }

                        for (const auto& js : fr.joints)
                        {
                            if (js.jointId == targetJid)
                            {
                                foundJ = true;
                                // 旋转驱动: T [N·mm] * omega [deg/s * pi/180] * 1e-3 = W；平移驱动: F [N] * v [mm/s] * 1e-3 = W
                                const double rateSi = (mType == QLatin1String("Rotation"))
                                    ? (js.speed * kPi / 180.0)
                                    : js.speed;
                                pwrW[f] = axialEffort * rateSi * 1.0e-3;
                                break;
                            }
                        }
                    }
                    if (foundJ)
                    {
                        pushChannel(QStringLiteral("drives"), QStringLiteral("驱动"), ch.sourceId, entName,
                                    QStringLiteral("MechanicalPower"), QStringLiteral("驱动瞬时功率"),
                                    QStringLiteral("W"), tSub, pwrW);
                    }
                }
            }
        }

        // 2. 提取运动副广义位移与速度时程
        if (result.frames.size() >= 2)
        {
            for (std::size_t j = 0; j < result.frames.front().joints.size(); ++j)
            {
                const int jid = result.frames.front().joints[j].jointId;
                const QString jName = lookupEntityName(QStringLiteral("joints"), jid, QStringLiteral("运动副"));
                QVector<double> posY, spdY;
                posY.reserve(frameTimes.size());
                spdY.reserve(frameTimes.size());
                for (const auto& f : result.frames)
                {
                    if (j < f.joints.size())
                    {
                        posY.push_back(f.joints[j].position);
                        spdY.push_back(f.joints[j].speed);
                    }
                }
                pushChannel(QStringLiteral("joints"), QStringLiteral("运动副"), jid, jName,
                            QStringLiteral("JointCoord"), QStringLiteral("广义位移/转角"), QStringLiteral("deg/mm"), frameTimes, posY);
                pushChannel(QStringLiteral("joints"), QStringLiteral("运动副"), jid, jName,
                            QStringLiteral("JointSpeed"), QStringLiteral("广义速度"), QStringLiteral("deg/s"), frameTimes, spdY);
            }

            // 3. 提取活动运动体完整 X/Y/Z/幅值 位移、速度、加速度、角速度及平动+转动动能与重力势能时程
            QVector3D gravityMmS2(0.0f, 0.0f, -9806.65f);
            if (m_namedDoc)
            {
                const QJsonArray scArr = m_namedDoc->collection(QStringLiteral("scenarios"));
                for (const auto& sv : scArr)
                {
                    const QJsonObject so = sv.toObject();
                    if (so.value(QStringLiteral("id")).toInt(-1) == result.scenarioId)
                    {
                        const QJsonObject go = so.value(QStringLiteral("gravity")).toObject();
                        if (!go.isEmpty())
                        {
                            gravityMmS2 = QVector3D(static_cast<float>(go.value(QStringLiteral("x")).toDouble(0.0)),
                                                    static_cast<float>(go.value(QStringLiteral("y")).toDouble(0.0)),
                                                    static_cast<float>(go.value(QStringLiteral("z")).toDouble(-9806.65)));
                        }
                        break;
                    }
                }
            }

            const int nF = frameTimes.size();
            for (std::size_t b = 0; b < result.frames.front().bodies.size(); ++b)
            {
                const int bid = result.frames.front().bodies[b].bodyId;
                const auto p0 = result.frames.front().bodies[b].positionMm;
                const QString bName = lookupEntityName(QStringLiteral("bodies"), bid, QStringLiteral("运动体"));

                QVector<double> px(nF), py(nF), pz(nF), dx(nF), dy(nF), dz(nF), dMag(nF);
                QVector<double> vx(nF), vy(nF), vz(nF), vMag(nF);
                QVector<double> wx(nF), wy(nF), wz(nF), wMag(nF);
                double maxMove = 0.0;
                double maxAngVel = 0.0;
                bool isFixedBody = false;
                if (m_namedDoc)
                    isFixedBody = m_namedDoc->entity(QStringLiteral("bodies"), bid).value(QStringLiteral("isFixed")).toBool(false);

                for (int f = 0; f < nF; ++f)
                {
                    const auto& bs = result.frames[static_cast<std::size_t>(f)].bodies[b];
                    px[f] = bs.positionMm[0]; py[f] = bs.positionMm[1]; pz[f] = bs.positionMm[2];
                    dx[f] = px[f] - p0[0];    dy[f] = py[f] - p0[1];    dz[f] = pz[f] - p0[2];
                    dMag[f] = std::sqrt(dx[f] * dx[f] + dy[f] * dy[f] + dz[f] * dz[f]);
                    maxMove = std::max(maxMove, dMag[f]);

                    vx[f] = bs.velocityMmS[0]; vy[f] = bs.velocityMmS[1]; vz[f] = bs.velocityMmS[2];
                    vMag[f] = std::sqrt(vx[f] * vx[f] + vy[f] * vy[f] + vz[f] * vz[f]);

                    wx[f] = bs.angularVelocityDegS[0]; wy[f] = bs.angularVelocityDegS[1]; wz[f] = bs.angularVelocityDegS[2];
                    wMag[f] = std::sqrt(wx[f] * wx[f] + wy[f] * wy[f] + wz[f] * wz[f]);
                    maxAngVel = std::max(maxAngVel, wMag[f]);
                }
                if (isFixedBody && maxMove <= 1.0e-6 && maxAngVel <= 1.0e-6)
                    continue;

                // 二阶中心差分求质心线加速度
                QVector<double> ax(nF, 0.0), ay(nF, 0.0), az(nF, 0.0), aMag(nF, 0.0);
                for (int f = 0; f < nF; ++f)
                {
                    const int i0 = std::max(0, f - 1);
                    const int i1 = std::min(nF - 1, f + 1);
                    const double dt = std::max(1.0e-9, frameTimes[i1] - frameTimes[i0]);
                    ax[f] = (vx[i1] - vx[i0]) / dt;
                    ay[f] = (vy[i1] - vy[i0]) / dt;
                    az[f] = (vz[i1] - vz[i0]) / dt;
                    aMag[f] = std::sqrt(ax[f] * ax[f] + ay[f] * ay[f] + az[f] * az[f]);
                }

                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Disp.Mag"), QStringLiteral("质心位移幅值"), QStringLiteral("mm"), frameTimes, dMag);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Disp.X"),   QStringLiteral("质心位移.X"),   QStringLiteral("mm"), frameTimes, dx);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Disp.Y"),   QStringLiteral("质心位移.Y"),   QStringLiteral("mm"), frameTimes, dy);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Disp.Z"),   QStringLiteral("质心位移.Z"),   QStringLiteral("mm"), frameTimes, dz);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Pos.X"),    QStringLiteral("质心坐标.X"),   QStringLiteral("mm"), frameTimes, px);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Pos.Y"),    QStringLiteral("质心坐标.Y"),   QStringLiteral("mm"), frameTimes, py);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Pos.Z"),    QStringLiteral("质心坐标.Z"),   QStringLiteral("mm"), frameTimes, pz);

                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Vel.Mag"),  QStringLiteral("线速度幅值"),   QStringLiteral("mm/s"), frameTimes, vMag);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Vel.X"),    QStringLiteral("线速度.X"),     QStringLiteral("mm/s"), frameTimes, vx);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Vel.Y"),    QStringLiteral("线速度.Y"),     QStringLiteral("mm/s"), frameTimes, vy);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Vel.Z"),    QStringLiteral("线速度.Z"),     QStringLiteral("mm/s"), frameTimes, vz);

                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Acc.Mag"),  QStringLiteral("线加速度幅值"), QStringLiteral("mm/s²"), frameTimes, aMag);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Acc.X"),    QStringLiteral("线加速度.X"),   QStringLiteral("mm/s²"), frameTimes, ax);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Acc.Y"),    QStringLiteral("线加速度.Y"),   QStringLiteral("mm/s²"), frameTimes, ay);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("Acc.Z"),    QStringLiteral("线加速度.Z"),   QStringLiteral("mm/s²"), frameTimes, az);

                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("AngVel.Mag"), QStringLiteral("角速度幅值"), QStringLiteral("deg/s"), frameTimes, wMag);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("AngVel.X"),   QStringLiteral("角速度.X"),   QStringLiteral("deg/s"), frameTimes, wx);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("AngVel.Y"),   QStringLiteral("角速度.Y"),   QStringLiteral("deg/s"), frameTimes, wy);
                pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName, QStringLiteral("AngVel.Z"),   QStringLiteral("角速度.Z"),   QStringLiteral("deg/s"), frameTimes, wz);

                // 动能与重力势能变化 (mJ)
                if (m_namedDoc)
                {
                    const QJsonObject bo = m_namedDoc->entity(QStringLiteral("bodies"), bid);
                    const double massKg = std::max(0.0, bo.value(QStringLiteral("mass")).toDouble(1.0));
                    const QJsonArray ia = bo.value(QStringLiteral("inertia")).toArray();
                    const double ixx = (ia.size() >= 3) ? ia[0].toDouble(0.0) : 0.0; // kg·mm²
                    const double iyy = (ia.size() >= 3) ? ia[1].toDouble(0.0) : 0.0;
                    const double izz = (ia.size() >= 3) ? ia[2].toDouble(0.0) : 0.0;
                    if (massKg > 0.0)
                    {
                        QVector<double> keMj(nF, 0.0), peMj(nF, 0.0);
                        for (int f = 0; f < nF; ++f)
                        {
                            // 1 kg * (mm/s)^2 * 1e-3 = mJ
                            const double keTrans = 0.5 * massKg * (vMag[f] * vMag[f]) * 1.0e-3;
                            const double ox = wx[f] * kPi / 180.0;
                            const double oy = wy[f] * kPi / 180.0;
                            const double oz = wz[f] * kPi / 180.0;
                            const double keRot = 0.5 * (ixx * ox * ox + iyy * oy * oy + izz * oz * oz) * 1.0e-3;
                            keMj[f] = keTrans + keRot;
                            // dPE = -m * (g · dr) [kg * mm/s^2 * mm * 1e-3 = mJ]
                            const double gDotDr = gravityMmS2.x() * dx[f] + gravityMmS2.y() * dy[f] + gravityMmS2.z() * dz[f];
                            peMj[f] = -massKg * gDotDr * 1.0e-3;
                        }
                        pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName,
                                    QStringLiteral("KineticEnergy"), QStringLiteral("总动能"), QStringLiteral("mJ"), frameTimes, keMj);
                        pushChannel(QStringLiteral("bodies"), QStringLiteral("运动体"), bid, bName,
                                    QStringLiteral("PotentialEnergy"), QStringLiteral("重力势能变化"), QStringLiteral("mJ"), frameTimes, peMj);
                    }
                }
            }

            // 4. 提取参考标记点 (markers) 世界坐标、相对位移、速度与加速度曲线
            if (m_namedDoc)
            {
                for (const auto& mv : m_namedDoc->collection(QStringLiteral("markers")))
                {
                    const QJsonObject mo = mv.toObject();
                    if (!mo.value(QStringLiteral("enabled")).toBool(true))
                        continue;
                    const int mid = mo.value(QStringLiteral("id")).toInt(-1);
                    const int parentBid = mo.value(QStringLiteral("bodyId")).toInt(-1);
                    const QString mName = mo.value(QStringLiteral("name")).toString(QStringLiteral("标记点 #%1").arg(mid + 1));
                    const QJsonObject lp = mo.value(QStringLiteral("localPosition")).toObject();
                    const QVector3D markerInitWorld(static_cast<float>(lp.value(QStringLiteral("x")).toDouble(0.0)),
                                                    static_cast<float>(lp.value(QStringLiteral("y")).toDouble(0.0)),
                                                    static_cast<float>(lp.value(QStringLiteral("z")).toDouble(0.0)));

                    int bodySlot = -1;
                    for (std::size_t b = 0; b < result.frames.front().bodies.size(); ++b)
                    {
                        if (result.frames.front().bodies[b].bodyId == parentBid)
                        {
                            bodySlot = static_cast<int>(b);
                            break;
                        }
                    }

                    QVector<double> mx(nF), my(nF), mz(nF), mdMag(nF), mvMag(nF), maMag(nF);
                    QVector3D initCom(0, 0, 0);
                    if (bodySlot >= 0)
                    {
                        const auto& b0 = result.frames.front().bodies[static_cast<std::size_t>(bodySlot)];
                        initCom = QVector3D(static_cast<float>(b0.positionMm[0]),
                                            static_cast<float>(b0.positionMm[1]),
                                            static_cast<float>(b0.positionMm[2]));
                    }
                    const QVector3D rLocal = (bodySlot >= 0) ? (markerInitWorld - initCom) : QVector3D(0, 0, 0);

                    for (int f = 0; f < nF; ++f)
                    {
                        QVector3D wp = markerInitWorld;
                        if (bodySlot >= 0)
                        {
                            const auto& bs = result.frames[static_cast<std::size_t>(f)].bodies[static_cast<std::size_t>(bodySlot)];
                            const QVector3D com(static_cast<float>(bs.positionMm[0]),
                                                static_cast<float>(bs.positionMm[1]),
                                                static_cast<float>(bs.positionMm[2]));
                            wp = com + rotateVecByQuat(bs.rotation, rLocal);
                        }
                        mx[f] = wp.x(); my[f] = wp.y(); mz[f] = wp.z();
                        mdMag[f] = (wp - markerInitWorld).length();
                    }
                    for (int f = 0; f < nF; ++f)
                    {
                        const int i0 = std::max(0, f - 1);
                        const int i1 = std::min(nF - 1, f + 1);
                        const double dt = std::max(1.0e-9, frameTimes[i1] - frameTimes[i0]);
                        const double vxM = (mx[i1] - mx[i0]) / dt;
                        const double vyM = (my[i1] - my[i0]) / dt;
                        const double vzM = (mz[i1] - mz[i0]) / dt;
                        mvMag[f] = std::sqrt(vxM * vxM + vyM * vyM + vzM * vzM);
                    }
                    for (int f = 0; f < nF; ++f)
                    {
                        const int i0 = std::max(0, f - 1);
                        const int i1 = std::min(nF - 1, f + 1);
                        const double dt = std::max(1.0e-9, frameTimes[i1] - frameTimes[i0]);
                        maMag[f] = std::abs(mvMag[i1] - mvMag[i0]) / dt;
                    }
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerDisp"), QStringLiteral("位移幅值"), QStringLiteral("mm"), frameTimes, mdMag);
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerPos.X"), QStringLiteral("世界坐标.X"), QStringLiteral("mm"), frameTimes, mx);
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerPos.Y"), QStringLiteral("世界坐标.Y"), QStringLiteral("mm"), frameTimes, my);
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerPos.Z"), QStringLiteral("世界坐标.Z"), QStringLiteral("mm"), frameTimes, mz);
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerVel"),  QStringLiteral("线速度幅值"), QStringLiteral("mm/s"), frameTimes, mvMag);
                    pushChannel(QStringLiteral("markers"), QStringLiteral("标记点"), mid, mName, QStringLiteral("MarkerAcc"),  QStringLiteral("加速度幅值"), QStringLiteral("mm/s²"), frameTimes, maMag);
                }
            }
        }

        if (!m_channels.isEmpty())
        {
            // 优先匹配方案中预置的 curveRequests 与 xAxisCurveRequestId（对齐原版算例曲线请求与 X-Y 相图）
            bool restoredPresetCurves = false;
            if (m_namedDoc)
            {
                QJsonObject activeScObj;
                const QJsonArray scArr = m_namedDoc->collection(QStringLiteral("scenarios"));
                for (const auto& sv : scArr)
                {
                    if (sv.toObject().value(QStringLiteral("id")).toInt(-1) == result.scenarioId)
                    {
                        activeScObj = sv.toObject();
                        break;
                    }
                }
                if (activeScObj.isEmpty() && !scArr.isEmpty())
                    activeScObj = scArr.first().toObject();

                const QJsonArray reqArr = activeScObj.value(QStringLiteral("curveRequests")).toArray();
                const int xAxisReqId = activeScObj.value(QStringLiteral("xAxisCurveRequestId")).toInt(-1);
                if (!reqArr.isEmpty())
                {
                    auto matchCurveRequest = [&](const QJsonObject& req) -> int {
                        const int srcId = req.value(QStringLiteral("sourceId")).toInt(-1);
                        int comp = 0;
                        if (req.value(QStringLiteral("component")).isString())
                        {
                            const QString cs = req.value(QStringLiteral("component")).toString().trimmed().toUpper();
                            if (cs == QLatin1String("X"))      comp = 0;
                            else if (cs == QLatin1String("Y")) comp = 1;
                            else if (cs == QLatin1String("Z")) comp = 2;
                            else                               comp = 3;
                        }
                        else
                        {
                            comp = req.value(QStringLiteral("component")).toInt(0);
                        }
                        QString srcType = req.value(QStringLiteral("sourceType")).toString().trimmed();
                        static const QMap<QString, QString> kPascalSourceAliases{
                            {QStringLiteral("Body"),              QStringLiteral("bodies")},
                            {QStringLiteral("Joint"),             QStringLiteral("joints")},
                            {QStringLiteral("Marker"),            QStringLiteral("markers")},
                            {QStringLiteral("Drive"),             QStringLiteral("drives")},
                            {QStringLiteral("BodyDrive"),         QStringLiteral("bodyDrives")},
                            {QStringLiteral("Coupling"),          QStringLiteral("couplings")},
                            {QStringLiteral("Sensor"),            QStringLiteral("sensors")},
                            {QStringLiteral("Controller"),        QStringLiteral("controllers")},
                            {QStringLiteral("Spring"),            QStringLiteral("springs")},
                            {QStringLiteral("TensionCable"),      QStringLiteral("tensionCables")},
                            {QStringLiteral("SoftStop"),          QStringLiteral("softStops")},
                            {QStringLiteral("VectorForce"),       QStringLiteral("vectorForces")},
                            {QStringLiteral("ScalarForce"),       QStringLiteral("scalarForces")},
                            {QStringLiteral("ScalarTorque"),      QStringLiteral("scalarTorques")},
                            {QStringLiteral("ThreePointForce"),   QStringLiteral("threePointForces")},
                            {QStringLiteral("ThreePointTorque"),  QStringLiteral("threePointTorques")},
                            {QStringLiteral("Contact"),           QStringLiteral("contacts")},
                            {QStringLiteral("AutoFlexBody"),      QStringLiteral("autoFlexBodies")},
                            {QStringLiteral("ImportedMnfBody"),   QStringLiteral("importedMnfBodies")},
                            {QStringLiteral("HydraulicCylinder"), QStringLiteral("hydraulicCylinders")},
                            {QStringLiteral("HydraulicMotor"),    QStringLiteral("hydraulicMotors")},
                            {QStringLiteral("HydraulicNode"),     QStringLiteral("hydraulicNodes")},
                            {QStringLiteral("HydraulicComponent"),QStringLiteral("hydraulicComponents")},
                            {QStringLiteral("PowerSupply"),       QStringLiteral("powerSupplies")},
                            {QStringLiteral("Inverter"),          QStringLiteral("inverters")},
                            {QStringLiteral("ElectricMotor"),     QStringLiteral("electricMotors")},
                            {QStringLiteral("EhaActuator"),       QStringLiteral("ehaActuators")},
                            {QStringLiteral("EmaActuator"),       QStringLiteral("emaActuators")}
                        };
                        srcType = kPascalSourceAliases.value(srcType, srcType);

                        QString varName = req.value(QStringLiteral("variable")).toString().trimmed();
                        const QString metric = req.value(QStringLiteral("metric")).toString().trimmed().toLower();
                        if (!metric.isEmpty())
                        {
                            if (metric == QLatin1String("joint_coordinate"))     { srcType = QStringLiteral("joints"); varName = QStringLiteral("Coordinate"); }
                            else if (metric == QLatin1String("joint_speed"))     { srcType = QStringLiteral("joints"); varName = QStringLiteral("Speed"); }
                            else if (metric == QLatin1String("body_position"))   { srcType = QStringLiteral("bodies"); varName = QStringLiteral("Position"); }
                            else if (metric == QLatin1String("body_displacement")) { srcType = QStringLiteral("bodies"); varName = QStringLiteral("Displacement"); }
                            else if (metric == QLatin1String("body_velocity"))   { srcType = QStringLiteral("bodies"); varName = QStringLiteral("Velocity"); }
                            else if (metric == QLatin1String("body_acceleration")) { srcType = QStringLiteral("bodies"); varName = QStringLiteral("Acceleration"); }
                        }
                        if (srcType.isEmpty() || varName.isEmpty())
                            return -1;

                        const QString mappedDomain = kDomainMap.value(srcType, {srcType, srcType}).first;
                        const QString axisSuffix = (comp == 0) ? QStringLiteral(".X")
                                                 : (comp == 1) ? QStringLiteral(".Y")
                                                 : (comp == 2) ? QStringLiteral(".Z")
                                                 : QStringLiteral(".Mag");
                        QStringList varCandidates;
                        varCandidates << (varName + axisSuffix) << varName;
                        if (comp >= 0)
                            varCandidates << QStringLiteral("%1[%2]").arg(varName).arg(comp + 1);
                        if (varName == QLatin1String("Position"))        varCandidates << (QStringLiteral("Pos") + axisSuffix) << (QStringLiteral("MarkerPos") + axisSuffix);
                        if (varName == QLatin1String("Displacement"))    varCandidates << (QStringLiteral("Disp") + axisSuffix) << QStringLiteral("MarkerDisp");
                        if (varName == QLatin1String("Velocity"))        varCandidates << (QStringLiteral("Vel") + axisSuffix) << QStringLiteral("MarkerVel");
                        if (varName == QLatin1String("Acceleration"))    varCandidates << (QStringLiteral("Acc") + axisSuffix) << QStringLiteral("MarkerAcc");
                        if (varName == QLatin1String("AngularVelocity")) varCandidates << (QStringLiteral("AngVel") + axisSuffix);
                        if (varName == QLatin1String("Coordinate"))      varCandidates << QStringLiteral("JointCoord");
                        if (varName == QLatin1String("Speed"))           varCandidates << QStringLiteral("JointSpeed");

                        for (const QString& vc : varCandidates)
                        {
                            for (int ci = 0; ci < m_channels.size(); ++ci)
                            {
                                const auto& ch = m_channels[ci];
                                if (ch.entityId == srcId &&
                                    (ch.domainKey == mappedDomain || ch.domainKey == srcType) &&
                                    ch.variableKey.compare(vc, Qt::CaseInsensitive) == 0)
                                {
                                    return ci;
                                }
                            }
                        }
                        return -1;
                    };

                    QMap<int, int> reqIdToChanIdx;
                    int firstComboIdx = -1;
                    for (const auto& rv : reqArr)
                    {
                        const QJsonObject req = rv.toObject();
                        const int reqId = req.contains(QStringLiteral("requestId"))
                            ? req.value(QStringLiteral("requestId")).toInt(-1)
                            : req.value(QStringLiteral("id")).toInt(-1);
                        const int chanIdx = matchCurveRequest(req);
                        if (chanIdx < 0)
                            continue;
                        if (reqId >= 0)
                            reqIdToChanIdx.insert(reqId, chanIdx);
                        if (xAxisReqId >= 0 && reqId == xAxisReqId && reqArr.size() > 1)
                            continue;

                        const QString reqTitle = req.value(QStringLiteral("requestName")).toString(
                            req.value(QStringLiteral("name")).toString(req.value(QStringLiteral("title")).toString())).trimmed();
                        QColor reqCol;
                        if (req.value(QStringLiteral("color")).isObject())
                        {
                            const QJsonObject co = req.value(QStringLiteral("color")).toObject();
                            reqCol = QColor(co.value(QStringLiteral("r")).toInt(33),
                                            co.value(QStringLiteral("g")).toInt(118),
                                            co.value(QStringLiteral("b")).toInt(193),
                                            co.value(QStringLiteral("a")).toInt(255));
                        }
                        else
                        {
                            reqCol = QColor(req.value(QStringLiteral("color")).toString().trimmed());
                        }
                        const bool vis = req.value(QStringLiteral("visible")).toBool(true);

                        const int ovIdx = addOverlayChannel(chanIdx, reqTitle, reqCol);
                        if (ovIdx >= 0 && !vis)
                            setOverlayCurveVisible(ovIdx, false);
                        if (firstComboIdx < 0 && vis)
                            firstComboIdx = chanIdx;
                    }

                    if (!m_overlays.isEmpty())
                    {
                        bool anyVis = false;
                        for (const auto& ov : m_overlays)
                            if (ov.visible) { anyVis = true; break; }
                        if (!anyVis)
                        {
                            setOverlayCurveVisible(0, true);
                            firstComboIdx = m_overlays.front().channelIndex;
                        }
                        if (firstComboIdx >= 0)
                        {
                            QSignalBlocker blkCombo(m_channelCombo);
                            m_channelCombo->setCurrentIndex(firstComboIdx);
                        }
                        if (xAxisReqId >= 0 && reqIdToChanIdx.contains(xAxisReqId))
                            setXAxisChannelIndex(reqIdToChanIdx.value(xAxisReqId));
                        restoredPresetCurves = true;
                    }
                }
            }

            if (!restoredPresetCurves)
            {
                // 自动优选首条具有动态峰峰值变化的物理响应通道（避开固定机架恒定零线），开箱即展示真实动态波形
                int bestIdx = 0;
                for (int ci = 0; ci < m_channels.size(); ++ci)
                {
                    const auto& yv = m_channels[ci].y;
                    if (yv.size() < 2) continue;
                    auto mm = std::minmax_element(yv.cbegin(), yv.cend());
                    if ((*mm.second - *mm.first) > 1.0e-4)
                    {
                        bestIdx = ci;
                        // 优先选择活动构件线速度/位移、运动副转角/速度或机电液行程/压力曲线
                        if (m_channels[ci].domainKey == QLatin1String("bodies") ||
                            m_channels[ci].domainKey == QLatin1String("joints") ||
                            m_channels[ci].domainKey == QLatin1String("multiphysics") ||
                            m_channels[ci].domainKey == QLatin1String("flex"))
                        {
                            break;
                        }
                    }
                }
                QSignalBlocker blk(m_channelCombo);
                m_channelCombo->setCurrentIndex(bestIdx);
                addOverlayChannel(bestIdx);
            }
        }
        else
        {
            rebuildActivePlot();
        }
    }

    void MxMotionPlotDockWidget::setPlaybackCursorTime(double timeSec)
    {
        m_cursorTimeSec = timeSec;
        if (m_processMode == SignalProcessMode::TimeDomain && m_xAxisChannelIdx < 0)
            m_canvas->setTimeCursor(timeSec, true);
    }

    void MxMotionPlotDockWidget::clearPlaybackCursor()
    {
        if (m_canvas)
            m_canvas->setTimeCursor(m_cursorTimeSec, false);
    }

    void MxMotionPlotDockWidget::setSpectrumMode(bool fftMode)
    {
        setSignalProcessMode(fftMode ? SignalProcessMode::FftAmplitude : SignalProcessMode::TimeDomain);
    }

    void MxMotionPlotDockWidget::setSignalProcessMode(SignalProcessMode mode)
    {
        m_processMode = mode;
        if (m_modeCombo)
        {
            QSignalBlocker blk(m_modeCombo);
            const int idx = m_modeCombo->findData(static_cast<int>(mode));
            if (idx >= 0)
                m_modeCombo->setCurrentIndex(idx);
        }
        m_canvas->resetZoomView();
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setFftWindowKind(FftWindowKind winKind)
    {
        m_fftWindow = winKind;
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setFilterParameters(double cutoffHz, int movingAvgWindow)
    {
        m_cutoffHz = std::max(0.01, cutoffHz);
        m_movingAvgWin = std::clamp(movingAvgWindow, 2, 201);
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setXAxisChannelIndex(int channelIdx)
    {
        m_xAxisChannelIdx = (channelIdx >= 0 && channelIdx < m_channels.size()) ? channelIdx : -1;
        m_canvas->resetZoomView();
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setTimeWindow(bool enabled, double tStartSec, double tEndSec)
    {
        m_timeWinEnabled = enabled;
        m_timeWinStart = std::min(tStartSec, tEndSec);
        m_timeWinEnd   = std::max(tStartSec, tEndSec);
        m_canvas->resetZoomView();
        rebuildActivePlot();
    }

    bool MxMotionPlotDockWidget::selectChannelByIndex(int index)
    {
        if (index < 0 || index >= m_channels.size())
            return false;
        {
            QSignalBlocker blk(m_channelCombo);
            m_channelCombo->setCurrentIndex(index);
        }
        m_overlays.clear();
        addOverlayChannel(index);
        return true;
    }

    int MxMotionPlotDockWidget::addOverlayChannel(int channelIdx, const QString& customTitle, const QColor& customColor)
    {
        if (channelIdx < 0 || channelIdx >= m_channels.size())
            return -1;
        const auto& ch = m_channels[channelIdx];
        ActiveOverlayCurve item;
        item.uid          = m_nextOverlayUid++;
        item.channelIndex = channelIdx;
        item.title        = customTitle.trimmed().isEmpty() ? ch.label : customTitle.trimmed();
        item.unit         = ch.unit;
        item.color        = customColor.isValid() ? customColor : kCurvePalette[m_overlays.size() % 8];
        item.visible      = true;
        m_overlays.push_back(std::move(item));
        rebuildActivePlot();
        return m_overlays.size() - 1;
    }

    int MxMotionPlotDockWidget::addCustomOverlaySeries(const QString& title,
                                                       const QString& unit,
                                                       const QVector<double>& x,
                                                       const QVector<double>& y,
                                                       const QColor& color,
                                                       bool dashed,
                                                       bool isExternalTest)
    {
        if (x.size() < 2 || x.size() != y.size())
            return -1;
        ActiveOverlayCurve item;
        item.uid            = m_nextOverlayUid++;
        item.channelIndex   = -1;
        item.title          = title;
        item.unit           = unit;
        item.color          = color.isValid() ? color : kCurvePalette[m_overlays.size() % 8];
        item.visible        = true;
        item.dashed         = dashed;
        item.isExternalTest = isExternalTest;
        item.customX        = x;
        item.customY        = y;
        m_overlays.push_back(std::move(item));
        rebuildActivePlot();
        return m_overlays.size() - 1;
    }

    bool MxMotionPlotDockWidget::setOverlayCurveVisible(int overlayIdx, bool visible)
    {
        if (overlayIdx < 0 || overlayIdx >= m_overlays.size())
            return false;
        m_overlays[overlayIdx].visible = visible;
        rebuildActivePlot();
        return true;
    }

    bool MxMotionPlotDockWidget::setOverlayCurveColor(int overlayIdx, const QColor& color)
    {
        if (overlayIdx < 0 || overlayIdx >= m_overlays.size() || !color.isValid())
            return false;
        m_overlays[overlayIdx].color = color;
        rebuildActivePlot();
        return true;
    }

    bool MxMotionPlotDockWidget::setOverlayCurveTitle(int overlayIdx, const QString& title)
    {
        if (overlayIdx < 0 || overlayIdx >= m_overlays.size() || title.trimmed().isEmpty())
            return false;
        m_overlays[overlayIdx].title = title.trimmed();
        rebuildActivePlot();
        return true;
    }

    bool MxMotionPlotDockWidget::removeOverlayCurve(int overlayIdx)
    {
        if (overlayIdx < 0 || overlayIdx >= m_overlays.size())
            return false;
        m_overlays.removeAt(overlayIdx);
        rebuildActivePlot();
        return true;
    }

    void MxMotionPlotDockWidget::clearOverlayCurves()
    {
        m_overlays.clear();
        m_lastTestComp = {};
        rebuildActivePlot();
    }

    bool MxMotionPlotDockWidget::importAndCompareExternalCsv(const QString& csvFilePath,
                                                             int valueColumnIndex,
                                                             QString* outError)
    {
        QVector<double> refT, refY;
        QString refUnit;
        for (const auto& ov : m_overlays)
        {
            if (!ov.visible || ov.isExternalTest)
                continue;
            if (ov.channelIndex >= 0 && ov.channelIndex < m_channels.size())
            {
                refT = m_channels[ov.channelIndex].t;
                refY = m_channels[ov.channelIndex].y;
                refUnit = m_channels[ov.channelIndex].unit;
                break;
            }
            if (ov.customX.size() >= 2)
            {
                refT = ov.customX;
                refY = ov.customY;
                refUnit = ov.unit;
                break;
            }
        }
        if (refT.size() < 2)
        {
            if (outError) *outError = QStringLiteral("请先添加并显示至少一条仿真基准曲线后再关联试验数据。");
            return false;
        }

        const auto comp = MxMotionExt::MotionPostSignalAnalyzer::compareWithExternalCsv(
            refT, refY, csvFilePath, valueColumnIndex, outError);
        if (!comp.valid)
            return false;

        // 移除旧的试验曲线覆盖层后叠加新的虚线试验实测曲线
        for (int i = m_overlays.size() - 1; i >= 0; --i)
        {
            if (m_overlays[i].isExternalTest)
                m_overlays.removeAt(i);
        }
        m_lastTestComp = comp;
        addCustomOverlaySeries(QStringLiteral("试验实测 · %1").arg(comp.seriesName),
                               refUnit, comp.expT, comp.expY, QColor(220, 38, 38), true, true);
        return true;
    }

    void MxMotionPlotDockWidget::clearExternalTestComparison()
    {
        m_lastTestComp = {};
        for (int i = m_overlays.size() - 1; i >= 0; --i)
        {
            if (m_overlays[i].isExternalTest)
                m_overlays.removeAt(i);
        }
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::transformSingleSeries(const QVector<double>& rawT,
                                                       const QVector<double>& rawY,
                                                       const QString& baseTitle,
                                                       const QString& baseUnit,
                                                       QVector<double>& outX,
                                                       QVector<double>& outY,
                                                       QString& outTitle,
                                                       QString& outUnit,
                                                       QString& outXTitle) const
    {
        // 1. 时间窗截取
        QVector<double> inT, inY;
        const int rawN = std::min(rawT.size(), rawY.size());
        if (m_timeWinEnabled && m_timeWinEnd > m_timeWinStart + 1.0e-9)
        {
            for (int i = 0; i < rawN; ++i)
            {
                if (rawT[i] >= m_timeWinStart - 1.0e-9 && rawT[i] <= m_timeWinEnd + 1.0e-9)
                {
                    inT.push_back(rawT[i]);
                    inY.push_back(rawY[i]);
                }
            }
        }
        if (inT.size() < 2)
        {
            inT = rawT.mid(0, rawN);
            inY = rawY.mid(0, rawN);
        }

        const int n = std::min(inT.size(), inY.size());
        outTitle  = baseTitle;
        outUnit   = baseUnit;
        outXTitle = QStringLiteral("时间 / s");

        if (n < 2)
        {
            outX = inT;
            outY = inY;
            return;
        }

        switch (m_processMode)
        {
        case SignalProcessMode::TimeDomain:
        {
            if (m_xAxisChannelIdx >= 0 && m_xAxisChannelIdx < m_channels.size())
            {
                const auto& xCh = m_channels[m_xAxisChannelIdx];
                outX.resize(n);
                for (int i = 0; i < n; ++i)
                    outX[i] = interpLinearSorted(xCh.t, xCh.y, inT[i]);
                outY = inY;
                outXTitle = xCh.label;
            }
            else
            {
                outX = inT;
                outY = inY;
            }
            break;
        }
        case SignalProcessMode::FftAmplitude:
        case SignalProcessMode::FftDb:
        case SignalProcessMode::Psd:
        {
            QVector<double> fHz, amp, db, psd;
            computeWindowedSpectrum(inT, inY, m_fftWindow, fHz, amp, db, psd);
            outX = fHz;
            outXTitle = QStringLiteral("频率 / Hz");
            if (m_processMode == SignalProcessMode::FftAmplitude)
            {
                outY = amp;
                outTitle = baseTitle + QStringLiteral(" · 幅值谱");
            }
            else if (m_processMode == SignalProcessMode::FftDb)
            {
                outY = db;
                outUnit = QStringLiteral("dB");
                outTitle = baseTitle + QStringLiteral(" · 分贝谱 dB");
            }
            else
            {
                outY = psd;
                outUnit = baseUnit.isEmpty() ? QStringLiteral("1/Hz") : QStringLiteral("%1²/Hz").arg(baseUnit);
                outTitle = baseTitle + QStringLiteral(" · PSD");
            }
            break;
        }
        case SignalProcessMode::FirstDerivative:
        {
            outX = inT;
            outY.resize(n);
            for (int i = 0; i < n; ++i)
            {
                const int i0 = std::max(0, i - 1);
                const int i1 = std::min(n - 1, i + 1);
                const double dt = std::max(1.0e-12, inT[i1] - inT[i0]);
                outY[i] = (inY[i1] - inY[i0]) / dt;
            }
            outUnit = baseUnit.isEmpty() ? QStringLiteral("1/s") : (baseUnit + QStringLiteral("/s"));
            outTitle = QStringLiteral("d/dt · %1").arg(baseTitle);
            break;
        }
        case SignalProcessMode::SecondDerivative:
        {
            QVector<double> d1(n, 0.0);
            for (int i = 0; i < n; ++i)
            {
                const int i0 = std::max(0, i - 1);
                const int i1 = std::min(n - 1, i + 1);
                d1[i] = (inY[i1] - inY[i0]) / std::max(1.0e-12, inT[i1] - inT[i0]);
            }
            outX = inT;
            outY.resize(n);
            for (int i = 0; i < n; ++i)
            {
                const int i0 = std::max(0, i - 1);
                const int i1 = std::min(n - 1, i + 1);
                outY[i] = (d1[i1] - d1[i0]) / std::max(1.0e-12, inT[i1] - inT[i0]);
            }
            outUnit = baseUnit.isEmpty() ? QStringLiteral("1/s²") : (baseUnit + QStringLiteral("/s²"));
            outTitle = QStringLiteral("d²/dt² · %1").arg(baseTitle);
            break;
        }
        case SignalProcessMode::CumulativeIntegral:
        {
            outX = inT;
            outY.resize(n);
            outY[0] = 0.0;
            for (int i = 1; i < n; ++i)
            {
                const double dt = inT[i] - inT[i - 1];
                outY[i] = outY[i - 1] + 0.5 * (inY[i] + inY[i - 1]) * dt;
            }
            outUnit = baseUnit.isEmpty() ? QStringLiteral("s") : (baseUnit + QStringLiteral("·s"));
            outTitle = QStringLiteral("∫ %1 dt").arg(baseTitle);
            break;
        }
        case SignalProcessMode::LowPassButterworth:
        {
            outX = inT;
            outY = applyZeroPhaseButterworthLowPass(inT, inY, m_cutoffHz);
            outTitle = QStringLiteral("%1 · 低通 %2Hz").arg(baseTitle).arg(m_cutoffHz, 0, 'g', 3);
            break;
        }
        case SignalProcessMode::MovingAverage:
        {
            outX = inT;
            outY.resize(n);
            const int half = std::max(1, m_movingAvgWin / 2);
            for (int i = 0; i < n; ++i)
            {
                const int lo = std::max(0, i - half);
                const int hi = std::min(n - 1, i + half);
                double sum = 0.0;
                for (int k = lo; k <= hi; ++k) sum += inY[k];
                outY[i] = sum / static_cast<double>(hi - lo + 1);
            }
            outTitle = QStringLiteral("%1 · 平滑 %2点").arg(baseTitle).arg(2 * half + 1);
            break;
        }
        }
    }

    void MxMotionPlotDockWidget::rebuildActivePlot()
    {
        m_renderedSeries.clear();
        m_allStats.clear();
        m_lastStats = {};
        m_lastFft = {};

        QString xAxisTitle = QStringLiteral("时间 / s");
        QString yAxisTitle;

        for (const auto& ov : m_overlays)
        {
            if (!ov.visible)
                continue;
            QVector<double> rawT, rawY;
            QString baseUnit = ov.unit;
            if (ov.channelIndex >= 0 && ov.channelIndex < m_channels.size())
            {
                rawT = m_channels[ov.channelIndex].t;
                rawY = m_channels[ov.channelIndex].y;
                if (baseUnit.isEmpty())
                    baseUnit = m_channels[ov.channelIndex].unit;
            }
            else
            {
                rawT = ov.customX;
                rawY = ov.customY;
            }
            if (rawT.size() < 2)
                continue;

            // 计算时域 9 项统计摘要与首条曲线的声振 FFT 特征
            const auto st = MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(rawT, rawY, ov.title);
            m_allStats.push_back(st);
            if (m_allStats.size() == 1)
            {
                m_lastStats = st;
                m_lastFft = MxMotionExt::MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(rawT, rawY, ov.title);
            }

            QVector<double> px, py;
            QString sTitle, sUnit, sXTitle;
            transformSingleSeries(rawT, rawY, ov.title, baseUnit, px, py, sTitle, sUnit, sXTitle);
            if (px.size() < 2)
                continue;

            PlotSeriesData psd;
            psd.title  = sTitle;
            psd.unit   = sUnit;
            psd.color  = ov.color;
            psd.dashed = ov.dashed;
            psd.x      = std::move(px);
            psd.y      = std::move(py);
            m_renderedSeries.push_back(std::move(psd));

            xAxisTitle = sXTitle;
            if (yAxisTitle.isEmpty())
                yAxisTitle = sUnit.isEmpty() ? QStringLiteral("响应幅值") : sUnit;
            else if (!sUnit.isEmpty() && !yAxisTitle.contains(sUnit))
                yAxisTitle = QStringLiteral("多物理量叠加");
        }

        m_renderedXTitle = xAxisTitle;
        m_renderedYTitle = yAxisTitle.isEmpty() ? QStringLiteral("幅值") : yAxisTitle;
        m_canvas->setSeries(m_renderedSeries, m_renderedXTitle, m_renderedYTitle);

        const bool showTimeCursor = (m_processMode == SignalProcessMode::TimeDomain && m_xAxisChannelIdx < 0 && !m_renderedSeries.isEmpty());
        m_canvas->setTimeCursor(m_cursorTimeSec, showTimeCursor);

        if (m_renderedSeries.isEmpty())
        {
            m_statsLabel->setText(QStringLiteral("暂无可见曲线"));
        }
        else if (m_lastTestComp.valid)
        {
            m_statsLabel->setText(QStringLiteral("试验对比 RMSE: %1  |  最大误差: %2  |  相关系数 r: %3")
                .arg(m_lastTestComp.rmse, 0, 'g', 4)
                .arg(m_lastTestComp.maxAbsError, 0, 'g', 4)
                .arg(m_lastTestComp.correlationR, 0, 'f', 4));
        }
        else if (isSpectrumMode())
        {
            if (!m_lastFft.dominantPeaks.isEmpty())
            {
                const auto& pk = m_lastFft.dominantPeaks.front();
                m_statsLabel->setText(QStringLiteral("主频: %1 Hz · 幅值 %2  |  %3: %4 dB  |  等效声压: %5 dBA")
                    .arg(pk.freqHz, 0, 'f', 2)
                    .arg(pk.amplitude, 0, 'g', 4)
                    .arg(m_lastFft.vibLevelLabel)
                    .arg(m_lastFft.vibLevelDb, 0, 'f', 1)
                    .arg(m_lastFft.soundPressureDba, 0, 'f', 1));
            }
            else
            {
                m_statsLabel->setText(QStringLiteral("频谱分辨率: %1 Hz").arg(m_lastFft.freqResolutionHz, 0, 'f', 2));
            }
        }
        else
        {
            m_statsLabel->setText(QStringLiteral("[%1 条曲线] 首条极值: [%2, %3]  |  RMS: %4  |  峰峰值: %5")
                .arg(m_renderedSeries.size())
                .arg(m_lastStats.minVal, 0, 'g', 4)
                .arg(m_lastStats.maxVal, 0, 'g', 4)
                .arg(m_lastStats.rmsVal, 0, 'g', 4)
                .arg(m_lastStats.peakToPeak, 0, 'g', 4));
        }
        emit curvesUpdated();
    }

    bool MxMotionPlotDockWidget::exportCurrentCsv(const QString& filePath,
                                                  QString* outError,
                                                  double resampleStepSec) const
    {
        if (m_renderedSeries.isEmpty())
        {
            if (outError) *outError = QStringLiteral("当前没有可导出的可见曲线");
            return false;
        }
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            if (outError) *outError = QStringLiteral("无法写入文件: %1").arg(filePath);
            return false;
        }
        // 写入 UTF-8 BOM，确保 Excel 双击打开中文列名零乱码
        f.write("\xEF\xBB\xBF", 3);

        QTextStream ts(&f);
        ts.setCodec("UTF-8");

        QVector<double> gridX;
        const auto& s0 = m_renderedSeries.front();
        if (resampleStepSec > 1.0e-7 && s0.x.size() >= 2 && s0.x.back() > s0.x.front())
        {
            for (double xv = s0.x.front(); xv <= s0.x.back() + 1.0e-9 * resampleStepSec; xv += resampleStepSec)
                gridX.push_back(std::min(xv, s0.x.back()));
        }
        else
        {
            gridX = s0.x;
        }

        auto sanitizeCsvCell = [](QString text) {
            text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char(' ')))
                return QStringLiteral("\"%1\"").arg(text);
            return text;
        };

        ts << sanitizeCsvCell(m_renderedXTitle);
        for (const auto& s : m_renderedSeries)
            ts << "," << sanitizeCsvCell(s.title);
        ts << "\n";

        const bool monotonicX = (m_xAxisChannelIdx < 0);
        for (int r = 0; r < gridX.size(); ++r)
        {
            const double xv = gridX[r];
            ts << QString::number(xv, 'g', 12);
            for (const auto& s : m_renderedSeries)
            {
                double yv = 0.0;
                if (!monotonicX || (s.x.size() == gridX.size() && resampleStepSec <= 0.0))
                    yv = (r < s.y.size()) ? s.y[r] : 0.0;
                else
                    yv = interpLinearSorted(s.x, s.y, xv);
                ts << "," << QString::number(yv, 'g', 12);
            }
            ts << "\n";
        }
        f.close();
        return true;
    }

    MxMotionExt::PublicationCurveSeries MxMotionPlotDockWidget::buildPublicationSeries() const
    {
        MxMotionExt::PublicationCurveSeries pub;
        pub.chartTitle = isSpectrumMode()
            ? QStringLiteral("多体系统频域响应分析")
            : QStringLiteral("多体系统响应曲线");
        pub.xAxisTitle = m_renderedXTitle.isEmpty() ? QStringLiteral("时间 / s") : m_renderedXTitle;
        pub.yAxisTitle = m_renderedYTitle.isEmpty() ? QStringLiteral("响应幅值") : m_renderedYTitle;
        pub.showPeakAnnotations = m_canvas ? m_canvas->showPeakAnnotations() : true;
        for (const auto& s : m_renderedSeries)
        {
            pub.xs.push_back(s.x);
            pub.ys.push_back(s.y);
            pub.titles.push_back(s.title);
            pub.colors.push_back(s.color);
        }
        return pub;
    }

    bool MxMotionPlotDockWidget::exportPublicationChart(const QString& filePath,
                                                        QSize pixelSize,
                                                        QString* outError) const
    {
        return MxMotionExt::MotionMediaExporter::exportPublicationSeriesToFile(
            filePath, buildPublicationSeries(), pixelSize, outError);
    }

    bool MxMotionPlotDockWidget::copyChartToClipboard() const
    {
        const QImage img = captureChartImage();
        if (img.isNull() || !QApplication::clipboard())
            return false;
        QApplication::clipboard()->setImage(img);
        return true;
    }

    QImage MxMotionPlotDockWidget::captureChartImage() const
    {
        const auto pub = buildPublicationSeries();
        if (pub.isValid())
        {
            QImage out(1440, 840, QImage::Format_RGB32);
            out.fill(Qt::white);
            QPainter painter(&out);
            MxMotionExt::MotionMediaExporter::renderPublicationSeriesChart(painter, QRectF(0, 0, 1440, 840), pub);
            return out;
        }
        return m_canvas ? m_canvas->grab().toImage() : QImage();
    }
}
