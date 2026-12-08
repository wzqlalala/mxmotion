#pragma execution_character_set("utf-8")

#include "mMotionClearancePanel.h"
#include "MotionJsonBridge.h"
#include "MotionMediaExporter.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mCurveWindow.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mMeshData.h"
#include "mModelData.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionPanelColors.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"
#include "mMotionResultQueryService.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mPlotView.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/GeometryEditPreview.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QSignalBlocker>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <set>

namespace MechMainWindow
{
    namespace
    {
        constexpr const char* kRulerSymbolName = "motionClearanceRuler";
        constexpr const char* kInterfWireSymbolName = "motionClearanceInterfWire";
        constexpr const char* kCurveMarkerName = "动画当前帧";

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

        int variantToInt(const QVariant& v, int fallback = -1)
        {
            bool ok = false;
            const int val = v.toInt(&ok);
            return ok ? val : fallback;
        }

        QSet<int> toIdSet(const std::vector<int>& ids)
        {
            QSet<int> s;
            s.reserve(static_cast<int>(ids.size()));
            for (int id : ids)
                s.insert(id);
            return s;
        }

        void styleCompactActionBtn(QPushButton* btn, int minWidthPx = 38)
        {
            if (!btn)
                return;
            MxMotionExt::styleMotionSecondaryButton(btn, false);
            btn->setMinimumWidth(minWidthPx);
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
    } // namespace

    // 紧凑内嵌双指标曲线图（最小间隙-时间 & 干涉体积-时间，支持点击/拖拽跳帧）
    class MotionClearanceChartWidget final : public QWidget
    {
    public:
        explicit MotionClearanceChartWidget(QWidget* parent = nullptr)
            : QWidget(parent)
        {
            setMinimumWidth(110);
            setFixedHeight(148);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            setCursor(Qt::PointingHandCursor);
            setMouseTracking(true);
            setToolTip(QStringLiteral("单击或拖动曲线可联动跳转三维视口姿态与最近点标尺"));
        }

        void setReportData(const MxMotionExt::DynamicClearanceReport* report, int activeSampleIdx)
        {
            m_report = report;
            m_activeSample = activeSampleIdx;
            update();
        }

        void setActiveSample(int activeSampleIdx)
        {
            if (m_activeSample == activeSampleIdx)
                return;
            m_activeSample = activeSampleIdx;
            update();
        }

        void setOnSamplePicked(std::function<void(int)> cb)
        {
            m_onSamplePicked = std::move(cb);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const QRect fullRect = rect().adjusted(0, 0, -1, -1);
            p.fillRect(fullRect, MxFunctions::UiPalette::surface());
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
            p.drawRect(fullRect);

            QFont helperFont(MxFunctions::UiMetrics::uiFontFamily());
            helperFont.setPixelSize(std::max(10, MxFunctions::UiMetrics::helperFontSize() - 1));
            p.setFont(helperFont);

            if (!m_report || m_report->samples.empty())
            {
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(fullRect.adjusted(6, 6, -6, -6),
                           Qt::AlignCenter | Qt::TextWordWrap,
                           QStringLiteral("点击“开始检查”生成\n最小间隙与干涉体积曲线"));
                return;
            }

            // 顶部紧凑图例区
            const int legendH = 18;
            const QRect legendRect(fullRect.left() + 5, fullRect.top() + 2, fullRect.width() - 10, legendH);
            {
                int lx = legendRect.left();
                const int cy = legendRect.center().y();

                p.setPen(QPen(MxFunctions::UiPalette::action(), 2.0));
                p.drawLine(lx, cy, lx + 11, cy);
                lx += 14;
                p.setPen(MxFunctions::UiPalette::text());
                const QString sGap = QStringLiteral("间隙(mm)");
                p.drawText(QRect(lx, legendRect.top(), 56, legendH), Qt::AlignLeft | Qt::AlignVCenter, sGap);
                lx += p.fontMetrics().horizontalAdvance(sGap) + 6;

                QPen warnPen(MxFunctions::UiPalette::warning(), 1.4, Qt::DashLine);
                p.setPen(warnPen);
                p.drawLine(lx, cy, lx + 10, cy);
                lx += 13;
                p.setPen(MxFunctions::UiPalette::label());
                const QString sThr = QStringLiteral("阈值");
                p.drawText(QRect(lx, legendRect.top(), 32, legendH), Qt::AlignLeft | Qt::AlignVCenter, sThr);
                lx += p.fontMetrics().horizontalAdvance(sThr) + 6;

                if (lx + 42 <= legendRect.right())
                {
                    QColor volFill = MxFunctions::UiPalette::error();
                    volFill.setAlpha(95);
                    p.fillRect(QRect(lx, cy - 4, 9, 8), volFill);
                    p.setPen(QPen(MxFunctions::UiPalette::error(), 1.0));
                    p.drawRect(QRect(lx, cy - 4, 9, 8));
                    lx += 12;
                    p.setPen(MxFunctions::UiPalette::label());
                    p.drawText(QRect(lx, legendRect.top(), legendRect.right() - lx, legendH),
                               Qt::AlignLeft | Qt::AlignVCenter,
                               QStringLiteral("干涉体积"));
                }
            }

            const int leftMargin = 38;
            const int rightMargin = 7;
            const int topMargin = legendH + 5;
            const int bottomMargin = 18;
            const QRect plotRect(fullRect.left() + leftMargin,
                                 fullRect.top() + topMargin,
                                 std::max(24, fullRect.width() - leftMargin - rightMargin),
                                 std::max(24, fullRect.height() - topMargin - bottomMargin));
            m_lastPlotRect = plotRect;

            p.fillRect(plotRect, MxFunctions::UiPalette::panel().lighter(102));
            p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
            p.drawRect(plotRect);

            const auto& samples = m_report->samples;
            const double tMin = samples.front().timeSec;
            const double tMax = std::max(tMin + 1e-6, samples.back().timeSec);

            double yMin = std::min(0.0, m_report->safetyThresholdMm);
            double yMax = std::max(1.0, m_report->safetyThresholdMm * 1.25);
            double maxVol = 0.0;
            for (const auto& s : samples)
            {
                if (std::isfinite(s.minDistanceMm))
                {
                    yMin = std::min(yMin, s.minDistanceMm);
                    yMax = std::max(yMax, s.minDistanceMm);
                }
                maxVol = std::max(maxVol, s.interferenceVolumeMm3);
            }
            const double span = std::max(1.0, yMax - yMin);
            yMin -= 0.08 * span;
            yMax += 0.08 * span;

            auto mapX = [&](double t) -> double {
                const double u = std::clamp((t - tMin) / (tMax - tMin), 0.0, 1.0);
                return plotRect.left() + u * plotRect.width();
            };
            auto mapY = [&](double val) -> double {
                const double u = std::clamp((val - yMin) / (yMax - yMin), 0.0, 1.0);
                return plotRect.bottom() - u * plotRect.height();
            };

            // 负值穿透背景浅红警示带
            if (yMin < 0.0)
            {
                const double zeroY = mapY(0.0);
                QColor negZone = MxFunctions::UiPalette::error();
                negZone.setAlpha(26);
                p.fillRect(QRectF(plotRect.left() + 1,
                                  zeroY,
                                  plotRect.width() - 1,
                                  std::max(0.0, plotRect.bottom() - zeroY)),
                           negZone);
                p.setPen(QPen(MxFunctions::UiPalette::error().lighter(135), 1.0, Qt::SolidLine));
                p.drawLine(QPointF(plotRect.left(), zeroY), QPointF(plotRect.right(), zeroY));
            }

            // 水平参考网格线
            {
                QColor gridCol = MxFunctions::UiPalette::border();
                gridCol.setAlpha(110);
                p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
                const double midY = 0.5 * (plotRect.top() + plotRect.bottom());
                p.drawLine(QPointF(plotRect.left(), midY), QPointF(plotRect.right(), midY));
            }

            // 安全阈值虚线
            if (m_report->safetyThresholdMm >= yMin && m_report->safetyThresholdMm <= yMax)
            {
                const double thrY = mapY(m_report->safetyThresholdMm);
                p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.3, Qt::DashLine));
                p.drawLine(QPointF(plotRect.left(), thrY), QPointF(plotRect.right(), thrY));
            }

            // 干涉体积—时间阴影面积曲线（mm³，归一化叠加于绘图区下半幅）
            if (maxVol > 1e-9)
            {
                QPainterPath volArea;
                QPainterPath volStroke;
                const double baseBottom = plotRect.bottom();
                const double maxVolHeight = 0.46 * plotRect.height();
                for (std::size_t i = 0; i < samples.size(); ++i)
                {
                    const double px = mapX(samples[i].timeSec);
                    const double py = baseBottom - (samples[i].interferenceVolumeMm3 / maxVol) * maxVolHeight;
                    if (i == 0)
                    {
                        volArea.moveTo(px, baseBottom);
                        volArea.lineTo(px, py);
                        volStroke.moveTo(px, py);
                    }
                    else
                    {
                        volArea.lineTo(px, py);
                        volStroke.lineTo(px, py);
                    }
                }
                volArea.lineTo(mapX(samples.back().timeSec), baseBottom);
                volArea.closeSubpath();

                QColor volFill = MxFunctions::UiPalette::error();
                volFill.setAlpha(68);
                p.fillPath(volArea, volFill);

                QColor volLine = MxFunctions::UiPalette::error();
                volLine.setAlpha(185);
                p.setPen(QPen(volLine, 1.3));
                p.drawPath(volStroke);
            }

            // 最小间隙—时间主曲线（mm）
            {
                QPainterPath gapPath;
                for (std::size_t i = 0; i < samples.size(); ++i)
                {
                    const QPointF pt(mapX(samples[i].timeSec), mapY(samples[i].minDistanceMm));
                    if (i == 0) gapPath.moveTo(pt);
                    else gapPath.lineTo(pt);
                }
                p.setPen(QPen(MxFunctions::UiPalette::action(), 1.8));
                p.drawPath(gapPath);

                // 标注干涉采样点红点
                p.setPen(Qt::NoPen);
                p.setBrush(MxFunctions::UiPalette::error());
                const std::size_t markStep = std::max<std::size_t>(1, samples.size() / 60);
                for (std::size_t i = 0; i < samples.size(); i += markStep)
                {
                    if (samples[i].hasInterference)
                    {
                        const QPointF pt(mapX(samples[i].timeSec), mapY(samples[i].minDistanceMm));
                        p.drawEllipse(pt, 2.3, 2.3);
                    }
                }
            }

