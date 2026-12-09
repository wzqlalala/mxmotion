#pragma execution_character_set("utf-8")

#include "mMotionOptimizationPanel.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionLinearizationEngine.h"
#include "MotionMediaExporter.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionJointSymbolHelper.h"
#include "mParameterPageLayout.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/mShapeRender.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace MechMainWindow
{
    using MxMotionExt::MotionModelStore;

    namespace
    {
        ModelData::mModelData* currentModelData(int* outModelId = nullptr)
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outModelId)
                *outModelId = md ? md->getModelDataID() : 0;
            return md;
        }

        bool isSilentUiMode()
        {
            return qApp && qApp->property("mxmotion_silent_ui").toBool();
        }

        int variantToIntOr(const QVariant& v, int fallback)
        {
            if (!v.isValid() || v.isNull())
                return fallback;
            bool ok = false;
            const int val = v.toInt(&ok);
            return ok ? val : fallback;
        }

        QDoubleSpinBox* makeCompactDoubleSpin(double minVal, double maxVal, int decimals,
                                              double initVal, const QString& suffix = {})
        {
            auto* sp = new QDoubleSpinBox();
            sp->setRange(minVal, maxVal);
            sp->setDecimals(decimals);
            sp->setValue(initVal);
            sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sp->setMinimumWidth(44);
            sp->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            if (!suffix.isEmpty())
                sp->setSuffix(suffix);
            return sp;
        }

        QSpinBox* makeCompactIntSpin(int minVal, int maxVal, int initVal)
        {
            auto* sp = new QSpinBox();
            sp->setRange(minVal, maxVal);
            sp->setValue(initVal);
            sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sp->setMinimumWidth(44);
            sp->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return sp;
        }

        QComboBox* makeNarrowCombo(QWidget* parent)
        {
            auto* cmb = new QComboBox(parent);
            cmb->setMinimumWidth(44);
            return cmb;
        }

        void clampNarrowButton(QPushButton* b, int minW = 40)
        {
            if (!b)
                return;
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(minW);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }

        void styleManagementTable(QTableWidget* tbl, int minHeightPx = 132)
        {
            if (!tbl)
                return;
            const int rowH = MxFunctions::UiMetrics::controlHeight();
            tbl->setMinimumWidth(72);
            tbl->setMinimumHeight(minHeightPx);
            tbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            tbl->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            tbl->setAlternatingRowColors(false);
            tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            tbl->setSelectionMode(QAbstractItemView::SingleSelection);
            tbl->verticalHeader()->setVisible(false);
            tbl->verticalHeader()->setDefaultSectionSize(rowH);
            tbl->horizontalHeader()->setFixedHeight(rowH);
            tbl->horizontalHeader()->setHighlightSections(false);
            tbl->setStyleSheet(QStringLiteral(
                "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; gridline-color: %3; }"
                "QHeaderView::section { background-color: %4; color: %2; border: none; border-right: 1px solid %3; border-bottom: 1px solid %3; padding: 0px 4px; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::headerHex()));
        }
    } // namespace

    // =========================================================================
    // 归一化灵敏度龙卷风条形图控件（自适应窄停靠栏与宽幅独立报告窗）
    // =========================================================================
    class MotionTornadoChartWidget final : public QWidget
    {
    public:
        explicit MotionTornadoChartWidget(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setMinimumSize(72, 156);
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        }

        void setData(const std::vector<MxMotionExt::MotionSensitivityEntry>& entries, int metricMode)
        {
            m_entries = entries;
            m_metricMode = metricMode;
            const int targetH = std::max(148, static_cast<int>(m_entries.size()) * 26 + 38);
            setMinimumHeight(std::min(targetH, 280));
            updateGeometry();
            update();
        }

        QSize sizeHint() const override
        {
            const int h = std::max(156, static_cast<int>(m_entries.size()) * 26 + 40);
            return QSize(210, std::min(h, 300));
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const QRect box = rect().adjusted(0, 0, -1, -1);
            p.fillRect(box, MxFunctions::UiPalette::surface());
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(box);

            QFont f = font();
            f.setPixelSize(std::max(11, MxFunctions::UiMetrics::bodyFontSize() - 1));
            p.setFont(f);

            if (m_entries.empty())
            {
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(box, Qt::AlignCenter, QStringLiteral("点击“计算参数灵敏度”生成龙卷风图"));
                return;
            }

            auto valueOf = [this](const MxMotionExt::MotionSensitivityEntry& e) -> double {
                switch (m_metricMode)
                {
                case 1: return e.normalizedTransmissionGrad;
                case 2: return e.normalizedTrajectoryGrad;
                case 3: return e.normalizedEffortGrad;
                case 4: return e.normalizedVibrationGrad;
                default: return e.contributionPercent;
                }
            };

            std::vector<MxMotionExt::MotionSensitivityEntry> sorted = m_entries;
            std::sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
                return std::abs(valueOf(a)) > std::abs(valueOf(b));
            });

            double maxAbs = 1e-6;
            for (const auto& e : sorted)
                maxAbs = std::max(maxAbs, std::abs(valueOf(e)));

            const int w = width();
            const int h = height();
            const bool compact = (w < 300);
            const int labelW = compact ? std::clamp(w * 38 / 100, 62, 92) : std::clamp(w * 30 / 100, 110, 190);
            const int rightPad = compact ? 8 : 56;
            const int topPad = 22;
            const int bottomPad = 10;
            const QRect plotRect(labelW + 6, topPad, std::max(40, w - labelW - rightPad - 12), std::max(40, h - topPad - bottomPad));
            const int zeroX = plotRect.center().x();

            // 顶部标题条说明
            static const char* const kMetricTitles[] = {
                "归一化目标贡献率 (%)",
                "最小传动角灵敏度 (°)",
                "轨迹RMSE灵敏度 (mm)",
                "峰值作动载荷灵敏度",
                "频带峰值传递增益灵敏度 (dB)"};
            p.setPen(MxFunctions::UiPalette::muted());
            p.drawText(QRect(6, 3, w - 12, 16), Qt::AlignCenter,
                       QString::fromUtf8(kMetricTitles[std::clamp(m_metricMode, 0, 4)]));

            // 辅助零轴与半幅网格虚线
            QPen gridPen(MxFunctions::UiPalette::border(), 1, Qt::DashLine);
            p.setPen(gridPen);
            p.drawLine(plotRect.left() + plotRect.width() / 4, plotRect.top(),
                       plotRect.left() + plotRect.width() / 4, plotRect.bottom());
            p.drawLine(plotRect.left() + 3 * plotRect.width() / 4, plotRect.top(),
                       plotRect.left() + 3 * plotRect.width() / 4, plotRect.bottom());

            p.setPen(QPen(MxFunctions::UiPalette::text(), 1));
            p.drawLine(zeroX, plotRect.top(), zeroX, plotRect.bottom());

            const int nRows = static_cast<int>(sorted.size());
            const double rowStep = static_cast<double>(plotRect.height()) / std::max(1, nRows);
            const int barH = std::clamp(static_cast<int>(rowStep * 0.62), 10, 18);
            const QFontMetrics fm(f);

            for (int i = 0; i < nRows; ++i)
            {
                const auto& e = sorted[static_cast<std::size_t>(i)];
                const double val = valueOf(e);
                const int cy = plotRect.top() + static_cast<int>((i + 0.5) * rowStep);

                p.setPen(MxFunctions::UiPalette::text());
                const QString elided = fm.elidedText(e.variableName, Qt::ElideRight, labelW - 6);
                p.drawText(QRect(5, cy - 9, labelW - 6, 18), Qt::AlignRight | Qt::AlignVCenter, elided);

                const double ratio = std::clamp(val / (maxAbs * 1.08), -1.0, 1.0);
                const int halfSpan = plotRect.width() / 2;
                const int barPx = std::max(2, static_cast<int>(std::round(std::abs(ratio) * halfSpan)));
                const QRect barRect = (val >= 0.0)
                    ? QRect(zeroX, cy - barH / 2, barPx, barH)
                    : QRect(zeroX - barPx, cy - barH / 2, barPx, barH);

                const QColor barColor = (val >= 0.0) ? QColor(37, 99, 235) : QColor(234, 88, 12);
                p.fillRect(barRect, barColor);

                const QString numStr = QString::number(val, 'f', (m_metricMode == 0) ? 1 : 2);
                if (!compact)
                {
                    p.setPen(MxFunctions::UiPalette::text());
                    p.drawText(QRect(plotRect.right() + 4, cy - 9, rightPad - 6, 18),
                               Qt::AlignLeft | Qt::AlignVCenter, numStr);
                }
            }
        }

    private:
        std::vector<MxMotionExt::MotionSensitivityEntry> m_entries;
        int m_metricMode = 0;
    };

    // =========================================================================
    // 双轴迭代收敛曲线图控件（左轴：目标函数 J，右轴：最小空间传动角 γ_min）
    // =========================================================================
    class MotionConvergenceChartWidget final : public QWidget
    {
    public:
        explicit MotionConvergenceChartWidget(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setMinimumSize(72, 152);
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        }

        void setHistory(const std::vector<MxMotionExt::MotionOptimizationIteration>& history,
                        double minAllowedGammaDeg)
        {
            m_history = history;
            m_minAllowedGamma = minAllowedGammaDeg;
            update();
        }

        QSize sizeHint() const override { return QSize(210, 168); }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const QRect box = rect().adjusted(0, 0, -1, -1);
            p.fillRect(box, MxFunctions::UiPalette::surface());
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(box);

            QFont f = font();
            f.setPixelSize(std::max(10, MxFunctions::UiMetrics::bodyFontSize() - 1));
            p.setFont(f);

            if (m_history.empty())
            {
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(box, Qt::AlignCenter, QStringLiteral("点击“开始寻优”实时绘制收敛曲线"));
                return;
            }

            double minJ = m_history.front().objectiveValue, maxJ = minJ;
            double minG = m_history.front().minTransmissionDeg, maxG = minG;
            for (const auto& h : m_history)
            {
                minJ = std::min(minJ, h.objectiveValue);
                maxJ = std::max(maxJ, h.objectiveValue);
                minG = std::min(minG, h.minTransmissionDeg);
                maxG = std::max(maxG, h.minTransmissionDeg);
            }
            minG = std::min(minG, m_minAllowedGamma - 2.0);
            maxG = std::max(maxG, m_minAllowedGamma + 5.0);

            const double spanJ = std::max(1e-3, maxJ - minJ);
            minJ -= 0.06 * spanJ;
            maxJ += 0.06 * spanJ;

            const double spanG = std::max(1.0, maxG - minG);
            minG -= 0.06 * spanG;
            maxG += 0.06 * spanG;

            const bool compact = (width() < 290);
            const QString txtMaxJ = QString::number(maxJ, 'g', compact ? 3 : 4);
            const QString txtMinJ = QString::number(minJ, 'g', compact ? 3 : 4);
            const QString txtMaxG = QString::number(maxG, 'f', 0) + QStringLiteral("°");
            const QString txtMinG = QString::number(minG, 'f', 0) + QStringLiteral("°");

            // 按实际刻度文字宽度动态预留左右边距，避免科学计数法（如 1.724e+04）左侧被裁切
            const QFontMetrics fm(f);
            const int leftTextW = std::max(fm.horizontalAdvance(txtMaxJ), fm.horizontalAdvance(txtMinJ));
            const int rightTextW = std::max(fm.horizontalAdvance(txtMaxG), fm.horizontalAdvance(txtMinG));
            int leftPad = std::max(compact ? 36 : 52, leftTextW + 8);
            int rightPad = std::max(compact ? 30 : 42, rightTextW + 8);
            constexpr int kMinPlotW = 48;
            if (width() - leftPad - rightPad < kMinPlotW)
            {
                const int avail = std::max(0, width() - kMinPlotW);
                const int total = std::max(1, leftPad + rightPad);
                leftPad = std::max(28, avail * leftPad / total);
                rightPad = std::max(24, avail - leftPad);
            }
            const int topPad = 12;
            const int bottomPad = 36;
            const QRect plot(leftPad, topPad, std::max(40, width() - leftPad - rightPad),
                             std::max(44, height() - topPad - bottomPad));

            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(plot);

            auto mapX = [&](std::size_t idx) -> qreal {
                if (m_history.size() <= 1)
                    return plot.center().x();
                return plot.left() + (static_cast<qreal>(idx) / (m_history.size() - 1)) * plot.width();
            };
            auto mapYJ = [&](double v) -> qreal {
                const double u = std::clamp((v - minJ) / (maxJ - minJ), 0.0, 1.0);
                return plot.bottom() - u * plot.height();
            };
            auto mapYG = [&](double v) -> qreal {
                const double u = std::clamp((v - minG) / (maxG - minG), 0.0, 1.0);
                return plot.bottom() - u * plot.height();
            };

            // 辅助横向网格虚线与许用传动角阈值红线
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DashLine));
            p.drawLine(plot.left(), plot.center().y(), plot.right(), plot.center().y());

            const qreal yAllow = mapYG(m_minAllowedGamma);
            if (yAllow >= plot.top() && yAllow <= plot.bottom())
            {
                p.setPen(QPen(QColor(220, 38, 38, 150), 1, Qt::DashLine));
                p.drawLine(QPointF(plot.left(), yAllow), QPointF(plot.right(), yAllow));
            }

            // 绘制目标函数 J(k) 实线（蓝）与最小传动角 γ_min(k) 实线（绿）
            const QColor colJ(37, 99, 235);
            const QColor colG(5, 150, 105);

            QPainterPath pathJ, pathG;
            for (std::size_t i = 0; i < m_history.size(); ++i)
            {
                const QPointF pj(mapX(i), mapYJ(m_history[i].objectiveValue));
                const QPointF pg(mapX(i), mapYG(m_history[i].minTransmissionDeg));
                if (i == 0)
                {
                    pathJ.moveTo(pj);
                    pathG.moveTo(pg);
                }
                else
                {
                    pathJ.lineTo(pj);
                    pathG.lineTo(pg);
                }
            }
            p.setPen(QPen(colJ, 1.8));
            p.drawPath(pathJ);
            p.setPen(QPen(colG, 1.8));
            p.drawPath(pathG);

            if (m_history.size() == 1)
            {
                p.setBrush(colJ);
                p.drawEllipse(QPointF(mapX(0), mapYJ(m_history[0].objectiveValue)), 3.0, 3.0);
                p.setBrush(colG);
                p.drawEllipse(QPointF(mapX(0), mapYG(m_history[0].minTransmissionDeg)), 3.0, 3.0);
            }

            // 刻度文字（左 Y1 蓝色，右 Y2 绿色，底部居中图例）
            p.setPen(colJ);
            p.drawText(QRect(2, plot.top() - 2, leftPad - 5, 14), Qt::AlignRight | Qt::AlignVCenter, txtMaxJ);
            p.drawText(QRect(2, plot.bottom() - 12, leftPad - 5, 14), Qt::AlignRight | Qt::AlignVCenter, txtMinJ);

            p.setPen(colG);
            p.drawText(QRect(plot.right() + 3, plot.top() - 2, rightPad - 4, 14), Qt::AlignLeft | Qt::AlignVCenter, txtMaxG);
            p.drawText(QRect(plot.right() + 3, plot.bottom() - 12, rightPad - 4, 14), Qt::AlignLeft | Qt::AlignVCenter, txtMinG);

            // 底部居中实线图例（符合 D9 图例规则）
            const int legY = height() - 15;
            const int midX = width() / 2;
            p.setPen(QPen(colJ, 2.0));
            p.drawLine(midX - 88, legY, midX - 74, legY);
            p.setPen(MxFunctions::UiPalette::text());
            p.drawText(QRect(midX - 71, legY - 8, 66, 16), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Y1 目标J"));

            p.setPen(QPen(colG, 2.0));
            p.drawLine(midX + 4, legY, midX + 18, legY);
            p.setPen(MxFunctions::UiPalette::text());
            p.drawText(QRect(midX + 21, legY - 8, 78, 16), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Y2 传动角(°)"));
        }

    private:
        std::vector<MxMotionExt::MotionOptimizationIteration> m_history;
        double m_minAllowedGamma = 40.0;
    };

    // =========================================================================
    // 二维空间轨迹投影对比绘图控件（用于独立宽幅分析报告弹窗）
    // =========================================================================
    class MotionTrajectoryPlotWidget final : public QWidget
    {
    public:
        explicit MotionTrajectoryPlotWidget(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setMinimumSize(280, 220);
        }

        void setPaths(const QVector<MxMotionExt::MotionTrajectoryTargetPoint>& targetPts,
                      const QVector<QVector3D>& initSimPts,
                      const QVector<QVector3D>& bestSimPts)
        {
            m_targetPts.clear();
            for (const auto& tp : targetPts)
                m_targetPts.push_back(tp.positionMm);
            m_initPts = initSimPts;
            m_bestPts = bestSimPts;
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const QRect box = rect().adjusted(0, 0, -1, -1);
            p.fillRect(box, MxFunctions::UiPalette::surface());
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(box);

            if (m_targetPts.isEmpty() && m_bestPts.isEmpty() && m_initPts.isEmpty())
            {
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(box, Qt::AlignCenter, QStringLiteral("暂无三维空间测点轨迹对比数据"));
                return;
            }

            float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
            auto accBounds = [&](const QVector<QVector3D>& arr) {
                for (const auto& v : arr)
                {
                    minX = std::min(minX, v.x()); maxX = std::max(maxX, v.x());
                    minY = std::min(minY, v.y()); maxY = std::max(maxY, v.y());
                }
            };
            accBounds(m_targetPts);
            accBounds(m_initPts);
            accBounds(m_bestPts);

            const float sx = std::max(1.0f, maxX - minX);
            const float sy = std::max(1.0f, maxY - minY);
            minX -= 0.08f * sx; maxX += 0.08f * sx;
            minY -= 0.08f * sy; maxY += 0.08f * sy;

            const QRect plot(58, 18, std::max(60, width() - 78), std::max(60, height() - 62));
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(plot);

            auto toPt = [&](const QVector3D& v) -> QPointF {
                const qreal ux = (v.x() - minX) / (maxX - minX);
                const qreal uy = (v.y() - minY) / (maxY - minY);
                return QPointF(plot.left() + ux * plot.width(), plot.bottom() - uy * plot.height());
            };

            auto drawCurve = [&](const QVector<QVector3D>& pts, const QColor& col, Qt::PenStyle style, qreal w) {
                if (pts.size() < 2)
                    return;
                QPainterPath path;
                path.moveTo(toPt(pts[0]));
                for (int i = 1; i < pts.size(); ++i)
                    path.lineTo(toPt(pts[i]));
                p.setPen(QPen(col, w, style));
                p.drawPath(path);
            };

            drawCurve(m_targetPts, QColor(16, 185, 129), Qt::SolidLine, 2.6);
            drawCurve(m_initPts, QColor(220, 38, 38), Qt::DashLine, 1.6);
            drawCurve(m_bestPts, QColor(249, 115, 22), Qt::SolidLine, 2.0);

            p.setPen(MxFunctions::UiPalette::text());
            p.drawText(QRect(4, plot.top(), 50, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(maxY, 'f', 1));
            p.drawText(QRect(4, plot.bottom() - 14, 50, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(minY, 'f', 1));
            p.drawText(QRect(plot.left(), plot.bottom() + 4, 80, 16), Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("X: %1 mm").arg(minX, 0, 'f', 1));
            p.drawText(QRect(plot.right() - 90, plot.bottom() + 4, 90, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1 mm").arg(maxX, 0, 'f', 1));

            const int ly = height() - 16;
            const int cx = width() / 2;
            p.setPen(QPen(QColor(16, 185, 129), 2.5)); p.drawLine(cx - 175, ly, cx - 155, ly);
            p.setPen(MxFunctions::UiPalette::text()); p.drawText(cx - 150, ly + 4, QStringLiteral("期望轨迹 (mm)"));
            p.setPen(QPen(QColor(220, 38, 38), 1.8, Qt::DashLine)); p.drawLine(cx - 45, ly, cx - 25, ly);
            p.setPen(MxFunctions::UiPalette::text()); p.drawText(cx - 20, ly + 4, QStringLiteral("初始实测轨迹"));
            p.setPen(QPen(QColor(249, 115, 22), 2.2)); p.drawLine(cx + 80, ly, cx + 100, ly);
            p.setPen(MxFunctions::UiPalette::text()); p.drawText(cx + 105, ly + 4, QStringLiteral("寻优后轨迹"));
        }

    private:
        QVector<QVector3D> m_targetPts;
        QVector<QVector3D> m_initPts;
        QVector<QVector3D> m_bestPts;
    };

    // =========================================================================
    // 优化前后频域强迫振动传递函数 (FRF) 减振/隔振对比绘图控件
    // =========================================================================
    class MotionVibrationComparePlotWidget final : public QWidget
    {
    public:
        explicit MotionVibrationComparePlotWidget(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setMinimumSize(320, 240);
        }

        void setSeries(const std::vector<double>& initFreqHz,
                       const std::vector<double>& initMagDb,
                       const std::vector<double>& bestFreqHz,
                       const std::vector<double>& bestMagDb,
                       double bandMinHz,
                       double bandMaxHz,
                       double maxAllowedDb)
        {
            m_initFreq = initFreqHz;
            m_initDb = initMagDb;
            m_bestFreq = bestFreqHz;
            m_bestDb = bestMagDb;
            m_bandMin = bandMinHz;
            m_bandMax = bandMaxHz;
            m_maxAllowedDb = maxAllowedDb;
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const QRect box = rect().adjusted(0, 0, -1, -1);
            p.fillRect(box, MxFunctions::UiPalette::surface());
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(box);

            if (m_initFreq.size() < 2 && m_bestFreq.size() < 2)
            {
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(box, Qt::AlignCenter,
                           QStringLiteral("勾选“频域减振与隔振约束”并运行寻优后，此处展示优化前后 FRF 幅频衰减对比"));
                return;
            }

            double fMin = 1.0e18, fMax = 0.0;
            double yMin = std::min(-10.0, m_maxAllowedDb - 6.0);
            double yMax = std::max(6.0, m_maxAllowedDb + 6.0);
            auto acc = [&](const std::vector<double>& fv, const std::vector<double>& dv) {
                const std::size_t n = std::min(fv.size(), dv.size());
                for (std::size_t i = 0; i < n; ++i)
                {
                    if (fv[i] <= 0.0)
                        continue;
                    fMin = std::min(fMin, fv[i]);
                    fMax = std::max(fMax, fv[i]);
                    yMin = std::min(yMin, dv[i]);
                    yMax = std::max(yMax, dv[i]);
                }
            };
            acc(m_initFreq, m_initDb);
            acc(m_bestFreq, m_bestDb);
            if (!(fMax > fMin))
                return;

            const double spanY = std::max(6.0, yMax - yMin);
            yMin -= 0.08 * spanY;
            yMax += 0.12 * spanY;

            const int padL = 62, padR = 20, padT = 24, padB = 42;
            const QRect plot(padL, padT, std::max(60, width() - padL - padR), std::max(60, height() - padT - padB));
            const bool logX = (fMin > 0.0 && fMax / fMin > 1.3);
            const double x0 = logX ? std::log10(fMin) : fMin;
            const double x1 = logX ? std::log10(fMax) : fMax;

            auto mapX = [&](double f) -> qreal {
                const double xv = logX ? std::log10(std::max(1.0e-9, f)) : f;
                return plot.left() + (xv - x0) / std::max(1.0e-9, x1 - x0) * plot.width();
            };
            auto mapY = [&](double db) -> qreal {
                return plot.bottom() - (db - yMin) / std::max(1.0e-9, yMax - yMin) * plot.height();
            };

            // Shaded target assessment frequency band [m_bandMin, m_bandMax]
            if (m_bandMax > m_bandMin)
            {
                const qreal bx0 = std::clamp(mapX(m_bandMin), static_cast<qreal>(plot.left()), static_cast<qreal>(plot.right()));
                const qreal bx1 = std::clamp(mapX(m_bandMax), static_cast<qreal>(plot.left()), static_cast<qreal>(plot.right()));
                if (bx1 > bx0 + 1.0)
                {
                    p.fillRect(QRectF(bx0, plot.top(), bx1 - bx0, plot.height()), QColor(37, 99, 235, 16));
                }
            }

            // Grid lines
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
            for (int i = 0; i <= 4; ++i)
            {
                const qreal gy = plot.top() + (plot.height() * i) / 4.0;
                p.drawLine(QPointF(plot.left(), gy), QPointF(plot.right(), gy));
                const double val = yMax - (yMax - yMin) * (i / 4.0);
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(QRectF(4, gy - 8, padL - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(val, 'f', 1));
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
            }
            for (int i = 0; i <= 5; ++i)
            {
                const qreal gx = plot.left() + (plot.width() * i) / 5.0;
                p.drawLine(QPointF(gx, plot.top()), QPointF(gx, plot.bottom()));
                const double xv = x0 + (x1 - x0) * (i / 5.0);
                const double fTick = logX ? std::pow(10.0, xv) : xv;
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(QRectF(gx - 34, plot.bottom() + 3, 68, 16), Qt::AlignCenter,
                           QString::number(fTick, 'g', 3));
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DotLine));
            }

            // Allowed peak dB threshold line
            const qreal yLim = mapY(m_maxAllowedDb);
            if (yLim >= plot.top() && yLim <= plot.bottom())
            {
                p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.3, Qt::DashLine));
                p.drawLine(QPointF(plot.left(), yLim), QPointF(plot.right(), yLim));
                p.drawText(QRectF(plot.right() - 128, yLim - 16, 124, 15), Qt::AlignRight | Qt::AlignVCenter,
                           QStringLiteral("许用上限 %1 dB").arg(m_maxAllowedDb, 0, 'f', 1));
            }

            p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
            p.drawRect(plot);

            auto drawSeries = [&](const std::vector<double>& fv, const std::vector<double>& dv,
                                  const QColor& col, Qt::PenStyle st, qreal w) {
                const std::size_t n = std::min(fv.size(), dv.size());
                if (n < 2)
                    return;
                QPainterPath path;
                bool started = false;
                for (std::size_t k = 0; k < n; ++k)
                {
                    if (fv[k] <= 0.0)
                        continue;
                    const QPointF pt(mapX(fv[k]), mapY(dv[k]));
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
                p.save();
                p.setClipRect(plot);
                p.setPen(QPen(col, w, st));
                p.drawPath(path);
                p.restore();
            };

            drawSeries(m_initFreq, m_initDb, QColor(220, 38, 38), Qt::DashLine, 1.7);
            drawSeries(m_bestFreq, m_bestDb, QColor(5, 150, 105), Qt::SolidLine, 2.2);

            p.setPen(MxFunctions::UiPalette::text());
            p.drawText(QRect(plot.left(), height() - 18, plot.width(), 16), Qt::AlignCenter,
                       logX ? QStringLiteral("激励频率 f (Hz, 对数)  |  红色虚线: 初始频响  |  绿色实线: 寻优后减振频响")
                            : QStringLiteral("激励频率 f (Hz)  |  红色虚线: 初始频响  |  绿色实线: 寻优后减振频响"));
            p.save();
            p.translate(14, plot.center().y());
            p.rotate(-90.0);
            p.drawText(QRect(-80, -10, 160, 18), Qt::AlignCenter, QStringLiteral("传递增益 (dB)"));
            p.restore();
        }

    private:
        std::vector<double> m_initFreq, m_initDb;
        std::vector<double> m_bestFreq, m_bestDb;
        double m_bandMin = 5.0, m_bandMax = 200.0, m_maxAllowedDb = -3.0;
    };

    // =========================================================================
    // mMotionOptimizationPanel 主实现
    // =========================================================================
    mMotionOptimizationPanel::mMotionOptimizationPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setTitle(QStringLiteral("机构设计与寻优分析"));
        buildUi();
    }

    mMotionOptimizationPanel::~mMotionOptimizationPanel()
    {
        if (m_popoutDialog)
            m_popoutDialog->deleteLater();
    }

    void mMotionOptimizationPanel::buildUi()
    {
        setMinimumWidth(0);
        m_rootLayout = new QVBoxLayout(this);
        m_rootLayout->setContentsMargins(0, 0, 0, 0);
        m_rootLayout->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        // 顶部公共控制区：求解方案 + 五阶段紧凑分段导航条（严格 <= 220px 最小宽）
        auto* topSec = new FoldSection(QStringLiteral("分析阶段与方案"), this);
        topSec->setMinimumWidth(0);
        m_cmbScenario = makeNarrowCombo(this);
        topSec->addRow(QStringLiteral("求解方案:"), m_cmbScenario);

        auto* segHost = new QWidget(this);
        segHost->setMinimumWidth(0);
        segHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* segLay = new QHBoxLayout(segHost);
        segLay->setContentsMargins(0, 2, 0, 2);
        segLay->setSpacing(0);
        m_pageBtnGroup = new QButtonGroup(this);
        m_pageBtnGroup->setExclusive(true);

        struct StageTabInfo { const char* shortLabel; const char* tip; };
        static const StageTabInfo kStages[5] = {
            {"变量", "设计变量绑定与上下界（铰点、弹簧/衬套刚度阻尼等）"},
            {"目标", "防死点传动角、空间轨迹、剩余能力与频域减振隔振约束"},
            {"试验", "拉丁超立方与正交试验设计 (DOE)"},
            {"灵敏", "归一化参数灵敏度与龙卷风图"},
            {"寻优", "非线性多目标约束寻优与参数写回"}};

        const int btnH = MxFunctions::UiMetrics::controlHeight();
        for (int i = 0; i < 5; ++i)
        {
            auto* b = new QPushButton(QString::fromUtf8(kStages[i].shortLabel), segHost);
            b->setCheckable(true);
            b->setToolTip(QString::fromUtf8(kStages[i].tip));
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setMinimumWidth(30);
            b->setFixedHeight(btnH);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            const QString radiusRule = (i == 0)
                ? QStringLiteral("border-top-left-radius: 4px; border-bottom-left-radius: 4px; border-top-right-radius: 0px; border-bottom-right-radius: 0px;")
                : ((i == 4)
                    ? QStringLiteral("border-top-right-radius: 4px; border-bottom-right-radius: 4px; border-top-left-radius: 0px; border-bottom-left-radius: 0px; border-left: none;")
                    : QStringLiteral("border-radius: 0px; border-left: none;"));
            b->setStyleSheet(QStringLiteral(
                "QPushButton { width: auto; min-width: 0px; background-color: %1; color: %2; border: 1px solid %3; padding: 0px 2px; %4 }"
                "QPushButton:hover { background-color: %5; }"
                "QPushButton:checked { background-color: %6; color: %7; border-color: %6; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     radiusRule,
                     MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::actionHex(),
                     MxFunctions::UiPalette::onActionHex()));
            m_pageBtnGroup->addButton(b, i);
            m_pageBtns.push_back(b);
            segLay->addWidget(b, 1);
        }
        m_pageBtns[0]->setChecked(true);
        topSec->addRow(segHost);
        m_rootLayout->addWidget(topSec);

        auto* stackHost = new QWidget(this);
        stackHost->setMinimumWidth(0);
        m_pageStack = new ParameterPageLayout(stackHost);
        m_pageStack->addWidget(buildVariablesPage());
        m_pageStack->addWidget(buildObjectivesPage());
        m_pageStack->addWidget(buildDoePage());
        m_pageStack->addWidget(buildSensitivityPage());
        m_pageStack->addWidget(buildOptimizationPage());
        m_rootLayout->addWidget(stackHost);
        m_rootLayout->addStretch(1);

        connect(m_pageBtnGroup, QOverload<int>::of(&QButtonGroup::buttonClicked), this, [this](int idx) {
            switchPage(static_cast<Page>(std::clamp(idx, 0, 4)));
        });
        connect(m_cmbScenario, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_syncingUi || idx < 0)
                return;
            m_config.scenarioId = variantToIntOr(m_cmbScenario->itemData(idx), -1);
            persistToActiveModel();
        });
    }

    QWidget* mMotionOptimizationPanel::buildVariablesPage()
    {
        auto* page = new QWidget(this);
        page->setMinimumWidth(0);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldList = new FoldSection(QStringLiteral("设计变量列表"), page);
        m_tblVars = new QTableWidget(0, 4, foldList);
        m_tblVars->setHorizontalHeaderLabels({
            QStringLiteral("启用"),
            QStringLiteral("名称"),
            QStringLiteral("初值"),
            QStringLiteral("范围")});
        styleManagementTable(m_tblVars, 140);
        m_tblVars->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
        m_tblVars->setColumnWidth(0, 30);
        m_tblVars->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_tblVars->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_tblVars->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        foldList->addRow(m_tblVars);

        auto* rowBtnsHost = new QWidget(foldList);
        rowBtnsHost->setMinimumWidth(0);
        rowBtnsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* rowBtns = new QHBoxLayout(rowBtnsHost);
        rowBtns->setContentsMargins(0, 0, 0, 0);
        rowBtns->setSpacing(4);
        m_btnAddVar = new QPushButton(QStringLiteral("新建"), rowBtnsHost);
        m_btnDelVar = new QPushButton(QStringLiteral("删除"), rowBtnsHost);
        m_btnDiscoverVars = new QPushButton(QStringLiteral("自动提取"), rowBtnsHost);
        MxMotionExt::styleMotionPrimaryButton(m_btnAddVar);
        MxMotionExt::styleMotionSecondaryButton(m_btnDelVar);
        MxMotionExt::styleMotionSecondaryButton(m_btnDiscoverVars);
        clampNarrowButton(m_btnAddVar, 38);
        clampNarrowButton(m_btnDelVar, 38);
        clampNarrowButton(m_btnDiscoverVars, 52);
        rowBtns->addWidget(m_btnAddVar, 1);
        rowBtns->addWidget(m_btnDelVar, 1);
        rowBtns->addWidget(m_btnDiscoverVars, 1);
        foldList->addRow(rowBtnsHost);
        lay->addWidget(foldList);

        auto* foldEdit = new FoldSection(QStringLiteral("参数绑定与边界"), page);
        m_edtVarName = new QLineEdit(foldEdit);
        m_edtVarName->setMinimumWidth(44);
        m_edtVarName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldEdit->addRow(QStringLiteral("变量名称:"), m_edtVarName);

        m_cmbVarKind = makeNarrowCombo(foldEdit);
        for (int k = 0; k <= static_cast<int>(MxMotionExt::DesignVariableKind::CustomField); ++k)
        {
            const auto kind = static_cast<MxMotionExt::DesignVariableKind>(k);
            m_cmbVarKind->addItem(MxMotionExt::MotionDesignOptimizer::variableKindLabel(kind), k);
        }
        foldEdit->addRow(QStringLiteral("参数类别:"), m_cmbVarKind);

        m_cmbVarEntity = makeNarrowCombo(foldEdit);
        foldEdit->addRow(QStringLiteral("关联对象:"), m_cmbVarEntity);

        m_cmbVarField = makeNarrowCombo(foldEdit);
        foldEdit->addRow(QStringLiteral("绑定分量:"), m_cmbVarField);

        m_cmbVarLinkedEntity = makeNarrowCombo(foldEdit);
        foldEdit->addRow(QStringLiteral("对称联动:"), m_cmbVarLinkedEntity);

        m_spbVarMin = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, -50.0, QStringLiteral(" mm"));
        m_spbVarInit = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, 0.0, QStringLiteral(" mm"));
        m_spbVarMax = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, 50.0, QStringLiteral(" mm"));

        auto* initRowHost = new QWidget(foldEdit);
        initRowHost->setMinimumWidth(0);
        initRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* initRow = new QHBoxLayout(initRowHost);
        initRow->setContentsMargins(0, 0, 0, 0);
        initRow->setSpacing(4);
        m_btnReadModelVal = new QPushButton(QStringLiteral("读值"), initRowHost);
        m_btnReadModelVal->setToolTip(QStringLiteral("从当前三维多体模型读取该字段实时数值"));
        MxMotionExt::styleMotionSecondaryButton(m_btnReadModelVal);
        clampNarrowButton(m_btnReadModelVal, 38);
        m_btnReadModelVal->setMaximumWidth(44);
        initRow->addWidget(m_spbVarInit, 1);
        initRow->addWidget(m_btnReadModelVal, 0);

        foldEdit->addRow(QStringLiteral("变化下限:"), m_spbVarMin);
        foldEdit->addRow(QStringLiteral("当前初值:"), initRowHost);
        foldEdit->addRow(QStringLiteral("变化上限:"), m_spbVarMax);
        lay->addWidget(foldEdit);

        connect(m_tblVars, &QTableWidget::itemSelectionChanged, this, [this] {
            if (m_syncingUi)
                return;
            selectVariableRow(m_tblVars->currentRow());
        });
        connect(m_tblVars, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
            if (m_syncingUi || !it || it->column() != 0)
                return;
            const int r = it->row();
            if (r >= 0 && r < static_cast<int>(m_vars.size()))
            {
                m_vars[static_cast<std::size_t>(r)].enabled = (it->checkState() == Qt::Checked);
                persistToActiveModel();
            }
        });

        connect(m_btnAddVar, &QPushButton::clicked, this, [this] {
            int modelId = 0;
            ModelData::mModelData* md = currentModelData(&modelId);
            const auto& doc = MotionModelStore::instance().ensure(modelId).extDoc;
            if (md)
                MxMotionExt::syncRecordToDocument(md, MotionModelStore::instance().ensure(modelId));

            MxMotionExt::MotionDesignVariable nv;
            nv.id = static_cast<int>(m_vars.size()) + 1;
            nv.kind = MxMotionExt::DesignVariableKind::JointOrigin;
            nv.collection = QStringLiteral("joints");
            const QJsonArray jArr = doc.collection(QStringLiteral("joints"));
            nv.entityId = !jArr.isEmpty() ? jArr.first().toObject().value(QStringLiteral("id")).toInt(1) : 1;
            nv.fieldPath = QStringLiteral("origin.x");
            nv.unit = QStringLiteral("mm");
            double curVal = 0.0;
            MxMotionExt::MotionDesignOptimizer::readVariableValue(doc, nv, curVal);
            nv.initialValue = curVal;
            nv.lowerBound = curVal - 25.0;
            nv.upperBound = curVal + 25.0;
            nv.name = QStringLiteral("铰点参数_%1").arg(nv.id);
            m_vars.push_back(nv);
            refreshVariableTable();
            selectVariableRow(static_cast<int>(m_vars.size()) - 1);
            persistToActiveModel();
        });

        connect(m_btnDelVar, &QPushButton::clicked, this, [this] {
            if (m_selectedVarIndex < 0 || m_selectedVarIndex >= static_cast<int>(m_vars.size()))
                return;
            m_vars.erase(m_vars.begin() + m_selectedVarIndex);
            refreshVariableTable();
            selectVariableRow(std::min(m_selectedVarIndex, static_cast<int>(m_vars.size()) - 1));
            persistToActiveModel();
        });

        connect(m_btnDiscoverVars, &QPushButton::clicked, this, [this] {
            int modelId = 0;
            ModelData::mModelData* md = currentModelData(&modelId);
            auto& rec = MotionModelStore::instance().ensure(modelId);
            if (md)
                MxMotionExt::syncRecordToDocument(md, rec);
            m_vars = MxMotionExt::MotionDesignOptimizer::discoverCandidateVariables(rec.extDoc);
            refreshVariableTable();
            if (!m_vars.empty())
                selectVariableRow(0);
            persistToActiveModel();
        });

        connect(m_cmbVarKind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_syncingUi || idx < 0)
                return;
            const auto kind = static_cast<MxMotionExt::DesignVariableKind>(m_cmbVarKind->itemData(idx).toInt());
            populateEntityComboForKind(kind);
            populateFieldComboForKind(kind);
            commitSelectedVariableEdits();
        });
        connect(m_cmbVarEntity, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_cmbVarField, &QComboBox::currentTextChanged, this, [this](const QString&) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_cmbVarLinkedEntity, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_edtVarName, &QLineEdit::editingFinished, this, [this] {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_spbVarMin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_spbVarInit, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_spbVarMax, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) {
            if (!m_syncingUi)
                commitSelectedVariableEdits();
        });
        connect(m_btnReadModelVal, &QPushButton::clicked, this, [this] {
            if (m_selectedVarIndex < 0 || m_selectedVarIndex >= static_cast<int>(m_vars.size()))
                return;
            int modelId = 0;
            ModelData::mModelData* md = currentModelData(&modelId);
            auto& rec = MotionModelStore::instance().ensure(modelId);
            if (md)
                MxMotionExt::syncRecordToDocument(md, rec);
            double cur = 0.0;
            if (MxMotionExt::MotionDesignOptimizer::readVariableValue(rec.extDoc, m_vars[static_cast<std::size_t>(m_selectedVarIndex)], cur))
            {
                m_spbVarInit->setValue(cur);
                commitSelectedVariableEdits();
            }
        });

        return page;
    }

    QWidget* mMotionOptimizationPanel::buildObjectivesPage()
    {
        auto* page = new QWidget(this);
        page->setMinimumWidth(0);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        // 1. 避死点与空间传动角评价
        m_foldTrans = new FoldSection(QStringLiteral("防死点与空间传动角"), page);
        m_foldTrans->setCheckable(true);
        m_foldTrans->setChecked(true);
        m_cmbJointA = makeNarrowCombo(m_foldTrans);
        m_cmbJointB = makeNarrowCombo(m_foldTrans);
        m_cmbJointO4 = makeNarrowCombo(m_foldTrans);
        m_spbMinGamma = makeCompactDoubleSpin(0.0, 89.0, 1, 40.0, QStringLiteral(" °"));
        m_spbMinSigma = makeCompactDoubleSpin(0.0, 10.0, 3, 0.12);
        m_spbWeightTrans = makeCompactDoubleSpin(0.0, 100.0, 2, 1.5);
        m_foldTrans->addRow(QStringLiteral("连杆前铰A:"), m_cmbJointA);
        m_foldTrans->addRow(QStringLiteral("公共铰点B:"), m_cmbJointB);
        m_foldTrans->addRow(QStringLiteral("机架支座O4:"), m_cmbJointO4);
        m_foldTrans->addRow(QStringLiteral("许用传动角:"), m_spbMinGamma);
        m_foldTrans->addRow(QStringLiteral("奇异值下限:"), m_spbMinSigma);
        m_foldTrans->addRow(QStringLiteral("传动角权重:"), m_spbWeightTrans);
        lay->addWidget(m_foldTrans);

        // 2. 三维空间目标轨迹拟合
        m_foldTraj = new FoldSection(QStringLiteral("空间目标轨迹拟合"), page);
        m_foldTraj->setCheckable(true);
        m_foldTraj->setChecked(true);
        m_cmbTargetMarker = makeNarrowCombo(m_foldTraj);
        m_cmbTrajMode = makeNarrowCombo(m_foldTraj);
        m_cmbTrajMode->addItem(QStringLiteral("三维位置 (mm)"), false);
        m_cmbTrajMode->addItem(QStringLiteral("位置+姿态 (mm, °)"), true);
        m_spbMaxPosErr = makeCompactDoubleSpin(0.01, 1000.0, 2, 3.0, QStringLiteral(" mm"));
        m_spbWeightTraj = makeCompactDoubleSpin(0.0, 100.0, 2, 2.5);
        m_lblTrajCount = new QLabel(QStringLiteral("未导入 (0 点)"), m_foldTraj);
        m_lblTrajCount->setMinimumWidth(48);
        m_lblTrajCount->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

        m_foldTraj->addRow(QStringLiteral("追踪测点:"), m_cmbTargetMarker);
        m_foldTraj->addRow(QStringLiteral("拟合准则:"), m_cmbTrajMode);
        m_foldTraj->addRow(QStringLiteral("位置误差限:"), m_spbMaxPosErr);
        m_foldTraj->addRow(QStringLiteral("轨迹权重:"), m_spbWeightTraj);
        m_foldTraj->addRow(QStringLiteral("期望曲线:"), m_lblTrajCount);

        auto* trajBtnsHost = new QWidget(m_foldTraj);
        trajBtnsHost->setMinimumWidth(0);
        trajBtnsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* trajBtns = new QHBoxLayout(trajBtnsHost);
        trajBtns->setContentsMargins(0, 0, 0, 0);
        trajBtns->setSpacing(4);
        m_btnImportTrajCsv = new QPushButton(QStringLiteral("导入CSV"), trajBtnsHost);
        m_btnToggleOverlay = new QPushButton(QStringLiteral("视口双轨叠加"), trajBtnsHost);
        m_btnToggleOverlay->setCheckable(true);
        m_btnToggleOverlay->setChecked(true);
        MxMotionExt::styleMotionSecondaryButton(m_btnImportTrajCsv);
        MxMotionExt::styleMotionPrimaryButton(m_btnToggleOverlay);
        clampNarrowButton(m_btnImportTrajCsv, 44);
        clampNarrowButton(m_btnToggleOverlay, 58);
        trajBtns->addWidget(m_btnImportTrajCsv, 1);
        trajBtns->addWidget(m_btnToggleOverlay, 1);
        m_foldTraj->addRow(trajBtnsHost);
        lay->addWidget(m_foldTraj);

        // 3. 作动器剩余能力与双通道降级卡阻约束
        m_foldActuator = new FoldSection(QStringLiteral("作动器剩余能力约束"), page);
        m_foldActuator->setCheckable(true);
        m_foldActuator->setChecked(true);
        m_cmbActuatorType = makeNarrowCombo(m_foldActuator);
        m_cmbActuatorType->addItem(QStringLiteral("关节驱动"), QStringLiteral("drives"));
        m_cmbActuatorType->addItem(QStringLiteral("电液 EHA"), QStringLiteral("ehaActuators"));
        m_cmbActuatorType->addItem(QStringLiteral("机电 EMA"), QStringLiteral("emaActuators"));
        m_cmbActuatorType->addItem(QStringLiteral("液压缸"), QStringLiteral("hydraulicCylinders"));
        m_cmbActuatorType->addItem(QStringLiteral("液压马达"), QStringLiteral("hydraulicMotors"));

        m_cmbPrimaryActuator = makeNarrowCombo(m_foldActuator);
        m_cmbSecondaryActuator = makeNarrowCombo(m_foldActuator);
        m_chkDegradedCheck = new QCheckBox(QStringLiteral("单通道降级"), m_foldActuator);
        m_chkDegradedCheck->setMinimumWidth(44);
        m_chkDegradedCheck->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_chkDegradedCheck->setToolTip(QStringLiteral("考核副通道失效断开及不对称卡阻附加载荷下的单通道剩余驱动能力"));
        m_spbJamLoad = makeCompactDoubleSpin(-1.0e6, 1.0e6, 1, 0.0, QStringLiteral(" N·m"));
        m_spbRatedEffort = makeCompactDoubleSpin(0.1, 1.0e8, 1, 280.0, QStringLiteral(" N·m"));
        m_spbRatedPower = makeCompactDoubleSpin(0.1, 1.0e8, 1, 550.0, QStringLiteral(" W"));
        m_spbMaxStroke = makeCompactDoubleSpin(0.1, 1.0e6, 1, 86.4, QStringLiteral(" °"));
        m_spbMinEffortMargin = makeCompactDoubleSpin(0.0, 95.0, 1, 15.0, QStringLiteral(" %"));

        m_foldActuator->addRow(QStringLiteral("作动类型:"), m_cmbActuatorType);
        m_foldActuator->addRow(QStringLiteral("主作动器:"), m_cmbPrimaryActuator);
        m_foldActuator->addRow(QStringLiteral("冗余副通道:"), m_cmbSecondaryActuator);
        m_foldActuator->addRow(QStringLiteral("降级工况:"), m_chkDegradedCheck);
        m_foldActuator->addRow(QStringLiteral("卡阻阻力:"), m_spbJamLoad);
        m_foldActuator->addRow(QStringLiteral("额定载荷:"), m_spbRatedEffort);
        m_foldActuator->addRow(QStringLiteral("额定功率:"), m_spbRatedPower);
        m_foldActuator->addRow(QStringLiteral("许用行程:"), m_spbMaxStroke);
        m_foldActuator->addRow(QStringLiteral("最小余量:"), m_spbMinEffortMargin);
        lay->addWidget(m_foldActuator);

        // 4. 基于频域振动响应的减振与隔振约束
        m_foldVibration = new FoldSection(QStringLiteral("频域减振与隔振约束"), page);
        m_foldVibration->setObjectName(QStringLiteral("mxOptVibrationFold"));
        m_foldVibration->setCheckable(true);
        m_foldVibration->setChecked(false);

        m_cmbVibOpMode = makeNarrowCombo(m_foldVibration);
        m_cmbVibOpMode->addItem(QStringLiteral("静力平衡工作点"), 0);
        m_cmbVibOpMode->addItem(QStringLiteral("已求解时刻帧"), 1);
        m_cmbVibOpMode->addItem(QStringLiteral("初始装配构型"), 2);

        m_cmbVibInput = makeNarrowCombo(m_foldVibration);
        m_cmbVibOutput = makeNarrowCombo(m_foldVibration);
        m_spbVibFreqMin = makeCompactDoubleSpin(0.01, 5000.0, 2, 5.0, QStringLiteral(" Hz"));
        m_spbVibFreqMax = makeCompactDoubleSpin(0.1, 20000.0, 1, 200.0, QStringLiteral(" Hz"));
        m_spbMaxPeakDb = makeCompactDoubleSpin(-120.0, 80.0, 1, -3.0, QStringLiteral(" dB"));
        m_spbTargetExcFreq = makeCompactDoubleSpin(0.0, 20000.0, 1, 0.0, QStringLiteral(" Hz"));
        m_spbTargetExcFreq->setToolTip(QStringLiteral("大于 0 时启用定频主激励固有频率避频约束；0 表示仅考核频带传递率峰值"));
        m_spbMinFreqSep = makeCompactDoubleSpin(0.0, 95.0, 1, 15.0, QStringLiteral(" %"));
        m_spbWeightVib = makeCompactDoubleSpin(0.0, 100.0, 2, 2.0);

        m_foldVibration->addRow(QStringLiteral("工作状态:"), m_cmbVibOpMode);
        m_foldVibration->addRow(QStringLiteral("激励输入:"), m_cmbVibInput);
        m_foldVibration->addRow(QStringLiteral("响应输出:"), m_cmbVibOutput);
        m_foldVibration->addRow(QStringLiteral("频带下限:"), m_spbVibFreqMin);
        m_foldVibration->addRow(QStringLiteral("频带上限:"), m_spbVibFreqMax);
        m_foldVibration->addRow(QStringLiteral("许用峰值:"), m_spbMaxPeakDb);
        m_foldVibration->addRow(QStringLiteral("避频主频:"), m_spbTargetExcFreq);
        m_foldVibration->addRow(QStringLiteral("避频裕度:"), m_spbMinFreqSep);
        m_foldVibration->addRow(QStringLiteral("减振权重:"), m_spbWeightVib);
        lay->addWidget(m_foldVibration);

        auto bindSync = [this] {
            if (!m_syncingUi)
            {
                syncConfigFromObjectivesUi();
                refreshOptimizationComparisonTable();
                persistToActiveModel();
            }
        };

        connect(m_foldTrans, &FoldWidget::enabledChanged, this, [bindSync](bool) { bindSync(); });
        connect(m_foldTraj, &FoldWidget::enabledChanged, this, [bindSync](bool) { bindSync(); });
        connect(m_foldActuator, &FoldWidget::enabledChanged, this, [bindSync](bool) { bindSync(); });
        connect(m_foldVibration, &FoldWidget::enabledChanged, this, [bindSync](bool) { bindSync(); });
        for (QComboBox* c : {m_cmbJointA, m_cmbJointB, m_cmbJointO4, m_cmbTargetMarker, m_cmbTrajMode,
                             m_cmbPrimaryActuator, m_cmbSecondaryActuator,
                             m_cmbVibOpMode, m_cmbVibInput, m_cmbVibOutput})
            connect(c, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [bindSync](int) { bindSync(); });
        connect(m_cmbActuatorType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (m_syncingUi)
                return;
            m_config.actuatorCollection = m_cmbActuatorType->currentData().toString();
            refreshModelEntityCombos();
            persistToActiveModel();
        });
        connect(m_chkDegradedCheck, &QCheckBox::toggled, this, [bindSync](bool) { bindSync(); });
        for (QDoubleSpinBox* s : {m_spbMinGamma, m_spbMinSigma, m_spbWeightTrans, m_spbMaxPosErr, m_spbWeightTraj,
                                  m_spbJamLoad, m_spbRatedEffort, m_spbRatedPower, m_spbMaxStroke, m_spbMinEffortMargin,
                                  m_spbVibFreqMin, m_spbVibFreqMax, m_spbMaxPeakDb,
                                  m_spbTargetExcFreq, m_spbMinFreqSep, m_spbWeightVib})
            connect(s, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [bindSync](double) { bindSync(); });

        connect(m_btnImportTrajCsv, &QPushButton::clicked, this, &mMotionOptimizationPanel::importTrajectoryCsvInteractive);
        connect(m_btnToggleOverlay, &QPushButton::toggled, this, [this](bool on) {
            m_overlayEnabled = on;
            if (on)
                syncTrajectoryOverlayToViewport();
            else
                clearTrajectoryOverlayFromViewport();
        });

        return page;
    }

    QWidget* mMotionOptimizationPanel::buildDoePage()
    {
        auto* page = new QWidget(this);
        page->setMinimumWidth(0);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldCfg = new FoldSection(QStringLiteral("试验设计采样设置"), page);
        m_cmbDoeMethod = makeNarrowCombo(foldCfg);
        m_cmbDoeMethod->addItem(QStringLiteral("拉丁超立方 (LHS)"), 0);
        m_cmbDoeMethod->addItem(QStringLiteral("正交试验表 (OA)"), 1);
        m_spbDoeSamples = makeCompactIntSpin(4, 256, 16);
        m_spbDoeSeed = makeCompactIntSpin(1, 999999, 2026);
        m_btnRunDoe = new QPushButton(QStringLiteral("运行试验设计"), foldCfg);
        MxMotionExt::styleMotionPrimaryButton(m_btnRunDoe);
        clampNarrowButton(m_btnRunDoe, 64);

        foldCfg->addRow(QStringLiteral("采样方法:"), m_cmbDoeMethod);
        foldCfg->addRow(QStringLiteral("样本数量:"), m_spbDoeSamples);
        foldCfg->addRow(QStringLiteral("随机种子:"), m_spbDoeSeed);
        foldCfg->addRow(m_btnRunDoe);
        lay->addWidget(foldCfg);

        auto* foldTbl = new FoldSection(QStringLiteral("DOE 采样响应矩阵"), page);
        m_tblDoe = new QTableWidget(0, 5, foldTbl);
        m_tblDoe->setHorizontalHeaderLabels({
            QStringLiteral("#"),
            QStringLiteral("目标J"),
            QStringLiteral("传动角"),
            QStringLiteral("误差"),
            QStringLiteral("余量")});
        static const char* kDoeHeaderTips[5] = {
            "样本序号",
            "综合目标函数 J",
            "全行程最小空间传动角 (°)",
            "三维轨迹位置拟合误差 RMSE (mm)",
            "控制工况作动载荷剩余裕度 (%)"};
        for (int c = 0; c < 5; ++c)
        {
            if (auto* hi = m_tblDoe->horizontalHeaderItem(c))
                hi->setToolTip(QString::fromUtf8(kDoeHeaderTips[c]));
        }
        styleManagementTable(m_tblDoe, 182);
        m_tblDoe->setColumnWidth(0, 26);
        for (int c = 1; c < 5; ++c)
            m_tblDoe->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Stretch);
        foldTbl->addRow(m_tblDoe);

        auto* doeBtnsHost = new QWidget(foldTbl);
        doeBtnsHost->setMinimumWidth(0);
        doeBtnsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* doeBtns = new QHBoxLayout(doeBtnsHost);
        doeBtns->setContentsMargins(0, 0, 0, 0);
        doeBtns->setSpacing(4);
        m_btnPopDoe = new QPushButton(QStringLiteral("宽幅矩阵窗"), doeBtnsHost);
        m_btnExportDoeCsv = new QPushButton(QStringLiteral("导出CSV"), doeBtnsHost);
        MxMotionExt::styleMotionSecondaryButton(m_btnPopDoe);
        MxMotionExt::styleMotionSecondaryButton(m_btnExportDoeCsv);
        clampNarrowButton(m_btnPopDoe, 48);
        clampNarrowButton(m_btnExportDoeCsv, 44);
        doeBtns->addWidget(m_btnPopDoe, 1);
        doeBtns->addWidget(m_btnExportDoeCsv, 1);
        foldTbl->addRow(doeBtnsHost);
        lay->addWidget(foldTbl);

        connect(m_cmbDoeMethod, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_syncingUi) return;
            m_config.doeMethod = (idx == 1) ? MxMotionExt::DoeSamplingMethod::OrthogonalArray : MxMotionExt::DoeSamplingMethod::LatinHypercube;
            persistToActiveModel();
        });
        connect(m_spbDoeSamples, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
            if (m_syncingUi) return;
            m_config.doeSampleCount = v;
            persistToActiveModel();
        });
        connect(m_spbDoeSeed, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
            if (m_syncingUi) return;
            m_config.randomSeed = v;
            persistToActiveModel();
        });
        connect(m_btnRunDoe, &QPushButton::clicked, this, &mMotionOptimizationPanel::runDoeInteractive);
        connect(m_btnPopDoe, &QPushButton::clicked, this, [this] { openPopoutViewer(3); });
        connect(m_btnExportDoeCsv, &QPushButton::clicked, this, &mMotionOptimizationPanel::exportResultCsvInteractive);

        return page;
    }

    QWidget* mMotionOptimizationPanel::buildSensitivityPage()
    {
        auto* page = new QWidget(this);
        page->setMinimumWidth(0);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldCfg = new FoldSection(QStringLiteral("参数灵敏度设置"), page);
        m_spbSensPerturb = makeCompactDoubleSpin(0.1, 20.0, 2, 2.0, QStringLiteral(" %"));
        m_cmbSensMetric = makeNarrowCombo(foldCfg);
        m_cmbSensMetric->addItem(QStringLiteral("综合目标贡献率 (%)"), 0);
        m_cmbSensMetric->addItem(QStringLiteral("最小传动角 (°)"), 1);
        m_cmbSensMetric->addItem(QStringLiteral("空间轨迹RMSE (mm)"), 2);
        m_cmbSensMetric->addItem(QStringLiteral("峰值作动载荷"), 3);
        m_cmbSensMetric->addItem(QStringLiteral("频带峰值增益 (dB)"), 4);
        m_btnRunSens = new QPushButton(QStringLiteral("计算参数灵敏度"), foldCfg);
        MxMotionExt::styleMotionPrimaryButton(m_btnRunSens);
        clampNarrowButton(m_btnRunSens, 64);

        foldCfg->addRow(QStringLiteral("微扰跨度比:"), m_spbSensPerturb);
        foldCfg->addRow(QStringLiteral("龙卷风指标:"), m_cmbSensMetric);
        foldCfg->addRow(m_btnRunSens);
        lay->addWidget(foldCfg);

        auto* foldChart = new FoldSection(QStringLiteral("归一化灵敏度龙卷风图"), page);
        m_tornadoChart = new MotionTornadoChartWidget(foldChart);
        foldChart->addRow(m_tornadoChart);

        auto* sensBtnsHost = new QWidget(foldChart);
        sensBtnsHost->setMinimumWidth(0);
        sensBtnsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* sensBtns = new QHBoxLayout(sensBtnsHost);
        sensBtns->setContentsMargins(0, 0, 0, 0);
        sensBtns->setSpacing(4);
        m_btnPopSens = new QPushButton(QStringLiteral("放大图"), sensBtnsHost);
        auto* btnExpSensImg = new QPushButton(QStringLiteral("导出图"), sensBtnsHost);
        m_btnExportSensCsv = new QPushButton(QStringLiteral("导出CSV"), sensBtnsHost);
        MxMotionExt::styleMotionSecondaryButton(m_btnPopSens);
        MxMotionExt::styleMotionSecondaryButton(btnExpSensImg);
        MxMotionExt::styleMotionSecondaryButton(m_btnExportSensCsv);
        clampNarrowButton(m_btnPopSens, 42);
        clampNarrowButton(btnExpSensImg, 42);
        clampNarrowButton(m_btnExportSensCsv, 42);
        btnExpSensImg->setToolTip(QStringLiteral("将归一化灵敏度龙卷风图导出为 PNG / SVG 矢量 / PDF"));
        sensBtns->addWidget(m_btnPopSens, 1);
        sensBtns->addWidget(btnExpSensImg, 1);
        sensBtns->addWidget(m_btnExportSensCsv, 1);
        foldChart->addRow(sensBtnsHost);
        lay->addWidget(foldChart);

        connect(btnExpSensImg, &QPushButton::clicked, this, [this] {
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                this, m_tornadoChart, QStringLiteral("sensitivity_tornado"), QStringLiteral("归一化灵敏度龙卷风图"));
        });

        connect(m_spbSensPerturb, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (m_syncingUi) return;
            m_config.sensitivityPerturbRatio = v * 0.01;
            persistToActiveModel();
        });
        connect(m_cmbSensMetric, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            refreshSensitivityViews();
        });
        connect(m_btnRunSens, &QPushButton::clicked, this, &mMotionOptimizationPanel::runSensitivityInteractive);
        connect(m_btnPopSens, &QPushButton::clicked, this, [this] { openPopoutViewer(0); });
        connect(m_btnExportSensCsv, &QPushButton::clicked, this, &mMotionOptimizationPanel::exportResultCsvInteractive);

        return page;
    }

    QWidget* mMotionOptimizationPanel::buildOptimizationPage()
    {
        auto* page = new QWidget(this);
        page->setMinimumWidth(0);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldSolver = new FoldSection(QStringLiteral("非线性寻优求解"), page);
        m_cmbOptAlgo = makeNarrowCombo(foldSolver);
        m_cmbOptAlgo->addItem(QStringLiteral("Nelder-Mead 单纯形"), 0);
        m_cmbOptAlgo->addItem(QStringLiteral("Powell 共轭方向法"), 1);
        m_spbMaxIters = makeCompactIntSpin(5, 500, 50);
        m_spbFuncTol = makeCompactDoubleSpin(1e-8, 1.0, 6, 1e-4);
        m_chkWarmDoe = new QCheckBox(QStringLiteral("LHS热启动"), foldSolver);
        m_chkWarmDoe->setMinimumWidth(44);
        m_chkWarmDoe->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_chkWarmDoe->setToolTip(QStringLiteral("寻优前自动执行拉丁超立方全局预探以避免死点局部极值"));
        m_chkWarmDoe->setChecked(true);

        foldSolver->addRow(QStringLiteral("寻优算法:"), m_cmbOptAlgo);
        foldSolver->addRow(QStringLiteral("最大迭代步:"), m_spbMaxIters);
        foldSolver->addRow(QStringLiteral("收敛容差:"), m_spbFuncTol);
        foldSolver->addRow(QStringLiteral("初值策略:"), m_chkWarmDoe);

        auto* runBtnsHost = new QWidget(foldSolver);
        runBtnsHost->setMinimumWidth(0);
        runBtnsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* runBtns = new QHBoxLayout(runBtnsHost);
        runBtns->setContentsMargins(0, 0, 0, 0);
        runBtns->setSpacing(4);
        m_btnStopOpt = new QPushButton(QStringLiteral("停止"), runBtnsHost);
        m_btnRunOpt = new QPushButton(QStringLiteral("开始寻优"), runBtnsHost);
        MxMotionExt::styleMotionSecondaryButton(m_btnStopOpt);
        MxMotionExt::styleMotionPrimaryButton(m_btnRunOpt);
        m_btnStopOpt->setEnabled(false);
        clampNarrowButton(m_btnStopOpt, 40);
        clampNarrowButton(m_btnRunOpt, 56);
        runBtns->addWidget(m_btnStopOpt, 1);
        runBtns->addWidget(m_btnRunOpt, 2);
        foldSolver->addRow(runBtnsHost);

        m_progressBar = new QProgressBar(foldSolver);
        m_progressBar->setMinimumWidth(44);
        m_progressBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_progressBar->setFixedHeight(18);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(0);
        m_progressBar->setVisible(false);
        foldSolver->addRow(m_progressBar);

        m_lblRunStatus = new QLabel(QStringLiteral("就绪"), foldSolver);
        m_lblRunStatus->setMinimumWidth(48);
        m_lblRunStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldSolver->addRow(m_lblRunStatus);
        lay->addWidget(foldSolver);

        auto* foldRes = new FoldSection(QStringLiteral("收敛历程与最优参数写回"), page);
        m_convChart = new MotionConvergenceChartWidget(foldRes);
        foldRes->addRow(m_convChart);

        m_tblCompare = new QTableWidget(7, 3, foldRes);
        m_tblCompare->setHorizontalHeaderLabels({
            QStringLiteral("关键指标"),
            QStringLiteral("初始"),
            QStringLiteral("最优")});
        const int compareTblHeight = std::max(216, 8 * MxFunctions::UiMetrics::controlHeight() + 6);
        styleManagementTable(m_tblCompare, compareTblHeight);
        m_tblCompare->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tblCompare->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblCompare->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_tblCompare->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_tblCompare->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        foldRes->addRow(m_tblCompare);

        auto* writeRowHost = new QWidget(foldRes);
        writeRowHost->setMinimumWidth(0);
        writeRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* writeRow = new QHBoxLayout(writeRowHost);
        writeRow->setContentsMargins(0, 0, 0, 0);
        writeRow->setSpacing(4);
        m_btnRestoreSnapshot = new QPushButton(QStringLiteral("撤销写回"), writeRowHost);
        m_btnWriteBack = new QPushButton(QStringLiteral("写回最优参数"), writeRowHost);
        MxMotionExt::styleMotionSecondaryButton(m_btnRestoreSnapshot);
        MxMotionExt::styleMotionPrimaryButton(m_btnWriteBack);
        m_btnRestoreSnapshot->setEnabled(false);
        m_btnWriteBack->setEnabled(false);
        clampNarrowButton(m_btnRestoreSnapshot, 48);
        clampNarrowButton(m_btnWriteBack, 64);
        writeRow->addWidget(m_btnRestoreSnapshot, 1);
        writeRow->addWidget(m_btnWriteBack, 2);
        foldRes->addRow(writeRowHost);

        auto* reportRowHost = new QWidget(foldRes);
        reportRowHost->setMinimumWidth(0);
        reportRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* reportRow = new QHBoxLayout(reportRowHost);
        reportRow->setContentsMargins(0, 0, 0, 0);
        reportRow->setSpacing(4);
        m_btnPopReport = new QPushButton(QStringLiteral("报告窗"), reportRowHost);
        auto* btnExpConvImg = new QPushButton(QStringLiteral("导出图"), reportRowHost);
        m_btnExportOptCsv = new QPushButton(QStringLiteral("导出CSV"), reportRowHost);
        MxMotionExt::styleMotionSecondaryButton(m_btnPopReport);
        MxMotionExt::styleMotionSecondaryButton(btnExpConvImg);
        MxMotionExt::styleMotionSecondaryButton(m_btnExportOptCsv);
        clampNarrowButton(m_btnPopReport, 42);
        clampNarrowButton(btnExpConvImg, 42);
        clampNarrowButton(m_btnExportOptCsv, 42);
        btnExpConvImg->setToolTip(QStringLiteral("将寻优收敛曲线导出为 PNG / SVG 矢量 / PDF"));
        reportRow->addWidget(m_btnPopReport, 1);
        reportRow->addWidget(btnExpConvImg, 1);
        reportRow->addWidget(m_btnExportOptCsv, 1);
        foldRes->addRow(reportRowHost);

        connect(btnExpConvImg, &QPushButton::clicked, this, [this] {
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                this, m_convChart, QStringLiteral("optimization_convergence"), QStringLiteral("设计寻优迭代收敛曲线"));
        });

        lay->addWidget(foldRes);

        connect(m_cmbOptAlgo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_syncingUi) return;
            m_config.algorithm = (idx == 1) ? MxMotionExt::OptimizationAlgorithm::PowellDirection : MxMotionExt::OptimizationAlgorithm::NelderMeadSimplex;
            persistToActiveModel();
        });
        connect(m_spbMaxIters, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
            if (m_syncingUi) return;
            m_config.maxIterations = v;
            persistToActiveModel();
        });
        connect(m_spbFuncTol, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (m_syncingUi) return;
            m_config.functionTolerance = v;
            persistToActiveModel();
        });
        connect(m_chkWarmDoe, &QCheckBox::toggled, this, [this](bool on) {
            if (m_syncingUi) return;
            m_config.warmStartFromDoe = on;
            persistToActiveModel();
        });

        connect(m_btnStopOpt, &QPushButton::clicked, this, [this] { m_stopRequested.store(true); });
        connect(m_btnRunOpt, &QPushButton::clicked, this, &mMotionOptimizationPanel::runOptimizationInteractive);
        connect(m_btnWriteBack, &QPushButton::clicked, this, &mMotionOptimizationPanel::writeOptimalBackInteractive);
        connect(m_btnRestoreSnapshot, &QPushButton::clicked, this, &mMotionOptimizationPanel::restoreSnapshotInteractive);
        connect(m_btnPopReport, &QPushButton::clicked, this, [this] { openPopoutViewer(1); });
        connect(m_btnExportOptCsv, &QPushButton::clicked, this, &mMotionOptimizationPanel::exportResultCsvInteractive);

        refreshOptimizationComparisonTable();
        return page;
    }

    void mMotionOptimizationPanel::openOptimizationPanel(Page page)
    {
        setEditing(true);
        loadFromActiveModel();
        switchPage(page);
        if (m_overlayEnabled && !m_config.targetTrajectory.isEmpty())
            syncTrajectoryOverlayToViewport();
    }

    void mMotionOptimizationPanel::openOptimizationPanelByIndex(int pageIndex)
    {
        openOptimizationPanel(static_cast<Page>(std::clamp(pageIndex, 0, 4)));
    }

    void mMotionOptimizationPanel::uneditOptimizationPanel()
    {
        if (!isEditing())
            return;
        m_stopRequested.store(true);
        clearTrajectoryOverlayFromViewport();
        setEditing(false);
    }

    void mMotionOptimizationPanel::switchPage(Page page)
    {
        m_currentPage = page;
        const int idx = std::clamp(static_cast<int>(page), 0, 4);
        if (idx < m_pageBtns.size())
        {
            const QSignalBlocker b(m_pageBtnGroup);
            m_pageBtns[idx]->setChecked(true);
        }
        if (m_pageStack)
            m_pageStack->setCurrentIndex(idx);
    }

    void mMotionOptimizationPanel::loadFromActiveModel()
    {
        m_syncingUi = true;
        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        if (md)
            MxMotionExt::syncRecordToDocument(md, rec);

        MxMotionExt::MotionDesignOptimizer::loadConfigFromDocument(rec.extDoc, m_vars, m_config);
        if (m_vars.empty())
            m_vars = MxMotionExt::MotionDesignOptimizer::discoverCandidateVariables(rec.extDoc);

        refreshModelEntityCombos();
        refreshVariableTable();
        if (!m_vars.empty())
            selectVariableRow(0);
        else
            m_selectedVarIndex = -1;

        refreshObjectivesUiFromConfig();
        m_syncingUi = false;
    }

    void mMotionOptimizationPanel::persistToActiveModel()
    {
        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        MxMotionExt::MotionDesignOptimizer::saveConfigToRecord(md, rec, m_vars, m_config);
    }

    void mMotionOptimizationPanel::refreshModelEntityCombos()
    {
        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        if (md)
            MxMotionExt::syncRecordToDocument(md, rec);
        const auto& doc = rec.extDoc;

        const QSignalBlocker bs(m_cmbScenario);
        m_cmbScenario->clear();
        for (const auto& v : doc.collection(QStringLiteral("scenarios")))
        {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            m_cmbScenario->addItem(o.value(QStringLiteral("name")).toString(QStringLiteral("方案 %1").arg(id)), id);
        }
        const int sIdx = m_cmbScenario->findData(m_config.scenarioId);
        if (sIdx >= 0)
            m_cmbScenario->setCurrentIndex(sIdx);

        auto fillJointCombo = [&](QComboBox* cmb, int selectedId) {
            const QSignalBlocker b(cmb);
            cmb->clear();
            cmb->addItem(QStringLiteral("自动识别"), -1);
            for (const auto& v : doc.collection(QStringLiteral("joints")))
            {
                const QJsonObject j = v.toObject();
                const int jid = j.value(QStringLiteral("id")).toInt(-1);
                cmb->addItem(QStringLiteral("[%1] %2").arg(jid).arg(j.value(QStringLiteral("name")).toString()), jid);
            }
            const int idx = cmb->findData(selectedId);
            cmb->setCurrentIndex(idx >= 0 ? idx : 0);
        };
        fillJointCombo(m_cmbJointA, m_config.couplerJointAId);
        fillJointCombo(m_cmbJointB, m_config.sharedJointBId);
        fillJointCombo(m_cmbJointO4, m_config.followerPivotJointO4Id);

        {
            const QSignalBlocker bm(m_cmbTargetMarker);
            m_cmbTargetMarker->clear();
            for (const auto& v : doc.collection(QStringLiteral("markers")))
            {
                const QJsonObject m = v.toObject();
                const int mid = m.value(QStringLiteral("id")).toInt(-1);
                m_cmbTargetMarker->addItem(QStringLiteral("[%1] %2").arg(mid).arg(m.value(QStringLiteral("name")).toString()), mid);
            }
            const int idx = m_cmbTargetMarker->findData(m_config.targetMarkerId);
            if (idx >= 0)
                m_cmbTargetMarker->setCurrentIndex(idx);
        }

        {
            const QSignalBlocker bp(m_cmbPrimaryActuator);
            const QSignalBlocker bsec(m_cmbSecondaryActuator);
            m_cmbPrimaryActuator->clear();
            m_cmbSecondaryActuator->clear();
            m_cmbSecondaryActuator->addItem(QStringLiteral("无 (单通道)"), -1);
            for (const auto& v : doc.collection(m_config.actuatorCollection))
            {
                const QJsonObject a = v.toObject();
                const int aid = a.value(QStringLiteral("id")).toInt(-1);
                const QString label = QStringLiteral("[%1] %2").arg(aid).arg(a.value(QStringLiteral("name")).toString());
                m_cmbPrimaryActuator->addItem(label, aid);
                m_cmbSecondaryActuator->addItem(label, aid);
            }
            const int pIdx = m_cmbPrimaryActuator->findData(m_config.primaryActuatorId);
            if (pIdx >= 0) m_cmbPrimaryActuator->setCurrentIndex(pIdx);
            const int secIdx = m_cmbSecondaryActuator->findData(m_config.secondaryActuatorId);
            m_cmbSecondaryActuator->setCurrentIndex(secIdx >= 0 ? secIdx : 0);
        }

        if (m_cmbVibInput && m_cmbVibOutput)
        {
            QVector<MotionOcc::LinearizationChannelSpec> inSpecs, outSpecs;
            MotionOcc::MotionLinearizationEngine::discoverChannels(doc, inSpecs, outSpecs);

            const QSignalBlocker bi(m_cmbVibInput);
            const QSignalBlocker bo(m_cmbVibOutput);
            m_cmbVibInput->clear();
            m_cmbVibOutput->clear();
            m_cmbVibInput->addItem(QStringLiteral("自动选择首激励通道"), QString());
            for (const auto& sp : inSpecs)
            {
                const QString uTag = sp.unit.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(sp.unit);
                m_cmbVibInput->addItem(sp.label + uTag, sp.key);
            }
            m_cmbVibOutput->addItem(QStringLiteral("自动选择首响应通道"), QString());
            for (const auto& sp : outSpecs)
            {
                const QString uTag = sp.unit.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(sp.unit);
                m_cmbVibOutput->addItem(sp.label + uTag, sp.key);
            }
            const int inIdx = m_cmbVibInput->findData(m_config.vibInputChannelKey);
            m_cmbVibInput->setCurrentIndex(inIdx >= 0 ? inIdx : 0);
            const int outIdx = m_cmbVibOutput->findData(m_config.vibOutputChannelKey);
            m_cmbVibOutput->setCurrentIndex(outIdx >= 0 ? outIdx : 0);
        }
    }

    void mMotionOptimizationPanel::populateEntityComboForKind(MxMotionExt::DesignVariableKind kind)
    {
        int modelId = 0;
        currentModelData(&modelId);
        const auto& doc = MotionModelStore::instance().ensure(modelId).extDoc;

        QString col = QStringLiteral("joints");
        switch (kind)
        {
        case MxMotionExt::DesignVariableKind::JointOrigin:      col = QStringLiteral("joints"); break;
        case MxMotionExt::DesignVariableKind::MarkerPosition:   col = QStringLiteral("markers"); break;
        case MxMotionExt::DesignVariableKind::BodyPlacement:    col = QStringLiteral("bodies"); break;
        case MxMotionExt::DesignVariableKind::SpringStiffness:
        case MxMotionExt::DesignVariableKind::SpringFreeLength: col = QStringLiteral("springs"); break;
        case MxMotionExt::DesignVariableKind::BushingStiffness: col = QStringLiteral("vectorForces"); break;
        case MxMotionExt::DesignVariableKind::ActuatorMount:    col = QStringLiteral("ehaActuators"); break;
        case MxMotionExt::DesignVariableKind::ControllerGain:   col = QStringLiteral("controllers"); break;
        case MxMotionExt::DesignVariableKind::CustomField:      col = QStringLiteral("joints"); break;
        }

        const QSignalBlocker b1(m_cmbVarEntity);
        const QSignalBlocker b2(m_cmbVarLinkedEntity);
        m_cmbVarEntity->clear();
        m_cmbVarLinkedEntity->clear();
        m_cmbVarLinkedEntity->addItem(QStringLiteral("不联动"), QString());

        auto addCollectionItems = [&](const QString& cName) {
            for (const auto& v : doc.collection(cName))
            {
                const QJsonObject o = v.toObject();
                if (kind == MxMotionExt::DesignVariableKind::BushingStiffness
                    && o.value(QStringLiteral("loadType")).toString() != QLatin1String("Bushing"))
                    continue;
                if (kind == MxMotionExt::DesignVariableKind::BodyPlacement
                    && o.value(QStringLiteral("isFixed")).toBool(false))
                    continue;
                const int id = o.value(QStringLiteral("id")).toInt(-1);
                const QString token = QStringLiteral("%1:%2").arg(cName).arg(id);
                const QString text = QStringLiteral("[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
                m_cmbVarEntity->addItem(text, token);
                m_cmbVarLinkedEntity->addItem(text, token);
            }
        };

        if (kind == MxMotionExt::DesignVariableKind::ActuatorMount)
        {
            for (const char* ac : {"ehaActuators", "emaActuators", "hydraulicCylinders", "springs", "scalarForces", "tensionCables"})
                addCollectionItems(QString::fromLatin1(ac));
        }
        else if (kind == MxMotionExt::DesignVariableKind::ControllerGain)
        {
            addCollectionItems(QStringLiteral("controllers"));
            addCollectionItems(QStringLiteral("inverters"));
        }
        else
        {
            addCollectionItems(col);
        }
    }

    void mMotionOptimizationPanel::populateFieldComboForKind(MxMotionExt::DesignVariableKind kind)
    {
        const QSignalBlocker bf(m_cmbVarField);
        m_cmbVarField->clear();
        switch (kind)
        {
        case MxMotionExt::DesignVariableKind::JointOrigin:
            m_cmbVarField->addItems({QStringLiteral("origin.x"), QStringLiteral("origin.y"), QStringLiteral("origin.z")});
            break;
        case MxMotionExt::DesignVariableKind::MarkerPosition:
            m_cmbVarField->addItems({QStringLiteral("localPosition.x"), QStringLiteral("localPosition.y"), QStringLiteral("localPosition.z")});
            break;
        case MxMotionExt::DesignVariableKind::BodyPlacement:
            m_cmbVarField->addItems({QStringLiteral("placementOffset.x"), QStringLiteral("placementOffset.y"), QStringLiteral("placementOffset.z"),
                                     QStringLiteral("centerOfMass.x"), QStringLiteral("centerOfMass.y"), QStringLiteral("centerOfMass.z")});
            break;
        case MxMotionExt::DesignVariableKind::SpringStiffness:
            m_cmbVarField->addItems({QStringLiteral("stiffness"), QStringLiteral("damping"), QStringLiteral("preload")});
            break;
        case MxMotionExt::DesignVariableKind::SpringFreeLength:
            m_cmbVarField->addItems({QStringLiteral("freeValue"), QStringLiteral("installValue")});
            break;
        case MxMotionExt::DesignVariableKind::BushingStiffness:
            m_cmbVarField->addItems({
                QStringLiteral("stiffness.0"), QStringLiteral("stiffness.1"), QStringLiteral("stiffness.2"),
                QStringLiteral("stiffness.3"), QStringLiteral("stiffness.4"), QStringLiteral("stiffness.5"),
                QStringLiteral("damping.0"), QStringLiteral("damping.1"), QStringLiteral("damping.2"),
                QStringLiteral("damping.3"), QStringLiteral("damping.4"), QStringLiteral("damping.5")});
            break;
        case MxMotionExt::DesignVariableKind::ActuatorMount:
            m_cmbVarField->addItems({
                QStringLiteral("localI.x"), QStringLiteral("localI.y"), QStringLiteral("localI.z"),
                QStringLiteral("localJ.x"), QStringLiteral("localJ.y"), QStringLiteral("localJ.z")});
            break;
        case MxMotionExt::DesignVariableKind::ControllerGain:
            m_cmbVarField->addItems({QStringLiteral("kp"), QStringLiteral("ki"), QStringLiteral("kd"),
                                     QStringLiteral("kpPosition"), QStringLiteral("kpSpeed")});
            break;
        case MxMotionExt::DesignVariableKind::CustomField:
            m_cmbVarField->addItems({
                QStringLiteral("origin.x"), QStringLiteral("origin.y"), QStringLiteral("origin.z"),
                QStringLiteral("stiffness"), QStringLiteral("damping"), QStringLiteral("preload"),
                QStringLiteral("kp"), QStringLiteral("ki"), QStringLiteral("kd"),
                QStringLiteral("pistonDiameter"), QStringLiteral("rodDiameter"), QStringLiteral("stroke"),
                QStringLiteral("ratedFlowLpm"), QStringLiteral("gearRatio"), QStringLiteral("screwLead")});
            break;
        }
    }

    void mMotionOptimizationPanel::refreshVariableTable()
    {
        const QSignalBlocker bt(m_tblVars);
        m_tblVars->setRowCount(static_cast<int>(m_vars.size()));
        for (int i = 0; i < static_cast<int>(m_vars.size()); ++i)
        {
            const auto& v = m_vars[static_cast<std::size_t>(i)];
            auto* chkItem = new QTableWidgetItem();
            chkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
            chkItem->setCheckState(v.enabled ? Qt::Checked : Qt::Unchecked);
            m_tblVars->setItem(i, 0, chkItem);

            auto* nameItem = new QTableWidgetItem(v.name);
            nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            nameItem->setToolTip(QStringLiteral("%1 [%2:%3.%4]")
                                     .arg(v.name, v.collection).arg(v.entityId).arg(v.fieldPath));
            m_tblVars->setItem(i, 1, nameItem);

            auto* initItem = new QTableWidgetItem(QString::number(v.initialValue, 'g', 4));
            initItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_tblVars->setItem(i, 2, initItem);

            auto* rangeItem = new QTableWidgetItem(
                QStringLiteral("[%1,%2]").arg(v.lowerBound, 0, 'g', 3).arg(v.upperBound, 0, 'g', 3));
            rangeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_tblVars->setItem(i, 3, rangeItem);
        }
    }

    void mMotionOptimizationPanel::selectVariableRow(int row)
    {
        m_syncingUi = true;
        m_selectedVarIndex = (row >= 0 && row < static_cast<int>(m_vars.size())) ? row : -1;
        if (m_selectedVarIndex >= 0)
        {
            m_tblVars->selectRow(m_selectedVarIndex);
            const auto& v = m_vars[static_cast<std::size_t>(m_selectedVarIndex)];
            m_edtVarName->setText(v.name);
            const int kIdx = m_cmbVarKind->findData(static_cast<int>(v.kind));
            if (kIdx >= 0) m_cmbVarKind->setCurrentIndex(kIdx);

            populateEntityComboForKind(v.kind);
            populateFieldComboForKind(v.kind);

            const QString token = QStringLiteral("%1:%2").arg(v.collection).arg(v.entityId);
            const int eIdx = m_cmbVarEntity->findData(token);
            if (eIdx >= 0) m_cmbVarEntity->setCurrentIndex(eIdx);
            if (!v.fieldPath.isEmpty() && m_cmbVarField->findText(v.fieldPath) < 0)
                m_cmbVarField->addItem(v.fieldPath);
            const int fIdx = m_cmbVarField->findText(v.fieldPath);
            if (fIdx >= 0) m_cmbVarField->setCurrentIndex(fIdx);

            if (!v.linkedTargets.empty())
            {
                const auto& lt = v.linkedTargets.front();
                const int lIdx = m_cmbVarLinkedEntity->findData(QStringLiteral("%1:%2").arg(lt.collection).arg(lt.entityId));
                m_cmbVarLinkedEntity->setCurrentIndex(lIdx >= 0 ? lIdx : 0);
            }
            else
            {
                m_cmbVarLinkedEntity->setCurrentIndex(0);
            }

            const QString sfx = v.unit.isEmpty() ? QString() : (QLatin1Char(' ') + v.unit);
            m_spbVarMin->setSuffix(sfx);
            m_spbVarInit->setSuffix(sfx);
            m_spbVarMax->setSuffix(sfx);
            m_spbVarMin->setValue(v.lowerBound);
            m_spbVarInit->setValue(v.initialValue);
            m_spbVarMax->setValue(v.upperBound);
        }
        m_syncingUi = false;
    }

    void mMotionOptimizationPanel::commitSelectedVariableEdits()
    {
        if (m_selectedVarIndex < 0 || m_selectedVarIndex >= static_cast<int>(m_vars.size()))
            return;

        int modelId = 0;
        currentModelData(&modelId);
        const auto& doc = MotionModelStore::instance().ensure(modelId).extDoc;

        auto& v = m_vars[static_cast<std::size_t>(m_selectedVarIndex)];
        v.name = m_edtVarName->text().trimmed().isEmpty() ? v.name : m_edtVarName->text().trimmed();
        v.kind = static_cast<MxMotionExt::DesignVariableKind>(m_cmbVarKind->currentData().toInt());

        const QString entToken = m_cmbVarEntity->currentData().toString();
        const int sep = entToken.indexOf(QLatin1Char(':'));
        if (sep > 0)
        {
            v.collection = entToken.left(sep);
            v.entityId = entToken.mid(sep + 1).toInt();
        }
        v.fieldPath = m_cmbVarField->currentText().trimmed();
        v.unit = MxMotionExt::MotionDesignOptimizer::defaultUnitForVariable(v.kind, doc, v.collection, v.entityId, v.fieldPath);

        const QString linkToken = m_cmbVarLinkedEntity->currentData().toString();
        const int lSep = linkToken.indexOf(QLatin1Char(':'));
        if (lSep > 0)
        {
            // 若原已有多个关联目标（如算例预设的多铰点联动）且首个与当前下拉一致则完整保留，否则更新为单对称目标
            const QString lCol = linkToken.left(lSep);
            const int lId = linkToken.mid(lSep + 1).toInt();
            if (v.linkedTargets.empty() || v.linkedTargets.front().collection != lCol || v.linkedTargets.front().entityId != lId)
            {
                v.linkedTargets.clear();
                MxMotionExt::MotionLinkedFieldTarget lt;
                lt.collection = lCol;
                lt.entityId = lId;
                lt.fieldPath = v.fieldPath;
                lt.scale = 1.0;
                v.linkedTargets.push_back(lt);
            }
        }
        else if (m_cmbVarLinkedEntity->currentIndex() == 0 && v.linkedTargets.size() == 1)
        {
            v.linkedTargets.clear();
        }

        v.lowerBound = m_spbVarMin->value();
        v.initialValue = m_spbVarInit->value();
        v.upperBound = m_spbVarMax->value();

        const QString sfx = v.unit.isEmpty() ? QString() : (QLatin1Char(' ') + v.unit);
        m_spbVarMin->setSuffix(sfx);
        m_spbVarInit->setSuffix(sfx);
        m_spbVarMax->setSuffix(sfx);

        refreshVariableTable();
        const QSignalBlocker bt(m_tblVars);
        m_tblVars->selectRow(m_selectedVarIndex);
        persistToActiveModel();
    }

    void mMotionOptimizationPanel::refreshObjectivesUiFromConfig()
    {
        m_syncingUi = true;
        m_foldTrans->setChecked(m_config.enableTransmissionCheck);
        const int idxA = m_cmbJointA->findData(m_config.couplerJointAId);
        m_cmbJointA->setCurrentIndex(idxA >= 0 ? idxA : 0);
        const int idxB = m_cmbJointB->findData(m_config.sharedJointBId);
        m_cmbJointB->setCurrentIndex(idxB >= 0 ? idxB : 0);
        const int idxO4 = m_cmbJointO4->findData(m_config.followerPivotJointO4Id);
        m_cmbJointO4->setCurrentIndex(idxO4 >= 0 ? idxO4 : 0);
        m_spbMinGamma->setValue(m_config.minAllowedTransmissionDeg);
        m_spbMinSigma->setValue(m_config.minAllowedSingularValue);
        m_spbWeightTrans->setValue(m_config.weightTransmission);

        m_foldTraj->setChecked(m_config.enableTrajectoryFit);
        const int idxMk = m_cmbTargetMarker->findData(m_config.targetMarkerId);
        if (idxMk >= 0) m_cmbTargetMarker->setCurrentIndex(idxMk);
        m_cmbTrajMode->setCurrentIndex(m_config.matchOrientation ? 1 : 0);
        m_spbMaxPosErr->setValue(m_config.maxAllowedPosRmseMm);
        m_spbWeightTraj->setValue(m_config.weightTrajectory);
        m_lblTrajCount->setText(m_config.targetTrajectory.isEmpty()
            ? QStringLiteral("未导入 (0 点)")
            : QStringLiteral("已载入 %1 点").arg(m_config.targetTrajectory.size()));

        m_foldActuator->setChecked(m_config.enableActuatorCapability);
        const int actTypeIdx = m_cmbActuatorType->findData(m_config.actuatorCollection);
        if (actTypeIdx >= 0) m_cmbActuatorType->setCurrentIndex(actTypeIdx);
        const int pIdx = m_cmbPrimaryActuator->findData(m_config.primaryActuatorId);
        if (pIdx >= 0) m_cmbPrimaryActuator->setCurrentIndex(pIdx);
        const int sIdx = m_cmbSecondaryActuator->findData(m_config.secondaryActuatorId);
        m_cmbSecondaryActuator->setCurrentIndex(sIdx >= 0 ? sIdx : 0);
        m_chkDegradedCheck->setChecked(m_config.checkSingleChannelDegraded);
        m_spbJamLoad->setValue(m_config.jamResistiveLoad);
        m_spbRatedEffort->setValue(m_config.ratedEffort);
        m_spbRatedPower->setValue(m_config.ratedPowerW);
        m_spbMaxStroke->setValue(m_config.maxStrokeLimit);
        m_spbMinEffortMargin->setValue(m_config.minEffortMarginPct);

        if (m_foldVibration)
        {
            m_foldVibration->setChecked(m_config.enableVibrationIsolation);
            const int opIdx = m_cmbVibOpMode->findData(m_config.vibOperatingPointMode);
            m_cmbVibOpMode->setCurrentIndex(opIdx >= 0 ? opIdx : 0);
            const int viIdx = m_cmbVibInput->findData(m_config.vibInputChannelKey);
            m_cmbVibInput->setCurrentIndex(viIdx >= 0 ? viIdx : 0);
            const int voIdx = m_cmbVibOutput->findData(m_config.vibOutputChannelKey);
            m_cmbVibOutput->setCurrentIndex(voIdx >= 0 ? voIdx : 0);
            m_spbVibFreqMin->setValue(m_config.vibFreqMinHz);
            m_spbVibFreqMax->setValue(m_config.vibFreqMaxHz);
            m_spbMaxPeakDb->setValue(m_config.maxAllowedPeakGainDb);
            m_spbTargetExcFreq->setValue(m_config.targetExcitationFreqHz);
            m_spbMinFreqSep->setValue(m_config.minFreqSeparationPct);
            m_spbWeightVib->setValue(m_config.weightVibration);
        }

        m_cmbDoeMethod->setCurrentIndex(m_config.doeMethod == MxMotionExt::DoeSamplingMethod::OrthogonalArray ? 1 : 0);
        m_spbDoeSamples->setValue(m_config.doeSampleCount);
        m_spbDoeSeed->setValue(m_config.randomSeed);
        m_spbSensPerturb->setValue(m_config.sensitivityPerturbRatio * 100.0);

        m_cmbOptAlgo->setCurrentIndex(m_config.algorithm == MxMotionExt::OptimizationAlgorithm::PowellDirection ? 1 : 0);
        m_spbMaxIters->setValue(m_config.maxIterations);
        m_spbFuncTol->setValue(m_config.functionTolerance);
        m_chkWarmDoe->setChecked(m_config.warmStartFromDoe);
        m_syncingUi = false;
    }

    void mMotionOptimizationPanel::syncConfigFromObjectivesUi()
    {
        m_config.enableTransmissionCheck = m_foldTrans->isChecked();
        m_config.couplerJointAId = variantToIntOr(m_cmbJointA->currentData(), -1);
        m_config.sharedJointBId = variantToIntOr(m_cmbJointB->currentData(), -1);
        m_config.followerPivotJointO4Id = variantToIntOr(m_cmbJointO4->currentData(), -1);
        m_config.minAllowedTransmissionDeg = m_spbMinGamma->value();
        m_config.minAllowedSingularValue = m_spbMinSigma->value();
        m_config.weightTransmission = m_spbWeightTrans->value();

        m_config.enableTrajectoryFit = m_foldTraj->isChecked();
        m_config.targetMarkerId = variantToIntOr(m_cmbTargetMarker->currentData(), -1);
        m_config.matchOrientation = m_cmbTrajMode->currentData().toBool();
        m_config.maxAllowedPosRmseMm = m_spbMaxPosErr->value();
        m_config.weightTrajectory = m_spbWeightTraj->value();

        m_config.enableActuatorCapability = m_foldActuator->isChecked();
        m_config.actuatorCollection = m_cmbActuatorType->currentData().toString();
        m_config.primaryActuatorId = variantToIntOr(m_cmbPrimaryActuator->currentData(), 1);
        m_config.secondaryActuatorId = variantToIntOr(m_cmbSecondaryActuator->currentData(), -1);
        m_config.checkSingleChannelDegraded = m_chkDegradedCheck->isChecked();
        m_config.jamResistiveLoad = m_spbJamLoad->value();
        m_config.ratedEffort = m_spbRatedEffort->value();
        m_config.ratedPowerW = m_spbRatedPower->value();
        m_config.maxStrokeLimit = m_spbMaxStroke->value();
        m_config.minEffortMarginPct = m_spbMinEffortMargin->value();

        if (m_foldVibration)
        {
            m_config.enableVibrationIsolation = m_foldVibration->isChecked();
            m_config.vibOperatingPointMode = variantToIntOr(m_cmbVibOpMode->currentData(), 0);
            m_config.vibInputChannelKey = m_cmbVibInput->currentData().toString();
            m_config.vibOutputChannelKey = m_cmbVibOutput->currentData().toString();
            m_config.vibFreqMinHz = m_spbVibFreqMin->value();
            m_config.vibFreqMaxHz = std::max(m_config.vibFreqMinHz * 1.01, m_spbVibFreqMax->value());
            m_config.maxAllowedPeakGainDb = m_spbMaxPeakDb->value();
            m_config.targetExcitationFreqHz = m_spbTargetExcFreq->value();
            m_config.minFreqSeparationPct = m_spbMinFreqSep->value();
            m_config.weightVibration = m_spbWeightVib->value();
        }
    }

    void mMotionOptimizationPanel::runDoeInteractive()
    {
        if (m_isRunningTask)
            return;
        m_isRunningTask = true;
        m_stopRequested.store(false);

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        if (md)
            MxMotionExt::syncRecordToDocument(md, rec);

        const auto docSnap = rec.extDoc;
        auto varsSnap = m_vars;
        const auto cfgSnap = m_config;

        MotionOcc::NativeMotionInput baselineInput;
        const MotionOcc::NativeMotionInput* pBase = nullptr;
        QString prepErr;
        if (md && MxMotionExt::prepareBaseNativeMotion(md, rec, cfgSnap.scenarioId, baselineInput, prepErr))
            pBase = &baselineInput;

        QPointer<mMotionOptimizationPanel> self(this);
        MxMotionExt::OptimizationCallbacks cb;
        cb.stopRequested = [self] { return !self || self->m_stopRequested.load(); };
        cb.progress = [](int, int, const QString&) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
        };

        auto doeRes = MxMotionExt::MotionDesignOptimizer::runDoeStudy(docSnap, varsSnap, cfgSnap, pBase, cb);
        if (!self)
            return;
        m_result.doe = std::move(doeRes);
        refreshDoeTable();
        m_isRunningTask = false;
    }

    void mMotionOptimizationPanel::runSensitivityInteractive()
    {
        if (m_isRunningTask)
            return;
        m_isRunningTask = true;
        m_stopRequested.store(false);

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        if (md)
            MxMotionExt::syncRecordToDocument(md, rec);

        const auto docSnap = rec.extDoc;
        auto varsSnap = m_vars;
        const auto cfgSnap = m_config;

        MotionOcc::NativeMotionInput baselineInput;
        const MotionOcc::NativeMotionInput* pBase = nullptr;
        QString prepErr;
        if (md && MxMotionExt::prepareBaseNativeMotion(md, rec, cfgSnap.scenarioId, baselineInput, prepErr))
            pBase = &baselineInput;

        QPointer<mMotionOptimizationPanel> self(this);
        MxMotionExt::OptimizationCallbacks cb;
        cb.stopRequested = [self] { return !self || self->m_stopRequested.load(); };
        cb.progress = [](int, int, const QString&) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
        };

        auto sensRes = MxMotionExt::MotionDesignOptimizer::runSensitivityAnalysis(docSnap, varsSnap, cfgSnap, pBase, cb);
        if (!self)
            return;
        m_result.sensitivities = std::move(sensRes);
        refreshSensitivityViews();
        m_isRunningTask = false;
    }

    void mMotionOptimizationPanel::runOptimizationInteractive()
    {
        if (m_isRunningTask)
            return;
        m_isRunningTask = true;
        m_stopRequested.store(false);

        auto setEditControlsEnabled = [this](bool en) {
            if (m_cmbScenario) m_cmbScenario->setEnabled(en);
            if (m_tblVars) m_tblVars->setEnabled(en);
            if (m_btnAddVar) m_btnAddVar->setEnabled(en);
            if (m_btnDelVar) m_btnDelVar->setEnabled(en);
            if (m_btnDiscoverVars) m_btnDiscoverVars->setEnabled(en);
        };

        setEditControlsEnabled(false);
        m_btnRunOpt->setEnabled(false);
        m_btnStopOpt->setEnabled(true);
        m_progressBar->setVisible(true);
        m_progressBar->setValue(2);
        m_lblRunStatus->setText(QStringLiteral("正在初始化寻优模型…"));

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        if (md)
            MxMotionExt::syncRecordToDocument(md, rec);

        const auto docSnap = rec.extDoc;
        auto varsSnap = m_vars;
        const auto cfgSnap = m_config;

        MotionOcc::NativeMotionInput baselineInput;
        const MotionOcc::NativeMotionInput* pBase = nullptr;
        QString prepErr;
        if (md && MxMotionExt::prepareBaseNativeMotion(md, rec, cfgSnap.scenarioId, baselineInput, prepErr))
            pBase = &baselineInput;

        m_result.history.clear();
        QPointer<mMotionOptimizationPanel> self(this);
        MxMotionExt::OptimizationCallbacks cb;
        cb.stopRequested = [self] { return !self || self->m_stopRequested.load(); };
        cb.progress = [self](int cur, int total, const QString& stage) {
            if (!self)
                return;
            const int pct = std::clamp((cur * 95) / std::max(1, total), 3, 98);
            self->m_progressBar->setValue(pct);
            self->m_lblRunStatus->setText(stage);
            self->m_lblRunStatus->setToolTip(stage);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        };
        cb.onIteration = [self, minAllowG = cfgSnap.minAllowedTransmissionDeg](const MxMotionExt::MotionOptimizationIteration& it) {
            if (!self)
                return;
            if (self->m_result.history.empty() || self->m_result.history.back().iteration != it.iteration)
                self->m_result.history.push_back(it);
            self->m_convChart->setHistory(self->m_result.history, minAllowG);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        };

        auto optRes = MxMotionExt::MotionDesignOptimizer::runOptimization(docSnap, varsSnap, cfgSnap, pBase, cb);
        if (!self)
            return;
        m_vars = std::move(varsSnap);
        m_result = std::move(optRes);

        setEditControlsEnabled(true);
        m_progressBar->setValue(100);
        m_progressBar->setVisible(false);
        m_btnRunOpt->setEnabled(true);
        m_btnStopOpt->setEnabled(false);
        m_btnWriteBack->setEnabled(m_result.success && m_result.bestParameters.size() > 0);

        QString shortStat;
        if (!m_result.success)
        {
            shortStat = QStringLiteral("未找到可行改进方案");
        }
        else if (m_config.enableVibrationIsolation && m_result.bestMetrics.hasVibrationMetrics)
        {
            shortStat = QStringLiteral("完成: 峰值 %1→%2 dB")
                            .arg(m_result.initialMetrics.vibBandPeakGainDb, 0, 'f', 1)
                            .arg(m_result.bestMetrics.vibBandPeakGainDb, 0, 'f', 1);
        }
        else
        {
            shortStat = QStringLiteral("完成: %1°→%2°, %3 mm")
                            .arg(m_result.initialMetrics.minTransmissionDeg, 0, 'f', 1)
                            .arg(m_result.bestMetrics.minTransmissionDeg, 0, 'f', 1)
                            .arg(m_result.bestMetrics.trajectoryPosRmseMm, 0, 'f', 2);
        }
        m_lblRunStatus->setText(shortStat);
        m_lblRunStatus->setToolTip(m_result.summaryText);

        refreshVariableTable();
        refreshDoeTable();
        refreshSensitivityViews();
        m_convChart->setHistory(m_result.history, m_config.minAllowedTransmissionDeg);
        refreshOptimizationComparisonTable();
        persistToActiveModel();

        if (m_overlayEnabled)
            syncTrajectoryOverlayToViewport();

        m_isRunningTask = false;
    }

    bool mMotionOptimizationPanel::writeOptimalBackInteractive()
    {
        if (m_result.bestParameters.size() == 0)
            return false;

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        QString err;
        if (!MxMotionExt::MotionDesignOptimizer::writeOptimalParametersToModel(
                md, rec, m_vars, m_config, m_result.bestParameters, m_undoSnapshot, err))
        {
            if (!isSilentUiMode())
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("写回最优参数失败"), err);
            }
            return false;
        }

        m_btnRestoreSnapshot->setEnabled(m_undoSnapshot.valid);
        refreshVariableTable();
        if (m_selectedVarIndex >= 0)
            selectVariableRow(m_selectedVarIndex);

        if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
        {
            if (auto* pre = vm->getPreRenderWidget())
            {
                mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(pre);
                pre->updatePaint();
            }
        }
        if (m_overlayEnabled)
            syncTrajectoryOverlayToViewport();

        m_lblRunStatus->setText(QStringLiteral("已写回最优参数（支持撤销恢复）"));
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
            QStringLiteral("机构优化：最优参数已写回当前多体模型。"), false);
        return true;
    }

    bool mMotionOptimizationPanel::restoreSnapshotInteractive()
    {
        if (!m_undoSnapshot.valid)
            return false;
        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        auto& rec = MotionModelStore::instance().ensure(modelId);
        QString err;
        if (!MxMotionExt::MotionDesignOptimizer::restoreModelFromSnapshot(md, rec, m_undoSnapshot, m_vars, err))
        {
            if (!isSilentUiMode())
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("恢复写回前状态失败"), err);
            }
            return false;
        }
        m_undoSnapshot.valid = false;
        m_btnRestoreSnapshot->setEnabled(false);
        refreshVariableTable();
        if (m_selectedVarIndex >= 0)
            selectVariableRow(m_selectedVarIndex);
        m_lblRunStatus->setText(QStringLiteral("已撤销写回并恢复初始参数"));
        return true;
    }

    void mMotionOptimizationPanel::refreshDoeTable()
    {
        const QSignalBlocker b(m_tblDoe);
        m_tblDoe->setRowCount(static_cast<int>(m_result.doe.rows.size()));
        for (int i = 0; i < static_cast<int>(m_result.doe.rows.size()); ++i)
        {
            const auto& r = m_result.doe.rows[static_cast<std::size_t>(i)];
            const bool isBest = (i == m_result.doe.bestSampleIndex);
            auto makeCell = [isBest](const QString& txt) {
                auto* it = new QTableWidgetItem(txt);
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                if (isBest)
                    it->setForeground(QColor(5, 150, 105));
                return it;
            };
            m_tblDoe->setItem(i, 0, makeCell(QString::number(r.sampleIndex)));
            m_tblDoe->setItem(i, 1, makeCell(r.metrics.feasible ? QString::number(r.metrics.objective, 'f', 1) : QStringLiteral("不可行")));
            m_tblDoe->setItem(i, 2, makeCell(QString::number(r.metrics.minTransmissionDeg, 'f', 1)));
            m_tblDoe->setItem(i, 3, makeCell(QString::number(r.metrics.trajectoryPosRmseMm, 'f', 2)));
            m_tblDoe->setItem(i, 4, makeCell(QString::number(r.metrics.effortMarginPct, 'f', 1)));
        }
        if (m_result.doe.bestSampleIndex >= 0 && m_result.doe.bestSampleIndex < m_tblDoe->rowCount())
            m_tblDoe->selectRow(m_result.doe.bestSampleIndex);
    }

    void mMotionOptimizationPanel::refreshSensitivityViews()
    {
        if (m_tornadoChart)
            m_tornadoChart->setData(m_result.sensitivities, m_cmbSensMetric ? m_cmbSensMetric->currentIndex() : 0);
    }

    void mMotionOptimizationPanel::refreshOptimizationComparisonTable()
    {
        if (!m_tblCompare)
            return;
        const QString effUnit = m_result.bestMetrics.actuatorIsRotational ? QStringLiteral("N·m") : QStringLiteral("N");
        QStringList labels{
            QStringLiteral("最小传动角 (°)"),
            QStringLiteral("奇异值裕度"),
            QStringLiteral("轨迹误差 (mm)"),
            QStringLiteral("峰值载荷 (%1)").arg(effUnit),
            QStringLiteral("载荷余量 (%)"),
            QStringLiteral("功率余量 (%)"),
            QStringLiteral("行程余量 (%)")};

        const bool hasRes = !m_result.history.empty() || m_result.totalEvaluations > 0;
        const auto& m0 = m_result.initialMetrics;
        const auto& m1 = m_result.bestMetrics;
        const bool showVib = m_config.enableVibrationIsolation || m1.hasVibrationMetrics || m0.hasVibrationMetrics;

        QStringList initVals = hasRes ? QStringList{
            QString::number(m0.minTransmissionDeg, 'f', 1),
            QString::number(m0.minSingularValue, 'f', 3),
            QString::number(m0.trajectoryPosRmseMm, 'f', 2),
            QString::number(m0.governingPeakEffort, 'f', 1),
            QString::number(m0.effortMarginPct, 'f', 1),
            QString::number(m0.powerMarginPct, 'f', 1),
            QString::number(m0.strokeMarginPct, 'f', 1)}
            : QStringList{"--", "--", "--", "--", "--", "--", "--"};

        QStringList bestVals = hasRes ? QStringList{
            QString::number(m1.minTransmissionDeg, 'f', 1),
            QString::number(m1.minSingularValue, 'f', 3),
            QString::number(m1.trajectoryPosRmseMm, 'f', 2),
            QString::number(m1.governingPeakEffort, 'f', 1),
            QString::number(m1.effortMarginPct, 'f', 1),
            QString::number(m1.powerMarginPct, 'f', 1),
            QString::number(m1.strokeMarginPct, 'f', 1)}
            : QStringList{"--", "--", "--", "--", "--", "--", "--"};

        if (showVib)
        {
            labels << QStringLiteral("频带峰值增益 (dB)")
                   << QStringLiteral("频带峰值频率 (Hz)")
                   << QStringLiteral("一阶固有频率 (Hz)");
            if (hasRes && (m0.hasVibrationMetrics || m1.hasVibrationMetrics))
            {
                initVals << QString::number(m0.vibBandPeakGainDb, 'f', 2)
                         << QString::number(m0.vibPeakFreqHz, 'f', 2)
                         << QString::number(m0.vibFirstNaturalFreqHz, 'f', 2);
                bestVals << QString::number(m1.vibBandPeakGainDb, 'f', 2)
                         << QString::number(m1.vibPeakFreqHz, 'f', 2)
                         << QString::number(m1.vibFirstNaturalFreqHz, 'f', 2);
            }
            else
            {
                initVals << QStringLiteral("--") << QStringLiteral("--") << QStringLiteral("--");
                bestVals << QStringLiteral("--") << QStringLiteral("--") << QStringLiteral("--");
            }
        }

        const int nRows = labels.size();
        const QSignalBlocker b(m_tblCompare);
        m_tblCompare->setRowCount(nRows);
        const int targetH = std::max(216, (nRows + 1) * MxFunctions::UiMetrics::controlHeight() + 6);
        m_tblCompare->setMinimumHeight(targetH);
        m_tblCompare->setMaximumHeight(targetH);
        for (int r = 0; r < nRows; ++r)
        {
            m_tblCompare->setItem(r, 0, new QTableWidgetItem(labels[r]));
            m_tblCompare->setItem(r, 1, new QTableWidgetItem(initVals[r]));
            auto* bestIt = new QTableWidgetItem(bestVals[r]);
            if (hasRes)
                bestIt->setForeground(QColor(5, 150, 105));
            m_tblCompare->setItem(r, 2, bestIt);
        }
    }

    void mMotionOptimizationPanel::clearTrajectoryOverlayFromViewport()
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto shape = (vm && vm->getPreRenderWidget()) ? vm->getPreRenderWidget()->getCommonShapeRender() : nullptr;
        if (!shape)
            return;

        for (int i = 0; i < m_renderedTargetSegCount; ++i)
            shape->deleteCylinder(QStringLiteral("opt_tgt_seg_%1").arg(i));
        for (int i = 0; i < m_renderedSimSegCount; ++i)
            shape->deleteCylinder(QStringLiteral("opt_sim_seg_%1").arg(i));
        m_renderedTargetSegCount = 0;
        m_renderedSimSegCount = 0;

        shape->deletePoint(QStringLiteral("opt_tgt_pts"));
        shape->deletePoint(QStringLiteral("opt_sim_pts"));
        shape->deletePoint(QStringLiteral("opt_init_pts"));
        vm->getPreRenderWidget()->updatePaint();
    }

    void mMotionOptimizationPanel::syncTrajectoryOverlayToViewport()
    {
        clearTrajectoryOverlayFromViewport();
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if (!vm || !vm->getPreRenderWidget())
            return;
        auto shape = vm->getPreRenderWidget()->getCommonShapeRender();
        if (!shape)
            return;

        QVector<QVector3D> targetPts;
        targetPts.reserve(m_config.targetTrajectory.size());
        for (const auto& tp : m_config.targetTrajectory)
            targetPts.push_back(tp.positionMm);

        QVector<QVector3D> simPts = !m_result.bestMetrics.simulatedPathMm.isEmpty()
            ? m_result.bestMetrics.simulatedPathMm
            : m_result.initialMetrics.simulatedPathMm;

        // 若当前尚未执行寻优，自动试算一次基准测点轨迹，确保视口同屏展示“期望三维轨迹 + 实测测点三维轨迹”
        if (simPts.isEmpty())
        {
            int modelId = 0;
            ModelData::mModelData* md = currentModelData(&modelId);
            auto& rec = MotionModelStore::instance().ensure(modelId);
            if (md)
                MxMotionExt::syncRecordToDocument(md, rec);
            std::vector<MxMotionExt::MotionDesignVariable> activeVars;
            for (const auto& v : m_vars)
            {
                if (v.enabled)
                    activeVars.push_back(v);
            }
            Eigen::VectorXd x0(static_cast<Eigen::Index>(activeVars.size()));
            for (std::size_t i = 0; i < activeVars.size(); ++i)
                x0(static_cast<Eigen::Index>(i)) = activeVars[i].initialValue;

            MxMotionExt::MotionPerformanceConfig previewCfg = m_config;
            previewCfg.checkSingleChannelDegraded = false;
            previewCfg.evalStepOverride = 0.04;
            const auto baseEval = MxMotionExt::MotionDesignOptimizer::evaluateCandidate(rec.extDoc, activeVars, x0, previewCfg);
            simPts = baseEval.simulatedPathMm;
        }

        if (targetPts.isEmpty() && simPts.isEmpty())
            return;

        QVector3D bMin(1e9f, 1e9f, 1e9f), bMax(-1e9f, -1e9f, -1e9f);
        auto expandBBox = [&](const QVector<QVector3D>& arr) {
            for (const auto& p : arr)
            {
                bMin.setX(std::min(bMin.x(), p.x())); bMax.setX(std::max(bMax.x(), p.x()));
                bMin.setY(std::min(bMin.y(), p.y())); bMax.setY(std::max(bMax.y(), p.y()));
                bMin.setZ(std::min(bMin.z(), p.z())); bMax.setZ(std::max(bMax.z(), p.z()));
            }
        };
        expandBBox(targetPts);
        expandBBox(simPts);
        const float diag = std::max(30.0f, (bMax - bMin).length());
        const float tubeRadius = std::clamp(diag * 0.0085f, 0.75f, 3.2f);

        auto renderTubePolyline = [&](const QVector<QVector3D>& pts, const QString& prefix,
                                      const QVector4D& color, int& outCount) {
            outCount = 0;
            if (pts.size() < 2)
                return;
            const int stride = std::max(1, pts.size() / 48);
            int prev = 0;
            for (int i = stride; i < pts.size(); i += stride)
            {
                const QVector3D p0 = pts[prev];
                const QVector3D p1 = pts[i];
                const QVector3D diff = p1 - p0;
                if (diff.lengthSquared() > 1e-4f)
                {
                    shape->appendCylinder(prefix.arg(outCount++), 0.5f * (p0 + p1), 0.5f * diff, tubeRadius, color);
                    prev = i;
                }
            }
            if (prev != pts.size() - 1)
            {
                const QVector3D p0 = pts[prev];
                const QVector3D p1 = pts.back();
                const QVector3D diff = p1 - p0;
                if (diff.lengthSquared() > 1e-4f)
                    shape->appendCylinder(prefix.arg(outCount++), 0.5f * (p0 + p1), 0.5f * diff, tubeRadius, color);
            }
        };

        // 1) 期望三维空间轨迹曲线（翡翠青绿管线 + 采样控制点）
        if (!targetPts.isEmpty())
        {
            renderTubePolyline(targetPts, QStringLiteral("opt_tgt_seg_%1"),
                               QVector4D(0.06f, 0.73f, 0.51f, 0.96f), m_renderedTargetSegCount);
            shape->appendPoint(QStringLiteral("opt_tgt_pts"), targetPts, QVector3D(0.06f, 0.73f, 0.51f), 5.0f);
        }

        // 2) 实际/寻优后测点三维空间轨迹曲线（工程亮橙管线 + 采样点）
        if (!simPts.isEmpty())
        {
            renderTubePolyline(simPts, QStringLiteral("opt_sim_seg_%1"),
                               QVector4D(0.98f, 0.45f, 0.09f, 0.96f), m_renderedSimSegCount);
            shape->appendPoint(QStringLiteral("opt_sim_pts"), simPts, QVector3D(0.98f, 0.45f, 0.09f), 5.0f);
        }

        // 3) 若已完成优化且初始轨迹与最优轨迹不同，叠加初始未优化离散点供对比
        if (!m_result.initialMetrics.simulatedPathMm.isEmpty() && !m_result.bestMetrics.simulatedPathMm.isEmpty())
        {
            shape->appendPoint(QStringLiteral("opt_init_pts"),
                               m_result.initialMetrics.simulatedPathMm,
                               QVector3D(0.86f, 0.18f, 0.18f), 3.8f);
        }

        vm->getPreRenderWidget()->updatePaint();
    }

    void mMotionOptimizationPanel::importTrajectoryCsvInteractive()
    {
        const QString path = QFileDialog::getOpenFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导入期望三维空间轨迹 CSV"),
            QString(),
            QStringLiteral("CSV 轨迹表格 (*.csv *.txt *.tsv);;所有文件 (*.*)"));
        if (path.isEmpty())
            return;

        QVector<MxMotionExt::MotionTrajectoryTargetPoint> pts;
        bool hasOrient = false;
        QString err;
        if (!MxMotionExt::MotionDesignOptimizer::importTargetTrajectoryCsv(path, pts, hasOrient, err))
        {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                          QStringLiteral("导入轨迹失败"), err);
            return;
        }
        m_config.targetTrajectory = std::move(pts);
        if (hasOrient)
            m_config.matchOrientation = true;
        refreshObjectivesUiFromConfig();
        persistToActiveModel();
        if (m_overlayEnabled)
            syncTrajectoryOverlayToViewport();
    }

    void mMotionOptimizationPanel::exportResultCsvInteractive()
    {
        QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出机构优化与灵敏度/DOE 报告"),
            QStringLiteral("motion_optimization_report.csv"),
            QStringLiteral("CSV 分析报告 (*.csv)"));
        if (path.isEmpty())
            return;
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".csv");

        QString err;
        if (!MxMotionExt::MotionDesignOptimizer::exportOptimizationReportCsv(path, m_vars, m_config, m_result, err))
        {
            mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                          QStringLiteral("导出报告失败"), err);
        }
    }

    void mMotionOptimizationPanel::openPopoutViewer(int initialTab)
    {
        if (m_popoutDialog)
        {
            m_popoutDialog->close();
            m_popoutDialog->deleteLater();
        }

        auto* dlg = new QDialog(MxMotionExt::motionDialogParent(this), Qt::Window);
        dlg->setAttribute(Qt::WA_DeleteOnClose, true);
        dlg->setWindowTitle(QStringLiteral("机构参数化试验设计、灵敏度龙卷风图与多目标寻优分析报告"));
        dlg->resize(880, 580);
        dlg->setStyleSheet(QStringLiteral("QDialog { background-color: %1; color: %2; }")
                               .arg(MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::textHex()));
        m_popoutDialog = dlg;

        auto* vLay = new QVBoxLayout(dlg);
        vLay->setContentsMargins(10, 10, 10, 10);
        vLay->setSpacing(8);

        auto* tabs = new QTabWidget(dlg);

        // Tab 0: 宽幅归一化灵敏度龙卷风图 + 灵敏度明细表
        auto* tabSens = new QWidget(tabs);
        auto* sensLay = new QVBoxLayout(tabSens);
        auto* wideTornado = new MotionTornadoChartWidget(tabSens);
        wideTornado->setData(m_result.sensitivities, m_cmbSensMetric ? m_cmbSensMetric->currentIndex() : 0);
        sensLay->addWidget(wideTornado, 3);

        auto* tblSens = new QTableWidget(static_cast<int>(m_result.sensitivities.size()), 6, tabSens);
        tblSens->setHorizontalHeaderLabels({
            QStringLiteral("设计变量"), QStringLiteral("基准值"), QStringLiteral("目标梯度 dJ"),
            QStringLiteral("最小传动角灵敏度 (°)"), QStringLiteral("轨迹RMSE灵敏度 (mm)"), QStringLiteral("归一化贡献率 (%)")});
        styleManagementTable(tblSens, 150);
        tblSens->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        for (int i = 0; i < static_cast<int>(m_result.sensitivities.size()); ++i)
        {
            const auto& s = m_result.sensitivities[static_cast<std::size_t>(i)];
            tblSens->setItem(i, 0, new QTableWidgetItem(s.variableName));
            tblSens->setItem(i, 1, new QTableWidgetItem(QString::number(s.baseValue, 'f', 3)));
            tblSens->setItem(i, 2, new QTableWidgetItem(QString::number(s.normalizedObjectiveGrad, 'f', 3)));
            tblSens->setItem(i, 3, new QTableWidgetItem(QString::number(s.normalizedTransmissionGrad, 'f', 3)));
            tblSens->setItem(i, 4, new QTableWidgetItem(QString::number(s.normalizedTrajectoryGrad, 'f', 3)));
            tblSens->setItem(i, 5, new QTableWidgetItem(QString::number(s.contributionPercent, 'f', 1)));
        }
        sensLay->addWidget(tblSens, 2);
        tabs->addTab(tabSens, QStringLiteral("归一化灵敏度龙卷风图"));

        // Tab 1: 宽幅迭代收敛历程图 + 迭代记录表
        auto* tabConv = new QWidget(tabs);
        auto* convLay = new QVBoxLayout(tabConv);
        auto* wideConv = new MotionConvergenceChartWidget(tabConv);
        wideConv->setHistory(m_result.history, m_config.minAllowedTransmissionDeg);
        convLay->addWidget(wideConv, 3);

        auto* tblHist = new QTableWidget(static_cast<int>(m_result.history.size()), 6, tabConv);
        tblHist->setHorizontalHeaderLabels({
            QStringLiteral("迭代步"), QStringLiteral("累计评估"), QStringLiteral("综合目标 J"),
            QStringLiteral("最小传动角 (°)"), QStringLiteral("雅可比奇异值 σ_min"), QStringLiteral("轨迹RMSE (mm)")});
        styleManagementTable(tblHist, 150);
        tblHist->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        for (int i = 0; i < static_cast<int>(m_result.history.size()); ++i)
        {
            const auto& h = m_result.history[static_cast<std::size_t>(i)];
            tblHist->setItem(i, 0, new QTableWidgetItem(QString::number(h.iteration)));
            tblHist->setItem(i, 1, new QTableWidgetItem(QString::number(h.evaluationCount)));
            tblHist->setItem(i, 2, new QTableWidgetItem(QString::number(h.objectiveValue, 'f', 3)));
            tblHist->setItem(i, 3, new QTableWidgetItem(QString::number(h.minTransmissionDeg, 'f', 2)));
            tblHist->setItem(i, 4, new QTableWidgetItem(QString::number(h.minSingularValue, 'f', 4)));
            tblHist->setItem(i, 5, new QTableWidgetItem(QString::number(h.trajectoryPosRmseMm, 'f', 3)));
        }
        convLay->addWidget(tblHist, 2);
        tabs->addTab(tabConv, QStringLiteral("寻优迭代收敛曲线"));

        // Tab 2: 空间目标轨迹与实测轨迹拟合对比
        auto* tabTraj = new QWidget(tabs);
        auto* trajLay = new QVBoxLayout(tabTraj);
        auto* trajPlot = new MotionTrajectoryPlotWidget(tabTraj);
        trajPlot->setPaths(m_config.targetTrajectory,
                           m_result.initialMetrics.simulatedPathMm,
                           m_result.bestMetrics.simulatedPathMm);
        trajLay->addWidget(trajPlot, 1);
        tabs->addTab(tabTraj, QStringLiteral("空间轨迹拟合对比"));

        // Tab 3: 完整 DOE 采样矩阵
        auto* tabDoe = new QWidget(tabs);
        auto* doeLay = new QVBoxLayout(tabDoe);
        std::vector<MxMotionExt::MotionDesignVariable> activeVars;
        for (const auto& v : m_vars)
        {
            if (v.enabled)
                activeVars.push_back(v);
        }
        const int nV = static_cast<int>(activeVars.size());
        auto* wideDoeTbl = new QTableWidget(static_cast<int>(m_result.doe.rows.size()), nV + 6, tabDoe);
        QStringList doeHeaders{QStringLiteral("样本#")};
        for (const auto& v : activeVars)
            doeHeaders << v.name;
        doeHeaders << QStringLiteral("目标 J")
                   << QStringLiteral("最小传动角 (°)")
                   << QStringLiteral("最小奇异值")
                   << QStringLiteral("轨迹RMSE (mm)")
                   << QStringLiteral("载荷余量 (%)");
        wideDoeTbl->setHorizontalHeaderLabels(doeHeaders);
        styleManagementTable(wideDoeTbl, 240);
        wideDoeTbl->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        for (int i = 0; i < static_cast<int>(m_result.doe.rows.size()); ++i)
        {
            const auto& r = m_result.doe.rows[static_cast<std::size_t>(i)];
            wideDoeTbl->setItem(i, 0, new QTableWidgetItem(QString::number(r.sampleIndex)));
            for (int c = 0; c < nV && c < r.parameters.size(); ++c)
                wideDoeTbl->setItem(i, c + 1, new QTableWidgetItem(QString::number(r.parameters(c), 'f', 2)));
            wideDoeTbl->setItem(i, nV + 1, new QTableWidgetItem(QString::number(r.metrics.objective, 'f', 2)));
            wideDoeTbl->setItem(i, nV + 2, new QTableWidgetItem(QString::number(r.metrics.minTransmissionDeg, 'f', 2)));
            wideDoeTbl->setItem(i, nV + 3, new QTableWidgetItem(QString::number(r.metrics.minSingularValue, 'f', 4)));
            wideDoeTbl->setItem(i, nV + 4, new QTableWidgetItem(QString::number(r.metrics.trajectoryPosRmseMm, 'f', 3)));
            wideDoeTbl->setItem(i, nV + 5, new QTableWidgetItem(QString::number(r.metrics.effortMarginPct, 'f', 1)));
        }
        doeLay->addWidget(wideDoeTbl, 1);
        tabs->addTab(tabDoe, QStringLiteral("DOE 试验设计全表"));

        // Tab 4: 频域减振与隔振传递函数 (FRF) 优化前后对比
        auto* tabVib = new QWidget(tabs);
        auto* vibLay = new QVBoxLayout(tabVib);
        auto* vibPlot = new MotionVibrationComparePlotWidget(tabVib);
        vibPlot->setSeries(m_result.initialMetrics.vibFreqSeriesHz,
                           m_result.initialMetrics.vibMagDbSeries,
                           m_result.bestMetrics.vibFreqSeriesHz,
                           m_result.bestMetrics.vibMagDbSeries,
                           m_config.vibFreqMinHz,
                           m_config.vibFreqMaxHz,
                           m_config.maxAllowedPeakGainDb);
        vibLay->addWidget(vibPlot, 1);
        tabs->addTab(tabVib, QStringLiteral("频域减振频响对比 (FRF)"));

        if (initialTab == 1 && m_config.enableVibrationIsolation && m_result.bestMetrics.hasVibrationMetrics)
            tabs->setCurrentIndex(4);
        else
            tabs->setCurrentIndex(std::clamp(initialTab, 0, 4));
        vLay->addWidget(tabs, 1);

        auto* btmRow = new QHBoxLayout();
        btmRow->addStretch(1);
        auto* btnExpChart = new QPushButton(QStringLiteral("导出当前图表 (PNG/SVG/PDF)"), dlg);
        auto* btnExp = new QPushButton(QStringLiteral("导出完整CSV报告"), dlg);
        auto* btnClose = new QPushButton(QStringLiteral("关闭"), dlg);
        MxMotionExt::styleMotionSecondaryButton(btnExpChart, true);
        MxMotionExt::styleMotionPrimaryButton(btnExp, true);
        MxMotionExt::styleMotionSecondaryButton(btnClose, true);
        btmRow->addWidget(btnExpChart);
        btmRow->addWidget(btnExp);
        btmRow->addWidget(btnClose);
        vLay->addLayout(btmRow);

        connect(btnExpChart, &QPushButton::clicked, dlg, [=]() {
            const int idx = tabs->currentIndex();
            if (idx == 0) {
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    dlg, wideTornado, QStringLiteral("sensitivity_tornado"), QStringLiteral("归一化灵敏度龙卷风图"));
            } else if (idx == 1) {
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    dlg, wideConv, QStringLiteral("optimization_convergence"), QStringLiteral("寻优迭代收敛曲线"));
            } else if (idx == 2) {
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    dlg, trajPlot, QStringLiteral("trajectory_comparison"), QStringLiteral("空间轨迹拟合对比"));
            } else {
                tabs->setCurrentIndex(4);
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    dlg, vibPlot, QStringLiteral("vibration_isolation_frf_compare"), QStringLiteral("频域减振隔振优化前后传递函数对比"));
            }
        });
        connect(btnExp, &QPushButton::clicked, this, &mMotionOptimizationPanel::exportResultCsvInteractive);
        connect(btnClose, &QPushButton::clicked, dlg, &QDialog::close);

        dlg->show();
    }
} // namespace MechMainWindow
