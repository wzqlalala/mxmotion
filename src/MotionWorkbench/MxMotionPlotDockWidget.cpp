#include "MotionWorkbench/MxMotionPlotDockWidget.h"

#include "UiPalette.h"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionUi
{
    namespace
    {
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

        QString localizeChannelLabel(const MotionOcc::ResultChannel& ch, int compIdx)
        {
            static const QMap<QString, QString> kSrcNames{
                {QStringLiteral("bodies"), QStringLiteral("运动体")},
                {QStringLiteral("joints"), QStringLiteral("运动副")},
                {QStringLiteral("drives"), QStringLiteral("驱动")},
                {QStringLiteral("springs"), QStringLiteral("弹簧")},
                {QStringLiteral("contacts"), QStringLiteral("接触对")},
                {QStringLiteral("sensors"), QStringLiteral("传感器")},
                {QStringLiteral("controllers"), QStringLiteral("PID控制器")},
                {QStringLiteral("hydraulicCylinders"), QStringLiteral("液压缸")},
                {QStringLiteral("hydraulicMotors"), QStringLiteral("液压马达")},
                {QStringLiteral("hydraulicNodes"), QStringLiteral("液压节点")},
                {QStringLiteral("electricMotors"), QStringLiteral("伺服电机")},
                {QStringLiteral("ehaActuators"), QStringLiteral("电液EHA")},
                {QStringLiteral("emaActuators"), QStringLiteral("机电EMA")}
            };
            static const QMap<QString, QString> kVarNames{
                {QStringLiteral("Position"), QStringLiteral("质心位置")},
                {QStringLiteral("Velocity"), QStringLiteral("线速度")},
                {QStringLiteral("Acceleration"), QStringLiteral("线加速度")},
                {QStringLiteral("AngularVelocity"), QStringLiteral("角速度")},
                {QStringLiteral("Coordinate"), QStringLiteral("广义位移/转角")},
                {QStringLiteral("Speed"), QStringLiteral("运动副速度")},
                {QStringLiteral("ReactionForce"), QStringLiteral("约束反力")},
                {QStringLiteral("ReactionTorque"), QStringLiteral("约束反力矩")},
                {QStringLiteral("ActuationForce"), QStringLiteral("驱动力/力矩")},
                {QStringLiteral("SpringForce"), QStringLiteral("弹簧力")},
                {QStringLiteral("NormalForce"), QStringLiteral("接触法向力")},
                {QStringLiteral("Pressure"), QStringLiteral("腔室压力")},
                {QStringLiteral("CylinderForce"), QStringLiteral("液压缸推力")},
                {QStringLiteral("Output"), QStringLiteral("控制输出")}
            };

            const QString src = kSrcNames.value(ch.sourceType, ch.sourceType);
            const QString var = kVarNames.value(ch.variable, ch.variable);
            QString compSuffix;
            if (ch.components == 3)
            {
                const char* axes[3] = {".X", ".Y", ".Z"};
                compSuffix = QString::fromLatin1(axes[std::clamp(compIdx, 0, 2)]);
            }
            else if (ch.components > 1)
            {
                compSuffix = QStringLiteral("[%1]").arg(compIdx + 1);
            }
            const QString unitPart = ch.unit.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(ch.unit);
            return QStringLiteral("%1 #%2 · %3%4%5").arg(src).arg(ch.sourceId + 1).arg(var, compSuffix, unitPart);
        }
    }

    MxScientificPlotCanvas::MxScientificPlotCanvas(QWidget* parent)
        : QWidget(parent)
    {
        setMinimumHeight(175);
        setMouseTracking(true);
    }

    void MxScientificPlotCanvas::setSeries(const QVector<PlotSeriesData>& series,
                                           const QString& xAxisTitle,
                                           const QString& yAxisTitle)
    {
        m_series = series;
        m_xTitle = xAxisTitle;
        m_yTitle = yAxisTitle;
        update();
    }

    void MxScientificPlotCanvas::setTimeCursor(double timeSec, bool visible)
    {
        m_cursorX = timeSec;
        m_showCursor = visible;
        update();
    }

    void MxScientificPlotCanvas::handleScrubAt(int px)
    {
        if (m_series.isEmpty() || m_series.front().x.size() < 2)
            return;
        const int leftPad = 68;
        const int rightPad = 18;
        const int plotW = std::max(10, width() - leftPad - rightPad);
        const double xMin = m_series.front().x.front();
        const double xMax = m_series.front().x.back();
        if (xMax <= xMin)
            return;
        const double ratio = std::clamp(static_cast<double>(px - leftPad) / static_cast<double>(plotW), 0.0, 1.0);
        emit cursorScrubRequested(xMin + ratio * (xMax - xMin));
    }

    void MxScientificPlotCanvas::mousePressEvent(QMouseEvent* ev)
    {
        if (ev->button() == Qt::LeftButton && m_showCursor)
            handleScrubAt(ev->pos().x());
        QWidget::mousePressEvent(ev);
    }

    void MxScientificPlotCanvas::mouseMoveEvent(QMouseEvent* ev)
    {
        if ((ev->buttons() & Qt::LeftButton) && m_showCursor)
            handleScrubAt(ev->pos().x());
        QWidget::mouseMoveEvent(ev);
    }

    void MxScientificPlotCanvas::paintEvent(QPaintEvent* /*ev*/)
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

        const bool dark = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);
        const QColor bgCol   = dark ? QColor(32, 39, 49)   : QColor(255, 255, 255);
        const QColor plotBg  = dark ? QColor(26, 32, 41)   : QColor(249, 251, 254);
        const QColor gridCol = dark ? QColor(58, 70, 86)   : QColor(225, 232, 240);
        const QColor axisCol = dark ? QColor(140, 156, 178): QColor(112, 126, 144);
        const QColor textCol = dark ? QColor(222, 230, 242): QColor(48, 58, 72);

        p.fillRect(rect(), bgCol);

        const int leftPad = 68;
        const int rightPad = 26;
        const int topPad = 14;
        const int bottomPad = 40;
        const QRect plotRect(leftPad, topPad,
                             std::max(40, width() - leftPad - rightPad),
                             std::max(40, height() - topPad - bottomPad));

        p.fillRect(plotRect, plotBg);
        p.setPen(QPen(gridCol, 1.0));
        p.drawRect(plotRect);

        QFont font(QStringLiteral("Microsoft YaHei"));
        font.setPixelSize(11);
        p.setFont(font);

        if (m_series.isEmpty() || m_series.front().x.isEmpty())
        {
            p.setPen(axisCol);
            p.drawText(plotRect, Qt::AlignCenter, QStringLiteral("完成多体动力学/运动学求解后在此显示同步时程响应与 FFT 频谱曲线"));
            return;
        }

        double xMin = std::numeric_limits<double>::max();
        double xMax = std::numeric_limits<double>::lowest();
        double yMin = std::numeric_limits<double>::max();
        double yMax = std::numeric_limits<double>::lowest();

        for (const auto& s : m_series)
        {
            const int n = std::min(s.x.size(), s.y.size());
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i]))
                    continue;
                xMin = std::min(xMin, s.x[i]);
                xMax = std::max(xMax, s.x[i]);
                yMin = std::min(yMin, s.y[i]);
                yMax = std::max(yMax, s.y[i]);
            }
        }
        if (xMin >= xMax) { xMin -= 0.5; xMax += 0.5; }
        if (std::abs(yMax - yMin) < 1.0e-9)
        {
            const double pad = std::max(1.0, std::abs(yMax) * 0.1);
            yMin -= pad;
            yMax += pad;
        }
        else
        {
            const double pad = (yMax - yMin) * 0.08;
            yMin -= pad;
            yMax += pad;
        }

        const int xTicks = 5;
        const int yTicks = 4;
        for (int i = 0; i <= xTicks; ++i)
        {
            const double fx = static_cast<double>(i) / static_cast<double>(xTicks);
            const int px = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(px, plotRect.top(), px, plotRect.bottom());

            p.setPen(textCol);
            const double xv = xMin + fx * (xMax - xMin);
            p.drawText(QRect(px - 34, plotRect.bottom() + 4, 68, 18), Qt::AlignCenter, formatAxisNumber(xv));
        }

        for (int j = 0; j <= yTicks; ++j)
        {
            const double fy = static_cast<double>(j) / static_cast<double>(yTicks);
            const int py = plotRect.bottom() - static_cast<int>(std::lround(fy * plotRect.height()));
            p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
            p.drawLine(plotRect.left(), py, plotRect.right(), py);

            p.setPen(textCol);
            const double yv = yMin + fy * (yMax - yMin);
            p.drawText(QRect(4, py - 9, leftPad - 8, 18), Qt::AlignRight | Qt::AlignVCenter, formatAxisNumber(yv));
        }

        // 零基准线
        if (yMin < 0.0 && yMax > 0.0)
        {
            const double f0 = (0.0 - yMin) / (yMax - yMin);
            const int py0 = plotRect.bottom() - static_cast<int>(std::lround(f0 * plotRect.height()));
            p.setPen(QPen(axisCol, 1.0, Qt::DashLine));
            p.drawLine(plotRect.left(), py0, plotRect.right(), py0);
        }

        // 绘制平滑抗锯齿曲线
        p.save();
        p.setClipRect(plotRect);
        for (const auto& s : m_series)
        {
            const int n = std::min(s.x.size(), s.y.size());
            if (n < 2)
                continue;
            QPainterPath path;
            bool started = false;
            for (int i = 0; i < n; ++i)
            {
                const double fx = (s.x[i] - xMin) / (xMax - xMin);
                const double fy = (s.y[i] - yMin) / (yMax - yMin);
                const QPointF pt(plotRect.left() + fx * plotRect.width(),
                                 plotRect.bottom() - fy * plotRect.height());
                if (!started)
                {
                    path.moveTo(pt);
                    started = true;
                }
                else
                {
                    path.lineTo(pt);
                }
            }
            p.setPen(QPen(s.color, 1.85));
            p.drawPath(path);
        }

        // 同步三维动画回放红线游标
        if (m_showCursor && m_cursorX >= xMin && m_cursorX <= xMax)
        {
            const double fx = (m_cursorX - xMin) / (xMax - xMin);
            const int cx = plotRect.left() + static_cast<int>(std::lround(fx * plotRect.width()));
            p.setPen(QPen(QColor(232, 54, 68), 1.6));
            p.drawLine(cx, plotRect.top(), cx, plotRect.bottom());

            // 交点亮圆点
            const auto& s0 = m_series.front();
            const int n0 = std::min(s0.x.size(), s0.y.size());
            if (n0 >= 2)
            {
                auto it = std::lower_bound(s0.x.begin(), s0.x.begin() + n0, m_cursorX);
                const int idx = std::clamp(static_cast<int>(it - s0.x.begin()), 0, n0 - 1);
                const double fy = (s0.y[idx] - yMin) / (yMax - yMin);
                const QPointF dot(cx, plotRect.bottom() - fy * plotRect.height());
                p.setBrush(QColor(232, 54, 68));
                p.setPen(QPen(Qt::white, 1.2));
                p.drawEllipse(dot, 3.8, 3.8);
            }
        }
        p.restore();

        // 右上角曲线图例条
        int lx = plotRect.right() - 10;
        for (int si = m_series.size() - 1; si >= 0; --si)
        {
            const QString& t = m_series[si].title;
            const int tw = p.fontMetrics().horizontalAdvance(t);
            lx -= (tw + 22);
            if (lx < plotRect.left() + 8)
                break;
            p.setPen(QPen(m_series[si].color, 2.4));
            p.drawLine(lx, plotRect.top() + 11, lx + 14, plotRect.top() + 11);
            p.setPen(textCol);
            p.drawText(lx + 18, plotRect.top() + 15, t);
            lx -= 12;
        }

        p.setPen(axisCol);
        p.drawText(QRect(plotRect.left(), plotRect.bottom() + 22, plotRect.width(), 16),
                   Qt::AlignCenter, m_xTitle);
    }

    MxMotionPlotDockWidget::MxMotionPlotDockWidget(QWidget* parent)
        : QWidget(parent)
    {
        setProperty("mxSurface", true);
        auto* rootLay = new QVBoxLayout(this);
        rootLay->setContentsMargins(8, 4, 8, 4);
        rootLay->setSpacing(4);

        auto* topBar = new QHBoxLayout();
        topBar->setSpacing(6);

        auto* chLbl = new QLabel(QStringLiteral("响应通道:"), this);
        m_channelCombo = new QComboBox(this);
        m_channelCombo->setMinimumWidth(260);

        m_btnTimeMode = new QPushButton(QStringLiteral("时程响应"), this);
        m_btnFftMode  = new QPushButton(QStringLiteral("FFT 频谱"), this);
        m_btnExportCsv = new QPushButton(QStringLiteral("导出 CSV"), this);
        m_btnTimeMode->setCheckable(true);
        m_btnFftMode->setCheckable(true);
        m_btnTimeMode->setChecked(true);
        m_btnTimeMode->setFixedHeight(23);
        m_btnFftMode->setFixedHeight(23);
        m_btnExportCsv->setFixedHeight(23);

        m_statsLabel = new QLabel(QStringLiteral("就绪"), this);

        topBar->addWidget(chLbl);
        topBar->addWidget(m_channelCombo, 1);
        topBar->addWidget(m_btnTimeMode);
        topBar->addWidget(m_btnFftMode);
        topBar->addWidget(m_btnExportCsv);
        topBar->addSpacing(8);
        topBar->addWidget(m_statsLabel, 1);

        m_canvas = new MxScientificPlotCanvas(this);
        rootLay->addLayout(topBar);
        rootLay->addWidget(m_canvas, 1);

        connect(m_channelCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
            rebuildActivePlot();
        });
        connect(m_btnTimeMode, &QPushButton::clicked, this, [this] { setSpectrumMode(false); });
        connect(m_btnFftMode,  &QPushButton::clicked, this, [this] { setSpectrumMode(true); });
        connect(m_btnExportCsv, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出结果曲线 CSV"), QStringLiteral("motion_curve.csv"),
                QStringLiteral("CSV 数据 (*.csv)"));
            if (!path.isEmpty())
                exportCurrentCsv(path);
        });
        connect(m_canvas, &MxScientificPlotCanvas::cursorScrubRequested, this, [this](double xVal) {
            if (!m_fftMode)
                emit timeScrubRequested(xVal);
        });
    }

    void MxMotionPlotDockWidget::clearPlot()
    {
        m_channels.clear();
        m_channelCombo->clear();
        m_canvas->setSeries({}, QStringLiteral("时间 (s)"), QStringLiteral("幅值"));
        m_statsLabel->setText(QStringLiteral("暂无曲线数据"));
    }

    void MxMotionPlotDockWidget::setResultData(
        const MotionOcc::RigidResult& result,
        const QString& hotspotTitle,
        const QString& hotspotUnit,
        const QVector<double>& hotspotTimes,
        const QVector<double>& hotspotValues)
    {
        m_channels.clear();
        m_channelCombo->blockSignals(true);
        m_channelCombo->clear();

        static const QColor kPalette[] = {
            QColor(24, 132, 242),
            QColor(226, 66, 58),
            QColor(34, 172, 104),
            QColor(232, 138, 24),
            QColor(138, 78, 222)
        };
        int colorIdx = 0;

        // 若存在柔性体峰值动应力热点时程，置顶作为首条关键工程曲线！
        if (!hotspotTitle.isEmpty() && hotspotTimes.size() >= 2 && hotspotTimes.size() == hotspotValues.size())
        {
            ChannelEntry hot;
            hot.label = QStringLiteral("%1 (%2)").arg(hotspotTitle, hotspotUnit);
            hot.unit  = hotspotUnit;
            hot.t     = hotspotTimes;
            hot.y     = hotspotValues;
            hot.color = QColor(220, 42, 62);
            m_channels.push_back(hot);
            m_channelCombo->addItem(hot.label);
        }

        QVector<double> frameTimes;
        frameTimes.reserve(static_cast<int>(result.frames.size()));
        for (const auto& f : result.frames)
            frameTimes.push_back(f.seconds);

        // 1. 提取原生全通道结果 (运动副反力、驱动输出、弹簧力、接触力、液压压力、电机转矩、传感器、PID)
        for (const auto& ch : result.channels)
        {
            const int comps = std::max(1, ch.components);
            const int nFrames = static_cast<int>(ch.values.size()) / comps;
            if (nFrames < 2 || nFrames > frameTimes.size())
                continue;

            QVector<double> tSub;
            tSub.reserve(nFrames);
            for (int f = 0; f < nFrames; ++f)
                tSub.push_back(frameTimes[f]);

            for (int c = 0; c < comps; ++c)
            {
                ChannelEntry entry;
                entry.label = localizeChannelLabel(ch, c);
                entry.unit  = ch.unit;
                entry.t     = tSub;
                entry.y.reserve(nFrames);
                for (int f = 0; f < nFrames; ++f)
                    entry.y.push_back(ch.values[static_cast<std::size_t>(f * comps + c)]);
                entry.color = kPalette[(colorIdx++) % 5];
                m_channels.push_back(std::move(entry));
                m_channelCombo->addItem(m_channels.back().label);
            }
        }

        // 2. 提取运动副广义坐标与速度时程
        if (!result.frames.empty())
        {
            for (std::size_t j = 0; j < result.frames.front().joints.size(); ++j)
            {
                const int jid = result.frames.front().joints[j].jointId;
                ChannelEntry posCh, spdCh;
                posCh.label = QStringLiteral("运动副 #%1 · 广义位移/转角").arg(jid + 1);
                posCh.unit  = QStringLiteral("deg/mm");
                posCh.t     = frameTimes;
                posCh.color = kPalette[(colorIdx++) % 5];

                spdCh.label = QStringLiteral("运动副 #%1 · 广义速度").arg(jid + 1);
                spdCh.unit  = QStringLiteral("deg/s");
                spdCh.t     = frameTimes;
                spdCh.color = kPalette[(colorIdx++) % 5];

                for (const auto& f : result.frames)
                {
                    if (j < f.joints.size())
                    {
                        posCh.y.push_back(f.joints[j].position);
                        spdCh.y.push_back(f.joints[j].speed);
                    }
                }
                if (posCh.y.size() == frameTimes.size())
                {
                    m_channels.push_back(std::move(posCh));
                    m_channelCombo->addItem(m_channels.back().label);
                    m_channels.push_back(std::move(spdCh));
                    m_channelCombo->addItem(m_channels.back().label);
                }
            }

            // 3. 提取活动运动体质心位移与线速度幅值
            for (std::size_t b = 0; b < result.frames.front().bodies.size(); ++b)
            {
                const int bid = result.frames.front().bodies[b].bodyId;
                const auto p0 = result.frames.front().bodies[b].positionMm;
                double maxDisp = 0.0;
                ChannelEntry dispCh, velCh;
                dispCh.label = QStringLiteral("运动体 #%1 · 质心位移幅值 (mm)").arg(bid + 1);
                dispCh.unit  = QStringLiteral("mm");
                dispCh.t     = frameTimes;
                dispCh.color = kPalette[(colorIdx++) % 5];

                velCh.label  = QStringLiteral("运动体 #%1 · 质心速度幅值 (mm/s)").arg(bid + 1);
                velCh.unit   = QStringLiteral("mm/s");
                velCh.t      = frameTimes;
                velCh.color  = kPalette[(colorIdx++) % 5];

                for (const auto& f : result.frames)
                {
                    if (b < f.bodies.size())
                    {
                        const auto& bs = f.bodies[b];
                        const double d = std::hypot(bs.positionMm[0] - p0[0],
                                         std::hypot(bs.positionMm[1] - p0[1], bs.positionMm[2] - p0[2]));
                        const double v = std::hypot(bs.velocityMmS[0],
                                         std::hypot(bs.velocityMmS[1], bs.velocityMmS[2]));
                        maxDisp = std::max(maxDisp, d);
                        dispCh.y.push_back(d);
                        velCh.y.push_back(v);
                    }
                }
                if (maxDisp > 1.0e-5 && dispCh.y.size() == frameTimes.size())
                {
                    m_channels.push_back(std::move(dispCh));
                    m_channelCombo->addItem(m_channels.back().label);
                    m_channels.push_back(std::move(velCh));
                    m_channelCombo->addItem(m_channels.back().label);
                }
            }
        }

        m_channelCombo->blockSignals(false);
        if (!m_channels.isEmpty())
            m_channelCombo->setCurrentIndex(0);
        rebuildActivePlot();
    }

    void MxMotionPlotDockWidget::setPlaybackCursorTime(double timeSec)
    {
        m_cursorTimeSec = timeSec;
        if (!m_fftMode)
            m_canvas->setTimeCursor(timeSec, true);
    }

    void MxMotionPlotDockWidget::setSpectrumMode(bool fftMode)
    {
        m_fftMode = fftMode;
        m_btnTimeMode->setChecked(!fftMode);
        m_btnFftMode->setChecked(fftMode);
        rebuildActivePlot();
    }

    int MxMotionPlotDockWidget::availableChannelCount() const
    {
        return m_channels.size();
    }

    bool MxMotionPlotDockWidget::selectChannelByIndex(int index)
    {
        if (index < 0 || index >= m_channels.size())
            return false;
        m_channelCombo->setCurrentIndex(index);
        rebuildActivePlot();
        return true;
    }

    void MxMotionPlotDockWidget::rebuildActivePlot()
    {
        const int idx = m_channelCombo->currentIndex();
        if (idx < 0 || idx >= m_channels.size())
        {
            m_canvas->setSeries({}, QStringLiteral("时间 (s)"), QStringLiteral("幅值"));
            return;
        }

        const ChannelEntry& ch = m_channels[idx];
        m_lastStats = MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(ch.t, ch.y, ch.label);
        m_lastFft = MxMotionExt::MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(ch.t, ch.y, ch.label);

        if (!m_fftMode)
        {
            PlotSeriesData s;
            s.title = ch.label;
            s.unit  = ch.unit;
            s.color = ch.color;
            s.x     = ch.t;
            s.y     = ch.y;
            m_canvas->setSeries({s}, QStringLiteral("时间 (s)"), ch.unit);
            m_canvas->setTimeCursor(m_cursorTimeSec, true);

            m_statsLabel->setText(QStringLiteral("极值: [%1, %2]  |  有效值 RMS: %3 %4")
                .arg(m_lastStats.minVal, 0, 'g', 4)
                .arg(m_lastStats.maxVal, 0, 'g', 4)
                .arg(m_lastStats.rmsVal, 0, 'g', 4)
                .arg(ch.unit));
        }
        else
        {
            PlotSeriesData s;
            s.title = QStringLiteral("%1 · 幅值谱").arg(ch.label);
            s.unit  = ch.unit;
            s.color = QColor(218, 86, 38);
            s.x     = m_lastFft.freqHz;
            s.y     = m_lastFft.amplitude;
            m_canvas->setSeries({s}, QStringLiteral("频率 (Hz)"), ch.unit);
            m_canvas->setTimeCursor(0.0, false);

            if (!m_lastFft.dominantPeaks.isEmpty())
            {
                const auto& pk = m_lastFft.dominantPeaks.front();
                m_statsLabel->setText(QStringLiteral("主频峰值: %1 Hz (幅值 %2 %3)  |  %4: %5 dB")
                    .arg(pk.freqHz, 0, 'f', 2)
                    .arg(pk.amplitude, 0, 'g', 4)
                    .arg(ch.unit, m_lastFft.vibLevelLabel)
                    .arg(m_lastFft.vibLevelDb, 0, 'f', 1));
            }
            else
            {
                m_statsLabel->setText(QStringLiteral("频谱分辨率: %1 Hz").arg(m_lastFft.freqResolutionHz, 0, 'f', 2));
            }
        }
    }

    bool MxMotionPlotDockWidget::exportCurrentCsv(const QString& filePath, QString* outError) const
    {
        const int idx = m_channelCombo->currentIndex();
        if (idx < 0 || idx >= m_channels.size())
        {
            if (outError) *outError = QStringLiteral("当前没有可导出的曲线通道");
            return false;
        }
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            if (outError) *outError = QStringLiteral("无法写入文件: %1").arg(filePath);
            return false;
        }
        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        const ChannelEntry& ch = m_channels[idx];
        if (!m_fftMode)
        {
            ts << "Time_s," << ch.label << "\n";
            const int n = std::min(ch.t.size(), ch.y.size());
            for (int i = 0; i < n; ++i)
                ts << QString::number(ch.t[i], 'g', 10) << "," << QString::number(ch.y[i], 'g', 10) << "\n";
        }
        else
        {
            ts << "Frequency_Hz,Amplitude\n";
            const int n = std::min(m_lastFft.freqHz.size(), m_lastFft.amplitude.size());
            for (int i = 0; i < n; ++i)
                ts << QString::number(m_lastFft.freqHz[i], 'g', 10) << ","
                   << QString::number(m_lastFft.amplitude[i], 'g', 10) << "\n";
        }
        return true;
    }

    QImage MxMotionPlotDockWidget::captureChartImage() const
    {
        return m_canvas ? m_canvas->grab().toImage() : QImage();
    }
}