            // 当前选中帧游标线
            if (m_activeSample >= 0 && m_activeSample < static_cast<int>(samples.size()))
            {
                const auto& cur = samples[static_cast<std::size_t>(m_activeSample)];
                const double cx = mapX(cur.timeSec);
                const double cy = mapY(cur.minDistanceMm);
                const QColor curCol = cur.hasInterference
                    ? MxFunctions::UiPalette::error()
                    : MxFunctions::UiPalette::focus();
                p.setPen(QPen(curCol, 1.3, Qt::DashDotLine));
                p.drawLine(QPointF(cx, plotRect.top()), QPointF(cx, plotRect.bottom()));
                p.setBrush(curCol);
                p.setPen(QPen(MxFunctions::UiPalette::surface(), 1.2));
                p.drawEllipse(QPointF(cx, cy), 3.6, 3.6);
            }

            // 坐标轴刻度文字
            p.setPen(MxFunctions::UiPalette::muted());
            auto fmtTick = [](double v) -> QString {
                if (std::abs(v) >= 100.0) return QString::number(v, 'f', 0);
                if (std::abs(v) >= 10.0) return QString::number(v, 'f', 1);
                return QString::number(v, 'f', 1);
            };
            p.drawText(QRect(fullRect.left() + 2, plotRect.top() - 4, leftMargin - 4, 14),
                       Qt::AlignRight | Qt::AlignTop, fmtTick(yMax));
            p.drawText(QRect(fullRect.left() + 2, plotRect.center().y() - 7, leftMargin - 4, 14),
                       Qt::AlignRight | Qt::AlignVCenter, fmtTick(0.5 * (yMax + yMin)));
            p.drawText(QRect(fullRect.left() + 2, plotRect.bottom() - 11, leftMargin - 4, 14),
                       Qt::AlignRight | Qt::AlignBottom, fmtTick(yMin));

            const int xTickY = plotRect.bottom() + 2;
            p.drawText(QRect(plotRect.left(), xTickY, 46, 14),
                       Qt::AlignLeft | Qt::AlignTop, QString::number(tMin, 'f', 2) + QStringLiteral("s"));
            p.drawText(QRect(plotRect.center().x() - 24, xTickY, 48, 14),
                       Qt::AlignCenter | Qt::AlignTop, QString::number(0.5 * (tMin + tMax), 'f', 2) + QStringLiteral("s"));
            p.drawText(QRect(plotRect.right() - 48, xTickY, 48, 14),
                       Qt::AlignRight | Qt::AlignTop, QString::number(tMax, 'f', 2) + QStringLiteral("s"));
        }

        void mousePressEvent(QMouseEvent* event) override
        {
            if (event->button() == Qt::LeftButton)
                pickAtPos(event->pos());
            QWidget::mousePressEvent(event);
        }

        void mouseMoveEvent(QMouseEvent* event) override
        {
            if (event->buttons() & Qt::LeftButton)
                pickAtPos(event->pos());
            QWidget::mouseMoveEvent(event);
        }

    private:
        void pickAtPos(const QPoint& pos)
        {
            if (!m_report || m_report->samples.empty() || m_lastPlotRect.width() <= 4)
                return;
            const auto& samples = m_report->samples;
            const double tMin = samples.front().timeSec;
            const double tMax = std::max(tMin + 1e-6, samples.back().timeSec);
            const double u = std::clamp(
                static_cast<double>(pos.x() - m_lastPlotRect.left()) / static_cast<double>(m_lastPlotRect.width()),
                0.0, 1.0);
            const double targetT = tMin + u * (tMax - tMin);

            int bestIdx = 0;
            double bestDt = std::numeric_limits<double>::infinity();
            for (int i = 0; i < static_cast<int>(samples.size()); ++i)
            {
                const double dt = std::abs(samples[static_cast<std::size_t>(i)].timeSec - targetT);
                if (dt < bestDt)
                {
                    bestDt = dt;
                    bestIdx = i;
                }
            }
            if (m_onSamplePicked)
                m_onSamplePicked(bestIdx);
        }

