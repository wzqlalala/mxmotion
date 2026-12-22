#include "MxMotionResultLabels.h"
#include "MotionResultIdentity.h"
#include "MotionCurveTicks.h"
#include "MotionTimeSeries.h"
#include "MotionSeriesSpectrum.h"
#include <QSaveFile>
#include "MotionCurveSelector.h"
#include <QCompleter>
#include <QLineEdit>
#include <QTimer>
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionCableHistory.h"

#include "UiMetrics.h"
#include "UiPalette.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHash>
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
        // 通道和处理方式成组。空间不足时把操作与读数放到下一行，保留下拉按钮的可点区域。
        class CurveToolRows final : public QBoxLayout
        {
        public:
            QHBoxLayout* channels = new QHBoxLayout;
            QHBoxLayout* commands = new QHBoxLayout;

            explicit CurveToolRows(QWidget* parent) : QBoxLayout(LeftToRight)
            {
                setSpacing(5);
                channels->setSpacing(5);
                commands->setSpacing(5);
                addLayout(channels,1);
                addLayout(commands,1);
                parent->installEventFilter(this);
            }

            QSize minimumSize() const override
            {
                auto size=QBoxLayout::minimumSize();
                size.setWidth(std::max(channels->minimumSize().width(),commands->minimumSize().width()));
                return size;
            }

        protected:
            bool eventFilter(QObject* obj,QEvent* event) override
            {
                if (event->type()==QEvent::Resize || event->type()==QEvent::LayoutRequest || event->type()==QEvent::Show) {
                    auto* panel=qobject_cast<QWidget*>(obj);
                    if (!panel || !panel->layout()) return false;
                    const int available=panel->contentsRect().width()-panel->layout()->contentsMargins().left()
                        -panel->layout()->contentsMargins().right();
                    const int needed=channels->minimumSize().width()+commands->minimumSize().width()+spacing()
                        +panel->fontMetrics().horizontalAdvance(QStringLiteral("峰值 123.456"));
                    const auto next=!channels->isEmpty() && available<needed?TopToBottom:LeftToRight;
                    if (direction()!=next) setDirection(next);
                }
                return QBoxLayout::eventFilter(obj,event);
            }
        };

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

        QVector3D rotateVecByQuat(const MotionOcc::Quaterniond& q, const QVector3D& v)
        {
            const QQuaternion qq(static_cast<float>(q[0]),
                                 static_cast<float>(q[1]),
                                 static_cast<float>(q[2]),
                                 static_cast<float>(q[3]));
            return qq.rotatedVector(v);
        }

        bool stateOrdinate(const QVector<PlotSeriesData>& series)
        {
            return !series.isEmpty() && std::all_of(series.cbegin(),series.cend(),[](const auto& s){
                return s.discrete && !s.xy;
            });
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
        const int leftPad = m_axisGutter;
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

    namespace
    {
    bool validView(double x0, double x1, double y0, double y1)
    {
        return x1 > x0 && y1 > y0 && std::isfinite(x1 - x0) && std::isfinite(y1 - y0);
    }

    double axisValue(double lo,double hi,double fraction)
    {
        if (fraction == 0.) return lo;
        if (fraction == 1.) return hi;
        return std::isfinite(hi-lo) ? lo+fraction*(hi-lo) : (1.-fraction)*lo+fraction*hi;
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
        if (outXMin > outXMax) { outXMin = 0.0; outXMax = 1.0; }
        MotionCurveTicks::expandConstant(outXMin,outXMax);
        if (outYMin > outYMax) { outYMin = -1.; outYMax = 1.; }
        else if (stateOrdinate(m_series)) MotionCurveTicks::stateBounds(outYMin,outYMax);
        else if (outYMin == outYMax) MotionCurveTicks::expandConstant(outYMin,outYMax);
        else
        {
            const double pad = (outYMax - outYMin) * 0.08;
            if (std::isfinite(outYMin-pad)) outYMin -= pad;
            if (std::isfinite(outYMax+pad)) outYMax += pad;
        }
    }

    void MxScientificPlotCanvas::activeBounds(double& outXMin, double& outXMax, double& outYMin, double& outYMax) const
    {
        if (m_hasCustomView && validView(m_viewXMin,m_viewXMax,m_viewYMin,m_viewYMax))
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
        emit cursorScrubRequested(axisValue(xMin,xMax,ratio));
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
            if (validView(m_viewXMin+dx,m_viewXMax+dx,m_viewYMin+dy,m_viewYMax+dy))
            {
                m_viewXMin += dx; m_viewXMax += dx;
                m_viewYMin += dy; m_viewYMax += dy;
            }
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
                const double nx0 = axisValue(xMin,xMax,double(sel.left()-plotRect.left())/plotRect.width());
                const double nx1 = axisValue(xMin,xMax,double(sel.right()-plotRect.left())/plotRect.width());
                const double ny0 = axisValue(yMin,yMax,double(plotRect.bottom()-sel.bottom())/plotRect.height());
                const double ny1 = axisValue(yMin,yMax,double(plotRect.bottom()-sel.top())/plotRect.height());
                if (validView(nx0,nx1,ny0,ny1))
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

        if (ev->angleDelta().y()==0) { ev->ignore(); return; }
        const double factor = (ev->angleDelta().y() > 0) ? 0.82 : 1.0/0.82;
        const double rx = std::clamp((ev->position().x() - plotRect.left()) / std::max(1, plotRect.width()), 0.0, 1.0);
        const double ry = std::clamp((plotRect.bottom() - ev->position().y()) / std::max(1, plotRect.height()), 0.0, 1.0);
        const double nx0 = axisValue(xMin,xMax,rx*(1.-factor));
        const double nx1 = axisValue(xMin,xMax,rx+(1.-rx)*factor);
        const double ny0 = axisValue(yMin,yMax,ry*(1.-factor));
        const double ny1 = axisValue(yMin,yMax,ry+(1.-ry)*factor);
        if (!validView(nx0,nx1,ny0,ny1)) { ev->accept(); return; }
        m_viewXMin = nx0; m_viewXMax = nx1;
        m_viewYMin = ny0; m_viewYMax = ny1;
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

        double xMin = 0.0, xMax = 1.0, yMin = -1.0, yMax = 1.0;
        activeBounds(xMin, xMax, yMin, yMax);
        const auto yTicks = stateOrdinate(m_series) ?
            MotionCurveTicks::stateAxis(yMin,yMax,computePlotRect().height(),p.fontMetrics().height()+4.) :
            MotionCurveTicks::vertical(yMin,yMax,computePlotRect().height(),
                                                       qMax(32.,p.fontMetrics().height()*3.6));
        // 预留常规科学计数法的宽度。缩放过程中不因少了一位小数而平移横轴。
        const int normalWidth = qMax(80,p.fontMetrics().horizontalAdvance(QStringLiteral("-0.00e-00"))+32);
        m_axisGutter = m_hasCustomView ? qMax(m_axisGutter,normalWidth) : normalWidth;
        for (const auto& tick : yTicks)
            m_axisGutter = qMax(m_axisGutter,p.fontMetrics().horizontalAdvance(tick.label)+32);
        const QRect plotRect = computePlotRect();
        p.fillRect(plotRect, plotBg);
        p.setPen(QPen(axisCol, 1.0));
        p.drawRect(plotRect);

        if (m_series.isEmpty() || m_series.front().x.isEmpty())
        {
            p.setPen(dark ? QColor(148, 163, 184) : QColor(112, 126, 144));
            p.setFont(legendFont);
            p.drawText(plotRect, Qt::AlignCenter,
                       QStringLiteral("暂无结果曲线"));
            return;
        }

        const auto xTicks = MotionCurveTicks::horizontal(xMin,xMax,plotRect.width(),
            plotRect.left()-18,width()-plotRect.right()-2,p.fontMetrics());
        for (const auto& tick : xTicks)
        {
            const double fx = tick.position;
            const int px = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(px, plotRect.top(), px, plotRect.bottom());
            p.setPen(QPen(axisCol, 1.0));
            p.drawLine(px, plotRect.bottom(), px, plotRect.bottom() + 4);

            p.setPen(textCol);
            p.drawText(QRectF(plotRect.left()+tick.left,plotRect.bottom()+5,tick.width,18),
                       Qt::AlignCenter,tick.label);
        }

        for (const auto& tick : yTicks)
        {
            const double fy = tick.position;
            const int py = plotRect.bottom() - static_cast<int>(std::lround(fy * plotRect.height()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(plotRect.left(), py, plotRect.right(), py);
            p.setPen(QPen(axisCol, 1.0));
            p.drawLine(plotRect.left() - 4, py, plotRect.left(), py);

            p.setPen(textCol);
            p.drawText(QRect(24,py-10,plotRect.left()-30,20),Qt::AlignRight|Qt::AlignVCenter,tick.label);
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
            if (n == 0)
                continue;
            QPainterPath path;
            bool started = false;
            int peakIdx = -1;
            // 分贝谱的最小值可能是零信号的显示下限。峰值用有符号的最大值。
            double peakScore = std::numeric_limits<double>::lowest();

            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i]))
                {
                    started = false;
                    continue;
                }
                const double fx = MotionCurveTicks::fraction(s.x[i],xMin,xMax);
                const double fy = MotionCurveTicks::fraction(s.y[i],yMin,yMax);
                const QPointF pt(plotRect.left() + fx * plotRect.width(),
                                 plotRect.bottom() - fy * plotRect.height());
                if (!started) { path.moveTo(pt); started = true; }
                else {
                    if (s.discrete && !s.xy) path.lineTo(pt.x(),path.currentPosition().y());
                    path.lineTo(pt);
                }
                // 缺测两侧只有一个样本时也需可见，不作跨区间连线。
                const bool alone=(!i || !std::isfinite(s.y[i-1]) || !std::isfinite(s.x[i-1])) &&
                                 (i+1==n || !std::isfinite(s.y[i+1]) || !std::isfinite(s.x[i+1]));
                if (alone) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(s.color);
                    p.drawEllipse(pt,2.6,2.6);
                }

                const double score=s.unit=="dB"?s.y[i]:std::abs(s.y[i]);
                if (!s.discrete && score > peakScore)
                {
                    peakScore = score;
                    peakIdx = i;
                }
            }
            QPen curvePen(s.color, s.dashed ? 1.75 : 1.95, s.dashed ? Qt::DashLine : Qt::SolidLine);
            p.setPen(curvePen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);

            if ((m_showPeakPins || s.showPeakPin) && peakIdx >= 0 && m_series.size() <= 4)
            {
                const double fx = MotionCurveTicks::fraction(s.x[peakIdx],xMin,xMax);
                const double fy = MotionCurveTicks::fraction(s.y[peakIdx],yMin,yMax);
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
            const double fx = MotionCurveTicks::fraction(m_cursorX,xMin,xMax);
            const int cx = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(QColor(232, 54, 68), 1.6));
            p.drawLine(cx, plotRect.top(), cx, plotRect.bottom());

            for (const auto& s : m_series)
            {
                if (s.ordered && !s.xy)
                {
                    const double yVal = CurveSampler::valueAt(s.x,s.y,m_cursorX,s.discrete);
                    if (!std::isfinite(yVal)) continue;
                    const double fy = MotionCurveTicks::fraction(yVal,yMin,yMax);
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

            const double hoverX = axisValue(xMin,xMax,double(m_hoverPos.x()-plotRect.left())/plotRect.width());
            QStringList tipLines;
            const double hoverY = axisValue(yMin,yMax,double(plotRect.bottom()-m_hoverPos.y())/plotRect.height());
            const int maxReadouts = std::min<int>(m_series.size(), 5);
            for (int si = 0; si < maxReadouts; ++si)
            {
                const auto& s = m_series[si];
                const int bestIdx = CurveSampler::nearest(s,hoverX,hoverY,plotRect.width()/(xMax-xMin),
                                                           plotRect.height()/(yMax-yMin));
                if (bestIdx < 0) continue;
                const double fx = MotionCurveTicks::fraction(s.x[bestIdx],xMin,xMax);
                const double fy = MotionCurveTicks::fraction(s.y[bestIdx],yMin,yMax);
                const QPointF pt(plotRect.left() + fx * plotRect.width(),
                                 plotRect.bottom() - fy * plotRect.height());
                p.setBrush(s.color);
                p.setPen(QPen(Qt::white, 1.0));
                p.drawEllipse(pt, 3.2, 3.2);

                const auto value = s.discrete ? MotionCurveTicks::stateLabel(s.y[bestIdx])
                                              : QString::number(s.y[bestIdx],'g',9);
                const auto pair = QStringLiteral("  (%1, %2)").arg(s.x[bestIdx],0,'g',9).arg(value);
                const int available = qBound(0,width()-24-p.fontMetrics().horizontalAdvance(pair),155);
                tipLines << p.fontMetrics().elidedText(s.title,Qt::ElideMiddle,available) + pair;
            }

            if (tipLines.isEmpty()) tipLines << QStringLiteral("当前范围无采样点");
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

            const QRect card(std::max(0,bx),std::max(0,by),boxW,boxH);
            p.setPen(QPen(gridCol, 1.0));
            p.setBrush(dark ? QColor(20, 26, 36, 228) : QColor(255, 255, 255, 236));
            p.drawRoundedRect(card, 4, 4);
            p.setPen(textCol);
            for (int i = 0; i < tipLines.size(); ++i)
                p.drawText(QRect(card.left() + 8, card.top() + 4 + i * lineH, boxW - 16, lineH),
                           Qt::AlignLeft | Qt::AlignVCenter, tipLines[i]);
        }
        p.restore();

        // 图例和横轴标题共用绘图区下方的独立一行，缩放时不遮盖曲线或读数卡片。
        p.setFont(axisTitleFont);
        p.setPen(textCol);
        const int footerY = plotRect.bottom()+24;
        const int titleWidth = qMin(plotRect.width()/3,p.fontMetrics().horizontalAdvance(m_xTitle)+6);
        p.drawText(QRect(plotRect.left(),footerY,titleWidth,18),Qt::AlignLeft|Qt::AlignVCenter,
                   p.fontMetrics().elidedText(m_xTitle,Qt::ElideMiddle,titleWidth));
        p.setFont(legendFont);
        const int available = qMax(0,plotRect.width()-titleWidth-8);
        const int total = m_series.size();
        int shown = qMin(total,available/94);
        const int more = shown < total ? p.fontMetrics().horizontalAdvance(QString("+%1").arg(total))+12 : 0;
        if (shown == 0 && available-more >= 52) shown = 1;
        const int slotWidth = shown ? qMin(230,(available-more)/shown) : 0;
        for (int i=0; i<shown; ++i) {
            const auto& series = m_series[i];
            const int lx = plotRect.right()-more-(shown-i)*slotWidth;
            p.setPen(QPen(series.color,2.3,series.dashed ? Qt::DashLine : Qt::SolidLine));
            p.drawLine(lx,footerY+9,lx+14,footerY+9);
            p.setPen(textCol);
            const auto text = p.fontMetrics().elidedText(series.title,Qt::ElideMiddle,slotWidth-24);
            p.drawText(QRect(lx+19,footerY,slotWidth-23,18),Qt::AlignLeft|Qt::AlignVCenter,text);
        }
        if (shown < total && available >= more)
            p.drawText(QRect(plotRect.right()-more,footerY,more,18),Qt::AlignRight|Qt::AlignVCenter,
                       QString("+%1").arg(total-shown));

        p.setFont(axisTitleFont);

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

        auto* topBar = new CurveToolRows(this);

        auto* chLbl = new QLabel(QStringLiteral("通道"), this);
        m_channelCombo = new CurveCombo(this);
        m_channelCombo->setObjectName(QStringLiteral("motionQuickCurveChannelCombo"));
        m_channelCombo->setEditable(true);
        m_channelCombo->setInsertPolicy(QComboBox::NoInsert);
        m_channelCombo->setToolTip(QStringLiteral("输入对象名、物理量或分量查找通道。可在曲线配置中分级选择。"));
        m_channelCombo->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_channelCombo->completer()->setFilterMode(Qt::MatchContains);
        m_channelCombo->completer()->setMaxVisibleItems(8);
        m_channelCombo->completer()->setCompletionMode(QCompleter::PopupCompletion);
        connect(m_channelCombo->lineEdit(), &QLineEdit::editingFinished, this, [this] {
            QTimer::singleShot(0, this, [this] {
                auto* edit = m_channelCombo->lineEdit();
                if (!edit || m_channelCombo->completer()->popup()->isVisible())
                    return;
                edit->setText(m_channelCombo->itemText(m_channelCombo->currentIndex()));
                edit->setCursorPosition(0);
            });
        });
        m_channelCombo->setMinimumWidth(180);
        m_channelCombo->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        chLbl->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
        m_channelCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

        const QString compactBtnCss = QStringLiteral("QPushButton { min-width: 0px; padding: 0 8px; }");

        m_btnAddOverlay = new QPushButton(QStringLiteral("+ 叠加"), this);
        m_btnAddOverlay->setObjectName("motionQuickCurveOverlay");
        m_btnAddOverlay->setToolTip(QStringLiteral("将当前下拉框选中的响应通道叠加至同屏对比"));
        m_btnAddOverlay->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnAddOverlay->setStyleSheet(compactBtnCss);

        m_modeCombo = new CurveCombo(this);
        m_modeCombo->setObjectName("motionQuickCurveMode");
        m_modeCombo->setMinimumWidth(QFontMetrics(m_modeCombo->font()).horizontalAdvance(QStringLiteral("功率谱密度 PSD")) +
                                     MxFunctions::UiMetrics::controlHeight() + 8);
        m_modeCombo->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_modeCombo->addItem(QStringLiteral("时程响应"),           static_cast<int>(SignalProcessMode::TimeDomain));
        m_modeCombo->addItem(QStringLiteral("FFT 幅值谱"),         static_cast<int>(SignalProcessMode::FftAmplitude));
        m_modeCombo->addItem(QStringLiteral("FFT 分贝谱 dB"),     static_cast<int>(SignalProcessMode::FftDb));
        m_modeCombo->addItem(QStringLiteral("功率谱密度 PSD"),     static_cast<int>(SignalProcessMode::Psd));
        m_modeCombo->addItem(QStringLiteral("一阶导数 dy/dt"),     static_cast<int>(SignalProcessMode::FirstDerivative));
        m_modeCombo->addItem(QStringLiteral("二阶导数 d²y/dt²"),   static_cast<int>(SignalProcessMode::SecondDerivative));
        m_modeCombo->addItem(QStringLiteral("累积积分 ∫y dt"),     static_cast<int>(SignalProcessMode::CumulativeIntegral));
        m_modeCombo->addItem(QStringLiteral("巴特沃斯低通滤波"),   static_cast<int>(SignalProcessMode::LowPassButterworth));
        m_modeCombo->addItem(QStringLiteral("移动平均"),       static_cast<int>(SignalProcessMode::MovingAverage));

        m_btnResetZoom = new QPushButton(QStringLiteral("重置视图"), this);
        m_btnResetZoom->setToolTip(QStringLiteral("恢复曲线自动全幅缩放，支持滚轮缩放、Shift+左键框选放大、右键拖拽平移与双击复位"));
        m_btnResetZoom->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnResetZoom->setStyleSheet(compactBtnCss);
        m_btnResetZoom->setEnabled(false);

        m_btnConfigPanel = new QPushButton(QStringLiteral("曲线配置…"), this);
        m_btnConfigPanel->setToolTip(QStringLiteral("打开结果响应曲线、信号处理、滤波与试验数据对比配置面板"));
        m_btnConfigPanel->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnConfigPanel->setStyleSheet(compactBtnCss);

        m_btnExportCsv = new QPushButton(QStringLiteral("导出 CSV"), this);
        m_btnExportCsv->setToolTip(QStringLiteral("将当前绘图窗中的全部可见曲线数据导出为 UTF-8 BOM CSV 文件"));
        m_btnExportCsv->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnExportCsv->setStyleSheet(compactBtnCss);

        m_btnExportImg = new QPushButton(QStringLiteral("导出图表"), this);
        m_btnExportImg->setToolTip(QStringLiteral("导出出版级 PNG / SVG 矢量图 / PDF 曲线图表"));
        m_btnExportImg->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnExportImg->setStyleSheet(compactBtnCss);

        m_statsLabel = new QLabel(QStringLiteral("就绪"), this);
        m_statsLabel->setObjectName("mxCurveReadout");
        m_statsLabel->setMinimumWidth(0);
        m_statsLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

        m_channelCaption=chLbl;
        topBar->channels->addWidget(chLbl);
        topBar->channels->addWidget(m_channelCombo, 1);
        topBar->channels->addWidget(m_btnAddOverlay);
        topBar->channels->addWidget(m_modeCombo);
        topBar->commands->addWidget(m_btnResetZoom);
        topBar->commands->addWidget(m_btnConfigPanel);
        topBar->commands->addWidget(m_btnExportCsv);
        topBar->commands->addWidget(m_btnExportImg);
        topBar->commands->addSpacing(6);
        topBar->commands->addWidget(m_statsLabel, 1);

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
            setSignalProcessMode(static_cast<SignalProcessMode>(m_modeCombo->currentData().toInt()));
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
            if (hasCableHistory() || (m_processMode == SignalProcessMode::TimeDomain && m_xAxisChannelIdx < 0))
                emit timeScrubRequested(xVal);
        });
    }

    void MxMotionPlotDockWidget::resetHistoryControls()
    {
        for (QWidget* w:QList<QWidget*>{m_channelCaption,m_channelCombo,m_btnAddOverlay,m_modeCombo,m_btnConfigPanel})
            w->setVisible(!hasCableHistory());
        m_canvas->resetZoomView();
    }

    bool MxMotionPlotDockWidget::displayCableHistory(const MxMotionExt::CableHistory* lines)
    {
        if (lines && !lines->valid()) return false;
        if (!lines && !hasCableHistory()) return true;
        m_inspection.clear();
        if (lines) for (int i=0;i<lines->titles.size();++i) {
            PlotSeriesData item;
            item.x=lines->times[i];item.y=lines->values[i];item.ordered=true;
            item.title=lines->titles[i];item.unit=lines->unit;item.color=lines->colors[i];
            m_inspection.append(std::move(item));
        }
        resetHistoryControls();
        rebuildActivePlot();
        return true;
    }

    void MxMotionPlotDockWidget::clearPlot()
    {
        if (hasCableHistory()) {m_inspection.clear();resetHistoryControls();}
        m_displayScenarioId=-1;
        m_recordedStep=0.;
        m_processingIssue.clear();
        m_targetIsState=false;
        m_targetStateText.clear();
        m_displayRun.clear();
        m_channels.clear();
        m_overlays.clear();
        m_renderedSeries.clear();
        m_allStats.clear();
        m_analysisTargetUid = -1;
        m_lastStats = {};
        m_lastFft = {};
        m_lastTestComp = {};
        m_channelCombo->clear();
        m_canvas->resetZoomView();
        m_canvas->setSeries({}, QStringLiteral("时间 / s"), QStringLiteral("幅值"));
        m_statsLabel->setText(QStringLiteral("暂无曲线数据"));
        m_statsLabel->setToolTip({});
        emit curvesUpdated();
    }

    void MxMotionPlotDockWidget::setResultData(
        const MotionOcc::RigidResult& result,
        const QString& hotspotTitle,
        const QString& hotspotUnit,
        const QVector<double>& hotspotTimes,
        const QVector<double>& hotspotValues)
    {
        if (hasCableHistory()) {m_inspection.clear();resetHistoryControls();}
        m_displayScenarioId=result.scenarioId;
        // 只使用本次求解的设置。可编辑方案、平均帧间隔和试验时标均不能替代。
        m_recordedStep=m_namedDoc ? m_namedDoc->entity("scenarios",result.scenarioId).value("stepSize").toDouble() : 0.;
        if (!std::isfinite(m_recordedStep) || m_recordedStep<=0.) m_recordedStep=0.;
        m_displayRun=result.runId;
        m_channels.clear();
        m_overlays.clear();
        m_xAxisChannelIdx = -1;
        m_analysisTargetUid = -1;
        m_targetSpectrum = false;
        m_lastTestComp = {};
        QSignalBlocker blk(m_channelCombo);
        m_channelCombo->clear();

        int colorIdx = 0;
        auto nextColor = [&]() -> QColor { return kCurvePalette[(colorIdx++) % 8]; };

        auto lookupEntityName = [this](const QString& col, int id, const QString& fallbackPrefix) -> QString {
            if (m_namedDoc)
            {
                const QJsonObject o = MotionOcc::resultEntity(*m_namedDoc,m_displayScenarioId,col,id);
                const QString n = o.value(QStringLiteral("name")).toString().trimmed();
                if (!n.isEmpty())
                    return n;
            }
            return QStringLiteral("%1 #%2").arg(fallbackPrefix).arg(col=="actions" ? id : id + 1);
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
                               const QColor& col = QColor(),const QString& source={}) {
            if (tVec.size() < 2 || tVec.size() != yVec.size())
                return;
            DiscoveredChannelInfo info;
            info.flatIndex     = m_channels.size();
            info.domainKey     = domKey;
            info.sourceType    = source.isEmpty() ? domKey : source;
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
        const auto& kDomainMap=resultDomainNames();
        // 旧曲线键后缀 _J 代表动作端。原始反力/力矩作用于基本体 J，关于 J 点。
        // 只使用本批结果的同一运动副和同一时间网格，不用当前编辑状态反推旧位置。
        using Raw=MotionOcc::ResultChannel;
        struct JointData {
            const Raw *i=nullptr,*j=nullptr,*force=nullptr;
            bool ambiguous=false;
        };
        QHash<int,JointData> jointData;
        for (const auto& v:result.channels) {
            if (v.sourceType!="joints" || (v.variable!="Position" && v.variable!="PositionJ"
                                          && v.variable!="ReactionForce")) continue;
            auto& set=jointData[v.sourceId];
            auto& slot=v.variable=="Position"?set.i:(v.variable=="PositionJ"?set.j:set.force);
            if (slot) set.ambiguous=true;
            slot=&v;
        }


        for (const auto& ch : result.channels)
        {
            const int comps = std::max(1, ch.components);
            const int nFrames = static_cast<int>(ch.values.size()) / comps;
            if (nFrames < 2 || nFrames > frameTimes.size() || ch.components<1 || ch.values.size()%std::size_t(comps)!=0)
                continue;

            QVector<double> tSub(nFrames);
            for (int f = 0; f < nFrames; ++f)
                tSub[f] = frameTimes[f];

            const auto domPair = kDomainMap.value(ch.sourceType, {ch.sourceType, ch.sourceType});
            const QString entName = lookupEntityName(ch.sourceType, ch.sourceId, domPair.second);
            const QString baseVar = resultVariableLabel(ch.sourceType,ch.variable);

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
                            ch.variable + compSuffix, baseVar + compSuffix, ch.unit, tSub, yVec,QColor(),ch.sourceType);
            }

            // 补齐三维矢量幅值及运动副动作端的全局分量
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
                            ch.variable + QStringLiteral(".Mag"), baseVar + QStringLiteral("幅值"), ch.unit, tSub, magVec,QColor(),ch.sourceType);

                if (ch.sourceType == QLatin1String("joints") &&
                    (ch.variable == QLatin1String("ReactionForce") || ch.variable == QLatin1String("ReactionTorque")))
                {
                    const bool moment=ch.variable=="ReactionTorque";
                    const auto d=jointData.value(ch.sourceId);
                    const auto matching=[&](const Raw* c,const QString& unit) {
                        return c && c->components==3 && c->unit==unit && c->values.size()==ch.values.size();
                    };
                    // 缺少任一力臂输入时不提供换点后的力矩，原始 J 端数据仍可查看。
                    if (moment && (d.ambiguous || ch.unit!=QStringLiteral("N·mm") || !matching(d.i,"mm") ||
                                   !matching(d.j,"mm") || !matching(d.force,"N"))) continue;
                    QVector<double> onI[3];
                    for (auto& column:onI) column.resize(nFrames);
                    QVector<double> magnitude(nFrames);
                    bool finite=true;
                    for (int f=0;f<nFrames && finite;++f) {
                        const auto base=std::size_t(f)*3;
                        for (int c=0;c<3;++c) {
                            double value=-ch.values[base+c];
                            if (moment) {
                                // M_I = -M_J + (p_I-p_J) × F_J，单位 N·mm。
                                const auto a=base+(c+1)%3,b=base+(c+2)%3;
                                value+=(d.i->values[a]-d.j->values[a])*d.force->values[b]
                                      -(d.i->values[b]-d.j->values[b])*d.force->values[a];
                            }
                            onI[c][f]=value;
                        }
                        magnitude[f]=std::hypot(onI[0][f],onI[1][f],onI[2][f]);
                        finite=std::isfinite(magnitude[f]);
                    }
                    if (!finite) continue;
                    const auto label=moment?QStringLiteral("全局系动作体反力矩"):QStringLiteral("全局系动作体反力");
                    constexpr const char* axes[]={".X",".Y",".Z",".Mag"};
                    for (int c=0;c<4;++c) {
                        const auto suffix=QString::fromLatin1(axes[c]);
                        pushChannel(domPair.first,domPair.second,ch.sourceId,entName,
                                    ch.variable+"_J"+suffix,label+(c==3?QStringLiteral("幅值"):suffix),
                                    ch.unit,tSub,c==3?magnitude:onI[c],QColor(),ch.sourceType);
                    }
                }
            }

            // 两类驱动都从求解结果读取机械输出功率，避免用当前装配轴重算历史数据。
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
                    if (j < f.joints.size() && f.joints[j].jointId==jid)
                    {
                        posY.push_back(f.joints[j].position);
                        spdY.push_back(f.joints[j].speed);
                    }
                }
                QString coordinateUnit, rateUnit;
                for (const auto& channel : result.channels) {
                    if (channel.sourceType != "joints" || channel.sourceId != jid) continue;
                    if (channel.variable == "Coordinate") coordinateUnit = channel.unit;
                    if (channel.variable == "Rate") rateUnit = channel.unit;
                }
                const auto type = m_namedDoc ? m_namedDoc->entity(QStringLiteral("joints"),jid).value("jointType").toString()
                                             : QString();
                const auto units = CurveSampler::jointUnits(coordinateUnit,rateUnit,type);
                pushChannel(QStringLiteral("joints"), QStringLiteral("运动副"), jid, jName,
                            QStringLiteral("JointCoord"), QStringLiteral("广义位移/转角"), units.position, frameTimes, posY);
                pushChannel(QStringLiteral("joints"), QStringLiteral("运动副"), jid, jName,
                            QStringLiteral("JointSpeed"), QStringLiteral("广义速度"), units.speed, frameTimes, spdY);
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
                // 不把缺帧或对象次序变化误解为原对象瞬时跳变。
                if (std::any_of(result.frames.cbegin(),result.frames.cend(),[&](const auto& f) {
                    return b>=f.bodies.size() || f.bodies[b].bodyId!=bid;
                })) continue;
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

                // 事件时刻可能打断规则步长。按各自的实际间隔求导，缺测和同时刻双值不生成导数。
                QVector<double> ax,ay,az,aMag;
                if (MotionTimeSeries::derivative(frameTimes,vx,ax)==MotionTimeSeries::Status::Ok &&
                    MotionTimeSeries::derivative(frameTimes,vy,ay)==MotionTimeSeries::Status::Ok &&
                    MotionTimeSeries::derivative(frameTimes,vz,az)==MotionTimeSeries::Status::Ok) {
                    aMag.reserve(nF);
                    for (int f=0;f<nF;++f) aMag.push_back(std::hypot(ax[f],ay[f],az[f]));
                } else { ax.clear();ay.clear();az.clear(); }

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
                    const QString mName = mo.value(QStringLiteral("name")).toString(QStringLiteral("标记点 #%1").arg(mid + 1));
                    auto series=[&](const QString& name)->const MotionOcc::ResultChannel* {
                        for(const auto& c:result.channels)
                            if(c.sourceType=="markers" && c.sourceId==mid && c.variable==name &&
                               c.components==3 && c.values.size()==3*result.frames.size()) return &c;
                        return nullptr;
                    };
                    const auto* p=series("Position"),*v=series("Velocity"),*a=series("Acceleration");
                    if(!p || !v || !a) continue;
                    QVector<double> mx(nF),my(nF),mz(nF),mdMag(nF),mvMag(nF),maMag(nF);
                    for(int i=0;i<nF;++i) {
                        mx[i]=p->values[3*i];my[i]=p->values[3*i+1];mz[i]=p->values[3*i+2];
                        auto mag=[&](const auto* channel) {
                            const auto* q=&channel->values[3*i];
                            return std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]);
                        };
                        mdMag[i]=std::hypot(mx[i]-mx[0],my[i]-my[0],mz[i]-mz[0]);
                        mvMag[i]=mag(v);maMag[i]=mag(a);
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
                const auto& config=m_curvePreferences ? *m_curvePreferences : *m_namedDoc;
                auto activeScObj=config.entity("scenarios",result.scenarioId);
                MotionOcc::syncActionCurveReferences(activeScObj);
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
                            {QStringLiteral("FlexibleCable"),     QStringLiteral("flexibleCables")},
                            {QStringLiteral("PulleyCable"),       QStringLiteral("pulleyCables")},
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

                        const auto domain = kDomainMap.value(srcType, {srcType, srcType});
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
                        if (varName == QLatin1String("Speed")) {
                            if (srcType == QLatin1String("joints")) varCandidates.prepend(QStringLiteral("Rate"));
                            varCandidates << QStringLiteral("JointSpeed");
                        }

                        for (const QString& vc : varCandidates)
                        {
                            for (int ci = 0; ci < m_channels.size(); ++ci)
                            {
                                const auto& ch = m_channels[ci];
                                if (ch.entityId == srcId && ch.sourceType == srcType &&
                                    ch.domainKey == domain.first &&
                                    (!kDomainMap.contains(srcType) || ch.domainLabel == domain.second) &&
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
                        if (firstComboIdx >= 0)
                        {
                            QSignalBlocker blkCombo(m_channelCombo);
                            m_channelCombo->setCurrentIndex(firstComboIdx);
                        }
                        if (xAxisReqId >= 0 && reqIdToChanIdx.contains(xAxisReqId))
                            setXAxisChannelIndex(reqIdToChanIdx.value(xAxisReqId));
                        restoredPresetCurves = true;
                    }
                    else
                    {
                        // 请求存在但本次未记录，不用无关通道代替此前选定的量。
                        rebuildActivePlot();
                        m_channelCombo->setCurrentIndex(-1);
                        m_statsLabel->setText(QStringLiteral("本次结果中没有已保存的通道"));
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
        if (hasCableHistory() || (m_processMode == SignalProcessMode::TimeDomain && m_xAxisChannelIdx < 0))
            m_canvas->setTimeCursor(timeSec, true);
    }

    void MxMotionPlotDockWidget::clearPlaybackCursor()
    {
        if (m_canvas)
            m_canvas->setTimeCursor(m_cursorTimeSec, false);
    }

    void MxMotionPlotDockWidget::setSpectrumMode(bool fftMode)
    {
        if (fftMode != isSpectrumMode())
            setSignalProcessMode(fftMode ? SignalProcessMode::FftAmplitude : SignalProcessMode::TimeDomain);
    }

    void MxMotionPlotDockWidget::setSignalProcessMode(SignalProcessMode mode, bool targetOnly)
    {
        m_processMode = mode;
        m_targetSpectrum = targetOnly && isSpectrumMode();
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

    void MxMotionPlotDockWidget::setRegularFramesOnly(bool enabled)
    {
        if(m_regularFramesOnly==enabled)return;
        m_regularFramesOnly=enabled;
        if(isSpectrumMode()) {m_canvas->resetZoomView();rebuildActivePlot();}
    }

    void MxMotionPlotDockWidget::setFilterParameters(double cutoffHz, int movingAvgWindow)
    {
        m_cutoffHz = cutoffHz;
        m_movingAvgWin = movingAvgWindow;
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
        const double lo = std::min(tStartSec, tEndSec), hi = std::max(tStartSec, tEndSec);
        if (m_timeWinEnabled != enabled || (enabled && (m_timeWinStart != lo || m_timeWinEnd != hi)))
            discardTestComparison();
        m_timeWinEnabled = enabled;
        m_timeWinStart = lo;
        m_timeWinEnd   = hi;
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
        if (m_overlays.size()==1) {
            const QSignalBlocker updating(m_channelCombo);
            m_channelCombo->setCurrentIndex(channelIdx);
            m_channelCombo->lineEdit()->setCursorPosition(0);
        }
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
        if (m_overlays[overlayIdx].isExternalTest)
            m_lastTestComp = {};
        const bool wasAxis = m_xAxisChannelIdx >= 0 && m_overlays[overlayIdx].channelIndex == m_xAxisChannelIdx;
        m_overlays.removeAt(overlayIdx);
        if (wasAxis && std::none_of(m_overlays.cbegin(), m_overlays.cend(), [this](const auto& other) {
                return other.channelIndex == m_xAxisChannelIdx;
            }))
            m_xAxisChannelIdx = -1;
        rebuildActivePlot();
        return true;
    }

    void MxMotionPlotDockWidget::clearOverlayCurves()
    {
        m_overlays.clear();
        m_xAxisChannelIdx = -1;
        m_lastTestComp = {};
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setAnalysisTargetUid(int uid)
    {
        if (uid == m_analysisTargetUid)
            return;
        const bool available = std::any_of(m_overlays.cbegin(), m_overlays.cend(), [&](const auto& ov) {
            return ov.uid == uid && ov.visible && !ov.isExternalTest && !isHorizontalSource(ov.channelIndex);
        });
        if (!available) return;
        m_analysisTargetUid = uid;
        discardTestComparison();
        rebuildActivePlot();
    }

    bool MxMotionPlotDockWidget::importAndCompareExternalCsv(const QString& csvFilePath,
                                                             int valueColumnIndex,
                                                             QString* outError)
    {
        if (m_targetIsState) {
            if(outError)*outError=QStringLiteral("动作状态不能用于连续测量值的试验对比。");
            return false;
        }
        QVector<double> refT, refY;
        QString refUnit;
        for (const auto& ov : m_overlays)
        {
            if (!ov.visible || ov.isExternalTest || ov.uid != m_analysisTargetUid || isHorizontalSource(ov.channelIndex))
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
        trimTimeWindow(refT, refY);
        if (refT.size() < 2)
        {
            if (outError) *outError = QStringLiteral("请先添加并显示至少一条仿真基准曲线后再关联试验数据。");
            return false;
        }

        const auto comp = MxMotionExt::MotionPostSignalAnalyzer::compareWithExternalCsv(
            refT, refY, csvFilePath, valueColumnIndex, outError, refUnit);
        if (!comp.valid)
            return false;

        // 试验时程与误差只对应本次导入使用的参考曲线和时间段。
        discardTestComparison();
        m_lastTestComp = comp;
        addCustomOverlaySeries(comp.seriesName,
                               comp.valueUnit, comp.expT, comp.expY, QColor(220, 38, 38), true, true);
        return true;
    }

    void MxMotionPlotDockWidget::clearExternalTestComparison()
    {
        discardTestComparison();
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::discardTestComparison()
    {
        m_lastTestComp = {};
        for (int i = m_overlays.size() - 1; i >= 0; --i)
        {
            if (m_overlays[i].isExternalTest)
                m_overlays.removeAt(i);
        }
    }

    void MxMotionPlotDockWidget::trimTimeWindow(QVector<double>& times, QVector<double>& values) const
    {
        const int count = qMin(times.size(), values.size());
        int begin = 0, end = count;
        if (m_timeWinEnabled && m_timeWinEnd > m_timeWinStart) {
            // 只容忍端点浮点舍入，不将相邻的短时事件补入显示区间。
            const double tolerance = 4.*std::numeric_limits<double>::epsilon();
            while (begin < end && (!std::isfinite(times[begin]) || times[begin] < m_timeWinStart - tolerance*std::abs(m_timeWinStart))) ++begin;
            while (end > begin && (!std::isfinite(times[end-1]) || times[end - 1] > m_timeWinEnd + tolerance*std::abs(m_timeWinEnd))) --end;
        }
        times = times.mid(begin, end - begin);
        values = values.mid(begin, end - begin);
    }

    void MxMotionPlotDockWidget::transformSingleSeries(
        const QVector<double>& inT, const QVector<double>& inY,
        const QString& baseTitle, const QString& baseUnit,
        const MxMotionExt::FftVibroAcousticResult& fft, QString& issue,
        QVector<double>& outX, QVector<double>& outY,
        QString& outTitle, QString& outUnit, QString& outXTitle) const
    {
        using namespace MotionTimeSeries;
        issue.clear();
        outTitle=baseTitle;
        outUnit=baseUnit;
        outXTitle=QStringLiteral("时间 / s");

        if (isSpectrumMode()) {
            if (!fft.valid) {issue=QStringLiteral("当前数据无法计算频谱。");return;}
            outX=fft.freqHz;
            outXTitle=QStringLiteral("频率 / Hz");
            if (m_processMode==SignalProcessMode::FftAmplitude) {
                outTitle+=QStringLiteral(" · 幅值谱");
                outY=fft.amplitude;
            } else if (m_processMode==SignalProcessMode::FftDb) {
                outTitle+=QStringLiteral(" · 分贝谱（基准 %1）").arg(fft.dbReference);
                outUnit=QStringLiteral("dB");
                outY=fft.levelDb;
            } else {
                outTitle+=QStringLiteral(" · 功率谱密度");
                outUnit=psdUnit(baseUnit);
                outY=fft.psd;
            }
            return;
        }
        if (m_processMode==SignalProcessMode::TimeDomain) {
            if (m_xAxisChannelIdx>=0 && m_xAxisChannelIdx<m_channels.size()) {
                const auto& xCh=m_channels[m_xAxisChannelIdx];
                const bool discrete=xCh.variableKey==QLatin1String("ActionState");
                outX.reserve(inT.size());
                for (const auto t:inT)
                    outX.push_back(CurveSampler::valueAt(xCh.t,xCh.y,t,discrete));
                outXTitle=xCh.label;
            } else outX=inT;
            outY=inY;
            return;
        }
        Status status=Status::TooShort;
        int minimumSamples=0;
        switch (m_processMode) {
        case SignalProcessMode::FirstDerivative:
        case SignalProcessMode::SecondDerivative: {
            const bool second=m_processMode==SignalProcessMode::SecondDerivative;
            status=derivative(inT,inY,outY,second);
            outTitle=(second?QStringLiteral("d²/dt² · "):QStringLiteral("d/dt · "))+baseTitle;
            outUnit=rateUnit(baseUnit,second?2:1);
            break;
        }
        case SignalProcessMode::CumulativeIntegral:
            status=integral(inT,inY,outY);
            outTitle=QStringLiteral("∫ %1 dt").arg(baseTitle);
            outUnit=integralUnit(baseUnit);
            break;
        case SignalProcessMode::LowPassButterworth:
            status=lowPass(inT,inY,m_cutoffHz,outY,&minimumSamples);
            outTitle+=QStringLiteral(" · 低通 %1 Hz").arg(m_cutoffHz,0,'g',8);
            break;
        case SignalProcessMode::MovingAverage:
            status=average(inT,inY,m_movingAvgWin,outY);
            outTitle+=QStringLiteral(" · 移动平均 %1 点").arg(m_movingAvgWin);
            break;
        default: break;
        }
        if (status!=Status::Ok) {
            if (status==Status::FilterSpan && minimumSamples)
                issue=QStringLiteral("低通滤波至少需要 %1 点，当前 %2 点。请扩大时段或调整截止频率。")
                    .arg(minimumSamples).arg(inY.size());
            else if (m_processMode==SignalProcessMode::MovingAverage && status==Status::TooShort)
                issue=QStringLiteral("平均窗口应为 2 至 %1 点。").arg(inY.size());
            else issue=diagnostic(status);
            return;
        }
        outX=inT;
    }

    void MxMotionPlotDockWidget::rebuildActivePlot()
    {
        m_renderedSeries.clear();
        m_allStats.clear();
        m_lastStats={};
        m_lastFft={};
        m_processingIssue.clear();
        m_targetIsState=false;
        m_targetStateText.clear();

        if (hasCableHistory()) {
            m_renderedXTitle="时间 / s";
            m_renderedYTitle=m_inspection.front().unit;
            m_renderedSeries=m_inspection;
            for (const auto& line:m_inspection) {
                const auto st=MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(line.x,line.y,line.title);
                if (st.sampleCount>0) m_allStats.push_back(st);
            }
            if (!m_allStats.isEmpty()) m_lastStats=m_allStats.front();
            m_canvas->setSeries(m_renderedSeries,m_renderedXTitle,m_renderedYTitle);
            m_canvas->setTimeCursor(m_cursorTimeSec,true);
            const auto& line=m_inspection.front();
            m_statsLabel->setText(line.title+" ("+line.unit+")");
            m_statsLabel->setToolTip(line.title+"\n"+QString::number(line.x.size())+" 个保存帧");
            emit curvesUpdated();
            return;
        }
        QString xAxisTitle=isSpectrumMode()?QStringLiteral("频率 / Hz"):QStringLiteral("时间 / s");
        QString yAxisTitle;
        int targetUid=-1;
        for (const auto& ov:m_overlays) {
            if (!ov.visible || ov.isExternalTest || isHorizontalSource(ov.channelIndex)) continue;
            if (targetUid<0 || ov.uid==m_analysisTargetUid) targetUid=ov.uid;
        }
        if (targetUid!=m_analysisTargetUid) {
            m_analysisTargetUid=targetUid;
            discardTestComparison();
        }

        // 保留目标曲线的诊断。部分叠加曲线不能变换时，不能将另一条曲线的结果作为目标读数。
        QStringList failures;
        for (const auto& ov:m_overlays) {
            if (!ov.visible || isHorizontalSource(ov.channelIndex)) continue;
            const bool target=ov.uid==targetUid;
            const auto* ch=ov.channelIndex>=0 && ov.channelIndex<m_channels.size()?&m_channels[ov.channelIndex]:nullptr;
            const bool discrete=ch && ch->variableKey==QLatin1String("ActionState");
            if (target) m_targetIsState=discrete;
            const auto reject=[&](const QString& reason) {
                if (target) m_processingIssue=reason;
                failures.push_back(ov.title+QStringLiteral("　")+reason);
            };
            QVector<double> t=ch?ch->t:ov.customX;
            QVector<double> y=ch?ch->y:ov.customY;
            const auto unit=ov.unit.isEmpty() && ch?ch->unit:ov.unit;
            if (t.size()!=y.size()) {
                reject(MotionTimeSeries::diagnostic(MotionTimeSeries::Status::SizeMismatch));
                continue;
            }
            trimTimeWindow(t,y);
            if (t.isEmpty()) {
                reject(QStringLiteral("当前时段没有采样点。"));
                continue;
            }
            if (discrete && target) {
                int changes=0;
                for (int i=1;i<y.size();++i) if(y[i]!=y[i-1])++changes;
                m_targetStateText=QStringLiteral("动作状态    末帧 %1    切换 %2 次")
                    .arg(MotionCurveTicks::stateLabel(y.back())).arg(changes);
            }
            if (!discrete && (isSpectrumMode() || m_processMode==SignalProcessMode::TimeDomain)) {
                const auto st=MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(t,y,ov.title);
                if (st.sampleCount>0)m_allStats.push_back(st);
                if (target)m_lastStats=st;
            }
            if (m_targetSpectrum && !target) continue;
            if (discrete && m_processMode!=SignalProcessMode::TimeDomain) {
                reject(QStringLiteral("动作状态只支持时域查看，请选择连续物理量。"));
                continue;
            }
            // 统计采用试验有效行，绘图和处理采用原始列。在选定区间内遇到缺测时断线。
            if (ov.isExternalTest && m_lastTestComp.valid && m_lastTestComp.rawY.size()!=m_lastTestComp.expY.size()) {
                t=m_lastTestComp.rawT;
                y=m_lastTestComp.rawY;
                trimTimeWindow(t,y);
            }
            MxMotionExt::FftVibroAcousticResult fft;
            QString issue;
            if (isSpectrumMode()) {
                if (m_regularFramesOnly && (!ch || !(m_recordedStep>0.) || ch->variableKey=="Hotspot")) {
                    reject(QStringLiteral("仅常规帧需要本次求解的输出步长。请使用全部采样点。"));
                    continue;
                }
                MxMotionExt::MotionSpectrum::Options settings;
                settings.window=static_cast<int>(m_fftWindow);
                settings.regularOnly=m_regularFramesOnly;
                settings.step=m_recordedStep;
                fft=MxMotionExt::MotionSpectrum::evaluate(t,y,ov.title,unit,settings,&issue);
                if (!fft.valid) {
                    reject(issue.isEmpty()?QStringLiteral("当前时段无法计算频谱。"):issue);
                    continue;
                }
                if (target)m_lastFft=fft;
            }

            PlotSeriesData series;
            QString horizontal;
            transformSingleSeries(t,y,ov.title,unit,fft,issue,series.x,series.y,series.title,series.unit,horizontal);
            if (!issue.isEmpty()) {reject(issue);continue;}
            if (series.x.isEmpty()) continue;
            if (!isSpectrumMode() && m_processMode!=SignalProcessMode::TimeDomain) {
                const auto st=MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(series.x,series.y,series.title);
                if (st.sampleCount>0)m_allStats.push_back(st);
                if (target)m_lastStats=st;
            }
            series.color=ov.color;
            series.dashed=ov.dashed;
            series.xy=m_processMode==SignalProcessMode::TimeDomain && m_xAxisChannelIdx>=0;
            series.isExternalTest=ov.isExternalTest && !isSpectrumMode();
            series.discrete=discrete;
            series.ordered=!series.xy && std::all_of(series.x.cbegin(),series.x.cend(),[](double x){return std::isfinite(x);})
                         && std::is_sorted(series.x.cbegin(),series.x.cend());
            const auto axisUnit=discrete?QStringLiteral("动作状态"):(series.unit.isEmpty()?QStringLiteral("响应幅值"):series.unit);
            if (yAxisTitle.isEmpty()) yAxisTitle=axisUnit;
            else if (yAxisTitle!=axisUnit) yAxisTitle=QStringLiteral("多物理量叠加");
            xAxisTitle=horizontal;
            m_renderedSeries.push_back(std::move(series));
        }

        m_renderedXTitle=xAxisTitle;
        m_renderedYTitle=yAxisTitle.isEmpty()?QStringLiteral("幅值"):yAxisTitle;
        m_canvas->setSeries(m_renderedSeries,m_renderedXTitle,m_renderedYTitle);
        const bool time=m_processMode==SignalProcessMode::TimeDomain && m_xAxisChannelIdx<0;
        m_canvas->setTimeCursor(m_cursorTimeSec,time && !m_renderedSeries.isEmpty());
        const bool comparing=time && m_lastTestComp.valid && std::any_of(m_renderedSeries.cbegin(),m_renderedSeries.cend(),
            [](const auto& item){return item.isExternalTest;});
        QString shortText,detail;
        if (!m_processingIssue.isEmpty()) {
            shortText=m_processingIssue;
        } else if (m_renderedSeries.isEmpty()) {
            shortText=isHorizontalSource(m_xAxisChannelIdx)?QStringLiteral("请选择纵轴曲线"):QStringLiteral("暂无可见曲线");
        } else if (m_targetIsState) {
            shortText=m_targetStateText;
        } else if (comparing) {
            const auto& c=m_lastTestComp;
            const auto unit=c.valueUnit.isEmpty()?QString():QStringLiteral(" ")+c.valueUnit;
            const auto r=std::isfinite(c.correlationR)?QString::number(c.correlationR,'f',4):QStringLiteral("未定义");
            shortText=QStringLiteral("实测 %1 点   RMSE %2   最大偏差 %3   R %4")
                .arg(c.overlapSamples).arg(QString::number(c.rmse,'g',4)+unit,QString::number(c.maxAbsError,'g',4)+unit,r);
            detail=c.summaryLine();
        } else if (isSpectrumMode()) {
            shortText=MxMotionExt::MotionSpectrum::concise(m_lastFft).section('\n',0,0);
            detail=m_lastFft.summaryLine();
        } else if (m_lastStats.sampleCount>0) {
            const auto limits=MotionCurveTicks::labels(m_lastStats.minVal,m_lastStats.maxVal,1);
            shortText=QStringLiteral("%1 条曲线    目标极值 [%2, %3]    RMS %4    峰峰值 %5")
                .arg(m_renderedSeries.size()).arg(limits.first(),limits.last())
                .arg(m_lastStats.rmsVal,0,'g',5).arg(m_lastStats.peakToPeak,0,'g',5);
        }
        if (!failures.isEmpty() && m_processingIssue.isEmpty()) {
            const auto why=failures.join('\n');
            const auto prefix=why.contains(QStringLiteral("缺测"))?QStringLiteral("存在缺测"):QStringLiteral("部分曲线不可用");
            shortText=prefix+QStringLiteral("    ")+shortText;
        }
        if (detail.isEmpty()) detail=shortText;
        if (!failures.isEmpty()) detail+="\n"+failures.join('\n');
        m_statsLabel->setText(shortText);
        m_statsLabel->setToolTip(detail);
        emit curvesUpdated();
    }

    bool MxMotionPlotDockWidget::exportCurrentCsv(const QString& filePath,
                                                  QString* outError,
                                                  double resampleStepSec,
                                                  int skipSamples) const
    {
        if (outError) outError->clear();
        if (m_renderedSeries.isEmpty())
        {
            if (outError) *outError = QStringLiteral("当前没有可导出的可见曲线");
            return false;
        }
        QSaveFile f(filePath);
        if (!f.open(QIODevice::WriteOnly))
        {
            if (outError) *outError = QStringLiteral("无法写入文件: %1").arg(filePath);
            return false;
        }
        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        ts.setGenerateByteOrderMark(true);
        const auto sep = filePath.endsWith(QStringLiteral(".txt"),Qt::CaseInsensitive) ? QLatin1Char('\t') : QLatin1Char(',');
        if (!CurveSampler::writeCsv(ts,m_renderedSeries,m_renderedXTitle,sep,
                                    isSpectrumMode() ? 0. : resampleStepSec,skipSamples,outError))
            return false;
        ts.flush();
        if (ts.status() != QTextStream::Ok || !f.commit()) {
            if (outError) *outError = QStringLiteral("写入文件失败: %1").arg(filePath);
            return false;
        }
        return true;
    }

    MxMotionExt::PublicationCurveSeries MxMotionPlotDockWidget::buildPublicationSeries() const
    {
        MxMotionExt::PublicationCurveSeries pub;
        pub.chartTitle = hasCableHistory()?QStringLiteral("线缆时程"):isSpectrumMode()
            ? QStringLiteral("多体系统频域响应分析")
            : QStringLiteral("多体系统响应曲线");
        pub.xAxisTitle = m_renderedXTitle.isEmpty() ? QStringLiteral("时间 / s") : m_renderedXTitle;
        pub.yAxisTitle = m_renderedYTitle.isEmpty() ? QStringLiteral("响应幅值") : m_renderedYTitle;
        pub.showPeakAnnotations = m_canvas ? m_canvas->showPeakAnnotations() : true;
        for (const auto& s : m_renderedSeries)
        {
            pub.xs.push_back(s.x);
            pub.ys.push_back(s.y);
            pub.actionStates.push_back(s.discrete && !s.xy);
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