        const MxMotionExt::DynamicClearanceReport* m_report = nullptr;
        int m_activeSample = -1;
        QRect m_lastPlotRect;
        std::function<void(int)> m_onSamplePicked;
    };

    mMotionClearancePanel::mMotionClearancePanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setObjectName(QStringLiteral("mMotionClearancePanel"));

        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        // ==================== 1. 检查配置 ====================
        FoldSection* foldConfig = new FoldSection(QStringLiteral("检查配置"), this);

        m_cmbScenario = new QComboBox(this);
        m_cmbScenario->setObjectName(QStringLiteral("mxClearanceScenarioCombo"));
        m_cmbScenario->setMinimumWidth(48);
        foldConfig->addRow(new PanelLabel(QStringLiteral("求解方案:")), m_cmbScenario);

        m_spbThreshold = new QDoubleSpinBox(this);
        m_spbThreshold->setObjectName(QStringLiteral("mxClearanceThresholdSpin"));
        m_spbThreshold->setRange(0.0, 100000.0);
        m_spbThreshold->setDecimals(2);
        m_spbThreshold->setValue(15.0);
        m_spbThreshold->setSuffix(QStringLiteral(" mm"));
        m_spbThreshold->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbThreshold->setMinimumWidth(56);
        m_spbThreshold->setToolTip(QStringLiteral("低于该安全间隙阈值的帧将被标记为预警帧；负间隙代表发生实体干涉穿透"));
        foldConfig->addRow(new PanelLabel(QStringLiteral("安全阈值:")), m_spbThreshold);

        m_spbStride = new QSpinBox(this);
        m_spbStride->setObjectName(QStringLiteral("mxClearanceStrideSpin"));
        m_spbStride->setRange(1, 500);
        m_spbStride->setValue(1);
        m_spbStride->setSuffix(QStringLiteral(" 帧"));
        m_spbStride->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbStride->setMinimumWidth(56);
        m_spbStride->setToolTip(QStringLiteral("每隔指定帧数采样校核全行程姿态，首尾帧始终包含"));
        foldConfig->addRow(new PanelLabel(QStringLiteral("帧步长:")), m_spbStride);

        m_chkExactProximity = new QCheckBox(QStringLiteral("精确曲面邻近度校核"), this);
        m_chkExactProximity->setObjectName(QStringLiteral("mxClearanceExactCheck"));
        m_chkExactProximity->setChecked(true);
        m_chkExactProximity->setMinimumWidth(40);
        m_chkExactProximity->setToolTip(QStringLiteral("对候选近距帧与干涉帧启用精确曲面投影、点到实体距离与内外分类校核"));
        foldConfig->addRow(m_chkExactProximity);

        m_btnRunCheck = new QPushButton(QStringLiteral("开始检查"), this);
        m_btnRunCheck->setObjectName(QStringLiteral("mxClearanceRunButton"));
        MxMotionExt::styleMotionPrimaryButton(m_btnRunCheck, false);
        m_btnRunCheck->setMinimumWidth(72);
        foldConfig->addRow(m_btnRunCheck);

        m_mainLayout->addWidget(foldConfig);

        // ==================== 2. 构件组选择 ====================
        FoldSection* foldGroups = new FoldSection(QStringLiteral("构件组选择"), this);

        m_edtBodyFilter = new QLineEdit(this);
        m_edtBodyFilter->setPlaceholderText(QStringLiteral("筛选运动体..."));
        m_edtBodyFilter->setClearButtonEnabled(true);
        m_edtBodyFilter->setMinimumWidth(60);
        foldGroups->addRow(m_edtBodyFilter);

        {
            auto* rowHeaderA = new QHBoxLayout();
            rowHeaderA->setContentsMargins(0, 0, 0, 0);
            rowHeaderA->setSpacing(4);
            m_lblGroupACount = new QLabel(QStringLiteral("组 A (0)"), this);
            m_lblGroupACount->setMinimumWidth(42);
            m_lblGroupACount->setToolTip(QStringLiteral("检查组 A：运动端构件集合（多选）"));
            m_btnAllA = new QPushButton(QStringLiteral("全选"), this);
            m_btnClearA = new QPushButton(QStringLiteral("清空"), this);
            styleCompactActionBtn(m_btnAllA, 38);
            styleCompactActionBtn(m_btnClearA, 38);
            rowHeaderA->addWidget(m_lblGroupACount, 1);
            rowHeaderA->addWidget(m_btnAllA);
            rowHeaderA->addWidget(m_btnClearA);
            foldGroups->addRow(rowHeaderA);
        }

        m_listGroupA = new QListWidget(this);
        m_listGroupA->setObjectName(QStringLiteral("mxClearanceGroupAList"));
        m_listGroupA->setFixedHeight(84);
        m_listGroupA->setMinimumWidth(80);
        m_listGroupA->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listGroupA->setTextElideMode(Qt::ElideRight);
        m_listGroupA->setStyleSheet(compactListQss());
        foldGroups->addRow(m_listGroupA);

        {
            auto* rowHeaderB = new QHBoxLayout();
            rowHeaderB->setContentsMargins(0, 0, 0, 0);
            rowHeaderB->setSpacing(4);
            m_lblGroupBCount = new QLabel(QStringLiteral("组 B (0)"), this);
            m_lblGroupBCount->setMinimumWidth(42);
            m_lblGroupBCount->setToolTip(QStringLiteral("对比组 B：基准框梁或相邻构件集合（多选）"));
            m_btnAllB = new QPushButton(QStringLiteral("全选"), this);
            m_btnClearB = new QPushButton(QStringLiteral("清空"), this);
            styleCompactActionBtn(m_btnAllB, 38);
            styleCompactActionBtn(m_btnClearB, 38);
            rowHeaderB->addWidget(m_lblGroupBCount, 1);
            rowHeaderB->addWidget(m_btnAllB);
            rowHeaderB->addWidget(m_btnClearB);
            foldGroups->addRow(rowHeaderB);
        }

        m_listGroupB = new QListWidget(this);
        m_listGroupB->setObjectName(QStringLiteral("mxClearanceGroupBList"));
        m_listGroupB->setFixedHeight(84);
        m_listGroupB->setMinimumWidth(80);
        m_listGroupB->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listGroupB->setTextElideMode(Qt::ElideRight);
        m_listGroupB->setStyleSheet(compactListQss());
        foldGroups->addRow(m_listGroupB);

        {
            auto* rowPreset = new QHBoxLayout();
            rowPreset->setContentsMargins(0, 0, 0, 0);
            rowPreset->setSpacing(MxFunctions::UiMetrics::rowGap());
            m_btnAutoPreset = new QPushButton(QStringLiteral("智能分组"), this);
            m_btnSwapGroups = new QPushButton(QStringLiteral("互换A/B"), this);
            styleCompactActionBtn(m_btnAutoPreset, 52);
            styleCompactActionBtn(m_btnSwapGroups, 52);
            m_btnAutoPreset->setToolTip(QStringLiteral("自动将主要运动构件归入组 A、固定框梁/基座构件归入组 B"));
            m_btnSwapGroups->setToolTip(QStringLiteral("互换组 A 与组 B 的已勾选构件"));
            rowPreset->addWidget(m_btnAutoPreset, 1);
            rowPreset->addWidget(m_btnSwapGroups, 1);
            foldGroups->addRow(rowPreset);
        }

        m_mainLayout->addWidget(foldGroups);

        // ==================== 3. 间隙与干涉曲线 ====================
        FoldSection* foldChart = new FoldSection(QStringLiteral("间隙与干涉曲线"), this);

        m_chartWidget = new MotionClearanceChartWidget(this);
        m_chartWidget->setObjectName(QStringLiteral("mxClearanceChartWidget"));
        m_chartWidget->setOnSamplePicked([this](int sIdx) {
            jumpToSampleIndex(sIdx);
        });
        foldChart->addRow(m_chartWidget);

        m_lblSummaryMin = new QLabel(QStringLiteral("全局最小间隙: -- mm"), this);
        m_lblSummaryMin->setObjectName(QStringLiteral("mxClearanceSummaryMinLabel"));
        m_lblSummaryMin->setMinimumWidth(60);
        m_lblSummaryMin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldChart->addRow(m_lblSummaryMin);

        m_lblSummaryVol = new QLabel(QStringLiteral("最大干涉体积: -- mm³"), this);
        m_lblSummaryVol->setObjectName(QStringLiteral("mxClearanceSummaryVolLabel"));
        m_lblSummaryVol->setMinimumWidth(60);
        m_lblSummaryVol->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldChart->addRow(m_lblSummaryVol);

        {
            auto* rowChartBtns = new QHBoxLayout();
            rowChartBtns->setContentsMargins(0, 0, 0, 0);
            rowChartBtns->setSpacing(4);
            m_btnJumpWorst = new QPushButton(QStringLiteral("最危险帧"), this);
            m_btnExportImg = new QPushButton(QStringLiteral("导出图片"), this);
            m_btnExportCsv = new QPushButton(QStringLiteral("导出CSV"), this);
            m_btnJumpWorst->setObjectName(QStringLiteral("mxClearanceJumpWorstButton"));
            m_btnExportImg->setObjectName(QStringLiteral("mxClearanceExportImageButton"));
            m_btnExportCsv->setObjectName(QStringLiteral("mxClearanceExportCsvButton"));
            styleCompactActionBtn(m_btnJumpWorst, 42);
            styleCompactActionBtn(m_btnExportImg, 42);
            styleCompactActionBtn(m_btnExportCsv, 42);
            m_btnExportImg->setToolTip(QStringLiteral("将全行程最小间隙与干涉体积曲线导出为 PNG / SVG 矢量 / PDF 图表"));
            m_btnJumpWorst->setEnabled(false);
            m_btnExportImg->setEnabled(false);
            m_btnExportCsv->setEnabled(false);
            rowChartBtns->addWidget(m_btnJumpWorst, 1);
            rowChartBtns->addWidget(m_btnExportImg, 1);
            rowChartBtns->addWidget(m_btnExportCsv, 1);
            foldChart->addRow(rowChartBtns);
        }

        m_mainLayout->addWidget(foldChart);

        // ==================== 4. 预警与干涉帧列表 ====================
        FoldSection* foldTable = new FoldSection(QStringLiteral("预警与干涉帧"), this);

        m_chkOnlyWarnings = new QCheckBox(QStringLiteral("仅显示预警与干涉帧"), this);
        m_chkOnlyWarnings->setObjectName(QStringLiteral("mxClearanceOnlyWarningsCheck"));
        m_chkOnlyWarnings->setChecked(true);
        m_chkOnlyWarnings->setMinimumWidth(40);
        foldTable->addRow(m_chkOnlyWarnings);

        m_chkTranslucentParts = new QCheckBox(QStringLiteral("干涉帧半透明透视"), this);
        m_chkTranslucentParts->setObjectName(QStringLiteral("mxClearanceTranslucentCheck"));
        m_chkTranslucentParts->setChecked(true);
        m_chkTranslucentParts->setMinimumWidth(40);
        m_chkTranslucentParts->setToolTip(QStringLiteral("跳转到干涉姿态时自动将背景构件半透明化，清晰显露相交体高亮红区与最近点标尺"));
        foldTable->addRow(m_chkTranslucentParts);

        m_tblFrames = new QTableWidget(0, 4, this);
        m_tblFrames->setObjectName(QStringLiteral("mxClearanceWarningTable"));
        m_tblFrames->setHorizontalHeaderLabels({
            QStringLiteral("帧"),
            QStringLiteral("时间(s)"),
            QStringLiteral("间隙(mm)"),
            QStringLiteral("状态")
        });
        m_tblFrames->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblFrames->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tblFrames->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tblFrames->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tblFrames->setAlternatingRowColors(false);
        m_tblFrames->setFixedHeight(168);
        m_tblFrames->setMinimumWidth(80);
        if (auto* vh = m_tblFrames->verticalHeader())
        {
            vh->setVisible(false);
            vh->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        }
        if (auto* hh = m_tblFrames->horizontalHeader())
        {
            hh->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
            hh->setSectionResizeMode(0, QHeaderView::ResizeToContents);
            hh->setSectionResizeMode(1, QHeaderView::Stretch);
            hh->setSectionResizeMode(2, QHeaderView::Stretch);
            hh->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        }
        m_tblFrames->setStyleSheet(compactTableQss());
        foldTable->addRow(m_tblFrames);

        m_mainLayout->addWidget(foldTable);
        m_mainLayout->addStretch();

        // ==================== 信号连接 ====================
        connect(m_cmbScenario, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionClearancePanel::onScenarioChanged);
        connect(m_edtBodyFilter, &QLineEdit::textChanged,
                this, &mMotionClearancePanel::onFilterTextChanged);

        auto bindListCheckActions = [this](QListWidget* list, QPushButton* btnAll, QPushButton* btnClear) {
            connect(btnAll, &QPushButton::clicked, this, [this, list] {
                if (!list) return;
                m_updatingLists = true;
                for (int i = 0; i < list->count(); ++i)
                {
                    if (auto* it = list->item(i); it && !it->isHidden())
                        it->setCheckState(Qt::Checked);
                }
                m_updatingLists = false;
                updateGroupCounters();
            });
            connect(btnClear, &QPushButton::clicked, this, [this, list] {
                if (!list) return;
                m_updatingLists = true;
                for (int i = 0; i < list->count(); ++i)
                {
                    if (auto* it = list->item(i); it && !it->isHidden())
                        it->setCheckState(Qt::Unchecked);
                }
                m_updatingLists = false;
                updateGroupCounters();
            });
            connect(list, &QListWidget::itemChanged, this, [this](QListWidgetItem*) {
                if (!m_updatingLists)
                    updateGroupCounters();
            });
        };
        bindListCheckActions(m_listGroupA, m_btnAllA, m_btnClearA);
        bindListCheckActions(m_listGroupB, m_btnAllB, m_btnClearB);

        connect(m_btnAutoPreset, &QPushButton::clicked,
                this, &mMotionClearancePanel::onAutoPresetClicked);
        connect(m_btnSwapGroups, &QPushButton::clicked,
                this, &mMotionClearancePanel::onSwapGroupsClicked);
        connect(m_btnRunCheck, &QPushButton::clicked,
                this, &mMotionClearancePanel::onRunCheckClicked);
        connect(m_btnJumpWorst, &QPushButton::clicked,
                this, &mMotionClearancePanel::onJumpWorstClicked);
        connect(m_btnExportImg, &QPushButton::clicked,
                this, &mMotionClearancePanel::onExportChartImageClicked);
        connect(m_btnExportCsv, &QPushButton::clicked,
                this, &mMotionClearancePanel::onExportCsvClicked);
        connect(m_chkOnlyWarnings, &QCheckBox::toggled,
                this, &mMotionClearancePanel::onWarningFilterToggled);
        connect(m_chkTranslucentParts, &QCheckBox::toggled,
                this, &mMotionClearancePanel::onTranslucentToggled);
        connect(m_tblFrames, &QTableWidget::itemSelectionChanged,
                this, &mMotionClearancePanel::onTableSelectionChanged);
        connect(m_tblFrames, &QTableWidget::cellClicked,
                this, &mMotionClearancePanel::onTableCellClicked);

        connect(MxMotionExt::MotionWorkbenchSignals::instance(),
                &MxMotionExt::MotionWorkbenchSignals::solveFinishedSig,
                this,
                [this](int scenId, bool ok) {
                    if (!isEditing())
                        return;
                    refreshScenarioCombo(scenId);
                    if (!ok)
                    {
                        m_report = MxMotionExt::DynamicClearanceReport{};
                        populateReportUi();
                    }
                });
    }

    mMotionClearancePanel::~mMotionClearancePanel()
    {
        clearViewportOverlays(false);
    }

    void mMotionClearancePanel::openClearancePanel(int scenarioId)
    {
        editClearancePanel(scenarioId);
    }

    void mMotionClearancePanel::editClearancePanel(int scenarioId)
    {
        if (m_boundViewport && m_boundViewport != currentViewportModel())
            clearViewportOverlays(true);

        m_boundViewport = currentViewportModel();
        setEditing(true);

        m_listGroupA->setStyleSheet(compactListQss());
        m_listGroupB->setStyleSheet(compactListQss());
        m_tblFrames->setStyleSheet(compactTableQss());

        refreshScenarioCombo(scenarioId);
        refreshBodyLists(true);

        // 若模型文档预置了 clearanceInspection 默认参数（如标准验证算例），自动载入
        int modelId = 0;
        if (ModelData::mModelData* md = currentModelData(&modelId))
        {
            const auto& rec = MxMotionExt::MotionModelStore::instance().ensure(modelId);
            QJsonObject cfg = rec.extDoc.root.value(QStringLiteral("clearanceInspection")).toObject();
            if (cfg.isEmpty())
            {
                cfg = rec.extDoc.root.value(QStringLiteral("motionData")).toObject()
                          .value(QStringLiteral("clearanceInspection")).toObject();
            }
            if (!cfg.isEmpty())
            {
                if (cfg.contains(QStringLiteral("safetyThresholdMm")))
                    m_spbThreshold->setValue(std::max(0.0, cfg.value(QStringLiteral("safetyThresholdMm")).toDouble(15.0)));
                if (cfg.contains(QStringLiteral("frameStride")))
                    m_spbStride->setValue(std::clamp(cfg.value(QStringLiteral("frameStride")).toInt(1), 1, 500));

                std::vector<int> cfgA;
                std::vector<int> cfgB;
                for (const auto& v : cfg.value(QStringLiteral("groupABodyIds")).toArray())
                    cfgA.push_back(v.toInt(-1));
                for (const auto& v : cfg.value(QStringLiteral("groupBBodyIds")).toArray())
                    cfgB.push_back(v.toInt(-1));
                if (!cfgA.empty() && !cfgB.empty())
                    setSelectedBodies(cfgA, cfgB);
            }
        }

        if (m_report.scenarioId != currentScenarioId())
        {
            m_report = MxMotionExt::DynamicClearanceReport{};
            m_currentSampleIndex = -1;
            populateReportUi();
        }
    }

    void mMotionClearancePanel::uneditClearancePanel()
    {
        if (m_isRunningCheck)
            m_cancelRequested.store(true, std::memory_order_relaxed);
        if (!isEditing())
            return;
        setEditing(false);
        clearViewportOverlays(true);
        m_boundViewport = nullptr;
    }

    void mMotionClearancePanel::onScenarioDataAboutToBeDestroyed(int scenarioId)
    {
        if (m_report.scenarioId == scenarioId)
        {
            m_report = MxMotionExt::DynamicClearanceReport{};
            m_currentSampleIndex = -1;
            clearViewportOverlays(true);
            populateReportUi();
        }
        refreshScenarioCombo(-1);
    }

    int mMotionClearancePanel::currentScenarioId() const
    {
        if (!m_cmbScenario || m_cmbScenario->currentIndex() < 0)
            return -1;
        return variantToInt(m_cmbScenario->currentData(), -1);
    }

    void mMotionClearancePanel::refreshScenarioCombo(int preferredScenarioId)
    {
        if (!m_cmbScenario)
            return;

        const int prevId = (preferredScenarioId >= 0) ? preferredScenarioId : currentScenarioId();
        const QSignalBlocker blocker(m_cmbScenario);
        m_cmbScenario->clear();

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        if (!md)
            return;

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(modelId);
        int restoreIdx = -1;
        int firstWithResultIdx = -1;

        for (int sid : rec.scenarios.getAllIDs())
        {
            auto* sc = rec.scenarios.getData(sid);
            if (!sc)
                continue;
            const bool solved = sc->hasResult() && sc->getResult() && sc->getResult()->getFrameCount() > 0;
            const QString label = solved
                ? QStringLiteral("%1 (%2帧)").arg(sc->getName()).arg(sc->getResult()->getFrameCount())
                : QStringLiteral("%1 (未求解)").arg(sc->getName());
            const int itemIdx = m_cmbScenario->count();
            m_cmbScenario->addItem(label, sid);
            m_cmbScenario->setItemData(itemIdx, label, Qt::ToolTipRole);
            if (sid == prevId)
                restoreIdx = itemIdx;
            if (solved && firstWithResultIdx < 0)
                firstWithResultIdx = itemIdx;
        }

        if (restoreIdx >= 0)
            m_cmbScenario->setCurrentIndex(restoreIdx);
        else if (firstWithResultIdx >= 0)
            m_cmbScenario->setCurrentIndex(firstWithResultIdx);
        else if (m_cmbScenario->count() > 0)
            m_cmbScenario->setCurrentIndex(0);
    }

    void mMotionClearancePanel::refreshBodyLists(bool applyDefaultPresetIfEmpty)
    {
        if (!m_listGroupA || !m_listGroupB)
            return;

        const std::vector<int> prevA = selectedGroupABodyIds();
        const std::vector<int> prevB = selectedGroupBBodyIds();
        const QSet<int> setA = toIdSet(prevA);
        const QSet<int> setB = toIdSet(prevB);

        m_updatingLists = true;
        m_listGroupA->clear();
        m_listGroupB->clear();

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        if (md)
        {
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(modelId);
            for (int bid : rec.bodies.getAllIDs())
            {
                auto* b = rec.bodies.getData(bid);
                if (!b)
                    continue;
                const QString tag = b->getIsFixed() ? QStringLiteral(" [固定]") : QString();
                const QString label = b->getName() + tag;

                auto* itemA = new QListWidgetItem(label, m_listGroupA);
                itemA->setData(Qt::UserRole, bid);
                itemA->setData(Qt::UserRole + 1, b->getIsFixed());
                itemA->setFlags(itemA->flags() | Qt::ItemIsUserCheckable);
                itemA->setCheckState(setA.contains(bid) ? Qt::Checked : Qt::Unchecked);
                itemA->setToolTip(label);

                auto* itemB = new QListWidgetItem(label, m_listGroupB);
                itemB->setData(Qt::UserRole, bid);
                itemB->setData(Qt::UserRole + 1, b->getIsFixed());
                itemB->setFlags(itemB->flags() | Qt::ItemIsUserCheckable);
                itemB->setCheckState(setB.contains(bid) ? Qt::Checked : Qt::Unchecked);
                itemB->setToolTip(label);
            }
        }
        m_updatingLists = false;

        if (applyDefaultPresetIfEmpty
            && (selectedGroupABodyIds().empty() || selectedGroupBBodyIds().empty())
            && m_listGroupA->count() >= 2)
        {
            onAutoPresetClicked();
        }
        else
        {
            updateGroupCounters();
        }

        if (m_edtBodyFilter && !m_edtBodyFilter->text().isEmpty())
            onFilterTextChanged(m_edtBodyFilter->text());
    }

    void mMotionClearancePanel::setSelectedBodies(
        const std::vector<int>& groupAIds,
        const std::vector<int>& groupBIds)
    {
        const QSet<int> setA = toIdSet(groupAIds);
        const QSet<int> setB = toIdSet(groupBIds);
        m_updatingLists = true;
        if (m_listGroupA)
        {
            for (int i = 0; i < m_listGroupA->count(); ++i)
            {
                if (auto* it = m_listGroupA->item(i))
                    it->setCheckState(setA.contains(variantToInt(it->data(Qt::UserRole), -1)) ? Qt::Checked : Qt::Unchecked);
            }
        }
        if (m_listGroupB)
        {
            for (int i = 0; i < m_listGroupB->count(); ++i)
            {
                if (auto* it = m_listGroupB->item(i))
                    it->setCheckState(setB.contains(variantToInt(it->data(Qt::UserRole), -1)) ? Qt::Checked : Qt::Unchecked);
            }
        }
        m_updatingLists = false;
        updateGroupCounters();
    }

    std::vector<int> mMotionClearancePanel::selectedGroupABodyIds() const
    {
        std::vector<int> ids;
        if (!m_listGroupA)
            return ids;
        for (int i = 0; i < m_listGroupA->count(); ++i)
        {
            if (auto* it = m_listGroupA->item(i); it && it->checkState() == Qt::Checked)
                ids.push_back(variantToInt(it->data(Qt::UserRole), -1));
        }
        return ids;
    }

    std::vector<int> mMotionClearancePanel::selectedGroupBBodyIds() const
    {
        std::vector<int> ids;
        if (!m_listGroupB)
            return ids;
        for (int i = 0; i < m_listGroupB->count(); ++i)
        {
            if (auto* it = m_listGroupB->item(i); it && it->checkState() == Qt::Checked)
                ids.push_back(variantToInt(it->data(Qt::UserRole), -1));
        }
        return ids;
    }

    void mMotionClearancePanel::setSafetyThresholdMm(double thresholdMm)
    {
        if (m_spbThreshold)
            m_spbThreshold->setValue(std::max(0.0, thresholdMm));
    }

    double mMotionClearancePanel::safetyThresholdMm() const
    {
        return m_spbThreshold ? m_spbThreshold->value() : 5.0;
    }

    void mMotionClearancePanel::setFrameStride(int stride)
    {
        if (m_spbStride)
            m_spbStride->setValue(std::clamp(stride, 1, 500));
    }

    int mMotionClearancePanel::frameStride() const
    {
        return m_spbStride ? m_spbStride->value() : 1;
    }

    void mMotionClearancePanel::updateGroupCounters()
    {
        const int countA = static_cast<int>(selectedGroupABodyIds().size());
        const int countB = static_cast<int>(selectedGroupBBodyIds().size());
        if (m_lblGroupACount)
            m_lblGroupACount->setText(QStringLiteral("组 A (%1)").arg(countA));
        if (m_lblGroupBCount)
            m_lblGroupBCount->setText(QStringLiteral("组 B (%1)").arg(countB));
    }

    void mMotionClearancePanel::onScenarioChanged(int)
    {
        if (!isEditing())
            return;
        if (m_report.scenarioId != currentScenarioId())
        {
            m_report = MxMotionExt::DynamicClearanceReport{};
            m_currentSampleIndex = -1;
            clearViewportOverlays(true);
            populateReportUi();
        }
    }

    void mMotionClearancePanel::onFilterTextChanged(const QString& text)
    {
        const QString key = text.trimmed();
        for (QListWidget* list : {m_listGroupA, m_listGroupB})
        {
            if (!list) continue;
            for (int i = 0; i < list->count(); ++i)
            {
                if (auto* it = list->item(i))
                    it->setHidden(!key.isEmpty() && !it->text().contains(key, Qt::CaseInsensitive));
            }
        }
    }

    void mMotionClearancePanel::onAutoPresetClicked()
    {
        if (!m_listGroupA || !m_listGroupB || m_listGroupA->count() == 0)
            return;

        std::vector<int> fixedIds;
        std::vector<int> doorOrPrimaryMovingIds;
        std::vector<int> allMovingIds;

        for (int i = 0; i < m_listGroupA->count(); ++i)
        {
            auto* it = m_listGroupA->item(i);
            if (!it) continue;
            const int bid = variantToInt(it->data(Qt::UserRole), -1);
            const bool isFixed = it->data(Qt::UserRole + 1).toBool();
            const QString txt = it->text();
            if (isFixed)
            {
                fixedIds.push_back(bid);
            }
            else
            {
                allMovingIds.push_back(bid);
                if (txt.contains(QStringLiteral("门"))
                    || txt.contains(QStringLiteral("Door"), Qt::CaseInsensitive)
                    || txt.contains(QStringLiteral("襟翼"))
                    || txt.contains(QStringLiteral("舵"))
                    || txt.contains(QStringLiteral("连杆")))
                {
                    doorOrPrimaryMovingIds.push_back(bid);
                }
            }
        }

        std::vector<int> pickA;
        std::vector<int> pickB;
        if (!fixedIds.empty() && !allMovingIds.empty())
        {
            pickA = !doorOrPrimaryMovingIds.empty() ? doorOrPrimaryMovingIds : allMovingIds;
            pickB = fixedIds;
        }
        else if (m_listGroupA->count() >= 2)
        {
            pickA.push_back(variantToInt(m_listGroupA->item(0)->data(Qt::UserRole), -1));
            for (int i = 1; i < m_listGroupB->count(); ++i)
                pickB.push_back(variantToInt(m_listGroupB->item(i)->data(Qt::UserRole), -1));
        }

        setSelectedBodies(pickA, pickB);
    }

    void mMotionClearancePanel::onSwapGroupsClicked()
    {
        const std::vector<int> a = selectedGroupABodyIds();
        const std::vector<int> b = selectedGroupBBodyIds();
        setSelectedBodies(b, a);
    }

    void mMotionClearancePanel::onRunCheckClicked()
    {
        if (m_isRunningCheck)
        {
            m_cancelRequested.store(true, std::memory_order_relaxed);
            if (m_btnRunCheck)
                m_btnRunCheck->setText(QStringLiteral("正在停止..."));
            return;
        }

        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        if (!runCheck() && !silentUi && !m_cancelRequested.load(std::memory_order_relaxed))
        {
            // 错误信息已通过全局消息栏输出，交互态弹窗提示
            int modelId = 0;
            ModelData::mModelData* md = currentModelData(&modelId);
            QString hint = QStringLiteral("请确认当前求解方案已完成求解，且组 A 与组 B 均已选择有效几何运动体。");
            if (md)
            {
                auto& rec = MxMotionExt::MotionModelStore::instance().ensure(modelId);
                auto* sc = rec.scenarios.getData(currentScenarioId());
                if (!sc || !sc->hasResult())
                    hint = QStringLiteral("当前求解方案尚未生成结果帧，请先执行求解后再运行干涉与间隙检查。");
            }
            mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("干涉与间隙检查"),
                hint);
        }
    }

    bool mMotionClearancePanel::runCheck()
    {
        if (m_isRunningCheck)
            return false;

        int modelId = 0;
        ModelData::mModelData* md = currentModelData(&modelId);
        if (!md)
            return false;

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(modelId);
        int scenId = currentScenarioId();
        if (scenId < 0 && !rec.scenarios.getAllIDs().empty())
            scenId = rec.scenarios.getAllIDs().front();

        auto* scenario = rec.scenarios.getData(scenId);
        const MechMotionData::mMotionResultData* resData =
            (scenario && scenario->hasResult()) ? scenario->getResult() : nullptr;
        if (!resData || resData->getFrameCount() == 0)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                1, QStringLiteral("干涉与间隙检查：当前方案尚无求解结果帧。"), true);
            return false;
        }

        m_cancelRequested.store(false, std::memory_order_relaxed);
        MxMotionExt::ClearanceCheckOptions opts;
        opts.groupABodyIds = selectedGroupABodyIds();
        opts.groupBBodyIds = selectedGroupBBodyIds();
        opts.safetyThresholdMm = safetyThresholdMm();
        opts.frameStride = frameStride();
        opts.refineCloseFramesWithExactCad = m_chkExactProximity ? m_chkExactProximity->isChecked() : true;
        opts.computeInterferencePreview = true;
        opts.cancelFlag = &m_cancelRequested;

        // 持久化本次检查对象与阈值设置
        {
            QJsonArray arrA, arrB;
            for (int id : opts.groupABodyIds) arrA.append(id);
            for (int id : opts.groupBBodyIds) arrB.append(id);
            QJsonObject cfgObj{
                {QStringLiteral("groupABodyIds"), arrA},
                {QStringLiteral("groupBBodyIds"), arrB},
                {QStringLiteral("safetyThresholdMm"), opts.safetyThresholdMm},
                {QStringLiteral("frameStride"), opts.frameStride}
            };
            MxMotionExt::setDocumentObjectField(md, rec, QStringLiteral("clearanceInspection"), cfgObj);
        }

        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        m_isRunningCheck = true;
        auto setInputsEnabled = [this](bool en) {
            if (m_cmbScenario) m_cmbScenario->setEnabled(en);
            if (m_spbThreshold) m_spbThreshold->setEnabled(en);
            if (m_spbStride) m_spbStride->setEnabled(en);
            if (m_chkExactProximity) m_chkExactProximity->setEnabled(en);
            if (m_listGroupA) m_listGroupA->setEnabled(en);
            if (m_listGroupB) m_listGroupB->setEnabled(en);
            if (m_btnAllA) m_btnAllA->setEnabled(en);
            if (m_btnClearA) m_btnClearA->setEnabled(en);
            if (m_btnAllB) m_btnAllB->setEnabled(en);
            if (m_btnClearB) m_btnClearB->setEnabled(en);
            if (m_btnAutoPreset) m_btnAutoPreset->setEnabled(en);
            if (m_btnSwapGroups) m_btnSwapGroups->setEnabled(en);
        };
        setInputsEnabled(false);
        if (m_btnRunCheck)
            m_btnRunCheck->setText(QStringLiteral("停止检查 (0%)"));
        if (m_lblSummaryMin)
        {
            m_lblSummaryMin->setStyleSheet(QString());
            m_lblSummaryMin->setText(QStringLiteral("正在构建几何空间加速树..."));
        }
        if (!silentUi && isVisible())
            QCoreApplication::processEvents();

        struct RunStateGuard
        {
            mMotionClearancePanel* self = nullptr;
            std::function<void(bool)> restoreFn;
            ~RunStateGuard()
            {
                if (self)
                {
                    self->m_isRunningCheck = false;
                    if (self->m_btnRunCheck)
                        self->m_btnRunCheck->setText(QStringLiteral("开始检查"));
                }
                if (restoreFn)
                    restoreFn(true);
            }
        } runGuard{this, setInputsEnabled};

        QElapsedTimer wallTimer;
        wallTimer.start();
        QElapsedTimer uiTickTimer;
        uiTickTimer.start();

        QPointer<mMotionClearancePanel> guardThis(this);
        auto onProgress = [&](int done, int total) {
            if (!guardThis || total <= 0)
                return;
            if (done < total && uiTickTimer.elapsed() < 40)
                return;
            uiTickTimer.restart();
            const int pct = std::clamp((done * 100) / std::max(1, total), 0, 100);
            if (m_btnRunCheck && !m_cancelRequested.load(std::memory_order_relaxed))
                m_btnRunCheck->setText(QStringLiteral("停止检查 (%1%)").arg(pct));
            if (m_lblSummaryMin)
                m_lblSummaryMin->setText(QStringLiteral("正在检查: %1 / %2 帧").arg(done).arg(total));
            if (!silentUi && isVisible())
                QCoreApplication::processEvents();
        };

        MxMotionExt::DynamicClearanceReport newReport;
        QString err;
        const bool ok = MxMotionExt::MotionClearanceInspector::runDynamicCheck(
            md, rec, scenId, resData, opts, newReport, err, onProgress);
        const double elapsedSec = static_cast<double>(wallTimer.elapsed()) / 1000.0;

        if (!guardThis)
            return false;

        if (!ok)
        {
            populateReportUi();
            const int msgLevel = m_cancelRequested.load(std::memory_order_relaxed) ? 0 : 1;
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                msgLevel,
                m_cancelRequested.load(std::memory_order_relaxed)
                    ? QStringLiteral("干涉与间隙检查已停止。")
                    : QStringLiteral("干涉与间隙检查失败：%1").arg(err),
                !m_cancelRequested.load(std::memory_order_relaxed));
            return false;
        }

        restoreTempHiddenParts();
        m_report = std::move(newReport);
        populateReportUi();

        const QString msg = (m_report.interferenceFrameCount > 0)
            ? QStringLiteral("干涉与间隙检查完成：共采样 %1 帧，检出干涉 %2 帧、安全预警 %3 帧，最深穿透 %4 mm（t = %5 s），最大干涉体积 %6 mm³（耗时 %7 s）。")
                  .arg(m_report.totalSampledFrames)
                  .arg(m_report.interferenceFrameCount)
                  .arg(m_report.warningFrameCount)
                  .arg(m_report.maxPenetrationDepthMm, 0, 'f', 3)
                  .arg(m_report.worstTimeSec, 0, 'f', 3)
                  .arg(m_report.maxInterferenceVolumeMm3, 0, 'f', 2)
                  .arg(elapsedSec, 0, 'f', 2)
            : QStringLiteral("干涉与间隙检查完成：共采样 %1 帧，全行程无干涉，最小安全间隙 %2 mm（t = %3 s），低于阈值预警 %4 帧（耗时 %5 s）。")
                  .arg(m_report.totalSampledFrames)
                  .arg(m_report.globalMinClearanceMm, 0, 'f', 3)
                  .arg(m_report.worstTimeSec, 0, 'f', 3)
                  .arg(m_report.warningFrameCount)
                  .arg(elapsedSec, 0, 'f', 2);
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, msg, false);

        if (m_report.worstSampleIndex >= 0)
            jumpToSampleIndex(m_report.worstSampleIndex);

        return true;
    }

    void mMotionClearancePanel::populateReportUi()
    {
        const bool valid = m_report.isValid();
        if (m_btnJumpWorst)
            m_btnJumpWorst->setEnabled(valid && m_report.worstSampleIndex >= 0);
        if (m_btnExportImg)
            m_btnExportImg->setEnabled(valid);
        if (m_btnExportCsv)
            m_btnExportCsv->setEnabled(valid);

        if (!valid)
        {
            if (m_lblSummaryMin)
            {
                m_lblSummaryMin->setText(QStringLiteral("全局最小间隙: -- mm"));
                m_lblSummaryMin->setStyleSheet(QString());
                m_lblSummaryMin->setToolTip(QString());
            }
            if (m_lblSummaryVol)
            {
                m_lblSummaryVol->setText(QStringLiteral("最大干涉体积: -- mm³"));
                m_lblSummaryVol->setToolTip(QString());
            }
            if (m_chartWidget)
                m_chartWidget->setReportData(nullptr, -1);
            if (m_tblFrames)
                m_tblFrames->setRowCount(0);
            m_tableRowToSampleIndex.clear();
            return;
        }

        if (m_lblSummaryMin)
        {
            const QString minTxt = QStringLiteral("最小间隙: %1 mm (%2 s)")
                .arg(m_report.globalMinClearanceMm, 0, 'f', 2)
                .arg(m_report.worstTimeSec, 0, 'f', 3);
            m_lblSummaryMin->setText(minTxt);
            m_lblSummaryMin->setToolTip(minTxt);

            const QString colHex = (m_report.interferenceFrameCount > 0)
                ? MxFunctions::UiPalette::errorHex()
                : (m_report.warningFrameCount > 0
                    ? MxFunctions::UiPalette::warningHex()
                    : MxFunctions::UiPalette::successHex());
            m_lblSummaryMin->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(colHex));
        }

        if (m_lblSummaryVol)
        {
            const QString volTxt = QStringLiteral("峰值体积: %1 mm³ | 预警:%2")
                .arg(m_report.maxInterferenceVolumeMm3, 0, 'f', 1)
                .arg(m_report.warningFrameCount);
            m_lblSummaryVol->setText(volTxt);
            m_lblSummaryVol->setToolTip(
                QStringLiteral("最大干涉体积: %1 mm³；干涉帧: %2；预警总帧数: %3")
                    .arg(m_report.maxInterferenceVolumeMm3, 0, 'f', 3)
                    .arg(m_report.interferenceFrameCount)
                    .arg(m_report.warningFrameCount));
        }

        if (m_chartWidget)
            m_chartWidget->setReportData(&m_report, m_currentSampleIndex);

        populateFrameTable();
    }

    void mMotionClearancePanel::populateFrameTable()
    {
        if (!m_tblFrames)
            return;

        m_updatingTable = true;
        const QSignalBlocker tblBlocker(m_tblFrames);
        m_tblFrames->setUpdatesEnabled(false);
        m_tblFrames->setRowCount(0);
        m_tableRowToSampleIndex.clear();

        if (!m_report.isValid())
        {
            m_tblFrames->setUpdatesEnabled(true);
            m_updatingTable = false;
            return;
        }

        const bool onlyWarn = m_chkOnlyWarnings && m_chkOnlyWarnings->isChecked();
        // 若当前勾选了“仅显示预警与干涉帧”但全行程零预警，展示最接近的极值帧便于定位核查
        const bool fallbackAll = onlyWarn && (m_report.warningFrameCount == 0);

        m_tableRowToSampleIndex.reserve(m_report.samples.size());
        int maxFrameIdx = 0;
        for (int i = 0; i < static_cast<int>(m_report.samples.size()); ++i)
        {
            const auto& s = m_report.samples[static_cast<std::size_t>(i)];
            if (onlyWarn && !fallbackAll && !s.isWarning)
                continue;
            if (fallbackAll && i != m_report.worstSampleIndex && (i % std::max(1, static_cast<int>(m_report.samples.size()) / 12) != 0))
                continue;
            m_tableRowToSampleIndex.push_back(i);
            maxFrameIdx = std::max(maxFrameIdx, s.frameIndex);
        }

        const int totalRows = static_cast<int>(m_tableRowToSampleIndex.size());
        if (auto* hh = m_tblFrames->horizontalHeader())
        {
            // 批量插入前切换为固定列宽，彻底规避数千行插入期间 QHeaderView::ResizeToContents 的 O(N^2) 重排卡顿
            hh->setSectionResizeMode(0, QHeaderView::Fixed);
            hh->setSectionResizeMode(3, QHeaderView::Fixed);
        }
        m_tblFrames->setRowCount(totalRows);

        for (int r = 0; r < totalRows; ++r)
        {
            const int i = m_tableRowToSampleIndex[static_cast<std::size_t>(r)];
            const auto& s = m_report.samples[static_cast<std::size_t>(i)];

            const QString stateStr = s.hasInterference
                ? QStringLiteral("干涉")
                : (s.isWarning ? QStringLiteral("预警") : QStringLiteral("安全"));
            const QColor rowFg = s.hasInterference
                ? MxFunctions::UiPalette::error()
                : (s.isWarning ? MxFunctions::UiPalette::warning() : MxFunctions::UiPalette::text());

            const QString tip = QStringLiteral(
                "帧 %1 (t = %2 s)\n最近构件对: %3 ↔ %4\n最小间隙: %5 mm\n干涉体积: %6 mm³\n最近点 A: (%7, %8, %9) mm\n最近点 B: (%10, %11, %12) mm")
                .arg(s.frameIndex)
                .arg(s.timeSec, 0, 'f', 4)
                .arg(s.closestBodyAName, s.closestBodyBName)
                .arg(s.minDistanceMm, 0, 'f', 4)
                .arg(s.interferenceVolumeMm3, 0, 'f', 3)
                .arg(s.witnessPointA.x(), 0, 'f', 2)
                .arg(s.witnessPointA.y(), 0, 'f', 2)
                .arg(s.witnessPointA.z(), 0, 'f', 2)
                .arg(s.witnessPointB.x(), 0, 'f', 2)
                .arg(s.witnessPointB.y(), 0, 'f', 2)
                .arg(s.witnessPointB.z(), 0, 'f', 2);

            auto makeCell = [&](const QString& txt, Qt::Alignment align, bool emphasize) {
                auto* item = new QTableWidgetItem(txt);
                item->setTextAlignment(align);
                item->setToolTip(tip);
                if (emphasize)
                    item->setForeground(rowFg);
                return item;
            };

            m_tblFrames->setItem(r, 0, makeCell(QString::number(s.frameIndex), Qt::AlignCenter, false));
            m_tblFrames->setItem(r, 1, makeCell(QString::number(s.timeSec, 'f', 3), Qt::AlignRight | Qt::AlignVCenter, false));
            m_tblFrames->setItem(r, 2, makeCell(QString::number(s.minDistanceMm, 'f', 2), Qt::AlignRight | Qt::AlignVCenter, true));
            m_tblFrames->setItem(r, 3, makeCell(stateStr, Qt::AlignCenter, true));
        }

        if (auto* hh = m_tblFrames->horizontalHeader())
        {
            if (totalRows <= 300)
            {
                hh->setSectionResizeMode(0, QHeaderView::ResizeToContents);
                hh->setSectionResizeMode(3, QHeaderView::ResizeToContents);
            }
            else
            {
                const QFontMetrics fm(m_tblFrames->font());
                const int col0W = std::max(38, fm.horizontalAdvance(QString::number(std::max(999, maxFrameIdx))) + 18);
                const int col3W = std::max(42, fm.horizontalAdvance(QStringLiteral("干涉")) + 18);
                m_tblFrames->setColumnWidth(0, col0W);
                m_tblFrames->setColumnWidth(3, col3W);
            }
        }

        // 同步高亮当前选中的采样帧行
        if (m_currentSampleIndex >= 0)
        {
            for (int r = 0; r < totalRows; ++r)
            {
                if (m_tableRowToSampleIndex[static_cast<std::size_t>(r)] == m_currentSampleIndex)
                {
                    m_tblFrames->selectRow(r);
                    break;
                }
            }
        }
        m_tblFrames->setUpdatesEnabled(true);
        m_updatingTable = false;
    }

    void mMotionClearancePanel::onJumpWorstClicked()
    {
        if (m_report.isValid() && m_report.worstSampleIndex >= 0)
            jumpToSampleIndex(m_report.worstSampleIndex);
    }

    void mMotionClearancePanel::onExportCsvClicked()
    {
        if (!m_report.isValid())
            return;

        const QString path = QFileDialog::getSaveFileName(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("导出动态干涉与最小间隙数据"),
            QStringLiteral("clearance_report.csv"),
            QStringLiteral("CSV 表格 (*.csv)"));
        if (path.isEmpty())
            return;

        QString finalPath = path;
        if (QFileInfo(finalPath).suffix().isEmpty())
            finalPath += QStringLiteral(".csv");

        if (!exportReportCsv(finalPath))
        {
            mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("导出失败"),
                QStringLiteral("无法写入文件：%1").arg(finalPath));
        }
        else
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                0, QStringLiteral("已导出间隙与干涉时程数据：%1").arg(finalPath), false);
        }
    }

    bool mMotionClearancePanel::exportReportCsv(const QString& filePath) const
    {
        QString err;
        return MxMotionExt::MotionClearanceInspector::exportReportCsv(filePath, m_report, err);
    }

    bool mMotionClearancePanel::exportChartImage(const QString& filePath) const
    {
        return MxMotionExt::MotionMediaExporter::exportWidgetChartToFile(
            m_chartWidget,
            filePath,
            QStringLiteral("全行程最小间隙与干涉体积历程"),
            2.5);
    }

    void mMotionClearancePanel::onExportChartImageClicked()
    {
        MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
            const_cast<mMotionClearancePanel*>(this),
            m_chartWidget,
            QStringLiteral("clearance_curve"),
            QStringLiteral("全行程最小间隙与干涉体积历程"));
    }

    void mMotionClearancePanel::onWarningFilterToggled(bool)
    {
        populateFrameTable();
    }

    void mMotionClearancePanel::onTranslucentToggled(bool)
    {
        if (m_currentSampleIndex >= 0 && m_currentSampleIndex < static_cast<int>(m_report.samples.size()))
            applySampleToViewport(m_currentSampleIndex);
    }

    void mMotionClearancePanel::onTableSelectionChanged()
    {
        if (m_updatingTable || !m_tblFrames)
            return;
        const int row = m_tblFrames->currentRow();
        if (row >= 0 && row < static_cast<int>(m_tableRowToSampleIndex.size()))
            jumpToSampleIndex(m_tableRowToSampleIndex[static_cast<std::size_t>(row)]);
    }

    void mMotionClearancePanel::onTableCellClicked(int row, int)
    {
        if (m_updatingTable)
            return;
        if (row >= 0 && row < static_cast<int>(m_tableRowToSampleIndex.size()))
            jumpToSampleIndex(m_tableRowToSampleIndex[static_cast<std::size_t>(row)]);
    }

    bool mMotionClearancePanel::jumpToSampleIndex(int sampleIndex)
    {
        if (!m_report.isValid() || sampleIndex < 0 || sampleIndex >= static_cast<int>(m_report.samples.size()))
            return false;

        m_currentSampleIndex = sampleIndex;
        if (m_chartWidget)
            m_chartWidget->setActiveSample(sampleIndex);

        if (m_tblFrames && !m_updatingTable)
        {
            m_updatingTable = true;
            for (int r = 0; r < static_cast<int>(m_tableRowToSampleIndex.size()); ++r)
            {
                if (m_tableRowToSampleIndex[static_cast<std::size_t>(r)] == sampleIndex)
                {
                    m_tblFrames->selectRow(r);
                    m_tblFrames->scrollToItem(m_tblFrames->item(r, 0), QAbstractItemView::EnsureVisible);
                    break;
                }
            }
            m_updatingTable = false;
        }

        applySampleToViewport(sampleIndex);
        return true;
    }

    void mMotionClearancePanel::applySampleToViewport(int sampleIndex)
    {
        if (!m_report.isValid() || sampleIndex < 0 || sampleIndex >= static_cast<int>(m_report.samples.size()))
            return;

        auto* vm = m_boundViewport ? m_boundViewport.data() : currentViewportModel();
        if (!vm || !vm->getModelData() || !vm->getPreRenderWidget())
            return;

        ModelData::mModelData* md = vm->getModelData();
        auto* rendWidget = vm->getPreRenderWidget();
        auto preRender = rendWidget->getPreRender();
        if (!preRender)
            return;

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
        auto* scenario = rec.scenarios.getData(m_report.scenarioId);
        const MechMotionData::mMotionResultData* resData =
            (scenario && scenario->hasResult()) ? scenario->getResult() : nullptr;

        const auto& sample = m_report.samples[static_cast<std::size_t>(sampleIndex)];

        // 0) 聚焦隔离：收集检查组 A、对比组 B 及其直接关联运动作动构件（自动排除无关远端空标记件与大尺寸外整流罩遮挡）
        std::set<int> focusBodies;
        for (int bid : m_report.groupABodyIds)
            if (bid > 0) focusBodies.insert(bid);
        for (int bid : m_report.groupBBodyIds)
            if (bid > 0) focusBodies.insert(bid);

        {
            std::set<int> frontier(m_report.groupABodyIds.begin(), m_report.groupABodyIds.end());
            const QJsonArray jointsArr = rec.extDoc.collection(QStringLiteral("joints"));
            for (int hop = 0; hop < 2 && !frontier.empty(); ++hop)
            {
                std::set<int> nextFrontier;
                for (const auto& jv : jointsArr)
                {
                    const QJsonObject jo = jv.toObject();
                    const int ba = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    const int bb = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                    auto tryAddMovingNeighbor = [&](int src, int dst) {
                        if (dst <= 0 || !frontier.count(src) || focusBodies.count(dst))
                            return;
                        auto* dstBody = rec.bodies.getData(dst);
                        if (dstBody && !dstBody->getIsFixed())
                        {
                            focusBodies.insert(dst);
                            nextFrontier.insert(dst);
                        }
                    };
                    tryAddMovingNeighbor(ba, bb);
                    tryAddMovingNeighbor(bb, ba);
                }
                frontier = std::move(nextFrontier);
            }
        }

        std::set<int> keepParts;
        for (int bid : focusBodies)
        {
            for (int pid : mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part))
                if (pid > 0) keepParts.insert(pid);
            for (int pid : rec.extDoc.bodyPartBindings.value(bid))
                if (pid > 0) keepParts.insert(pid);
        }

        // 保留用户完整装配体显隐状态，不擅自隐藏非检查组零件（通过下方干涉帧半透明透视显示内部红区与标尺）
        restoreTempHiddenParts();

        // 1) 更新全模型各运动体在目标时刻的三维世界姿态矩阵（不修改底层几何与撤销栈），并采集检查装配跨度
        QVector3D focusMin = sample.witnessPointA;
        QVector3D focusMax = sample.witnessPointA;
        auto expandFocusBox = [&](const QVector3D& p) {
            if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
                return;
            focusMin.setX(std::min(focusMin.x(), p.x()));
            focusMin.setY(std::min(focusMin.y(), p.y()));
            focusMin.setZ(std::min(focusMin.z(), p.z()));
            focusMax.setX(std::max(focusMax.x(), p.x()));
            focusMax.setY(std::max(focusMax.y(), p.y()));
            focusMax.setZ(std::max(focusMax.z(), p.z()));
        };
        expandFocusBox(sample.witnessPointB);
        for (const QVector3D& hp : sample.highlightTriangles)
            expandFocusBox(hp);

        if (resData && !resData->m_frames.empty())
        {
            for (int bid : rec.bodies.getAllIDs())
            {
                auto* body = rec.bodies.getData(bid);
                if (!body)
                    continue;

                QMatrix4x4 finalMat;
                if (!mMotionResultQueryService::getBodyMatrix(
                        resData, bid, body->getCenterOfMass(), sample.timeSec, finalMat))
                {
                    finalMat.setToIdentity();
                }

                if (focusBodies.count(bid) && body->getCenterOfMass().lengthSquared() > 1e-3f)
                {
                    expandFocusBox(finalMat.map(body->getCenterOfMass()));
                }

                glm::mat4 glmMat(1.0f);
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        glmMat[c][r] = finalMat(r, c);

                std::set<int> partIds = mMotionRefMap::getSet(
                    MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                for (int pid : rec.extDoc.bodyPartBindings.value(bid))
                {
                    if (pid > 0)
                        partIds.insert(pid);
                }
                for (int pid : partIds)
                    preRender->setModelMat(pid, glmMat);
            }
            preRender->updateModelMatrix();
        }
        const float focusSpan = std::max((focusMax - focusMin).length(), 120.0f);

        // 2) 干涉帧可选将背景构件切换为半透明透视，使内部干涉红区与最近点标尺一目了然
        const bool translucent = m_chkTranslucentParts && m_chkTranslucentParts->isChecked() && sample.hasInterference;
        preRender->setTransparent(translucent, translucent ? 0.48f : 1.0f);

        // 3) 清理上一帧叠加图元后绘制最近点距离标尺线与半透明相交体红区预览
        if (auto previewRenderer = rendWidget->getGeoEditPreviewRender())
        {
            const glm::mat4 identity(1.0f);
            previewRenderer->DrawVectFace({}, {}, glm::vec4(0.96f, 0.08f, 0.12f, 0.72f), identity);
            if (sample.hasInterference && sample.highlightTriangles.size() >= 3)
            {
                std::vector<glm::vec3> facePoses;
                facePoses.reserve(static_cast<std::size_t>(sample.highlightTriangles.size()));
                for (int i = 0; i + 2 < sample.highlightTriangles.size(); i += 3)
                {
                    const QVector3D& p0 = sample.highlightTriangles[i];
                    const QVector3D& p1 = sample.highlightTriangles[i + 1];
                    const QVector3D& p2 = sample.highlightTriangles[i + 2];
                    QVector3D n = QVector3D::crossProduct(p1 - p0, p2 - p0);
                    if (n.lengthSquared() > 1e-12f)
                        n.normalize();
                    const QVector3D bias = n * 0.08f;
                    facePoses.emplace_back(p0.x() + bias.x(), p0.y() + bias.y(), p0.z() + bias.z());
                    facePoses.emplace_back(p1.x() + bias.x(), p1.y() + bias.y(), p1.z() + bias.z());
                    facePoses.emplace_back(p2.x() + bias.x(), p2.y() + bias.y(), p2.z() + bias.z());
                }
                std::vector<float> faceFlags(facePoses.size(), 1.0f);
                previewRenderer->DrawFace(
                    facePoses, faceFlags, glm::vec4(0.96f, 0.08f, 0.12f, 0.78f), identity);
            }
            else
            {
                previewRenderer->DrawFace({}, {}, glm::vec4(0.96f, 0.08f, 0.12f, 0.78f), identity);
            }
            previewRenderer->DrawLine({}, {}, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), 1.0f, identity);
        }

        if (auto* symCtrl = rendWidget->GetSymbolController())
        {
            const QString rulerName = QString::fromLatin1(kRulerSymbolName);
            const QString wireName = QString::fromLatin1(kInterfWireSymbolName);
            symCtrl->deleteSymbol({rulerName, wireName});

            // 3a) 绘制三维最近点对距离标尺（含自适应装配比例卡尺十字刻线与醒目距离标注）
            {
                const QVector3D ptA = sample.witnessPointA;
                const QVector3D ptB = sample.witnessPointB;
                const QVector3D delta = ptB - ptA;
                const float distLen = delta.length();
                QVector3D dir = (distLen > 1e-4f) ? (delta / distLen) : QVector3D(0.0f, 0.0f, 1.0f);
                QVector3D refUp = (std::abs(dir.z()) < 0.85f) ? QVector3D(0.0f, 0.0f, 1.0f) : QVector3D(1.0f, 0.0f, 0.0f);
                QVector3D perp1 = QVector3D::crossProduct(dir, refUp).normalized();
                QVector3D perp2 = QVector3D::crossProduct(dir, perp1).normalized();
                const float tickHalf = std::clamp(std::max(0.28f * distLen, 0.030f * focusSpan), 14.0f, 165.0f);

                auto* rulerSym = symCtrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(rulerName);
                rulerSym->_vexter.clear();
                rulerSym->_lineIndex.clear();
                rulerSym->_pointIndex_size.clear();
                rulerSym->_txt_pos.clear();

                rulerSym->_vexter.append(ptA); // 0
                rulerSym->_vexter.append(ptB); // 1
                rulerSym->_lineIndex.push_back(0u);
                rulerSym->_lineIndex.push_back(1u);
                rulerSym->_pointIndex_size.push_back({0u, 9.5f});
                rulerSym->_pointIndex_size.push_back({1u, 9.5f});

                auto appendTickCross = [&](const QVector3D& c) {
                    const unsigned int base = static_cast<unsigned int>(rulerSym->_vexter.size());
                    rulerSym->_vexter.append(c - perp1 * tickHalf);
                    rulerSym->_vexter.append(c + perp1 * tickHalf);
                    rulerSym->_vexter.append(c - perp2 * tickHalf);
                    rulerSym->_vexter.append(c + perp2 * tickHalf);
                    rulerSym->_lineIndex.insert(rulerSym->_lineIndex.end(),
                                                {base, base + 1u, base + 2u, base + 3u});
                };
                appendTickCross(ptA);
                appendTickCross(ptB);

                const QVector3D rulerColor = sample.hasInterference
                    ? QVector3D(245.0f, 18.0f, 32.0f)
                    : (sample.isWarning ? QVector3D(255.0f, 136.0f, 0.0f) : QVector3D(0.0f, 140.0f, 255.0f));
                rulerSym->_lineColor = rulerColor;
                rulerSym->_pointColor = rulerColor;
                rulerSym->_textColor = rulerColor;
                rulerSym->_enableLineWidth = true;
                rulerSym->_lineWidth = 3.2f;
                rulerSym->_font_pixel_size = 16.0f;
                rulerSym->_lineDepthState = false;
                rulerSym->_pointDepthState = false;
                rulerSym->_textDepthState = false;
                rulerSym->_showState = true;

                const QString labelStr = sample.hasInterference
                    ? QStringLiteral("干涉 %1 mm").arg(sample.minDistanceMm, 0, 'f', 2)
                    : QStringLiteral("间隙 %1 mm").arg(sample.minDistanceMm, 0, 'f', 2);
                rulerSym->_txt_pos.push_back({
                    labelStr,
                    0.5f * (ptA + ptB) + perp1 * (1.25f * tickHalf) + perp2 * (0.30f * tickHalf)
                });
                symCtrl->createSymbol(rulerSym);
            }

            // 3b) 干涉帧同步叠加红色相交体网格轮廓与干涉区三维定位指示框（大尺度总成下局部干涉亦清晰醒目）
            if (sample.hasInterference)
            {
                auto* wireSym = symCtrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(wireName);
                wireSym->_vexter.clear();
                wireSym->_lineIndex.clear();
                wireSym->_pointIndex_size.clear();
                wireSym->_txt_pos.clear();

                QVector3D zoneMin(
                    std::min(sample.witnessPointA.x(), sample.witnessPointB.x()),
                    std::min(sample.witnessPointA.y(), sample.witnessPointB.y()),
                    std::min(sample.witnessPointA.z(), sample.witnessPointB.z()));
                QVector3D zoneMax(
                    std::max(sample.witnessPointA.x(), sample.witnessPointB.x()),
                    std::max(sample.witnessPointA.y(), sample.witnessPointB.y()),
                    std::max(sample.witnessPointA.z(), sample.witnessPointB.z()));

                if (sample.highlightTriangles.size() >= 3)
                {
                    const int triCount = sample.highlightTriangles.size() / 3;
                    const int triStep = std::max(1, triCount / 600);
                    for (int t = 0; t < triCount; t += triStep)
                    {
                        const QVector3D& v0 = sample.highlightTriangles[3 * t];
                        const QVector3D& v1 = sample.highlightTriangles[3 * t + 1];
                        const QVector3D& v2 = sample.highlightTriangles[3 * t + 2];
                        for (const QVector3D& v : {v0, v1, v2})
                        {
                            zoneMin.setX(std::min(zoneMin.x(), v.x()));
                            zoneMin.setY(std::min(zoneMin.y(), v.y()));
                            zoneMin.setZ(std::min(zoneMin.z(), v.z()));
                            zoneMax.setX(std::max(zoneMax.x(), v.x()));
                            zoneMax.setY(std::max(zoneMax.y(), v.y()));
                            zoneMax.setZ(std::max(zoneMax.z(), v.z()));
                        }
                        const unsigned int base = static_cast<unsigned int>(wireSym->_vexter.size());
                        wireSym->_vexter.append(v0);
                        wireSym->_vexter.append(v1);
                        wireSym->_vexter.append(v2);
                        wireSym->_lineIndex.insert(wireSym->_lineIndex.end(),
                                                   {base, base + 1u, base + 1u, base + 2u, base + 2u, base});
                    }
                }

                // 围绕干涉体积/最近点绘制自适应三维红色定位框（12条棱线）
                const QVector3D zoneCenter = 0.5f * (zoneMin + zoneMax);
                const float minHalf = std::clamp(0.020f * focusSpan, 8.0f, 110.0f);
                const QVector3D halfExt(
                    std::max(0.55f * (zoneMax.x() - zoneMin.x()) + 4.0f, minHalf),
                    std::max(0.55f * (zoneMax.y() - zoneMin.y()) + 4.0f, minHalf),
                    std::max(0.55f * (zoneMax.z() - zoneMin.z()) + 4.0f, minHalf));
                const QVector3D bMin = zoneCenter - halfExt;
                const QVector3D bMax = zoneCenter + halfExt;
                const unsigned int cb = static_cast<unsigned int>(wireSym->_vexter.size());
                wireSym->_vexter.append(QVector3D(bMin.x(), bMin.y(), bMin.z())); // 0
                wireSym->_vexter.append(QVector3D(bMax.x(), bMin.y(), bMin.z())); // 1
                wireSym->_vexter.append(QVector3D(bMax.x(), bMax.y(), bMin.z())); // 2
                wireSym->_vexter.append(QVector3D(bMin.x(), bMax.y(), bMin.z())); // 3
                wireSym->_vexter.append(QVector3D(bMin.x(), bMin.y(), bMax.z())); // 4
                wireSym->_vexter.append(QVector3D(bMax.x(), bMin.y(), bMax.z())); // 5
                wireSym->_vexter.append(QVector3D(bMax.x(), bMax.y(), bMax.z())); // 6
                wireSym->_vexter.append(QVector3D(bMin.x(), bMax.y(), bMax.z())); // 7
                wireSym->_lineIndex.insert(wireSym->_lineIndex.end(), {
                    cb + 0u, cb + 1u, cb + 1u, cb + 2u, cb + 2u, cb + 3u, cb + 3u, cb + 0u,
                    cb + 4u, cb + 5u, cb + 5u, cb + 6u, cb + 6u, cb + 7u, cb + 7u, cb + 4u,
                    cb + 0u, cb + 4u, cb + 1u, cb + 5u, cb + 2u, cb + 6u, cb + 3u, cb + 7u
                });

                wireSym->_lineColor = QVector3D(242.0f, 18.0f, 28.0f);
                wireSym->_enableLineWidth = true;
                wireSym->_lineWidth = 2.4f;
                wireSym->_lineDepthState = false;
                wireSym->_showState = true;
                symCtrl->createSymbol(wireSym);
            }

            symCtrl->UpdateAllSymbol();
        }

        // 4) 使用无近裁切面退化的 FitView() 对隔离后的检查总成执行等轴测居中自适应（避免 fitToView 的 0.1mm 视点裁切符号）
        if (auto camCtrl = rendWidget->getCameraController())
        {
            rendWidget->FitView();
            camCtrl->immediateToTargetState();
            camCtrl->applyStateToCamera();

            const auto camState = camCtrl->getCameraState();
            if (std::abs(camState.eye_dir.z) > 0.96 && std::abs(camState.eye_dir.x) < 0.15)
            {
                camCtrl->rotateAxis(-62.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                camCtrl->immediateToTargetState();
                camCtrl->rotateAxis(28.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                camCtrl->immediateToTargetState();
                rendWidget->FitView();
                camCtrl->immediateToTargetState();
                camCtrl->applyStateToCamera();
            }
            if (auto* symCtrl = rendWidget->GetSymbolController())
                symCtrl->UpdateAllSymbol();
        }

        // 5) 同步曲线窗口当前帧标记线与全局帧切换信号
        if (auto* cw = mCurveWindow::getInstance())
        {
            if (auto* plotView = cw->getPlotView())
            {
                if (auto* line = plotView->getMarkerLine(kCurveMarkerName))
                    line->setValue(sample.timeSec);
            }
        }
        emit MxMotionExt::MotionWorkbenchSignals::instance()->animationFrameChangedSig(
            m_report.scenarioId, sample.frameIndex, sample.timeSec);

        rendWidget->updatePaint();
    }

    void mMotionClearancePanel::restoreTempHiddenParts()
    {
        if (m_tempHiddenPartIds.empty())
            return;
        auto* vm = m_boundViewport ? m_boundViewport.data() : currentViewportModel();
        if (vm && vm->getModelData() && vm->getModelData()->getMeshData())
        {
            auto* meshData = vm->getModelData()->getMeshData();
            for (int pid : m_tempHiddenPartIds)
                meshData->setGeoPartMask(pid, false);
            vm->updateAllGeoModelOperate(mxr::ShowOnePart, m_tempHiddenPartIds);
        }
        m_tempHiddenPartIds.clear();
    }

    void mMotionClearancePanel::clearViewportOverlays(bool resetBodyMatrices)
    {
        restoreTempHiddenParts();
        auto* vm = m_boundViewport ? m_boundViewport.data() : currentViewportModel();
        if (!vm || !vm->getPreRenderWidget())
            return;

        auto* rendWidget = vm->getPreRenderWidget();
        if (auto previewRenderer = rendWidget->getGeoEditPreviewRender())
        {
            const glm::mat4 identity(1.0f);
            previewRenderer->DrawVectFace({}, {}, glm::vec4(0.93f, 0.10f, 0.14f, 0.56f), identity);
            previewRenderer->DrawFace({}, {}, glm::vec4(0.93f, 0.10f, 0.14f, 0.56f), identity);
            previewRenderer->DrawLine({}, {}, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), 1.0f, identity);
        }

        if (auto* symCtrl = rendWidget->GetSymbolController())
        {
            symCtrl->deleteSymbol({
                QString::fromLatin1(kRulerSymbolName),
                QString::fromLatin1(kInterfWireSymbolName)
            });
            symCtrl->UpdateAllSymbol();
        }

        if (auto preRender = rendWidget->getPreRender())
        {
            preRender->setTransparent(false, 1.0f);
            if (resetBodyMatrices && vm->getModelData())
            {
                auto& rec = MxMotionExt::MotionModelStore::instance().ensure(vm->getModelData()->getModelDataID());
                for (int bid : rec.bodies.getAllIDs())
                {
                    std::set<int> partIds = mMotionRefMap::getSet(
                        MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                    for (int pid : rec.extDoc.bodyPartBindings.value(bid))
                    {
                        if (pid > 0)
                            partIds.insert(pid);
                    }
                    for (int pid : partIds)
                        preRender->setModelMat(pid, glm::mat4(1.0f));
                }
                preRender->updateModelMatrix();
            }
        }
        rendWidget->updatePaint();
    }
} // namespace MechMainWindow
