#include "MotionCore/MxMotionCadLinks.h"
#include "MxMotionOptimizationResult.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "UiShell/MxAsyncTaskRunner.h"

#include "MotionLinearizationEngine.h"
#include "NativePhysicalInput.h"
#include "NativeKinematicStudy.h"
#include "MotionMediaExporter.h"
#include "mFramelessDialog.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QListWidget>
#include <QMessageBox>
#include <QMatrix4x4>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <vector>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        void styleCompactDesignButton(QPushButton* btn, bool primary = false, int minW = 36)
        {
            if (!btn)
                return;
            const int h = MxFunctions::UiMetrics::controlHeight();
            const int r = MxFunctions::UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minW);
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

        void styleCompactDesignTable(QTableWidget* tbl, int minH, int maxH = -1)
        {
            if (!tbl)
                return;
            const int rowH = MxFunctions::UiMetrics::controlHeight();
            tbl->setMinimumWidth(56);
            tbl->setMinimumHeight(minH);
            if (maxH > 0)
                tbl->setMaximumHeight(maxH);
            tbl->setSizePolicy(QSizePolicy::Ignored, maxH > 0 ? QSizePolicy::Fixed : QSizePolicy::Preferred);
            tbl->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            tbl->setSelectionMode(QAbstractItemView::SingleSelection);
            tbl->verticalHeader()->setVisible(false);
            tbl->verticalHeader()->setDefaultSectionSize(rowH);
            tbl->horizontalHeader()->setFixedHeight(rowH);
            tbl->horizontalHeader()->setHighlightSections(false);
            tbl->setStyleSheet(QStringLiteral(
                "QTableWidget { background-color:%1; color:%2; border:1px solid %3; border-radius:0px; gridline-color:%3; }"
                "QHeaderView::section { background-color:%4; color:%2; border:none; border-right:1px solid %3; "
                "border-bottom:1px solid %3; padding:0px 4px; }"
                "QTableWidget::item { padding:0px 4px; }"
                "QTableWidget::item:selected { background-color:%5; color:%2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::headerHex(),
                     MxFunctions::UiPalette::selectedHex()));
        }

        QDoubleSpinBox* makeCompactDoubleSpin(double minVal, double maxVal, int decimals,
                                              double initVal, const QString& suffix = {}, QWidget* parent = nullptr)
        {
            auto* sp = new QDoubleSpinBox(parent);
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

        QSpinBox* makeCompactIntSpin(int minVal, int maxVal, int initVal, QWidget* parent = nullptr)
        {
            auto* sp = new QSpinBox(parent);
            sp->setRange(minVal, maxVal);
            sp->setValue(initVal);
            sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sp->setMinimumWidth(44);
            sp->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return sp;
        }

        QComboBox* makeCompactCombo(QWidget* parent = nullptr)
        {
            auto* cmb = new QComboBox(parent);
            MxMotionExt::makeComboCompactShrinkable(cmb, 4);
            cmb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            cmb->setMinimumWidth(44);
            cmb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return cmb;
        }

        QString analysisTypeCnLabel(const QString& code)
        {
            if (code == QLatin1String("Kinematic"))         return QStringLiteral("运动学");
            if (code == QLatin1String("QuasiStatic"))       return QStringLiteral("准静态");
            if (code == QLatin1String("Static"))            return QStringLiteral("静力平衡");
            if (code == QLatin1String("PreloadedDynamics")) return QStringLiteral("预载后动力学");
            return QStringLiteral("动力学");
        }

        QColor scenarioOverlayColor(int idx)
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

        bool readEntityNumericField(const MotionOcc::NativeMotionDocument& doc,
                                    const QString& col,
                                    int id,
                                    const QString& fieldPath,
                                    double& outVal)
        {
            const QJsonObject row = doc.entity(col, id);
            if (row.isEmpty())
                return false;
            const int dot = fieldPath.indexOf(QLatin1Char('.'));
            if (dot < 0)
            {
                if (!row.value(fieldPath).isDouble())
                    return false;
                outVal = row.value(fieldPath).toDouble();
                return true;
            }
            const QString k1 = fieldPath.left(dot);
            const QString k2 = fieldPath.mid(dot + 1);
            const QJsonObject sub = row.value(k1).toObject();
            if (!sub.value(k2).isDouble())
                return false;
            outVal = sub.value(k2).toDouble();
            return true;
        }

        bool writeEntityNumericField(MotionOcc::NativeMotionDocument& doc,
                                     const QString& col,
                                     int id,
                                     const QString& fieldPath,
                                     double val)
        {
            QJsonObject row = doc.entity(col, id);
            if (row.isEmpty())
                return false;
            const int dot = fieldPath.indexOf(QLatin1Char('.'));
            if (dot < 0)
            {
                row[fieldPath] = val;
                // 驱动设定值同步刷新函数表达式；活动构件质量修改同步开启自定义质量属性
                if (col == QLatin1String("drives") && fieldPath == QLatin1String("constantValue"))
                    row[QStringLiteral("expression")] = QString::number(val, 'g', 12);
                else if (col == QLatin1String("bodies") && fieldPath == QLatin1String("mass"))
                {
                    row[QStringLiteral("useCustomMass")] = true;
                    row[QStringLiteral("isCustomMassProps")] = true;
                }
            }
            else
            {
                const QString k1 = fieldPath.left(dot);
                const QString k2 = fieldPath.mid(dot + 1);
                QJsonObject sub = row.value(k1).toObject();
                sub[k2] = val;
                row[k1] = sub;
            }
            MxMotionCore::MxNextMotionBridge::upsertEntity(doc, col, row);
            return true;
        }

        // =====================================================================
        // 优化工作台核心数据结构与多维图表控件
        // =====================================================================
        enum class OptVarKind : int
        {
            JointOrigin = 0,
            SpringParam = 1,
            ForceOrBushing = 2,
            DriveParam = 3,
            BodyMass = 4,
            ControllerGain = 5
        };

        QString optVarKindLabel(OptVarKind k)
        {
            switch (k)
            {
            case OptVarKind::JointOrigin:    return QStringLiteral("运动副铰点坐标");
            case OptVarKind::SpringParam:    return QStringLiteral("弹簧刚度与阻尼");
            case OptVarKind::ForceOrBushing: return QStringLiteral("载荷与衬套参数");
            case OptVarKind::DriveParam:     return QStringLiteral("驱动与作动设定");
            case OptVarKind::BodyMass:       return QStringLiteral("构件质量属性");
            case OptVarKind::ControllerGain: return QStringLiteral("控制器增益");
            }
            return QStringLiteral("模型参数");
        }

        QString optVarCollectionForKind(OptVarKind k)
        {
            switch (k)
            {
            case OptVarKind::JointOrigin:    return QStringLiteral("joints");
            case OptVarKind::SpringParam:    return QStringLiteral("springs");
            case OptVarKind::ForceOrBushing: return QStringLiteral("vectorForces");
            case OptVarKind::DriveParam:     return QStringLiteral("drives");
            case OptVarKind::BodyMass:       return QStringLiteral("bodies");
            case OptVarKind::ControllerGain: return QStringLiteral("controllers");
            }
            return QStringLiteral("bodies");
        }

        struct OptDesignVariable
        {
            bool enabled = true;
            QString name;
            OptVarKind kind = OptVarKind::DriveParam;
            QString collection;
            int entityId = -1;
            QString fieldPath;
            int linkedEntityId = -1; // >=0 对称联动实体
            QString unit;
            double lowerBound = 0.0;
            double initialValue = 0.0;
            double upperBound = 1.0;
        };

        struct OptSensitivityItem
        {
            QString variableName;
            double baseValue = 0.0;
            double contributionPct = 0.0;
            double gradObjective = 0.0;
            double gradTransmission = 0.0;
            double gradTrajectory = 0.0;
            double gradEffort = 0.0;
            double gradVibration = 0.0;
        };

        struct OptDoeRow
        {
            int sampleIndex = 1;
            QVector<double> params;
            OptEvalMetrics metrics;
        };

        // 1) 归一化灵敏度龙卷风双向水平条形图控件
        class OptTornadoChartWidget final : public QWidget
        {
        public:
            QVector<OptSensitivityItem> items;
            int metricMode = 0;

            explicit OptTornadoChartWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(72, 152);
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            }

            void setData(const QVector<OptSensitivityItem>& list, int mode)
            {
                items = list;
                metricMode = mode;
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

                QFont f = font();
                f.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
                p.setFont(f);

                if (items.isEmpty())
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(box, Qt::AlignCenter, QStringLiteral("暂无灵敏度数据"));
                    return;
                }

                auto valOf = [this](const OptSensitivityItem& e) -> double {
                    switch (metricMode)
                    {
                    case 1: return e.gradTransmission;
                    case 2: return e.gradTrajectory;
                    case 3: return e.gradEffort;
                    case 4: return e.gradVibration;
                    default: return e.contributionPct;
                    }
                };

                QVector<OptSensitivityItem> sorted = items;
                std::sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
                    return std::abs(valOf(a)) > std::abs(valOf(b));
                });

                double maxAbs = 1.0e-6;
                for (const auto& e : sorted)
                    maxAbs = std::max(maxAbs, std::abs(valOf(e)));

                static const char* const kTitles[] = {
                    "归一化目标贡献率 · %",
                    "最小传动角灵敏度 · °",
                    "空间轨迹 RMSE 灵敏度 · mm",
                    "峰值作动载荷灵敏度",
                    "频带峰值增益灵敏度 · dB"
                };
                p.setPen(MxFunctions::UiPalette::muted());
                p.drawText(QRect(6, 3, width() - 12, 16), Qt::AlignCenter,
                           QString::fromUtf8(kTitles[std::clamp(metricMode, 0, 4)]));

                const bool compact = (width() < 300);
                const int labelW = compact ? std::clamp(width() * 38 / 100, 62, 96)
                                           : std::clamp(width() * 30 / 100, 110, 190);
                const int rightPad = compact ? 10 : 54;
                const QRect plotRect(labelW + 6, 22,
                                     std::max(40, width() - labelW - rightPad - 12),
                                     std::max(40, height() - 32));
                const int zeroX = plotRect.center().x();

                p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DashLine));
                p.drawLine(plotRect.left() + plotRect.width() / 4, plotRect.top(),
                           plotRect.left() + plotRect.width() / 4, plotRect.bottom());
                p.drawLine(plotRect.left() + 3 * plotRect.width() / 4, plotRect.top(),
                           plotRect.left() + 3 * plotRect.width() / 4, plotRect.bottom());
                p.setPen(QPen(MxFunctions::UiPalette::text(), 1));
                p.drawLine(zeroX, plotRect.top(), zeroX, plotRect.bottom());

                const int nRows = std::min(8, sorted.size());
                const double rowStep = static_cast<double>(plotRect.height()) / std::max(1, nRows);
                const int barH = std::clamp(static_cast<int>(rowStep * 0.62), 10, 18);
                const QFontMetrics fm(f);

                for (int i = 0; i < nRows; ++i)
                {
                    const auto& e = sorted[i];
                    const double v = valOf(e);
                    const int cy = plotRect.top() + static_cast<int>((i + 0.5) * rowStep);

                    p.setPen(MxFunctions::UiPalette::text());
                    p.drawText(QRect(4, cy - 9, labelW - 5, 18), Qt::AlignRight | Qt::AlignVCenter,
                               fm.elidedText(e.variableName, Qt::ElideRight, labelW - 6));

                    const double ratio = std::clamp(v / (maxAbs * 1.08), -1.0, 1.0);
                    const int halfSpan = plotRect.width() / 2;
                    const int barPx = std::max(2, static_cast<int>(std::round(std::abs(ratio) * halfSpan)));
                    const QRect barRect = (v >= 0.0)
                        ? QRect(zeroX, cy - barH / 2, barPx, barH)
                        : QRect(zeroX - barPx, cy - barH / 2, barPx, barH);
                    p.fillRect(barRect, (v >= 0.0) ? QColor(37, 99, 235) : QColor(234, 88, 12));

                    if (!compact)
                    {
                        p.setPen(MxFunctions::UiPalette::text());
                        p.drawText(QRect(plotRect.right() + 4, cy - 9, rightPad - 6, 18),
                                   Qt::AlignLeft | Qt::AlignVCenter,
                                   QString::number(v, 'f', metricMode == 0 ? 1 : 2));
                    }
                }
            }
        };

        // 2) 双轴寻优迭代收敛历程图控件（Y1 目标函数 J，Y2 最小空间传动角 γ_min）
        class OptConvergenceChartWidget final : public QWidget
        {
        public:
            QVector<OptIterRecord> history;
            double minAllowedGammaDeg = 40.0;
            bool showTransmission = false;

            explicit OptConvergenceChartWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(72, 148);
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            }

            void setHistory(const QVector<OptIterRecord>& hist, double minGamma, bool withTransmission)
            {
                history = hist;
                minAllowedGammaDeg = minGamma;
                showTransmission = withTransmission;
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

                QFont f = font();
                f.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
                p.setFont(f);

                if (history.isEmpty())
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(box, Qt::AlignCenter, QStringLiteral("暂无迭代收敛数据"));
                    return;
                }

                double minJ = history.front().objectiveValue, maxJ = minJ;
                double minG = history.front().minTransmissionDeg, maxG = minG;
                for (const auto& h : history)
                {
                    minJ = std::min(minJ, h.objectiveValue);
                    maxJ = std::max(maxJ, h.objectiveValue);
                    minG = std::min(minG, h.minTransmissionDeg);
                    maxG = std::max(maxG, h.minTransmissionDeg);
                }
                minG = std::min(minG, minAllowedGammaDeg - 2.0);
                maxG = std::max(maxG, minAllowedGammaDeg + 5.0);
                const double spanJ = std::max(1.0e-3, maxJ - minJ);
                minJ -= 0.08 * spanJ;
                maxJ += 0.08 * spanJ;
                const double spanG = std::max(1.0, maxG - minG);
                minG -= 0.06 * spanG;
                maxG += 0.06 * spanG;

                const bool compact = (width() < 290);
                const QString txtMaxJ = QString::number(maxJ, 'g', compact ? 3 : 4);
                const QString txtMinJ = QString::number(minJ, 'g', compact ? 3 : 4);
                const QString txtMaxG = QString::number(maxG, 'f', 0) + QStringLiteral("°");
                const QString txtMinG = QString::number(minG, 'f', 0) + QStringLiteral("°");

                const QFontMetrics fm(f);
                int leftPad = std::max(compact ? 36 : 52,
                                       std::max(fm.horizontalAdvance(txtMaxJ), fm.horizontalAdvance(txtMinJ)) + 8);
                int rightPad = std::max(compact ? 30 : 42,
                                        std::max(fm.horizontalAdvance(txtMaxG), fm.horizontalAdvance(txtMinG)) + 8);
                if(!showTransmission) rightPad=12;
                if (width() - leftPad - rightPad < 48)
                {
                    leftPad = 32;
                    rightPad = 28;
                }
                const QRect plot(leftPad, 12, std::max(40, width() - leftPad - rightPad),
                                 std::max(44, height() - 46));
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
                p.drawRect(plot);

                auto mapX = [&](int idx) -> qreal {
                    if (history.size() <= 1)
                        return plot.center().x();
                    return plot.left() + (static_cast<qreal>(idx) / (history.size() - 1)) * plot.width();
                };
                auto mapYJ = [&](double v) -> qreal {
                    const double u = std::clamp((v - minJ) / (maxJ - minJ), 0.0, 1.0);
                    return plot.bottom() - u * plot.height();
                };
                auto mapYG = [&](double v) -> qreal {
                    const double u = std::clamp((v - minG) / (maxG - minG), 0.0, 1.0);
                    return plot.bottom() - u * plot.height();
                };

                p.setPen(QPen(MxFunctions::UiPalette::border(), 1, Qt::DashLine));
                p.drawLine(plot.left(), plot.center().y(), plot.right(), plot.center().y());

                const QColor colJ(37, 99, 235);
                const QColor colG(5, 150, 105);
                QPainterPath pathJ, pathG;
                for (int i = 0; i < history.size(); ++i)
                {
                    const QPointF pj(mapX(i), mapYJ(history[i].objectiveValue));
                    const QPointF pg(mapX(i), mapYG(history[i].minTransmissionDeg));
                    if (i == 0) { pathJ.moveTo(pj); pathG.moveTo(pg); }
                    else        { pathJ.lineTo(pj); pathG.lineTo(pg); }
                }
                p.setPen(QPen(colJ, 1.8));
                p.drawPath(pathJ);
                p.setPen(QPen(colG, 1.8));
                if(showTransmission) p.drawPath(pathG);
                p.setBrush(colJ);
                p.setPen(Qt::NoPen);
                for(int i=0;i<history.size();++i)
                    p.drawEllipse(QPointF(mapX(i),mapYJ(history[i].objectiveValue)),2.,2.);
                p.setBrush(Qt::NoBrush);

                p.setPen(colJ);
                p.drawText(QRect(2, plot.top() - 2, leftPad - 5, 14), Qt::AlignRight | Qt::AlignVCenter, txtMaxJ);
                p.drawText(QRect(2, plot.bottom() - 12, leftPad - 5, 14), Qt::AlignRight | Qt::AlignVCenter, txtMinJ);
                if(!showTransmission) {
                    p.setPen(MxFunctions::UiPalette::text());
                    p.drawText(QRect(0,height()-25,width(),22),Qt::AlignCenter,
                        QStringLiteral("目标值  ·  %1 次评估").arg(history.last().evalCount));
                    return;
                }
                p.setPen(colG);
                p.drawText(QRect(plot.right() + 3, plot.top() - 2, rightPad - 4, 14), Qt::AlignLeft | Qt::AlignVCenter, txtMaxG);
                p.drawText(QRect(plot.right() + 3, plot.bottom() - 12, rightPad - 4, 14), Qt::AlignLeft | Qt::AlignVCenter, txtMinG);

                const int legY = height() - 14;
                const int midX = width() / 2;
                p.setPen(QPen(colJ, 2.0));
                p.drawLine(midX - 86, legY, midX - 72, legY);
                p.setPen(MxFunctions::UiPalette::text());
                p.drawText(QRect(midX - 69, legY - 8, 66, 16), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Y1 目标J"));
                p.setPen(QPen(colG, 2.0));
                p.drawLine(midX + 4, legY, midX + 18, legY);
                p.setPen(MxFunctions::UiPalette::text());
                p.drawText(QRect(midX + 21, legY - 8, 78, 16), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Y2 传动角 / °"));
            }
        };

        // 3) 空间轨迹二维投影对比图（用于 880x580 寻优报告窗）
        class OptTrajectoryCompareWidget final : public QWidget
        {
        public:
            QVector<QVector3D> targetPts,initPts,bestPts;
            using Matches=std::vector<std::array<double,8>>;
            Matches before,after;
            explicit OptTrajectoryCompareWidget(QWidget* parent=nullptr): QWidget(parent) {
                setMinimumSize(530,345);
            }
        protected:
            void paintEvent(QPaintEvent*) override {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);
                using Palette=MxFunctions::UiPalette;
                p.fillRect(rect(),Palette::surface());
                const QColor oldColor("#BD590B"),newColor("#0867AC"),goalColor("#25816B");
                const int left=width()/2-171;
                auto legend=[&](int offset,const QColor& col,const QString& name,Qt::PenStyle ls) {
                    const int x=left+offset;
                    p.setPen(QPen(col,2,ls));p.drawLine(x,16,x+25,16);
                    p.setPen(Palette::text());p.drawText(x+30,20,name);
                };
                if(!targetPts.isEmpty())legend(0,goalColor,"目标点",Qt::DotLine);
                if(!initPts.isEmpty())legend(119,oldColor,"原方案",Qt::DashLine);
                if(!bestPts.isEmpty())legend(238,newColor,"候选方案",Qt::SolidLine);
                auto project=[&](int i,int j) {
                    QVector<QPointF> q[3];const QVector<QVector3D>* data[]={&targetPts,&initPts,&bestPts};
                    for(int k=0;k<3;++k)for(const auto& pt:*data[k])q[k].append({pt[i],pt[j]});
                    return std::array<QVector<QPointF>,3>{q[0],q[1],q[2]};
                };
                using Curves=std::array<QVector<QPointF>,3>;
                auto draw=[&](int slot,const QString& header,const Curves& curves,bool equal) {
                    double xmin=1.e100,ymin=xmin,xmax=-xmin,ymax=-xmin;
                    for(const auto& pts:curves)for(const auto& pt:pts) {
                        xmin=std::min(xmin,pt.x());xmax=std::max(xmax,pt.x());
                        ymin=std::min(ymin,pt.y());ymax=std::max(ymax,pt.y());
                    }
                    if(xmin>xmax)return;
                    const int halfWidth=width()/2,halfHeight=(height()-37)/2;
                    const QRect cell(slot%2*halfWidth,34+(slot/2)*halfHeight,halfWidth,halfHeight);
                    const QRect area=cell.adjusted(66,24,-24,-29);
                    if(equal) {
                        const double unit=std::max({(xmax-xmin)/area.width(),(ymax-ymin)/area.height(),1.e-8})*1.13;
                        const double x=.5*(xmin+xmax),y=.5*(ymin+ymax);
                        xmax=x+.5*area.width()*unit;xmin=2*x-xmax;
                        ymax=y+.5*area.height()*unit;ymin=2*y-ymax;
                    } else {
                        xmin=0.;xmax=100.;ymin=0.;ymax=std::max(1.e-9,ymax*1.08);
                    }
                    auto map=[&](const QPointF& at) {
                        return QPointF(area.left()+(at.x()-xmin)/(xmax-xmin)*(area.width()-1),
                            area.bottom()-(at.y()-ymin)/(ymax-ymin)*(area.height()-1));
                    };
                    p.setPen(Palette::text());
                    p.drawText(QRect(area.x(),cell.y(),area.width(),21),Qt::AlignVCenter|Qt::AlignLeft,header);
                    for(int k=0;k<=4;++k) {
                        const double x=xmin+k*.25*(xmax-xmin),y=ymin+k*.25*(ymax-ymin);
                        const auto at=map({x,y}).toPoint();
                        p.setPen(Palette::border());
                        p.drawLine(at.x(),area.top(),at.x(),area.bottom());
                        p.drawLine(area.left(),at.y(),area.right(),at.y());
                        p.setPen(Palette::muted());
                        if(area.width()>225 || k%2==0)
                            p.drawText(QRect(at.x()-35,area.bottom()+3,70,18),Qt::AlignCenter,QString::number(x,'g',4));
                        if(area.height()>96 || k%2==0)
                            p.drawText(QRect(cell.x(),at.y()-9,59,18),Qt::AlignRight|Qt::AlignVCenter,QString::number(y,'g',4));
                    }
                    for(int k:{1,2,0}) {
                        const auto& pts=curves[k];if(pts.isEmpty())continue;
                        if(k==0) {
                            p.setPen(QPen(goalColor,1.3));p.setBrush(Palette::surface());
                            for(int n=0;n<pts.size();n+=std::max(1,pts.size()/16))p.drawEllipse(map(pts[n]),2.4,2.4);
                            p.setBrush(Qt::NoBrush);continue;
                        }
                        p.setPen(QPen(k==1?oldColor:newColor,1.8,k==1?Qt::DashLine:Qt::SolidLine));
                        QPainterPath path;path.moveTo(map(pts.first()));
                        for(int n=1;n<pts.size();++n)path.lineTo(map(pts[n]));
                        p.drawPath(path);
                    }
                };
                draw(0,"X – Y  /  mm",project(0,1),true);
                draw(1,"X – Z  /  mm",project(0,2),true);
                draw(2,"Y – Z  /  mm",project(1,2),true);
                Curves difference;
                auto residual=[&](const Matches& samples,int k) {
                    for(const auto& m:samples)difference[k].append({m[0]*100.,std::hypot(m[2]-m[5],m[3]-m[6],m[4]-m[7])});
                };
                residual(before,1);residual(after,2);
                draw(3,"空间偏差 / mm    ·    进度 / %",difference,false);
            }
        };

        // 4) 频域减振与隔振传递函数 (FRF) 优化前后对比绘图控件
        class OptVibrationFrfCompareWidget final : public QWidget
        {
        public:
            std::vector<double> initFreq, initDb;
            std::vector<double> bestFreq, bestDb;
            double bandMinHz = 5.0, bandMaxHz = 200.0, maxAllowedDb = -3.0;

            explicit OptVibrationFrfCompareWidget(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(320, 230);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                const QRect box = rect().adjusted(0, 0, -1, -1);
                p.fillRect(box, MxFunctions::UiPalette::surface());
                p.setPen(QPen(MxFunctions::UiPalette::border(), 1));
                p.drawRect(box);

                if (initFreq.size() < 2 && bestFreq.size() < 2)
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(box, Qt::AlignCenter, QStringLiteral("暂无频响对比数据"));
                    return;
                }

                double fMin = 1.0e18, fMax = 0.0;
                double yMin = std::min(-12.0, maxAllowedDb - 6.0);
                double yMax = std::max(6.0, maxAllowedDb + 6.0);
                auto acc = [&](const std::vector<double>& fv, const std::vector<double>& dv) {
                    const std::size_t n = std::min(fv.size(), dv.size());
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        if (fv[i] <= 0.0) continue;
                        fMin = std::min(fMin, fv[i]); fMax = std::max(fMax, fv[i]);
                        yMin = std::min(yMin, dv[i]); yMax = std::max(yMax, dv[i]);
                    }
                };
                acc(initFreq, initDb);
                acc(bestFreq, bestDb);
                if (!(fMax > fMin))
                    return;

                const QRect plot(58, 20, std::max(60, width() - 78), std::max(60, height() - 58));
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

                if (bandMaxHz > bandMinHz)
                {
                    const qreal bx0 = std::clamp(mapX(bandMinHz), qreal(plot.left()), qreal(plot.right()));
                    const qreal bx1 = std::clamp(mapX(bandMaxHz), qreal(plot.left()), qreal(plot.right()));
                    if (bx1 > bx0 + 1.0)
                        p.fillRect(QRectF(bx0, plot.top(), bx1 - bx0, plot.height()), QColor(37, 99, 235, 18));
                }
                p.drawRect(plot);

                const qreal yLim = mapY(maxAllowedDb);
                if (yLim >= plot.top() && yLim <= plot.bottom())
                {
                    p.setPen(QPen(MxFunctions::UiPalette::warning(), 1.3, Qt::DashLine));
                    p.drawLine(QPointF(plot.left(), yLim), QPointF(plot.right(), yLim));
                }

                auto drawS = [&](const std::vector<double>& fv, const std::vector<double>& dv,
                                 const QColor& col, Qt::PenStyle st, qreal w) {
                    const std::size_t n = std::min(fv.size(), dv.size());
                    if (n < 2) return;
                    QPainterPath path;
                    bool started = false;
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        if (fv[i] <= 0.0) continue;
                        const QPointF pt(mapX(fv[i]), mapY(dv[i]));
                        if (!started) { path.moveTo(pt); started = true; }
                        else path.lineTo(pt);
                    }
                    p.save();
                    p.setClipRect(plot);
                    p.setPen(QPen(col, w, st));
                    p.drawPath(path);
                    p.restore();
                };
                drawS(initFreq, initDb, QColor(220, 38, 38), Qt::DashLine, 1.7);
                drawS(bestFreq, bestDb, QColor(5, 150, 105), Qt::SolidLine, 2.2);

                p.setPen(MxFunctions::UiPalette::text());
                p.drawText(QRect(plot.left(), height() - 18, plot.width(), 16), Qt::AlignCenter,
                           QStringLiteral("激励频率 f / Hz  |  红色虚线: 初始频响  |  绿色实线: 寻优后减振频响"));
            }
        };
    } // namespace

    // =========================================================================
    // 1. 多工况批处理求解与跨工况同屏曲线叠加对比面板
    // =========================================================================
    void MxMotionWorkbench::openBatchScenarioPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("多工况批处理与结果对比"), false);
        panel->setObjectName(QStringLiteral("mMotionBatchScenarioPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        auto solveMsMap = std::make_shared<std::map<int, qint64>>();

        // -------------------- 1. 工况库与批量求解队列 --------------------
        auto* foldQueue = new MechMainWindow::FoldSection(QStringLiteral("工况库与批量求解队列"), panel->bodyWidget());

        auto* cmbCloneMode = makeCompactCombo(foldQueue);
        cmbCloneMode->addItem(QStringLiteral("动力学"),       QStringLiteral("Dynamic"));
        cmbCloneMode->addItem(QStringLiteral("运动学"),       QStringLiteral("Kinematic"));
        cmbCloneMode->addItem(QStringLiteral("准静态"),       QStringLiteral("QuasiStatic"));
        cmbCloneMode->addItem(QStringLiteral("预载后动力学"), QStringLiteral("PreloadedDynamics"));
        cmbCloneMode->addItem(QStringLiteral("静力平衡"),     QStringLiteral("Static"));
        foldQueue->addRow(QStringLiteral("派生类型:"), cmbCloneMode);

        auto* topBtnRow = new QWidget(foldQueue);
        auto* topBtnLay = new QHBoxLayout(topBtnRow);
        topBtnLay->setContentsMargins(0, 0, 0, 0);
        topBtnLay->setSpacing(4);
        auto* btnSelectAll = new QPushButton(QStringLiteral("全选"), topBtnRow);
        auto* btnCloneScen = new QPushButton(QStringLiteral("派生新工况"), topBtnRow);
        btnCloneScen->setObjectName(QStringLiteral("mxBatchCloneScenarioBtn"));
        btnSelectAll->setToolTip(QStringLiteral("勾选工况库列表中的全部求解方案"));
        btnCloneScen->setToolTip(QStringLiteral("基于当前所选方案复制生成一套新的对比工况方案"));
        styleCompactDesignButton(btnSelectAll, false, 36);
        styleCompactDesignButton(btnCloneScen, false, 52);
        topBtnLay->addWidget(btnSelectAll, 1);
        topBtnLay->addWidget(btnCloneScen, 2);
        foldQueue->addRow(topBtnRow);

        auto* tbl = new QTableWidget(0, 4, foldQueue);
        tbl->setObjectName(QStringLiteral("mxBatchScenarioTable"));
        styleCompactDesignTable(tbl, 140, 200);
        tbl->setHorizontalHeaderLabels({
            QStringLiteral("工况方案"),
            QStringLiteral("模式"),
            QStringLiteral("时长/步长"),
            QStringLiteral("状态")
        });
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        foldQueue->addRow(tbl);

        auto* btnRunBatch = new QPushButton(QStringLiteral("批量排队求解勾选工况"), foldQueue);
        btnRunBatch->setObjectName(QStringLiteral("mxBatchRunAllBtn"));
        btnRunBatch->setToolTip(QStringLiteral("对所有已勾选工况方案依次执行求解并将各自完整结果归档至模型记录"));
        styleCompactDesignButton(btnRunBatch, true, 56);
        foldQueue->addRow(btnRunBatch);

        auto* barBatch = new QProgressBar(foldQueue);
        barBatch->setRange(0, 100);
        barBatch->setValue(0);
        barBatch->setFixedHeight(14);
        barBatch->setMinimumWidth(48);
        barBatch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        barBatch->setVisible(false);
        foldQueue->addRow(barBatch);

        auto* lblBatchStatus = new QLabel(QStringLiteral("就绪"), foldQueue);
        lblBatchStatus->setWordWrap(true);
        lblBatchStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        foldQueue->addRow(lblBatchStatus);
        panel->addSection(foldQueue);

        // -------------------- 2. 多工况结果对比与极值统计 --------------------
        auto* foldCompare = new MechMainWindow::FoldSection(QStringLiteral("多工况结果对比与极值统计"), panel->bodyWidget());

        auto* cmbCompareChannel = makeCompactCombo(foldCompare);
        foldCompare->addRow(QStringLiteral("对比通道:"), cmbCompareChannel);

        auto* btnOverlayCompare = new QPushButton(QStringLiteral("同屏叠加对比所选工况曲线"), foldCompare);
        btnOverlayCompare->setObjectName(QStringLiteral("mxBatchOverlayCurvesBtn"));
        btnOverlayCompare->setToolTip(QStringLiteral("将全部已解勾选工况的指定响应通道叠加绘制到科学绘图窗对比"));
        styleCompactDesignButton(btnOverlayCompare, true, 56);
        foldCompare->addRow(btnOverlayCompare);

        auto* tblStats = new QTableWidget(0, 5, foldCompare);
        tblStats->setObjectName(QStringLiteral("mxBatchCompareStatsTable"));
        styleCompactDesignTable(tblStats, 124, 184);
        tblStats->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblStats->setHorizontalHeaderLabels({
            QStringLiteral("工况"),
            QStringLiteral("最小值"),
            QStringLiteral("最大值"),
            QStringLiteral("均值"),
            QStringLiteral("有效值RMS")
        });
        tblStats->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 5; ++c)
            tblStats->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
        foldCompare->addRow(tblStats);

        auto* expRow = new QWidget(foldCompare);
        auto* expLay = new QHBoxLayout(expRow);
        expLay->setContentsMargins(0, 0, 0, 0);
        expLay->setSpacing(4);
        auto* btnExpChart = new QPushButton(QStringLiteral("导出对比图..."), expRow);
        auto* btnExpCsv   = new QPushButton(QStringLiteral("导出统计CSV..."), expRow);
        btnExpChart->setToolTip(QStringLiteral("将多工况叠加对比曲线图导出为图片或 PDF"));
        btnExpCsv->setToolTip(QStringLiteral("导出各工况峰值、均方根与极值时刻跨工况对比统计 CSV 表格"));
        styleCompactDesignButton(btnExpChart, false, 44);
        styleCompactDesignButton(btnExpCsv, false, 44);
        expLay->addWidget(btnExpChart, 1);
        expLay->addWidget(btnExpCsv, 1);
        foldCompare->addRow(expRow);
        panel->addSection(foldCompare);

        auto rebuildCompareChannels = [=] {
            const QString prevKey = cmbCompareChannel->currentData().toString();
            const QSignalBlocker blk(cmbCompareChannel);
            cmbCompareChannel->clear();

            ensurePlotDockCreated();
            QVector<DiscoveredChannelInfo> chList;
            if (m_plotWidget && !m_plotWidget->discoveredChannels().isEmpty())
            {
                chList = m_plotWidget->discoveredChannels();
            }
            else if (!m_resultsByScenario.empty())
            {
                MxMotionPlotDockWidget probe;
                probe.setNamedDocument(&m_motionDoc);
                probe.setResultData(m_resultsByScenario.begin()->second);
                chList = probe.discoveredChannels();
            }

            if (!chList.isEmpty())
            {
                for (const auto& ch : chList)
                {
                    const QString key = QStringLiteral("disc|%1|%2|%3|%4")
                        .arg(ch.domainKey).arg(ch.entityId).arg(ch.variableKey, ch.label);
                    const QString disp = ch.unit.isEmpty()
                        ? ch.label
                        : QStringLiteral("%1 / %2").arg(ch.label, ch.unit);
                    cmbCompareChannel->addItem(disp, key);
                }
            }
            else
            {
                cmbCompareChannel->addItem(QStringLiteral("首活动构件合位移 / mm"),     QStringLiteral("basic|1"));
                cmbCompareChannel->addItem(QStringLiteral("首活动构件合线速度 / mm/s"), QStringLiteral("basic|0"));
                cmbCompareChannel->addItem(QStringLiteral("首运动副转角/位移坐标"),     QStringLiteral("basic|2"));
                cmbCompareChannel->addItem(QStringLiteral("首运动副角速度/线速度"),     QStringLiteral("basic|3"));
            }

            const int restoreIdx = cmbCompareChannel->findData(prevKey);
            if (restoreIdx >= 0)
                cmbCompareChannel->setCurrentIndex(restoreIdx);
        };

        auto refreshScenarioTable = [=] {
            QSet<int> prevChecked;
            const bool hadRows = (tbl->rowCount() > 0);
            for (int r = 0; r < tbl->rowCount(); ++r)
            {
                if (auto* it = tbl->item(r, 0))
                {
                    if (it->checkState() == Qt::Checked && it->data(Qt::UserRole).isValid())
                        prevChecked.insert(it->data(Qt::UserRole).toInt());
                }
            }

            const auto scens = m_motionDoc.collection(QStringLiteral("scenarios"));
            tbl->setRowCount(scens.size());
            for (int i = 0; i < scens.size(); ++i)
            {
                const QJsonObject so = scens[i].toObject();
                const int sid = so.value(QStringLiteral("id")).toInt(-1);
                const QString aType = so.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
                const double endT = so.value(QStringLiteral("endTime")).toDouble(0.5);
                const double dt   = so.value(QStringLiteral("stepSize")).toDouble(0.005);

                auto* itName = new QTableWidgetItem(so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1)));
                itName->setData(Qt::UserRole, sid);
                itName->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
                itName->setCheckState((!hadRows || prevChecked.contains(sid)) ? Qt::Checked : Qt::Unchecked);
                tbl->setItem(i, 0, itName);

                auto* itMode = new QTableWidgetItem(analysisTypeCnLabel(aType));
                itMode->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                tbl->setItem(i, 1, itMode);

                auto* itTime = new QTableWidgetItem(QStringLiteral("%1s / %2s")
                    .arg(endT, 0, 'g', 4).arg(dt, 0, 'g', 4));
                itTime->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
                tbl->setItem(i, 2, itTime);

                QString stText = QStringLiteral("待求解");
                if (const auto* res = solvedResultForScenario(sid))
                {
                    const auto itMs = solveMsMap->find(sid);
                    if (itMs != solveMsMap->end())
                        stText = QStringLiteral("已解 · %1帧 · %2ms").arg(res->frames.size()).arg(itMs->second);
                    else
                        stText = QStringLiteral("已解 · %1帧").arg(res->frames.size());
                }
                auto* itStatus = new QTableWidgetItem(stText);
                itStatus->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                tbl->setItem(i, 3, itStatus);
            }
            rebuildCompareChannels();
        };
        refreshScenarioTable();

        connect(btnSelectAll, &QPushButton::clicked, panel, [=] {
            bool allChecked = (tbl->rowCount() > 0);
            for (int r = 0; r < tbl->rowCount(); ++r)
                if (tbl->item(r, 0) && tbl->item(r, 0)->checkState() != Qt::Checked)
                    allChecked = false;
            const Qt::CheckState nextState = allChecked ? Qt::Unchecked : Qt::Checked;
            for (int r = 0; r < tbl->rowCount(); ++r)
                if (tbl->item(r, 0))
                    tbl->item(r, 0)->setCheckState(nextState);
        });

        connect(btnCloneScen, &QPushButton::clicked, panel, [=] {
            int baseSid = m_activeScenarioId;
            if (tbl->currentRow() >= 0 && tbl->item(tbl->currentRow(), 0) &&
                tbl->item(tbl->currentRow(), 0)->data(Qt::UserRole).isValid())
                baseSid = tbl->item(tbl->currentRow(), 0)->data(Qt::UserRole).toInt();
            if (baseSid < 0 && !m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
                baseSid = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject().value(QStringLiteral("id")).toInt(0);

            const QString targetType = cmbCloneMode->currentData().toString();
            const QString targetCn   = analysisTypeCnLabel(targetType);
            int newSid = -1;
            if (baseSid >= 0)
                newSid = cloneMotionEntity(QStringLiteral("scenarios"), baseSid, false);
            else
                newSid = createDefaultEntity(QStringLiteral("scenarios"), targetType, false);

            if (newSid >= 0)
            {
                QJsonObject so = m_motionDoc.entity(QStringLiteral("scenarios"), newSid);
                if (!so.isEmpty())
                {
                    so[QStringLiteral("analysisType")] = targetType;
                    const QString baseName = m_motionDoc.entity(QStringLiteral("scenarios"), baseSid)
                        .value(QStringLiteral("name")).toString(QStringLiteral("求解方案"));
                    so[QStringLiteral("name")] = QStringLiteral("%1_%2#%3").arg(baseName, targetCn).arg(newSid + 1);
                    upsertMotionEntityLive(QStringLiteral("scenarios"), so);
                }
            }
            refreshScenarioTable();
            for (int r = 0; r < tbl->rowCount(); ++r)
            {
                if (tbl->item(r, 0) && tbl->item(r, 0)->data(Qt::UserRole).isValid() &&
                    tbl->item(r, 0)->data(Qt::UserRole).toInt() == newSid)
                    tbl->item(r, 0)->setCheckState(Qt::Checked);
            }
        });

        connect(btnRunBatch, &QPushButton::clicked, panel, [=] {
            QVector<int> targets;
            for (int r = 0; r < tbl->rowCount(); ++r)
            {
                auto* it0 = tbl->item(r, 0);
                if (!it0) continue;
                const int sid = it0->data(Qt::UserRole).isValid() ? it0->data(Qt::UserRole).toInt() : -1;
                QJsonObject so = m_motionDoc.entity(QStringLiteral("scenarios"), sid);
                if (!so.isEmpty())
                {
                    so[QStringLiteral("name")] = it0->text().trimmed();
                    if (auto* it2 = tbl->item(r, 2))
                    {
                        QString raw = it2->text();
                        raw.remove(QLatin1Char('s'), Qt::CaseInsensitive);
                        const QStringList parts = raw.split(QLatin1Char('/'));
                        if (!parts.isEmpty())
                        {
                            const double tEnd = parts[0].trimmed().toDouble();
                            if (tEnd > 0.0) so[QStringLiteral("endTime")] = std::max(0.005, tEnd);
                        }
                        if (parts.size() >= 2)
                        {
                            const double dt = parts[1].trimmed().toDouble();
                            if (dt > 0.0) so[QStringLiteral("stepSize")] = std::max(1.0e-5, dt);
                        }
                    }
                    upsertMotionEntityLive(QStringLiteral("scenarios"), so);
                }
                if (it0->checkState() == Qt::Checked && sid >= 0)
                    targets.push_back(sid);
            }

            if (targets.isEmpty())
            {
                lblBatchStatus->setText(QStringLiteral("请先勾选至少一个需要排队求解的工况方案"));
                return;
            }

            barBatch->setVisible(true);
            barBatch->setValue(0);
            int okCnt = 0;
            bool abortedBatch = false;
            for (int i = 0; i < targets.size(); ++i)
            {
                const int sid = targets[i];
                const QString scName = m_motionDoc.entity(QStringLiteral("scenarios"), sid)
                    .value(QStringLiteral("name")).toString(QStringLiteral("方案_%1").arg(sid + 1));
                lblBatchStatus->setText(QStringLiteral("正在排队求解 %1/%2：%3...")
                    .arg(i + 1).arg(targets.size()).arg(scName));
                barBatch->setValue(static_cast<int>(std::round((double(i) / targets.size()) * 100.0)));

                QElapsedTimer timer;
                timer.start();
                QString err;
                if (runSolveScenario(sid, &err))
                {
                    (*solveMsMap)[sid] = timer.elapsed();
                    ++okCnt;
                }
                else if (err.contains(QStringLiteral("中止")))
                {
                    abortedBatch = true;
                    break;
                }
                barBatch->setValue(static_cast<int>(std::round((double(i + 1) / targets.size()) * 100.0)));
            }
            barBatch->setVisible(false);
            lblBatchStatus->setText(abortedBatch
                ? QStringLiteral("批量排队求解已中止：已完成 %1 / %2 个工况").arg(okCnt).arg(targets.size())
                : QStringLiteral("批量排队求解完成：成功 %1 / %2 个工况").arg(okCnt).arg(targets.size()));
            refreshScenarioTable();
            logMessage(QStringLiteral("[多工况批处理] 已完成 %1 个勾选工况求解").arg(okCnt));
        });

        auto extractChannelForScenario = [this](const MotionOcc::RigidResult& res,
                                                const QString& key,
                                                QVector<double>& outT,
                                                QVector<double>& outY,
                                                QString& outUnit) -> bool {
            outT.clear();
            outY.clear();
            if (res.frames.empty())
                return false;

            if (key.startsWith(QStringLiteral("disc|")))
            {
                const QStringList tk = key.split(QLatin1Char('|'));
                const QString wantDomain = tk.value(1);
                const int wantId         = tk.value(2).toInt();
                const QString wantVar    = tk.value(3);
                const QString wantLabel  = tk.mid(4).join(QLatin1Char('|'));

                MxMotionPlotDockWidget probe;
                probe.setNamedDocument(&m_motionDoc);
                probe.setResultData(res);
                const auto& chs = probe.discoveredChannels();

                const DiscoveredChannelInfo* hit = nullptr;
                for (const auto& ch : chs)
                {
                    if (ch.domainKey == wantDomain && ch.entityId == wantId &&
                        ch.variableKey == wantVar && ch.label == wantLabel)
                    {
                        hit = &ch;
                        break;
                    }
                }
                if (!hit)
                {
                    for (const auto& ch : chs)
                    {
                        if (ch.domainKey == wantDomain && ch.entityId == wantId && ch.variableKey == wantVar)
                        {
                            hit = &ch;
                            break;
                        }
                    }
                }
                if (!hit && !chs.isEmpty())
                    hit = &chs.front();
                if (hit && !hit->t.isEmpty() && hit->t.size() == hit->y.size())
                {
                    outT = hit->t;
                    outY = hit->y;
                    outUnit = hit->unit;
                    return true;
                }
            }

            // 基础物理量兜底提取
            const int metric = key.startsWith(QStringLiteral("basic|")) ? key.mid(6).toInt() : 1;
            int targetMovingBody = -1;
            for (const auto& bv : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                if (!bv.toObject().value(QStringLiteral("isFixed")).toBool(false))
                {
                    targetMovingBody = bv.toObject().value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }

            QVector3D p0(0, 0, 0);
            bool hasP0 = false;
            outUnit = QStringLiteral("mm");
            for (const auto& fr : res.frames)
            {
                outT.push_back(fr.seconds);
                double val = 0.0;
                if (metric == 0 || metric == 1)
                {
                    for (const auto& bs : fr.bodies)
                    {
                        if (targetMovingBody < 0 || bs.bodyId == targetMovingBody)
                        {
                            const QVector3D p(float(bs.positionMm[0]), float(bs.positionMm[1]), float(bs.positionMm[2]));
                            if (!hasP0) { p0 = p; hasP0 = true; }
                            if (metric == 0)
                            {
                                val = std::sqrt(bs.velocityMmS[0] * bs.velocityMmS[0] +
                                                bs.velocityMmS[1] * bs.velocityMmS[1] +
                                                bs.velocityMmS[2] * bs.velocityMmS[2]);
                                outUnit = QStringLiteral("mm/s");
                            }
                            else
                            {
                                val = double((p - p0).length());
                                outUnit = QStringLiteral("mm");
                            }
                            break;
                        }
                    }
                }
                else if (!fr.joints.empty())
                {
                    val = (metric == 2) ? fr.joints.front().position : fr.joints.front().speed;
                    outUnit = (metric == 2) ? QStringLiteral("°/mm") : QStringLiteral("°/s");
                }
                outY.push_back(val);
            }
            return !outT.isEmpty();
        };

        connect(btnOverlayCompare, &QPushButton::clicked, panel, [=] {
            ensurePlotDockCreated();
            if (!m_plotWidget)
                return;
            if (cmbCompareChannel->count() == 0)
                rebuildCompareChannels();

            const QString chanKey  = cmbCompareChannel->currentData().toString();
            const QString chanText = cmbCompareChannel->currentText();
            m_plotWidget->clearOverlayCurves();
            tblStats->setRowCount(0);

            int added = 0;
            for (int r = 0; r < tbl->rowCount(); ++r)
            {
                auto* it0 = tbl->item(r, 0);
                if (!it0 || it0->checkState() != Qt::Checked)
                    continue;
                const int sid = it0->data(Qt::UserRole).isValid() ? it0->data(Qt::UserRole).toInt() : -1;
                const auto* res = solvedResultForScenario(sid);
                if (!res || res->frames.empty())
                    continue;

                QVector<double> xs, ys;
                QString unit;
                if (!extractChannelForScenario(*res, chanKey, xs, ys, unit) || ys.isEmpty())
                    continue;

                double minV = ys.front(), maxV = ys.front(), sumV = 0.0, sumSq = 0.0;
                for (double v : ys)
                {
                    minV = std::min(minV, v);
                    maxV = std::max(maxV, v);
                    sumV += v;
                    sumSq += v * v;
                }
                const double n = static_cast<double>(ys.size());
                const double meanV = sumV / n;
                const double rmsV  = std::sqrt(sumSq / n);

                const QString modeText = tbl->item(r, 1) ? tbl->item(r, 1)->text() : QStringLiteral("动力学");
                const int sr = tblStats->rowCount();
                tblStats->insertRow(sr);
                tblStats->setItem(sr, 0, new QTableWidgetItem(QStringLiteral("%1 · %2").arg(it0->text(), modeText)));
                tblStats->setItem(sr, 1, new QTableWidgetItem(QString::number(minV,  'g', 5)));
                tblStats->setItem(sr, 2, new QTableWidgetItem(QString::number(maxV,  'g', 5)));
                tblStats->setItem(sr, 3, new QTableWidgetItem(QString::number(meanV, 'g', 5)));
                tblStats->setItem(sr, 4, new QTableWidgetItem(QString::number(rmsV,  'g', 5)));

                m_plotWidget->addCustomOverlaySeries(
                    QStringLiteral("[%1|%2] %3").arg(it0->text(), modeText, chanText),
                    unit, xs, ys, scenarioOverlayColor(added), added > 0, false);
                ++added;
            }
            showCurvePlotDock(false);
        });

        connect(btnExpChart, &QPushButton::clicked, panel, [this] {
            ensurePlotDockCreated();
            if (!m_plotWidget) return;
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出多工况叠加对比曲线图"),
                QStringLiteral("batch_scenarios_comparison.png"),
                QStringLiteral("高清 PNG (*.png);;SVG 矢量图 (*.svg);;PDF 文档 (*.pdf)"));
            if (outPath.isEmpty()) return;
            QString err;
            if (!m_plotWidget->exportPublicationChart(outPath, QSize(1600, 960), &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出对比图失败"), err);
            else
                logMessage(QStringLiteral("[多工况对比] 已导出对比图：%1").arg(outPath));
        });

        connect(btnExpCsv, &QPushButton::clicked, panel, [=] {
            if (tblStats->rowCount() == 0)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("导出统计CSV"), QStringLiteral("请先执行同屏叠加对比以生成各工况极值与有效值统计。"));
                return;
            }
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出多工况统计汇总 CSV"),
                QStringLiteral("batch_scenarios_stats.csv"), QStringLiteral("CSV 表格 (*.csv)"));
            if (outPath.isEmpty()) return;
            QFile f(outPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                f.write("\xEF\xBB\xBF");
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                ts << QStringLiteral("对比通道,工况,最小值,最大值,均值,有效值RMS\n");
                for (int r = 0; r < tblStats->rowCount(); ++r)
                {
                    ts << "\"" << cmbCompareChannel->currentText() << "\","
                       << "\"" << (tblStats->item(r, 0) ? tblStats->item(r, 0)->text() : QString()) << "\","
                       << (tblStats->item(r, 1) ? tblStats->item(r, 1)->text() : QString()) << ","
                       << (tblStats->item(r, 2) ? tblStats->item(r, 2)->text() : QString()) << ","
                       << (tblStats->item(r, 3) ? tblStats->item(r, 3)->text() : QString()) << ","
                       << (tblStats->item(r, 4) ? tblStats->item(r, 4)->text() : QString()) << "\n";
                }
                logMessage(QStringLiteral("[多工况对比] 已导出统计汇总 CSV：%1").arg(outPath));
            }
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 2. 五阶段分段式试验设计 (DOE)、参数灵敏度龙卷风图与参数寻优工作台
    // =========================================================================
    void MxMotionWorkbench::openOptimizationPanel(int initialMode)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("机构设计与寻优分析"), false);
        panel->setObjectName(QStringLiteral("mMotionOptimizationPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);
        panel->setTeardownCallback([this] { clearPanelTransientHighlights(); });

        struct OptPanelSession
        {
            QVector<OptDesignVariable> vars;
            int selectedVarIdx = -1;
            bool syncingUi = false;

            QVector<QVector3D> targetTrajectoryMm;
            std::vector<MotionOcc::PathSample> targets;
            QJsonObject solvedModel,solvedSettings,appliedModel;
            OptimizationResult result;
            bool hasResult=false;
            bool stale=false;
            bool overlayTrajectory = true;

            QVector<OptDoeRow> doeRows;
            int bestDoeIdx = -1;
            QVector<OptSensitivityItem> sensitivities;
            QVector<OptIterRecord> history;
            OptEvalMetrics initMetrics;
            OptEvalMetrics bestMetrics;
            QVector<double> bestParams;
            bool hasBest = false;

            bool hasRollbackSnapshot = false;
            MotionOcc::NativeMotionDocument rollbackDoc;
            std::shared_ptr<MxGeo::AssemblyPositionSnapshot> rollbackAssembly;
            QPointer<MechMainWindow::mFramelessDialog> reportDlg;
        };
        auto st = std::make_shared<OptPanelSession>();
        const auto storedStudy=m_motionDoc.root.value("motionData").toObject().value("designOptimization").toObject();
        const auto cfg=storedStudy.value("config").toObject();

        // 自动提取候选设计变量辅助函数
        auto discoverVariablesFromDoc = [this]() -> QVector<OptDesignVariable> {
            QVector<OptDesignVariable> out;
            auto pushCand = [&](OptVarKind kind, const QString& col, int id, const QString& field,
                                const QString& suffix, const QString& unit, double relSpan, double minFloor) {
                const QJsonObject o = m_motionDoc.entity(col, id);
                if (o.isEmpty()) return;
                if (col == QLatin1String("bodies") && o.value(QStringLiteral("isFixed")).toBool(false))
                    return;
                double cur = 0.0;
                if (!readEntityNumericField(m_motionDoc, col, id, field, cur))
                    return;
                OptDesignVariable dv;
                dv.enabled = (out.size() < 3);
                dv.kind = kind;
                dv.collection = col;
                dv.entityId = id;
                dv.fieldPath = field;
                dv.unit = unit;
                dv.initialValue = cur;
                const double span = (std::abs(cur) > 1.0e-6) ? (std::abs(cur) * relSpan) : 5.0;
                dv.lowerBound = (minFloor > -1.0e20) ? std::max(minFloor, cur - span) : (cur - span);
                dv.upperBound = std::max(dv.lowerBound + 1.0e-4, cur + span);
                dv.name = QStringLiteral("%1·%2").arg(
                    o.value(QStringLiteral("name")).toString(QStringLiteral("%1#%2").arg(col).arg(id)), suffix);
                out.push_back(dv);
            };

            for (const auto& v : m_motionDoc.collection(QStringLiteral("springs")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                pushCand(OptVarKind::SpringParam, QStringLiteral("springs"), id, QStringLiteral("stiffness"), QStringLiteral("刚度K"), QStringLiteral("N/mm"), 0.40, 1.0e-4);
                pushCand(OptVarKind::SpringParam, QStringLiteral("springs"), id, QStringLiteral("damping"),   QStringLiteral("阻尼C"), QStringLiteral("N·s/mm"), 0.40, 0.0);
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("drives")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                pushCand(OptVarKind::DriveParam, QStringLiteral("drives"), id, QStringLiteral("constantValue"), QStringLiteral("驱动幅值"), QStringLiteral("°/s"), 0.35, -1.0e30);
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("controllers")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                pushCand(OptVarKind::ControllerGain, QStringLiteral("controllers"), id, QStringLiteral("kp"), QStringLiteral("比例Kp"), QString(), 0.40, 0.0);
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                pushCand(OptVarKind::BodyMass, QStringLiteral("bodies"), id, QStringLiteral("mass"), QStringLiteral("质量"), QStringLiteral("kg"), 0.35, 0.02);
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("vectorForces")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                pushCand(OptVarKind::ForceOrBushing, QStringLiteral("vectorForces"), id, QStringLiteral("magnitude"), QStringLiteral("载荷幅值"), QStringLiteral("N"), 0.35, -1.0e30);
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const int id = v.toObject().value(QStringLiteral("id")).toInt(-1);
                double cur = 0.0;
                if (readEntityNumericField(m_motionDoc, QStringLiteral("joints"), id, QStringLiteral("origin.x"), cur))
                {
                    OptDesignVariable dv;
                    dv.enabled = (out.size() < 2);
                    dv.kind = OptVarKind::JointOrigin;
                    dv.collection = QStringLiteral("joints");
                    dv.entityId = id;
                    dv.fieldPath = QStringLiteral("origin.x");
                    dv.unit = QStringLiteral("mm");
                    dv.initialValue = cur;
                    dv.lowerBound = cur - 3.0;
                    dv.upperBound = cur + 3.0;
                    dv.name = QStringLiteral("%1·铰点X").arg(
                        v.toObject().value(QStringLiteral("name")).toString(QStringLiteral("运动副#%1").arg(id)));
                    out.push_back(dv);
                }
            }
            return out;
        };
        for(const auto& item:storedStudy.value("variables").toArray()) {
            const auto row=item.toObject();
            OptDesignVariable dv;
            dv.name=row.value("name").toString();dv.enabled=row.value("enabled").toBool(true);
            dv.collection=row.value("collection").toString();
            for(int k=0;k<=5;++k) if(optVarCollectionForKind(OptVarKind(k))==dv.collection) dv.kind=OptVarKind(k);
            dv.entityId=row.value("entityId").toInt(-1);dv.fieldPath=row.value("fieldPath").toString();
            dv.unit=row.value("unit").toString();
            dv.initialValue=row.value("initialValue").toDouble();dv.lowerBound=row.value("lowerBound").toDouble();
            dv.upperBound=row.value("upperBound").toDouble();
            const auto links=row.value("linkedTargets").toArray();
            if(!links.isEmpty()) {
                const auto linked=links.at(0).toObject();
                if(linked.value("collection")==dv.collection && linked.value("fieldPath")==dv.fieldPath)
                    dv.linkedEntityId=linked.value("entityId").toInt(-1);
            }
            if(dv.lowerBound<=dv.upperBound) st->vars.push_back(dv);
        }
        if(st->vars.isEmpty()) st->vars=discoverVariablesFromDoc();

        // -------------------- 顶部：求解方案 + 五阶段分段导航条 --------------------
        auto* topSec = new MechMainWindow::FoldSection(QStringLiteral("分析阶段与方案"), panel->bodyWidget());
        auto* cmbScenario = makeCompactCombo(topSec);
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("scenarios")))
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            cmbScenario->addItem(so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1)), sid);
        }
        if (cmbScenario->count() == 0)
            cmbScenario->addItem(QStringLiteral("默认求解方案"), m_activeScenarioId >= 0 ? m_activeScenarioId : 0);
        else
        {
            const int sIdx = cmbScenario->findData(cfg.value("scenarioId").toInt(m_activeScenarioId));
            cmbScenario->setCurrentIndex(sIdx >= 0 ? sIdx : 0);
        }
        topSec->addRow(QStringLiteral("求解方案:"), cmbScenario);

        auto* segHost = new QWidget(topSec);
        auto* segLay  = new QHBoxLayout(segHost);
        segLay->setContentsMargins(0, 2, 0, 2);
        segLay->setSpacing(0);
        auto* pageBtnGroup = new QButtonGroup(panel);
        pageBtnGroup->setExclusive(true);

        struct StageSpec { const char* title; const char* tip; };
        static const StageSpec kStages[5] = {
            {"变量", "设计变量绑定、对称联动与上下界"},
            {"目标", "主考核指标及传动角、空间轨迹、剩余能力、频域减振约束"},
            {"试验", "拉丁超立方 LHS 与正交试验表 OA 试验设计"},
            {"灵敏", "归一化差分参数灵敏度与龙卷风图"},
            {"寻优", "按约束寻优、查看方案对比与写回参数"}
        };
        const int btnH = MxFunctions::UiMetrics::controlHeight();
        QVector<QPushButton*> stageBtns;
        for (int i = 0; i < 5; ++i)
        {
            auto* b = new QPushButton(QString::fromUtf8(kStages[i].title), segHost);
            b->setCheckable(true);
            b->setToolTip(QString::fromUtf8(kStages[i].tip));
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setMinimumWidth(30);
            b->setFixedHeight(btnH);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            const QString radRule = (i == 0)
                ? QStringLiteral("border-top-left-radius:4px; border-bottom-left-radius:4px; border-top-right-radius:0px; border-bottom-right-radius:0px;")
                : ((i == 4)
                    ? QStringLiteral("border-top-right-radius:4px; border-bottom-right-radius:4px; border-top-left-radius:0px; border-bottom-left-radius:0px; border-left:none;")
                    : QStringLiteral("border-radius:0px; border-left:none;"));
            b->setStyleSheet(QStringLiteral(
                "QPushButton { width:auto; min-width:0px; background-color:%1; color:%2; border:1px solid %3; padding:0px 2px; %4 }"
                "QPushButton:hover { background-color:%5; }"
                "QPushButton:checked { background-color:%6; color:%7; border-color:%6; font-weight:600; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     radRule,
                     MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::actionHex(),
                     MxFunctions::UiPalette::onActionHex()));
            pageBtnGroup->addButton(b, i);
            stageBtns.push_back(b);
            segLay->addWidget(b, 1);
        }
        topSec->addRow(segHost);
        panel->addSection(topSec);

        auto* pageStack = new QStackedWidget(panel->bodyWidget());
        pageStack->setObjectName(QStringLiteral("mxOptStageStack"));

        // ==================== Stage 0: 变量 ====================
        auto* pageVars = new QWidget(pageStack);
        auto* layVars  = new QVBoxLayout(pageVars);
        layVars->setContentsMargins(0, 0, 0, 0);
        layVars->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldVarList = new MechMainWindow::FoldSection(QStringLiteral("设计变量列表"), pageVars);
        auto* varTbl = new QTableWidget(0, 4, foldVarList);
        varTbl->setObjectName(QStringLiteral("mxOptVariablesTable"));
        styleCompactDesignTable(varTbl, 132, 188);
        varTbl->setHorizontalHeaderLabels({
            QStringLiteral("启用"), QStringLiteral("名称"), QStringLiteral("初值"), QStringLiteral("范围")
        });
        varTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
        varTbl->setColumnWidth(0, 34);
        varTbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        varTbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        varTbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        foldVarList->addRow(varTbl);

        auto* varBtnRow = new QWidget(foldVarList);
        auto* varBtnLay = new QHBoxLayout(varBtnRow);
        varBtnLay->setContentsMargins(0, 0, 0, 0);
        varBtnLay->setSpacing(4);
        auto* btnAddVar      = new QPushButton(QStringLiteral("新建"), varBtnRow);
        auto* btnDelVar      = new QPushButton(QStringLiteral("删除"), varBtnRow);
        auto* btnDiscoverVar = new QPushButton(QStringLiteral("自动提取"), varBtnRow);
        btnAddVar->setObjectName(QStringLiteral("mxOptAddVarBtn"));
        btnAddVar->setToolTip(QStringLiteral("手动新增一项绑定到模型实体字段的设计变量"));
        btnDelVar->setToolTip(QStringLiteral("删除当前选中的设计变量"));
        btnDiscoverVar->setToolTip(QStringLiteral("自动扫描当前多体模型中的铰点坐标、弹簧刚度阻尼、驱动与 PID 增益生成候选设计变量"));
        styleCompactDesignButton(btnAddVar, true, 38);
        styleCompactDesignButton(btnDelVar, false, 38);
        styleCompactDesignButton(btnDiscoverVar, false, 52);
        varBtnLay->addWidget(btnAddVar, 1);
        varBtnLay->addWidget(btnDelVar, 1);
        varBtnLay->addWidget(btnDiscoverVar, 1);
        foldVarList->addRow(varBtnRow);
        layVars->addWidget(foldVarList);

        auto* foldVarEdit = new MechMainWindow::FoldSection(QStringLiteral("参数绑定与边界"), pageVars);
        auto* cmbVarKind = makeCompactCombo(foldVarEdit);
        for (int k = 0; k <= static_cast<int>(OptVarKind::ControllerGain); ++k)
            cmbVarKind->addItem(optVarKindLabel(static_cast<OptVarKind>(k)), k);
        auto* cmbVarEntity = makeCompactCombo(foldVarEdit);
        auto* cmbVarField  = makeCompactCombo(foldVarEdit);
        auto* cmbVarLinked = makeCompactCombo(foldVarEdit);
        auto* spVarMin  = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, -10.0, QString(), foldVarEdit);
        auto* spVarInit = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, 0.0,   QString(), foldVarEdit);
        auto* spVarMax  = makeCompactDoubleSpin(-1.0e8, 1.0e8, 3, 10.0,  QString(), foldVarEdit);

        auto* initValHost = new QWidget(foldVarEdit);
        auto* initValLay  = new QHBoxLayout(initValHost);
        initValLay->setContentsMargins(0, 0, 0, 0);
        initValLay->setSpacing(4);
        auto* btnReadVal = new QPushButton(QStringLiteral("读值"), initValHost);
        btnReadVal->setToolTip(QStringLiteral("读取关联实体字段的当前模型实时数值填入初值"));
        styleCompactDesignButton(btnReadVal, false, 38);
        initValLay->addWidget(spVarInit, 1);
        initValLay->addWidget(btnReadVal, 0);

        foldVarEdit->addRow(QStringLiteral("参数类别:"), cmbVarKind);
        foldVarEdit->addRow(QStringLiteral("关联对象:"), cmbVarEntity);
        foldVarEdit->addRow(QStringLiteral("绑定分量:"), cmbVarField);
        foldVarEdit->addRow(QStringLiteral("对称联动:"), cmbVarLinked);
        foldVarEdit->addRow(QStringLiteral("变化下限:"), spVarMin);
        foldVarEdit->addRow(QStringLiteral("当前初值:"), initValHost);
        foldVarEdit->addRow(QStringLiteral("变化上限:"), spVarMax);
        layVars->addWidget(foldVarEdit);
        layVars->addStretch(1);
        pageStack->addWidget(pageVars);

        // ==================== Stage 1: 目标 ====================
        auto* pageObj = new QWidget(pageStack);
        auto* layObj  = new QVBoxLayout(pageObj);
        layObj->setContentsMargins(0, 0, 0, 0);
        layObj->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldPrimaryObj = new MechMainWindow::FoldSection(QStringLiteral("主优化考核指标"), pageObj);
        auto* cmbObjective = makeCompactCombo(foldPrimaryObj);
        cmbObjective->setObjectName(QStringLiteral("mxOptObjectiveCombo"));
        cmbObjective->addItem(QStringLiteral("最小化运动副峰值反力 / N"), 0);
        cmbObjective->addItem(QStringLiteral("最小化活动构件质心峰值加速度 / mm/s²"), 1);
        cmbObjective->addItem(QStringLiteral("最大化选定作动器行程"),     2);
        cmbObjective->addItem(QStringLiteral("最大化空间最小传动角 / °"),           3);
        cmbObjective->addItem(QStringLiteral("最小化空间目标轨迹误差 RMSE / mm"),    4);
        cmbObjective->addItem("最小化运动副峰值反力矩 / N·mm",5);
        cmbObjective->addItem("最小化测量上峰值",6);
        cmbObjective->addItem("最大化测量下峰值",7);
        cmbObjective->setCurrentIndex(std::clamp(cfg.value("objectiveIndex").toInt(),0,cmbObjective->count()-1));
        foldPrimaryObj->addRow("优化目标",cmbObjective);
        auto* studySensor=makeCompactCombo(foldPrimaryObj);
        studySensor->setObjectName("mxStudySensor");
        studySensor->addItem("未选择",-1);
        for(const auto& item:m_motionDoc.collection("sensors")) {
            auto row=item.toObject();
            if(!row.value("enabled").toBool(true) || row.value("componentMode")=="All") continue;
            int id=row.value("id").toInt();
            studySensor->addItem(QString("S%1 · %2").arg(id).arg(row.value("name").toString()),id);
        }
        studySensor->setCurrentIndex(std::max(0,studySensor->findData(cfg.value("sensorId").toInt(-1))));
        foldPrimaryObj->addRow("标量测量",studySensor);
        auto* limitSensor=new QCheckBox("全程限制测量范围",foldPrimaryObj);
        limitSensor->setChecked(cfg.value("boundSensor").toBool());
        foldPrimaryObj->addRow(limitSensor);
        auto* sensorMin=makeCompactDoubleSpin(-1.e12,1.e12,6,cfg.value("sensorMin").toDouble(),{},foldPrimaryObj);
        auto* sensorMax=makeCompactDoubleSpin(-1.e12,1.e12,6,cfg.value("sensorMax").toDouble(1000.),{},foldPrimaryObj);
        foldPrimaryObj->addRow("下限",sensorMin);foldPrimaryObj->addRow("上限",sensorMax);
        auto showSensorUnit=[=] {
            QString unit;
            const QString key="S"+QString::number(studySensor->currentData().toInt());
            for(const auto& item:MotionOcc::physicalInputVariables(m_motionDoc,true)) if(item.key==key) unit=item.unit;
            sensorMin->setSuffix(unit.isEmpty()?QString():" "+unit);
            sensorMax->setSuffix(unit.isEmpty()?QString():" "+unit);
            sensorMin->setEnabled(limitSensor->isChecked()); sensorMax->setEnabled(limitSensor->isChecked());
        };
        connect(studySensor,qOverload<int>(&QComboBox::currentIndexChanged),panel,showSensorUnit);
        connect(limitSensor,&QCheckBox::toggled,panel,showSensorUnit);
        showSensorUnit();
        layObj->addWidget(foldPrimaryObj);

        // 1) 防死点与空间传动角
        auto* foldTrans = new MechMainWindow::FoldSection(QStringLiteral("防死点与空间传动角"), pageObj);
        foldTrans->setCheckable(true);
        foldTrans->setChecked(cfg.value("enableTransmissionCheck").toBool(false));
        auto* cmbJointA  = makeCompactCombo(foldTrans);
        auto* cmbJointB  = makeCompactCombo(foldTrans);
        auto* cmbJointO4 = makeCompactCombo(foldTrans);
        populateJointCombo(cmbJointA,m_motionDoc,cfg.value("couplerJointAId").toInt(1));
        populateJointCombo(cmbJointB,m_motionDoc,cfg.value("sharedJointBId").toInt(2));
        populateJointCombo(cmbJointO4,m_motionDoc,cfg.value("followerPivotJointO4Id").toInt(3));
        auto* spMinGamma    = makeCompactDoubleSpin(0.0, 89.0, 1, 40.0, QStringLiteral(" °"), foldTrans);
        auto* spMinSigma    = makeCompactDoubleSpin(0.0, 1.0, 4, 0.12, QString(), foldTrans);
        auto* spWeightTrans = makeCompactDoubleSpin(0.0, 100.0, 2, 1.5, QString(), foldTrans);
        spMinGamma->setObjectName("mxStudyMinAngle");
        spMinGamma->setValue(cfg.value("minAllowedTransmissionDeg").toDouble(40.));
        spMinSigma->setValue(cfg.value("minAllowedSingularValue").toDouble(.12));
        spMinSigma->setToolTip("单位杆向量 BA、BO4 构成的两列矩阵的最小奇异值。共线为 0，垂直为 1。");
        spWeightTrans->setValue(cfg.value("weightTransmission").toDouble(1.5));
        foldTrans->addRow(QStringLiteral("连杆前铰A:"),  cmbJointA);
        foldTrans->addRow(QStringLiteral("公共铰点B:"),  cmbJointB);
        foldTrans->addRow(QStringLiteral("机架支座O4:"), cmbJointO4);
        foldTrans->addRow(QStringLiteral("许用传动角:"), spMinGamma);
        foldTrans->addRow(QStringLiteral("奇异值下限:"), spMinSigma);
        foldTrans->addRow(QStringLiteral("传动角权重:"), spWeightTrans);
        layObj->addWidget(foldTrans);

        // 2) 空间目标轨迹拟合
        auto* foldTraj = new MechMainWindow::FoldSection(QStringLiteral("空间目标轨迹拟合"), pageObj);
        foldTraj->setCheckable(true);
        foldTraj->setChecked(cfg.value("enableTrajectoryFit").toBool(false));
        auto* cmbTargetMarker = makeCompactCombo(foldTraj);
        for (const auto& mv : m_motionDoc.collection(QStringLiteral("markers")))
        {
            const QJsonObject mo = mv.toObject();
            cmbTargetMarker->addItem(mo.value(QStringLiteral("name")).toString(QStringLiteral("标记点")),
                                     mo.value(QStringLiteral("id")).toInt(-1));
        }
        if (cmbTargetMarker->count() == 0)
            cmbTargetMarker->addItem(QStringLiteral("首活动构件质心"), -1);
        auto* cmbTrajMode = makeCompactCombo(foldTraj);
        cmbTrajMode->addItem(QStringLiteral("三维位置 · mm"), false);
        cmbTrajMode->setItemText(0,"按时间进度匹配位置");
        const int storedMarker=cmbTargetMarker->findData(cfg.value("targetMarkerId").toInt(-1));
        if(storedMarker>=0) cmbTargetMarker->setCurrentIndex(storedMarker);
        auto* spMaxPosErr  = makeCompactDoubleSpin(0.01, 1000.0, 2, 3.0, QStringLiteral(" mm"), foldTraj);
        auto* spWeightTraj = makeCompactDoubleSpin(0.0, 100.0, 2, 2.5, QString(), foldTraj);
        auto* lblTrajCount = new QLabel(QStringLiteral("未导入"), foldTraj);

        spMaxPosErr->setValue(cfg.value("maxAllowedPosRmseMm").toDouble(3.));
        spWeightTraj->setValue(cfg.value("weightTrajectory").toDouble(2.5));
        auto refreshTargets=[=] {
            st->targetTrajectoryMm.clear();
            for(const auto& p:st->targets) st->targetTrajectoryMm.push_back(QVector3D(p.positionMm[0],p.positionMm[1],p.positionMm[2]));
            lblTrajCount->setText(st->targets.empty()?QStringLiteral("未导入"):QString("已载入 %1 点").arg(st->targets.size()));
        };
        for(const auto& v:cfg.value("targetTrajectory").toArray()) {
            const auto o=v.toObject(),p=o.value("position").toObject();
            st->targets.push_back({o.value("progress").toDouble(),{p["x"].toDouble(),p["y"].toDouble(),p["z"].toDouble()}});
        }
        refreshTargets();

        auto* trajBtnRow = new QWidget(foldTraj);
        auto* trajBtnLay = new QHBoxLayout(trajBtnRow);
        trajBtnLay->setContentsMargins(0, 0, 0, 0);
        trajBtnLay->setSpacing(4);
        auto* btnImportTrajCsv  = new QPushButton(QStringLiteral("导入CSV"), trajBtnRow);
        auto* btnViewportDualTr = new QPushButton(QStringLiteral("视口双轨叠加"), trajBtnRow);
        btnImportTrajCsv->setToolTip(QStringLiteral("从 CSV 或文本文件导入期望三维空间轨迹坐标点集"));
        btnViewportDualTr->setToolTip(QStringLiteral("在三维视口叠加显示期望目标轨迹与仿真测点轨迹"));
        btnViewportDualTr->setCheckable(true);
        btnViewportDualTr->setChecked(true);
        styleCompactDesignButton(btnImportTrajCsv, false, 44);
        styleCompactDesignButton(btnViewportDualTr, true, 58);
        trajBtnLay->addWidget(btnImportTrajCsv, 1);
        trajBtnLay->addWidget(btnViewportDualTr, 1);

        foldTraj->addRow(QStringLiteral("追踪测点:"),   cmbTargetMarker);
        foldTraj->addRow(QStringLiteral("拟合准则:"),   cmbTrajMode);
        foldTraj->addRow(QStringLiteral("位置误差限:"), spMaxPosErr);
        foldTraj->addRow(QStringLiteral("轨迹权重:"),   spWeightTraj);
        foldTraj->addRow(QStringLiteral("期望曲线:"),   lblTrajCount);
        foldTraj->addRow(trajBtnRow);
        layObj->addWidget(foldTraj);
        auto* avoid=new MechMainWindow::FoldSection("测点路径禁入球",pageObj);
        avoid->setCheckable(true);avoid->setChecked(cfg.value("avoidSphere").toBool());
        auto* center=new MxUi::MxPointPickerWidget("球心","模型拾取",avoid);
        center->setApplyButtonVisible(false);
        center->setCoordinate(readVec3Json(cfg.value("obstacleCenter")));
        auto* radius=makeCompactDoubleSpin(.001,1.e8,3,cfg.value("exclusionRadiusMm").toDouble(10.)," mm",avoid);
        auto* avoidMarker=makeCompactCombo(avoid);
        for(int i=0;i<cmbTargetMarker->count();++i) avoidMarker->addItem(cmbTargetMarker->itemText(i),cmbTargetMarker->itemData(i));
        avoidMarker->setCurrentIndex(cmbTargetMarker->currentIndex());
        connect(avoidMarker,qOverload<int>(&QComboBox::currentIndexChanged),cmbTargetMarker,&QComboBox::setCurrentIndex);
        connect(cmbTargetMarker,qOverload<int>(&QComboBox::currentIndexChanged),avoidMarker,&QComboBox::setCurrentIndex);
        avoid->addRow("追踪测点",avoidMarker);avoid->addRow(center);avoid->addRow("禁入半径",radius);
        layObj->addWidget(avoid);

        // 3) 作动器剩余能力约束
        auto* foldAct = new MechMainWindow::FoldSection(QStringLiteral("作动器剩余能力约束"), pageObj);
        foldAct->setCheckable(true);
        foldAct->setChecked(cfg.value("enableActuatorCapability").toBool(false));
        auto* cmbActType = makeCompactCombo(foldAct);
        cmbActType->addItem(QStringLiteral("关节驱动"),   QStringLiteral("drives"));
        cmbActType->addItem(QStringLiteral("电液 EHA"),   QStringLiteral("ehaActuators"));
        cmbActType->addItem(QStringLiteral("机电 EMA"),   QStringLiteral("emaActuators"));
        cmbActType->addItem(QStringLiteral("液压缸"),     QStringLiteral("hydraulicCylinders"));
        cmbActType->addItem(QStringLiteral("液压马达"),   QStringLiteral("hydraulicMotors"));
        auto* cmbPrimaryAct   = makeCompactCombo(foldAct);
        auto* cmbSecondaryAct = makeCompactCombo(foldAct);
        auto* chkDegraded     = new QCheckBox(QStringLiteral("单通道降级"), foldAct);
        auto* spJamLoad       = makeCompactDoubleSpin(-1.0e6, 1.0e6, 1, 0.0,   QStringLiteral(" N·m"), foldAct);
        auto* spRatedEffort   = makeCompactDoubleSpin(0.1,    1.0e8, 1, 280.0, QStringLiteral(" N·m"), foldAct);
        auto* spRatedPower    = makeCompactDoubleSpin(0.1,    1.0e8, 1, 550.0, QStringLiteral(" W"),   foldAct);
        auto* spMaxStroke     = makeCompactDoubleSpin(0.1,    1.0e6, 1, 180.0, QStringLiteral(" °"),   foldAct);
        auto* spMinMargin     = makeCompactDoubleSpin(0.0,    95.0,  1, 15.0,  QStringLiteral(" %"),   foldAct);

        auto repopulateActuatorCombos = [=] {
            const QString col = cmbActType->currentData().toString();
            cmbPrimaryAct->clear();
            cmbSecondaryAct->clear();
            cmbSecondaryAct->addItem(QStringLiteral("无副通道"), -1);
            for (const auto& av : m_motionDoc.collection(col))
            {
                const QJsonObject ao = av.toObject();
                const int aid = ao.value(QStringLiteral("id")).toInt(-1);
                const QString nm = ao.value(QStringLiteral("name")).toString(QStringLiteral("%1#%2").arg(col).arg(aid));
                cmbPrimaryAct->addItem(nm, aid);
                cmbSecondaryAct->addItem(nm, aid);
            }
            if (cmbPrimaryAct->count() == 0)
                cmbPrimaryAct->addItem(QStringLiteral("该类没有可用作动器"), -1);
        };
        repopulateActuatorCombos();
        connect(cmbActType, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { repopulateActuatorCombos(); });

        cmbActType->setCurrentIndex(std::max(0,cmbActType->findData(cfg.value("actuatorKind").toString("drives"))));
        if(cfg.contains("primaryActuator")) cmbPrimaryAct->setCurrentIndex(cmbPrimaryAct->findData(cfg.value("primaryActuator").toInt(-1)));
        cmbSecondaryAct->setCurrentIndex(std::max(0,cmbSecondaryAct->findData(cfg.value("secondaryActuator").toInt(-1))));
        auto actuatorUnits=[=] {
            const QString kind=cmbActType->currentData().toString();
            const auto act=m_motionDoc.entity(kind,comboInt(cmbPrimaryAct,-1));
            const bool rot=kind=="hydraulicMotors" || (kind=="drives" && act.value("motionType")=="Rotation");
            for(auto* control:{spRatedEffort,spJamLoad}) control->setSuffix(rot?" N·m":" N");
            spMaxStroke->setSuffix(rot?" °":" mm");
        };
        connect(cmbPrimaryAct,qOverload<int>(&QComboBox::currentIndexChanged),panel,actuatorUnits);
        actuatorUnits();
        if(cfg.contains("ratedEffortDisplay")) spRatedEffort->setValue(cfg.value("ratedEffortDisplay").toDouble());
        else if(cfg.contains("ratedEffort")) spRatedEffort->setValue(cfg.value("ratedEffort").toDouble()*(spRatedEffort->suffix().contains("·")?.001:1.));
        spMaxStroke->setValue(cfg.value("maxStroke").toDouble(180.));
        spRatedPower->setValue(cfg.value("ratedPowerW").toDouble(550.));
        spMinMargin->setValue(cfg.value("minMargin").toDouble(15.));
        chkDegraded->setText("从额定载荷扣除卡阻阻力");
        chkDegraded->setToolTip("用于静态余量校核，不向运动方程追加阻力。");
        chkDegraded->setChecked(cfg.value("degraded").toBool());spJamLoad->setValue(cfg.value("jamLoad").toDouble());
        foldAct->addRow(QStringLiteral("作动类型:"),   cmbActType);
        foldAct->addRow(QStringLiteral("主作动器:"),   cmbPrimaryAct);
        foldAct->addRow(QStringLiteral("冗余副通道:"), cmbSecondaryAct);
        foldAct->addRow(QStringLiteral("余量扣减"),   chkDegraded);
        foldAct->addRow(QStringLiteral("卡阻阻力:"),   spJamLoad);
        foldAct->addRow(QStringLiteral("额定载荷:"),   spRatedEffort);
        foldAct->addRow(QStringLiteral("额定功率:"),   spRatedPower);
        foldAct->addRow(QStringLiteral("许用行程:"),   spMaxStroke);
        foldAct->addRow(QStringLiteral("最小余量:"),   spMinMargin);
        layObj->addWidget(foldAct);

        // 4) 频域减振与隔振约束
        auto* foldVib = new MechMainWindow::FoldSection(QStringLiteral("频域减振与隔振约束"), pageObj);
        foldVib->setCheckable(true);
        foldVib->setChecked(false);
        auto* cmbVibOp = makeCompactCombo(foldVib);
        cmbVibOp->addItem(QStringLiteral("静力平衡工作点"), static_cast<int>(MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium));
        cmbVibOp->addItem(QStringLiteral("已求解时刻帧"),   static_cast<int>(MotionOcc::LinearizationOperatingPointMode::SolvedFrame));
        cmbVibOp->addItem(QStringLiteral("初始装配构型"),   static_cast<int>(MotionOcc::LinearizationOperatingPointMode::InitialAssembled));

        QVector<MotionOcc::LinearizationChannelSpec> discIns, discOuts;
        MotionOcc::MotionLinearizationEngine::discoverChannels(m_motionDoc, discIns, discOuts);
        auto* cmbVibIn  = makeCompactCombo(foldVib);
        auto* cmbVibOut = makeCompactCombo(foldVib);
        for (int i = 0; i < discIns.size(); ++i)  cmbVibIn->addItem(discIns[i].label, i);
        for (int i = 0; i < discOuts.size(); ++i) cmbVibOut->addItem(discOuts[i].label, i);
        if (cmbVibIn->count() == 0)  cmbVibIn->addItem(QStringLiteral("首激励输入"), -1);
        if (cmbVibOut->count() == 0) cmbVibOut->addItem(QStringLiteral("首响应输出"), -1);

        auto* spVibFMin    = makeCompactDoubleSpin(0.01,  5000.0,  2, 5.0,   QStringLiteral(" Hz"), foldVib);
        auto* spVibFMax    = makeCompactDoubleSpin(0.1,   20000.0, 1, 200.0, QStringLiteral(" Hz"), foldVib);
        auto* spMaxPeakDb  = makeCompactDoubleSpin(-120.0, 80.0,   1, -3.0,  QStringLiteral(" dB"), foldVib);
        auto* spTargetExcF = makeCompactDoubleSpin(0.0,   20000.0, 1, 0.0,   QStringLiteral(" Hz"), foldVib);
        auto* spMinFreqSep = makeCompactDoubleSpin(0.0,   95.0,    1, 15.0,  QStringLiteral(" %"),  foldVib);
        auto* spWeightVib  = makeCompactDoubleSpin(0.0,   100.0,   2, 2.0,   QString(),             foldVib);

        foldVib->addRow(QStringLiteral("工作状态:"), cmbVibOp);
        foldVib->addRow(QStringLiteral("激励输入:"), cmbVibIn);
        foldVib->addRow(QStringLiteral("响应输出:"), cmbVibOut);
        foldVib->addRow(QStringLiteral("频带下限:"), spVibFMin);
        foldVib->addRow(QStringLiteral("频带上限:"), spVibFMax);
        foldVib->addRow(QStringLiteral("许用峰值:"), spMaxPeakDb);
        foldVib->addRow(QStringLiteral("避频主频:"), spTargetExcF);
        foldVib->addRow(QStringLiteral("避频裕度:"), spMinFreqSep);
        foldVib->addRow(QStringLiteral("减振权重:"), spWeightVib);
        layObj->addWidget(foldVib);
        layObj->addStretch(1);
        pageStack->addWidget(pageObj);

        // ==================== Stage 2: 试验 (DOE) ====================
        auto* pageDoe = new QWidget(pageStack);
        auto* layDoe  = new QVBoxLayout(pageDoe);
        layDoe->setContentsMargins(0, 0, 0, 0);
        layDoe->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldDoeCfg = new MechMainWindow::FoldSection(QStringLiteral("试验设计采样设置"), pageDoe);
        auto* cmbDoeMethod = makeCompactCombo(foldDoeCfg);
        cmbDoeMethod->addItem(QStringLiteral("拉丁超立方采样"), 0);
        cmbDoeMethod->addItem(QStringLiteral("正交试验设计"),   1);
        auto* spDoeSamples = makeCompactIntSpin(2, 256, 16, foldDoeCfg);
        auto* spDoeSeed    = makeCompactIntSpin(1, 999999, 2026, foldDoeCfg);
        auto* btnRunDoe    = new QPushButton(QStringLiteral("运行试验设计"), foldDoeCfg);
        btnRunDoe->setToolTip(QStringLiteral("按设定采样方法与样本数后台批量评估 DOE 试验矩阵"));
        styleCompactDesignButton(btnRunDoe, true, 64);

        foldDoeCfg->addRow(QStringLiteral("采样方法:"), cmbDoeMethod);
        foldDoeCfg->addRow(QStringLiteral("样本数量:"), spDoeSamples);
        foldDoeCfg->addRow(QStringLiteral("随机种子:"), spDoeSeed);
        foldDoeCfg->addRow(btnRunDoe);
        layDoe->addWidget(foldDoeCfg);

        auto* foldDoeTbl = new MechMainWindow::FoldSection(QStringLiteral("DOE 采样响应矩阵"), pageDoe);
        auto* tblDoe = new QTableWidget(0, 5, foldDoeTbl);
        styleCompactDesignTable(tblDoe, 170, 230);
        tblDoe->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblDoe->setHorizontalHeaderLabels({
            QStringLiteral("#"), QStringLiteral("目标J"),
            QStringLiteral("传动角"), QStringLiteral("误差"), QStringLiteral("余量")
        });
        tblDoe->setColumnWidth(0, 28);
        for (int c = 1; c < 5; ++c)
            tblDoe->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Stretch);
        foldDoeTbl->addRow(tblDoe);

        auto* doeBtnRow = new QWidget(foldDoeTbl);
        auto* doeBtnLay = new QHBoxLayout(doeBtnRow);
        doeBtnLay->setContentsMargins(0, 0, 0, 0);
        doeBtnLay->setSpacing(4);
        auto* btnPopDoe    = new QPushButton(QStringLiteral("宽幅矩阵窗"), doeBtnRow);
        auto* btnExpDoeCsv = new QPushButton(QStringLiteral("导出CSV"), doeBtnRow);
        btnPopDoe->setToolTip(QStringLiteral("打开独立宽幅窗口查看包含全部设计变量列的完整 DOE 响应矩阵"));
        btnExpDoeCsv->setToolTip(QStringLiteral("将设计变量、DOE 样本、灵敏度与收敛历程导出为 CSV 分析报告"));
        styleCompactDesignButton(btnPopDoe, false, 52);
        styleCompactDesignButton(btnExpDoeCsv, false, 44);
        doeBtnLay->addWidget(btnPopDoe, 1);
        doeBtnLay->addWidget(btnExpDoeCsv, 1);
        foldDoeTbl->addRow(doeBtnRow);
        layDoe->addWidget(foldDoeTbl);
        layDoe->addStretch(1);
        pageStack->addWidget(pageDoe);

        // ==================== Stage 3: 灵敏 ====================
        auto* pageSens = new QWidget(pageStack);
        auto* laySens  = new QVBoxLayout(pageSens);
        laySens->setContentsMargins(0, 0, 0, 0);
        laySens->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* foldSensCfg = new MechMainWindow::FoldSection(QStringLiteral("参数灵敏度设置"), pageSens);
        auto* spSensPerturb = makeCompactDoubleSpin(0.1, 25.0, 2, 2.0, QStringLiteral(" %"), foldSensCfg);
        auto* cmbSensMetric = makeCompactCombo(foldSensCfg);
        cmbSensMetric->addItem(QStringLiteral("综合目标贡献率 / %"), 0);
        cmbSensMetric->addItem(QStringLiteral("最小传动角 / °"),     1);
        cmbSensMetric->addItem(QStringLiteral("空间轨迹RMSE / mm"),  2);
        cmbSensMetric->addItem(QStringLiteral("峰值作动载荷"),       3);
        cmbSensMetric->addItem(QStringLiteral("频带峰值增益 / dB"),  4);
        auto* btnRunSens = new QPushButton(QStringLiteral("计算参数灵敏度"), foldSensCfg);
        btnRunSens->setToolTip(QStringLiteral("对启用设计变量执行差分摄动扫描并生成归一化灵敏度龙卷风图"));
        styleCompactDesignButton(btnRunSens, true, 64);

        foldSensCfg->addRow(QStringLiteral("微扰跨度比:"), spSensPerturb);
        foldSensCfg->addRow(QStringLiteral("龙卷风指标:"), cmbSensMetric);
        foldSensCfg->addRow(btnRunSens);
        laySens->addWidget(foldSensCfg);

        auto* foldSensChart = new MechMainWindow::FoldSection(QStringLiteral("灵敏度"), pageSens);
        auto* tornadoChart = new OptTornadoChartWidget(foldSensChart);
        tornadoChart->setObjectName(QStringLiteral("mxOptTornadoCanvas"));
        foldSensChart->addRow(tornadoChart);

        auto* sensBtnRow = new QWidget(foldSensChart);
        auto* sensBtnLay = new QHBoxLayout(sensBtnRow);
        sensBtnLay->setContentsMargins(0, 0, 0, 0);
        sensBtnLay->setSpacing(4);
        auto* btnExpSensImg = new QPushButton(QStringLiteral("导出图"), sensBtnRow);
        auto* btnExpSensCsv = new QPushButton(QStringLiteral("导出CSV"), sensBtnRow);
        btnExpSensImg->setToolTip(QStringLiteral("将灵敏度龙卷风图导出为高清图片或 PDF"));
        btnExpSensCsv->setToolTip(QStringLiteral("将参数灵敏度梯度与贡献率导出为 CSV 分析报告"));
        styleCompactDesignButton(btnExpSensImg, false, 44);
        styleCompactDesignButton(btnExpSensCsv, false, 44);
        sensBtnLay->addWidget(btnExpSensImg, 1);
        sensBtnLay->addWidget(btnExpSensCsv, 1);
        foldSensChart->addRow(sensBtnRow);
        laySens->addWidget(foldSensChart);
        laySens->addStretch(1);
        pageStack->addWidget(pageSens);

        // ==================== Stage 4: 寻优 ====================
        auto* pageOpt = new QWidget(pageStack);
        auto* layOpt  = new QVBoxLayout(pageOpt);
        layOpt->setContentsMargins(0, 0, 0, 0);
        layOpt->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        auto* resultInfo=new MechMainWindow::FoldSection("最近一次寻优",pageOpt);
        auto* resultSummary=new QLabel(resultInfo);
        resultSummary->setObjectName("mxOptimizationResultSummary");
        resultSummary->setTextFormat(Qt::PlainText);
        resultSummary->setWordWrap(true);
        resultSummary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        resultSummary->setMinimumHeight(resultSummary->fontMetrics().lineSpacing()*4+6);
        auto* showComparison=new QPushButton("原方案与候选方案…",resultInfo);
        showComparison->setObjectName("mxOptimizationComparisonBtn");
        resultInfo->addRow(resultSummary);resultInfo->addRow(showComparison);
        layOpt->addWidget(resultInfo);resultInfo->hide();
        auto* foldOptSolver = new MechMainWindow::FoldSection(QStringLiteral("寻优设置"), pageOpt);
        auto* cmbOptAlgo = makeCompactCombo(foldOptSolver);
        cmbOptAlgo->addItem(QStringLiteral("Nelder-Mead 单纯形法"), 0);
        cmbOptAlgo->addItem(QStringLiteral("有界坐标搜索"),    1);
        auto* spMaxIters = makeCompactIntSpin(2, 500, 24, foldOptSolver);
        auto* spFuncTol  = makeCompactDoubleSpin(1.0e-8, 1.0, 6, 1.0e-4, QString(), foldOptSolver);
        auto* chkWarmLhs = new QCheckBox(QStringLiteral("LHS 热启动"), foldOptSolver);
        chkWarmLhs->setChecked(cfg.value("warmStartFromDoe").toBool(true));
        const auto showWarmCount=[chkWarmLhs](int sampleCount) {
            chkWarmLhs->setText(QStringLiteral("LHS 热启动 · %1 组").arg(std::clamp(sampleCount,2,12)));
        };
        chkWarmLhs->setToolTip("按试验设计样本数分层取初值，最多 12 组。每个变量的各区间各取一次。");
        connect(spDoeSamples,qOverload<int>(&QSpinBox::valueChanged),chkWarmLhs,showWarmCount);
        showWarmCount(spDoeSamples->value());
        spMaxIters->setValue(cfg.value("maxIterations").toInt(24));
        spFuncTol->setValue(cfg.value("functionTolerance").toDouble(1.e-4));
        spSensPerturb->setValue(100*cfg.value("sensitivityPerturbRatio").toDouble(.02));
        foldVib->setChecked(cfg.value("vibEnabled").toBool(false));
        cmbVibOp->setCurrentIndex(cfg.value("vibOp").toInt());cmbVibIn->setCurrentIndex(cfg.value("vibIn").toInt());
        cmbVibOut->setCurrentIndex(cfg.value("vibOut").toInt());
        spVibFMin->setValue(cfg.value("vibMinHz").toDouble(5.));spVibFMax->setValue(cfg.value("vibMaxHz").toDouble(200.));
        spMaxPeakDb->setValue(cfg.value("maxPeakDb").toDouble(-3.));spWeightVib->setValue(cfg.value("weightVib").toDouble(2.));
        spTargetExcF->setValue(cfg.value("excitationHz").toDouble());spMinFreqSep->setValue(cfg.value("minSeparation").toDouble(15.));
        spDoeSamples->setValue(cfg.value("doeSampleCount").toInt(16));
        spDoeSeed->setValue(cfg.value("randomSeed").toInt(2026));
        cmbOptAlgo->setCurrentIndex(cfg.value("algorithm")=="Coordinate" || cfg.value("algorithm")=="Powell"?1:0);
        cmbDoeMethod->setCurrentIndex(cfg.value("doeMethod")=="OA" || cfg.value("doeMethod")=="Orthogonal"?1:0);

        auto* btnCheck=new QPushButton("评估初值",foldOptSolver);
        auto* btnSaveCfg=new QPushButton("保存寻优设置",foldOptSolver);
        btnCheck->setObjectName("mxStudyEvaluate");btnSaveCfg->setObjectName("mxSaveStudy");
        auto* checkRow=new QWidget(foldOptSolver);
        auto* checkLayout=new QHBoxLayout(checkRow);
        checkLayout->setContentsMargins(0,0,0,0);checkLayout->setSpacing(6);
        checkLayout->addWidget(btnCheck);checkLayout->addWidget(btnSaveCfg);
        foldOptSolver->addRow(checkRow);
        auto* btnRunOpt = new QPushButton(QStringLiteral("开始寻优"), foldOptSolver);
        btnRunOpt->setObjectName(QStringLiteral("mxOptExecuteBtn"));
        btnRunOpt->setToolTip(QStringLiteral("启动后台多目标非线性参数自动寻优求解"));
        styleCompactDesignButton(btnRunOpt, true, 64);

        auto* barOpt = new QProgressBar(foldOptSolver);
        barOpt->setRange(0, 100);
        barOpt->setValue(0);
        barOpt->setFixedHeight(14);
        barOpt->setVisible(false);

        auto* lblOptStatus = new QLabel(QStringLiteral("暂无寻优结果"), foldOptSolver);
        lblOptStatus->setToolTip("在变量和目标中设置条件，再单击开始寻优。");
        lblOptStatus->setObjectName(QStringLiteral("mxOptBestSummaryLbl"));
        lblOptStatus->setWordWrap(true);
        lblOptStatus->setMinimumHeight(lblOptStatus->fontMetrics().lineSpacing()*2+6);
        lblOptStatus->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        lblOptStatus->setTextFormat(Qt::PlainText);
        lblOptStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

        foldOptSolver->addRow(QStringLiteral("寻优算法:"),   cmbOptAlgo);
        foldOptSolver->addRow(QStringLiteral("最大迭代步:"), spMaxIters);
        foldOptSolver->addRow(QStringLiteral("收敛容差:"),   spFuncTol);
        foldOptSolver->addRow(QStringLiteral("初值策略:"),   chkWarmLhs);
        foldOptSolver->addRow(btnRunOpt);
        foldOptSolver->addRow(barOpt);
        foldOptSolver->addRow(lblOptStatus);
        layOpt->addWidget(foldOptSolver);

        auto* foldOptRes = new MechMainWindow::FoldSection(QStringLiteral("收敛历程与最优参数写回"), pageOpt);
        auto* convChart = new OptConvergenceChartWidget(foldOptRes);
        convChart->setObjectName(QStringLiteral("mxOptHistoryCanvas"));
        foldOptRes->addRow(convChart);

        auto* tblCompare = new QTableWidget(7, 3, foldOptRes);
        styleCompactDesignTable(tblCompare, 184, 260);
        tblCompare->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblCompare->setHorizontalHeaderLabels({
            QStringLiteral("关键指标"), QStringLiteral("初始"), QStringLiteral("最优")
        });
        tblCompare->setObjectName("mxOptMetricTable");
        tblCompare->verticalHeader()->hide();
        tblCompare->horizontalHeader()->setMinimumSectionSize(38);
        tblCompare->horizontalHeader()->setStretchLastSection(false);
        tblCompare->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tblCompare->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tblCompare->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        foldOptRes->addRow(tblCompare);

        auto* writeBtnRow = new QWidget(foldOptRes);
        auto* writeBtnLay = new QHBoxLayout(writeBtnRow);
        writeBtnLay->setContentsMargins(0, 0, 0, 0);
        writeBtnLay->setSpacing(4);
        auto* btnRollback  = new QPushButton(QStringLiteral("撤销写回"), writeBtnRow);
        auto* btnApplyBest = new QPushButton(QStringLiteral("写回最优参数"), writeBtnRow);
        btnApplyBest->setObjectName(QStringLiteral("mxOptApplyOptimalBtn"));
        btnRollback->setToolTip(QStringLiteral("撤销参数写回并恢复写回前的原始多体模型快照"));
        btnApplyBest->setToolTip(QStringLiteral("将寻优得到的最优设计参数组合一键写回当前三维多体模型"));
        styleCompactDesignButton(btnRollback, false, 48);
        styleCompactDesignButton(btnApplyBest, true, 64);
        btnRollback->setEnabled(false);
        btnApplyBest->setEnabled(false);
        writeBtnLay->addWidget(btnRollback, 1);
        writeBtnLay->addWidget(btnApplyBest, 2);
        foldOptRes->addRow(writeBtnRow);

        auto* repBtnRow = new QWidget(foldOptRes);
        auto* repBtnLay = new QHBoxLayout(repBtnRow);
        repBtnLay->setContentsMargins(0, 0, 0, 0);
        repBtnLay->setSpacing(4);
        auto* btnPopReport = new QPushButton(QStringLiteral("报告窗"), repBtnRow);
        auto* btnExpOptCsv = new QPushButton(QStringLiteral("导出CSV"), repBtnRow);
        btnPopReport->setToolTip(QStringLiteral("打开独立五页签分析报告窗查看龙卷风图、收敛曲线、轨迹拟合、DOE 全表与频响对比"));
        btnExpOptCsv->setToolTip(QStringLiteral("将设计变量、灵敏度与收敛迭代历程导出为 CSV 分析报告"));
        styleCompactDesignButton(btnPopReport, false, 48);
        styleCompactDesignButton(btnExpOptCsv, false, 48);
        repBtnLay->addWidget(btnPopReport, 1);
        repBtnLay->addWidget(btnExpOptCsv, 1);
        foldOptRes->addRow(repBtnRow);
        layOpt->addWidget(foldOptRes);
        layOpt->addStretch(1);
        pageStack->addWidget(pageOpt);

        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), pageStack);

        auto switchStage = [=](int stageIdx) {
            const int clamped = std::clamp(stageIdx, 0, 4);
            pageStack->setCurrentIndex(clamped);
            if (clamped < stageBtns.size())
                stageBtns[clamped]->setChecked(true);
        };
        connect(pageBtnGroup, QOverload<int>::of(&QButtonGroup::buttonClicked), panel, switchStage);
        pageStack->setObjectName("mxOptimizationPages");
        switchStage(std::clamp(initialMode,0,4));

        // -------------------- 变量表与绑定编辑器联动 --------------------
        auto populateBindingCombosForKind = [=](OptVarKind kind, int selEntity, const QString& selField, int selLinked) {
            const QString col = optVarCollectionForKind(kind);
            cmbVarEntity->clear();
            cmbVarLinked->clear();
            cmbVarLinked->addItem(QStringLiteral("无对称联动"), -1);
            for (const auto& v : m_motionDoc.collection(col))
            {
                const QJsonObject o = v.toObject();
                if (col == QLatin1String("bodies") && o.value(QStringLiteral("isFixed")).toBool(false))
                    continue;
                const int id = o.value(QStringLiteral("id")).toInt(-1);
                const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("%1#%2").arg(col).arg(id));
                cmbVarEntity->addItem(nm, id);
                cmbVarLinked->addItem(nm, id);
            }
            const int eIdx = cmbVarEntity->findData(selEntity);
            if (eIdx >= 0) cmbVarEntity->setCurrentIndex(eIdx);
            const int lIdx = cmbVarLinked->findData(selLinked);
            if (lIdx >= 0) cmbVarLinked->setCurrentIndex(lIdx);

            cmbVarField->clear();
            if (kind == OptVarKind::JointOrigin)
            {
                cmbVarField->addItem(QStringLiteral("铰点 X"), QStringLiteral("origin.x"));
                cmbVarField->addItem(QStringLiteral("铰点 Y"), QStringLiteral("origin.y"));
                cmbVarField->addItem(QStringLiteral("铰点 Z"), QStringLiteral("origin.z"));
            }
            else if (kind == OptVarKind::SpringParam)
            {
                cmbVarField->addItem(QStringLiteral("刚度 K"), QStringLiteral("stiffness"));
                cmbVarField->addItem(QStringLiteral("阻尼 C"), QStringLiteral("damping"));
                cmbVarField->addItem(QStringLiteral("预载"),   QStringLiteral("preload"));
            }
            else if (kind == OptVarKind::ForceOrBushing)
            {
                cmbVarField->addItem(QStringLiteral("载荷幅值"), QStringLiteral("magnitude"));
            }
            else if (kind == OptVarKind::DriveParam)
            {
                cmbVarField->addItem(QStringLiteral("设定幅值"), QStringLiteral("constantValue"));
                cmbVarField->addItem(QStringLiteral("出力上限"), QStringLiteral("effortLimit"));
            }
            else if (kind == OptVarKind::BodyMass)
            {
                cmbVarField->addItem(QStringLiteral("构件质量 · mass"), QStringLiteral("mass"));
            }
            else
            {
                cmbVarField->addItem(QStringLiteral("比例增益 Kp · kp"), QStringLiteral("kp"));
                cmbVarField->addItem(QStringLiteral("积分增益 Ki · ki"), QStringLiteral("ki"));
                cmbVarField->addItem(QStringLiteral("微分增益 Kd · kd"), QStringLiteral("kd"));
            }
            const int fIdx = cmbVarField->findData(selField);
            if (fIdx >= 0) cmbVarField->setCurrentIndex(fIdx);
        };

        auto refreshVarTable = [=] {
            st->syncingUi = true;
            varTbl->setRowCount(st->vars.size());
            for (int i = 0; i < st->vars.size(); ++i)
            {
                const auto& v = st->vars[i];
                auto* itChk = new QTableWidgetItem();
                itChk->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
                itChk->setCheckState(v.enabled ? Qt::Checked : Qt::Unchecked);
                varTbl->setItem(i, 0, itChk);

                auto* itNm = new QTableWidgetItem(v.name);
                itNm->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                itNm->setToolTip(v.name);
                varTbl->setItem(i, 1, itNm);

                auto* itInit = new QTableWidgetItem(QString::number(v.initialValue, 'g', 4));
                itInit->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                varTbl->setItem(i, 2, itInit);

                auto* itRng = new QTableWidgetItem(QStringLiteral("[%1, %2]")
                    .arg(v.lowerBound, 0, 'g', 3).arg(v.upperBound, 0, 'g', 3));
                itRng->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                varTbl->setItem(i, 3, itRng);
            }
            st->syncingUi = false;
        };

        auto loadSelectedVarToEditor = [=](int row) {
            if (row < 0 || row >= st->vars.size())
            {
                st->selectedVarIdx = -1;
                return;
            }
            st->syncingUi = true;
            st->selectedVarIdx = row;
            const auto& v = st->vars[row];
            cmbVarKind->setCurrentIndex(static_cast<int>(v.kind));
            populateBindingCombosForKind(v.kind, v.entityId, v.fieldPath, v.linkedEntityId);
            spVarMin->setValue(v.lowerBound);
            spVarInit->setValue(v.initialValue);
            spVarMax->setValue(v.upperBound);
            st->syncingUi = false;
        };

        auto commitEditorToSelectedVar = [=] {
            if (st->syncingUi || st->selectedVarIdx < 0 || st->selectedVarIdx >= st->vars.size())
                return;
            auto& v = st->vars[st->selectedVarIdx];
            v.kind = static_cast<OptVarKind>(cmbVarKind->currentData().toInt());
            v.collection = optVarCollectionForKind(v.kind);
            v.entityId = comboInt(cmbVarEntity, -1);
            v.fieldPath = cmbVarField->currentData().toString();
            v.linkedEntityId = comboInt(cmbVarLinked, -1);
            v.lowerBound = spVarMin->value();
            v.initialValue = spVarInit->value();
            v.upperBound = std::max(v.lowerBound + 1.0e-6, spVarMax->value());
            refreshVarTable();
            varTbl->selectRow(st->selectedVarIdx);
        };

        refreshVarTable();
        if (!st->vars.isEmpty())
        {
            varTbl->selectRow(0);
            loadSelectedVarToEditor(0);
        }

        connect(varTbl, &QTableWidget::itemSelectionChanged, panel, [=] {
            if (!st->syncingUi) loadSelectedVarToEditor(varTbl->currentRow());
        });
        connect(varTbl, &QTableWidget::itemChanged, panel, [=](QTableWidgetItem* it) {
            if (st->syncingUi || !it || it->column() != 0) return;
            const int r = it->row();
            if (r >= 0 && r < st->vars.size())
                st->vars[r].enabled = (it->checkState() == Qt::Checked);
        });
        connect(btnAddVar, &QPushButton::clicked, panel, [=] {
            OptDesignVariable nv;
            nv.enabled = true;
            nv.kind = OptVarKind::JointOrigin;
            nv.collection = QStringLiteral("joints");
            const auto jArr = m_motionDoc.collection(QStringLiteral("joints"));
            nv.entityId = !jArr.isEmpty() ? jArr.first().toObject().value(QStringLiteral("id")).toInt(0) : 0;
            nv.fieldPath = QStringLiteral("origin.x");
            nv.unit = QStringLiteral("mm");
            double cur = 0.0;
            readEntityNumericField(m_motionDoc, nv.collection, nv.entityId, nv.fieldPath, cur);
            nv.initialValue = cur;
            nv.lowerBound = cur - 5.0;
            nv.upperBound = cur + 5.0;
            nv.name = QStringLiteral("设计变量_%1").arg(st->vars.size() + 1);
            st->vars.push_back(nv);
            refreshVarTable();
            varTbl->selectRow(st->vars.size() - 1);
            loadSelectedVarToEditor(st->vars.size() - 1);
        });
        connect(btnDelVar, &QPushButton::clicked, panel, [=] {
            if (st->selectedVarIdx < 0 || st->selectedVarIdx >= st->vars.size()) return;
            st->vars.removeAt(st->selectedVarIdx);
            refreshVarTable();
            const int next = std::min(st->selectedVarIdx, st->vars.size() - 1);
            if (next >= 0) { varTbl->selectRow(next); loadSelectedVarToEditor(next); }
        });
        connect(btnDiscoverVar, &QPushButton::clicked, panel, [=] {
            st->vars = discoverVariablesFromDoc();
            refreshVarTable();
            if (!st->vars.isEmpty()) { varTbl->selectRow(0); loadSelectedVarToEditor(0); }
        });
        connect(cmbVarKind, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            if (st->syncingUi || idx < 0) return;
            const auto k = static_cast<OptVarKind>(cmbVarKind->itemData(idx).toInt());
            populateBindingCombosForKind(k, -1, QString(), -1);
            commitEditorToSelectedVar();
        });
        connect(cmbVarEntity, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitEditorToSelectedVar(); });
        connect(cmbVarField,  qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitEditorToSelectedVar(); });
        connect(cmbVarLinked, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitEditorToSelectedVar(); });
        connect(spVarMin,  qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { commitEditorToSelectedVar(); });
        connect(spVarInit, qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { commitEditorToSelectedVar(); });
        connect(spVarMax,  qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { commitEditorToSelectedVar(); });
        connect(btnReadVal, &QPushButton::clicked, panel, [=] {
            if (st->selectedVarIdx < 0 || st->selectedVarIdx >= st->vars.size()) return;
            const auto& v = st->vars[st->selectedVarIdx];
            double cur = 0.0;
            if (readEntityNumericField(m_motionDoc, v.collection, v.entityId, v.fieldPath, cur))
            {
                spVarInit->setValue(cur);
                commitEditorToSelectedVar();
            }
        });

        // -------------------- 视口双轨叠加与轨迹 CSV 导入 --------------------
        auto syncDualTrajectoryToViewport = [=] {
            if (!st->overlayTrajectory)
            {
                clearPanelTransientHighlights();
                return;
            }
            std::vector<MxRender::TransientPointMarker3D> pts;
            for (int i = 0; i < st->targetTrajectoryMm.size(); i += std::max(1, st->targetTrajectoryMm.size() / 40))
            {
                MxRender::TransientPointMarker3D mk;
                mk.worldPos = st->targetTrajectoryMm[i];
                mk.color    = QColor(16, 185, 129);
                mk.radiusPx = 4.5f;
                pts.push_back(mk);
            }
            const QVector<QVector3D>& simPath = !st->bestMetrics.simulatedPathMm.isEmpty()
                ? st->bestMetrics.simulatedPathMm
                : st->initMetrics.simulatedPathMm;
            for (int i = 0; i < simPath.size(); i += std::max(1, simPath.size() / 40))
            {
                MxRender::TransientPointMarker3D mk;
                mk.worldPos = simPath[i];
                mk.color    = QColor(249, 115, 22);
                mk.radiusPx = 4.0f;
                pts.push_back(mk);
            }
            if (!pts.empty())
                setPanelTransientMarkers(pts, {});
            else
                clearPanelTransientHighlights();
        };

        connect(btnImportTrajCsv, &QPushButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("导入期望三维空间轨迹 CSV"),
                QString(), QStringLiteral("CSV 轨迹文件 (*.csv *.txt);;所有文件 (*.*)"));
            if (p.isEmpty()) return;
            QFile f(p);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                return;
            std::vector<MotionOcc::PathSample> loaded;
            QString issue;
            if(!MotionOcc::parseStudyTargets(f.read(8*1024*1024+1),loaded,issue)) {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"轨迹未导入",issue);
                return;
            }
            st->targets=std::move(loaded);refreshTargets();foldTraj->setChecked(true);
            syncDualTrajectoryToViewport();
        });
        connect(btnViewportDualTr, &QPushButton::toggled, panel, [=](bool on) {
            st->overlayTrajectory = on;
            syncDualTrajectoryToViewport();
        });

        // -------------------- 核心真实多体+频域候选点评估引擎（严禁截断 endTime!） --------------------
        auto collectActiveVars = [=]() -> QVector<OptDesignVariable> {
            QVector<OptDesignVariable> act;
            for (const auto& v : st->vars)
                if (v.enabled) act.push_back(v);

            return act;
        };

        auto refreshCompareTable = [=](const OptEvalMetrics* preview=nullptr) {
            const bool has=preview?preview->calculated:st->hasBest;
            const auto& m0=preview?*preview:st->initMetrics;
            const auto& m1=preview?*preview:st->bestMetrics;
            QStringList labels,iVals,bVals;
            auto add=[&](QString text,auto value) {
                labels<<text;
                iVals<<(has && m0.calculated?QString::number(value(m0),'g',7):QStringLiteral("—"));
                bVals<<(has && m1.calculated?QString::number(value(m1),'g',7):QStringLiteral("—"));
            };
            if(st->hasResult && !preview) {
                const auto& r=st->result;
                for(int i=0;i<r.variables.size();++i) {
                    const auto v=r.variables.at(i).toObject();
                    labels<<v["name"].toString()+" / "+v["unit"].toString();
                    iVals<<QString::number(r.initialValues.value(i),'g',6);
                    bVals<<QString::number(r.values.value(i),'g',6);
                }
            }
            if(m0.hasSensor && m1.hasSensor) add("最大值 / "+m1.sensorUnit,[](const auto& m){return m.sensorMax;});
            add("目标值",[](const auto& m){return m.objective;});
            add("反力峰值 / N",[](const auto& m){return m.peakReactionForce;});
            add("反力矩峰值 / N·mm",[](const auto& m){return m.peakTorqueNmm;});
            add("峰值加速度 / mm/s²",[](const auto& m){return m.peakComAccelMmS2;});
            if(m0.hasTransmission || m1.hasTransmission) {
                add("最小传动角 / °",[](const auto& m){return m.minTransmissionDeg;});
                add("最小角时刻 / s",[](const auto& m){return m.timeMin;});
                add("两杆最小奇异值",[](const auto& m){return m.minSingularValue;});
            }
            if(m1.hasPathError || m0.hasPathError) add("轨迹误差 / mm",[](const auto& m){return m.trajectoryRmseMm;});
            if(m1.hasActuator || m0.hasActuator) {
                add(m1.rotation?"主通道行程 / °":"主通道行程 / mm",[](const auto& m){return m.actuatorRange;});
                add(m1.rotation?"峰值力矩 / N·m":"峰值力 / N",[](const auto& m){return m.peakActuatorEffort;});
                add("机械功率峰值 / W",[](const auto& m){return m.peakPowerW;});
                if(foldAct->isChecked()) {
                    add("载荷余量 / %",[](const auto& m){return m.effortMarginPct;});
                    add("行程余量 / %",[](const auto& m){return m.strokeMarginPct;});
                    add("功率余量 / %",[](const auto& m){return m.powerMarginPct;});
                }
            }
            if(m1.hasVibration) {
                add("频带峰值增益 / dB",[](const auto& m){return m.vibBandPeakDb;});
                add("一阶固有频率 / Hz",[](const auto& m){return m.vibFirstNatFreqHz;});
            }
            if(!m1.measurementRange.isEmpty()) {
                labels<<"测量范围";iVals<<m0.measurementRange;bVals<<m1.measurementRange;
            }
            tblCompare->setHorizontalHeaderItem(2,new QTableWidgetItem(st->hasResult?"候选":"评估"));
            tblCompare->setColumnHidden(2,preview || !st->hasResult);
            tblCompare->setRowCount(labels.size());
            for (int r = 0; r < labels.size(); ++r)
            {
                tblCompare->setItem(r, 0, new QTableWidgetItem(labels[r]));
                tblCompare->item(r,0)->setToolTip(labels[r]);
                tblCompare->setItem(r, 1, new QTableWidgetItem(iVals[r]));
                auto* bIt = new QTableWidgetItem(bVals[r]);
                if (has && m1.feasible) bIt->setForeground(QColor(5, 150, 105));
                tblCompare->setItem(r, 2, bIt);
            }
        };
        refreshCompareTable();

        auto refreshDoeTable = [=] {
            tblDoe->setRowCount(st->doeRows.size());
            for (int i = 0; i < st->doeRows.size(); ++i)
            {
                const auto& r = st->doeRows[i];
                const bool isBest = (i == st->bestDoeIdx);
                auto mk = [isBest](const QString& txt) {
                    auto* it = new QTableWidgetItem(txt);
                    if (isBest) it->setForeground(QColor(5, 150, 105));
                    return it;
                };
                tblDoe->setItem(i, 0, mk(QString::number(r.sampleIndex)));
                tblDoe->setItem(i, 1, mk(r.metrics.feasible ? QString::number(r.metrics.objective, 'g', 4) : QStringLiteral("不可行")));
                tblDoe->item(i,1)->setToolTip(r.metrics.issue);
                tblDoe->setItem(i, 2, mk(!r.metrics.hasTransmission?"—":QString::number(r.metrics.minTransmissionDeg, 'f', 1)));
                tblDoe->setItem(i, 3, mk(!r.metrics.hasPathError?"—":QString::number(r.metrics.trajectoryRmseMm, 'f', 2)));
                tblDoe->setItem(i, 4, mk(!r.metrics.hasActuator?"—":QString::number(r.metrics.effortMarginPct, 'f', 1)));
            }
        };

        struct OptEvalSnapshot
        {
            MxGeo::MxAssemblyDocument assemblyDoc;
            std::unordered_map<uint32_t, MxMesh::PartMeshData> instanceMeshes;
            std::unordered_map<uint32_t, MxMesh::PartMeshData> prototypeMeshes;
            std::unordered_set<uint32_t> protoMeshExcludedNodes;
            MotionOcc::NativeMotionDocument motionDoc;
            int selectedScenId = -1;
            int targetMarkerId = -1;
            int jointAId = 1;
            int jointBId = 2;
            int jointO4Id = 3;
            MotionOcc::StudyRequest study;
            double ratedPower=0,excitation=0,frequencySeparation=0;
            double ratedEffort = 1000.0;
            bool degraded = false;
            double jamLoad = 0.0;
            double maxStroke = 100.0;
            bool vibEnabled = false;
            int vibOpMode = 0;
            int vibInIdx = 0;
            int vibOutIdx = 0;
            double vibFMin = 1.0;
            double vibFMax = 100.0;
            double maxPeakDb = 20.0;
            double weightVib = 1.0;
            int objKind = 0;
            bool transEnabled = false;
            double minGamma = 30.0;
            double weightTrans = 1.0;
            bool trajEnabled = false;
            double weightTraj = 1.0;
            bool actEnabled = false;
            double minMargin = 10.0;
            QVector<MotionOcc::LinearizationChannelSpec> discIns;
            QVector<MotionOcc::LinearizationChannelSpec> discOuts;
        };

        auto captureOptEvalSnapshot = [=]() -> OptEvalSnapshot {
            OptEvalSnapshot snap;
            if (m_host.assemblyDoc) snap.assemblyDoc = *m_host.assemblyDoc;
            if (m_host.instanceMeshes) snap.instanceMeshes = *m_host.instanceMeshes;
            if (m_host.prototypeMeshes) snap.prototypeMeshes = *m_host.prototypeMeshes;
            if (m_host.protoMeshExcludedNodes) snap.protoMeshExcludedNodes = *m_host.protoMeshExcludedNodes;
            snap.motionDoc = m_motionDoc;
            snap.selectedScenId = comboInt(cmbScenario, m_activeScenarioId);
            snap.targetMarkerId = comboInt(cmbTargetMarker, -1);
            snap.jointAId  = comboInt(cmbJointA,  1);
            snap.jointBId  = comboInt(cmbJointB,  2);
            snap.jointO4Id = comboInt(cmbJointO4, 3);

            snap.ratedEffort = std::max(1.0e-3, spRatedEffort->value());
            snap.degraded = chkDegraded->isChecked();
            snap.jamLoad  = std::abs(spJamLoad->value());
            snap.maxStroke = spMaxStroke->value();
            snap.vibEnabled = foldVib->isChecked();
            snap.vibOpMode  = cmbVibOp->currentData().toInt();
            snap.vibInIdx   = cmbVibIn->currentData().toInt();
            snap.vibOutIdx  = cmbVibOut->currentData().toInt();
            snap.vibFMin    = spVibFMin->value();
            snap.vibFMax    = spVibFMax->value();
            snap.maxPeakDb  = spMaxPeakDb->value();
            snap.weightVib  = spWeightVib->value();
            snap.objKind    = cmbObjective->currentData().toInt();
            snap.transEnabled = foldTrans->isChecked();
            snap.minGamma     = spMinGamma->value();
            snap.weightTrans  = spWeightTrans->value();
            snap.trajEnabled  = foldTraj->isChecked();
            snap.weightTraj   = spWeightTraj->value();
            snap.actEnabled   = foldAct->isChecked();
            snap.minMargin    = spMinMargin->value();
            snap.ratedPower=spRatedPower->value();
            snap.excitation=spTargetExcF->value();snap.frequencySeparation=spMinFreqSep->value();
            auto& req=snap.study;
            req.transmission=snap.transEnabled || snap.objKind==3;
            req.jointA=snap.jointAId;req.jointB=snap.jointBId;req.jointO4=snap.jointO4Id;
            if(snap.transEnabled) {req.minAngleDeg=snap.minGamma;req.minSigma=spMinSigma->value();}
            req.track=snap.trajEnabled || snap.objKind==4 || avoid->isChecked();
            req.tracked.marker=snap.targetMarkerId;
            if(req.tracked.marker<0) for(const auto& item:m_motionDoc.collection("bodies")) {
                if(!item.toObject().value("isFixed").toBool()) {req.tracked.body=item.toObject().value("id").toInt();break;}
            }
            if(snap.trajEnabled || snap.objKind==4) req.target=st->targets;
            if(snap.trajEnabled) req.maxRmseMm=spMaxPosErr->value();
            req.avoidSphere=avoid->isChecked();
            const auto c=center->coordinate();
            req.obstacleCenterMm={c.x(),c.y(),c.z()};req.exclusionRadiusMm=radius->value();
            req.boundSensor=limitSensor->isChecked();req.sensorMin=sensorMin->value();req.sensorMax=sensorMax->value();
            if(req.boundSensor || snap.objKind==6 || snap.objKind==7) req.sensor=comboInt(studySensor,-1);
            if(snap.actEnabled || snap.objKind==2) {
                const auto kind=cmbActType->currentData().toString();
                req.actuators.push_back({kind,comboInt(cmbPrimaryAct,-1)});
                if(snap.actEnabled && comboInt(cmbSecondaryAct,-1)>=0) req.actuators.push_back({kind,comboInt(cmbSecondaryAct,-1)});
            }
            snap.discIns      = discIns;
            snap.discOuts     = discOuts;
            return snap;
        };

        auto evaluateCandidateFromSnapshot = [](OptEvalSnapshot& snap,
                                                const QVector<OptDesignVariable>& activeVars,
                                                const QVector<double>& xVec,
                                                const std::atomic<bool>* cancelFlag = nullptr) -> OptEvalMetrics {
            OptEvalMetrics m;
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                return m;

            auto invalid=[&](const QString& why) {m.issue=why;m.objective=1.e100;m.feasible=false;return m;};
            if(activeVars.size()!=xVec.size()) return invalid("设计变量数量不一致。");
            if((snap.trajEnabled || snap.objKind==4) && snap.study.target.empty()) return invalid("请先导入目标轨迹。");
            if((snap.objKind==6 || snap.objKind==7 || snap.study.boundSensor) && snap.study.sensor<0) return invalid("请先指定标量测量。");
            if(snap.study.actuators.size()>1 && snap.study.actuators[0].id==snap.study.actuators[1].id) return invalid("主副作动器必须不同。");
            MotionOcc::NativeMotionDocument docTry = snap.motionDoc;
            for(int i=0;i<activeVars.size();++i) {
                const auto& v=activeVars[i];
                if(!std::isfinite(xVec[i]) || xVec[i]<v.lowerBound || xVec[i]>v.upperBound ||
                    !writeEntityNumericField(docTry,v.collection,v.entityId,v.fieldPath,xVec[i]))
                    return invalid(v.name+" 超出变量范围或引用不存在。");
                if(v.linkedEntityId>=0 && v.linkedEntityId!=v.entityId &&
                   !writeEntityNumericField(docTry,v.collection,v.linkedEntityId,v.fieldPath,xVec[i]))
                    return invalid(v.name+" 联动引用不存在。");
            }

            MotionOcc::NativeMotionInput prep;
            MotionOcc::RigidResult res;
            QString err;
            auto snapInstMeshes = snap.instanceMeshes;
            std::unique_ptr<MxGeo::MxAssemblyDocument> adjusted;
            if(MxMotionCore::hasJointPlacements(docTry)) {
                adjusted=std::make_unique<MxGeo::MxAssemblyDocument>(snap.assemblyDoc);
                if(!MxMotionCore::placeJointParts(*adjusted,&snap.motionDoc,docTry,err))return invalid(err);
            }
            if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                    adjusted?*adjusted:snap.assemblyDoc, snap.prototypeMeshes, docTry, snap.selectedScenId, prep, err,
                    {}, &snapInstMeshes, &snap.protoMeshExcludedNodes))
                return invalid(err.isEmpty()?QStringLiteral("未获得完整求解结果。"):err);

            MotionOcc::SolverCallbacks cbs;
            cbs.stopRequested = [cancelFlag] {
                return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
            };
            if (MotionOcc::solveNativeMotion(prep, res, err, cbs) != MotionOcc::SolveStatus::Completed || !res.complete() || res.frames.size() < 2)
                return invalid(err.isEmpty()?QStringLiteral("未获得完整求解结果。"):err);

            MotionOcc::StudyMetrics study;
            if(!MotionOcc::analyzeKinematicStudy(docTry,res,snap.study,study,err)) return invalid(err);
            if((snap.objKind==0 && !study.hasForce) || (snap.objKind==5 && !study.hasTorque) ||
               (snap.objKind==1 && !study.hasAccel)) return invalid("结果缺少所选目标通道。");
            m.peakReactionForce=study.peakReactionN;m.peakTorqueNmm=study.peakReactionNmm;
            m.hasSensor=snap.study.sensor>=0;
            m.sensorUnit=study.sensorUnit;m.sensorMin=study.sensorMin;m.sensorMax=study.sensorMax;
            m.clearance=snap.study.avoidSphere;
            if(m.clearance)m.minClearanceMm=study.minClearanceMm;
            if(m.hasSensor) {
                for(const auto& channel:res.channels) {
                    if(channel.sourceType!="sensors" || channel.sourceId!=snap.study.sensor || channel.variable!="SensorValue" ||
                       channel.components!=1 || channel.values.size()!=res.frames.size())continue;
                    for(size_t i=0;i<res.frames.size();++i)m.samples.push_back({res.frames[i].seconds,channel.values[i]});
                    break;
                }
            } else if(study.transmissionDeg.size()==res.frames.size()) {
                for(size_t i=0;i<res.frames.size();++i)m.samples.push_back({res.frames[i].seconds,study.transmissionDeg[i]});
            }
            m.peakComAccelMmS2=study.peakAccelMmS2;
            m.hasTransmission=snap.study.transmission;
            m.minTransmissionDeg=study.minTransmissionDeg;m.minSingularValue=study.minSigma;
            m.timeMin=study.minTime;
            m.hasPathError=!snap.study.target.empty();
            m.trajectoryRmseMm=study.rmseMm;
            for(const auto& p:study.path) {
                m.simulatedPathMm.push_back(QVector3D(p.positionMm[0],p.positionMm[1],p.positionMm[2]));
                m.timedPath.push_back({p.seconds,p.positionMm[0],p.positionMm[1],p.positionMm[2]});
            }
            for(size_t i=0;i<study.atTarget.size();++i) {
                const auto& q=study.atTarget[i]; const auto& ref=snap.study.target[i];
                m.matchedPath.push_back({ref.seconds,q.seconds,q.positionMm[0],q.positionMm[1],q.positionMm[2],
                                        ref.positionMm[0],ref.positionMm[1],ref.positionMm[2]});
            }
            if(snap.study.sensor>=0) m.measurementRange=QString("S%1  [%2, %3] %4").arg(snap.study.sensor)
                .arg(study.sensorMin,0,'g',6).arg(study.sensorMax,0,'g',6).arg(study.sensorUnit);
            if(!study.actuators.empty()) {
                m.hasActuator=true;
                m.rotation=study.actuators.front().rotational;
                m.actuatorRange=study.actuators.front().range;
                m.effortMarginPct=m.powerMarginPct=m.strokeMarginPct=100.;
                for(const auto& act:study.actuators) {
                    if(act.rotational!=m.rotation) return invalid("主副通道须为相同运动类型。");
                    m.peakActuatorEffort=std::max(m.peakActuatorEffort,act.peakEffort);
                    m.peakPowerW=std::max(m.peakPowerW,act.peakPowerW);
                    const double load=act.peakEffort+(snap.degraded?snap.jamLoad:0.);
                    m.effortMarginPct=std::min(m.effortMarginPct,100.*(1.-load/snap.ratedEffort));
                    m.strokeMarginPct=std::min(m.strokeMarginPct,100.*(1.-act.range/snap.maxStroke));
                    m.powerMarginPct=std::min(m.powerMarginPct,100.*(1.-act.peakPowerW/snap.ratedPower));
                }
                const auto margin=std::min({m.effortMarginPct,m.strokeMarginPct,m.powerMarginPct});
                if(snap.actEnabled && margin<snap.minMargin) {
                    study.violations<<QString("作动器最低余量 %1%").arg(margin,0,'f',2);
                    study.violation+=(snap.minMargin-margin)/100.;
                }
            }
            double separation=std::numeric_limits<double>::infinity();
            if (snap.vibEnabled)
            {
                MotionOcc::LinearizationConfig lCfg;
                lCfg.operatingPointMode = static_cast<MotionOcc::LinearizationOperatingPointMode>(snap.vibOpMode);
                if (!snap.discIns.isEmpty())
                    lCfg.selectedInputs.push_back(snap.discIns[std::clamp(snap.vibInIdx, 0, snap.discIns.size() - 1)]);
                if (!snap.discOuts.isEmpty())
                    lCfg.selectedOutputs.push_back(snap.discOuts[std::clamp(snap.vibOutIdx, 0, snap.discOuts.size() - 1)]);

                MotionOcc::LinearizedStateSpaceResult ss;
                if (MotionOcc::MotionLinearizationEngine::compute(prep, lCfg, ss, err, &res))
                {
                    if(snap.excitation>0) for(const auto& mode:ss.modes)
                        separation=std::min(separation,100.*std::abs(mode.undampedFreqHz-snap.excitation)/snap.excitation);
                    if (!ss.modes.isEmpty())
                        m.vibFirstNatFreqHz = ss.modes.front().undampedFreqHz;
                    MotionOcc::FrequencyResponseConfig fCfg;
                    fCfg.freqMinHz = std::max(0.05, snap.vibFMin);
                    fCfg.freqMaxHz = std::max(fCfg.freqMinHz + 1.0, snap.vibFMax);
                    fCfg.numPoints = 60;
                    MotionOcc::FrequencyResponseResult frf;
                    if (!ss.inputKeys.isEmpty() && !ss.outputKeys.isEmpty() &&
                        MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(ss, fCfg, frf, err) &&
                        !frf.frequenciesHz.empty() && !frf.H.empty())
                    {
                        m.hasVibration = true;
                        m.vibBandPeakDb = -200.0;
                        for (std::size_t k = 0; k < frf.frequenciesHz.size(); ++k)
                        {
                            const double f = frf.frequenciesHz[k];
                            const double db = 20.0 * std::log10(std::max(1.0e-9, std::abs(frf.H[k](0, 0))));
                            m.vibFreqHz.push_back(f);
                            m.vibMagDb.push_back(db);
                            if (f >= snap.vibFMin && f <= snap.vibFMax && db > m.vibBandPeakDb)
                            {
                                m.vibBandPeakDb = db;
                                m.vibPeakFreqHz = f;
                            }
                        }
                    }
                }
            }

            if(snap.vibEnabled) {
                if(!m.hasVibration || (snap.excitation>0 && !std::isfinite(separation))) return invalid("无法计算频域指标。"+err);
                if(m.vibBandPeakDb>snap.maxPeakDb || separation<snap.frequencySeparation) {
                    study.violations<<"频域峰值或激振频率间隔超限";
                    study.violation+=std::max(0.,m.vibBandPeakDb-snap.maxPeakDb)+std::max(0.,snap.frequencySeparation-separation)*.01;
                }
            }
            double J=m.peakReactionForce;
            if(snap.objKind==1) J=m.peakComAccelMmS2;
            if(snap.objKind==2) J=-m.actuatorRange;
            if(snap.objKind==3) J=-m.minTransmissionDeg;
            if(snap.objKind==4) J=m.trajectoryRmseMm;
            if(snap.objKind==5) J=m.peakTorqueNmm;
            if(snap.objKind==6) J=study.sensorMax;
            if(snap.objKind==7) J=-study.sensorMin;
            if(snap.trajEnabled && snap.objKind!=4) J+=snap.weightTraj*m.trajectoryRmseMm;
            if(snap.transEnabled && snap.objKind!=3) J+=snap.weightTrans*(90.-m.minTransmissionDeg);
            if(snap.vibEnabled) J+=snap.weightVib*m.vibBandPeakDb;
            if(!std::isfinite(J)) return invalid("候选目标值无效。");
            m.calculated=true;m.feasible=study.feasible();m.issue=study.violations.join("，");
            m.objective=J;
            m.searchCost=m.feasible?J:1.e20*(1.+study.violation);
            return m;
        };

        auto settings=[=] {
            QJsonObject config=cfg;
            config["scenarioId"]=comboInt(cmbScenario,-1);
            config["objectiveIndex"]=cmbObjective->currentIndex();
            config["enableTransmissionCheck"]=foldTrans->isChecked();
            config["couplerJointAId"]=comboInt(cmbJointA,-1);
            config["sharedJointBId"]=comboInt(cmbJointB,-1);
            config["followerPivotJointO4Id"]=comboInt(cmbJointO4,-1);
            config["minAllowedTransmissionDeg"]=spMinGamma->value();
            config["minAllowedSingularValue"]=spMinSigma->value();
            config["weightTransmission"]=spWeightTrans->value();
            config["enableTrajectoryFit"]=foldTraj->isChecked();
            config["weightTrajectory"]=spWeightTraj->value();
            config["maxAllowedPosRmseMm"]=spMaxPosErr->value();
            config["targetMarkerId"]=comboInt(cmbTargetMarker,-1);
            config["matchByProgress"]=true; config["matchOrientation"]=false;
            config["boundSensor"]=limitSensor->isChecked();
            config["sensorId"]=comboInt(studySensor,-1);
            config["sensorMin"]=sensorMin->value();config["sensorMax"]=sensorMax->value();
            config["avoidSphere"]=avoid->isChecked();config["obstacleCenter"]=makeVec3Json(center->coordinate());
            config["exclusionRadiusMm"]=radius->value();
            config["enableActuatorCapability"]=foldAct->isChecked();
            config["actuatorKind"]=cmbActType->currentData().toString();
            config["primaryActuator"]=comboInt(cmbPrimaryAct,-1);config["secondaryActuator"]=comboInt(cmbSecondaryAct,-1);
            config["maxStroke"]=spMaxStroke->value();config["ratedPowerW"]=spRatedPower->value();
            config["ratedEffortDisplay"]=spRatedEffort->value();
            config["ratedEffort"]=spRatedEffort->value()*(spRatedEffort->suffix().contains("·")?1000.:1.);
            config["degraded"]=chkDegraded->isChecked();config["jamLoad"]=spJamLoad->value();
            config["minMargin"]=spMinMargin->value();config["warmStartFromDoe"]=chkWarmLhs->isChecked();
            config["maxIterations"]=spMaxIters->value();config["functionTolerance"]=spFuncTol->value();
            config["sensitivityPerturbRatio"]=spSensPerturb->value()/100.;config["doeSampleCount"]=spDoeSamples->value();
            config["randomSeed"]=spDoeSeed->value();config["algorithm"]=cmbOptAlgo->currentIndex()==1?"Coordinate":"NelderMead";
            config["doeMethod"]=cmbDoeMethod->currentIndex()==1?"OA":"LHS";
            config["vibEnabled"]=foldVib->isChecked();config["vibOp"]=cmbVibOp->currentIndex();
            config["vibIn"]=cmbVibIn->currentIndex();config["vibOut"]=cmbVibOut->currentIndex();
            config["vibMinHz"]=spVibFMin->value();config["vibMaxHz"]=spVibFMax->value();
            config["maxPeakDb"]=spMaxPeakDb->value();config["weightVib"]=spWeightVib->value();
            config["excitationHz"]=spTargetExcF->value();config["minSeparation"]=spMinFreqSep->value();
            QJsonArray targets,variables;
            for(const auto& p:st->targets) targets.append(QJsonObject{{"progress",p.seconds},
                {"position",makeVec3Json(p.positionMm[0],p.positionMm[1],p.positionMm[2])}});
            config["targetTrajectory"]=targets;
            int index=0;
            for(const auto& v:st->vars) {
                QJsonArray links;
                if(v.linkedEntityId>=0) links.append(QJsonObject{{"collection",v.collection},{"entityId",v.linkedEntityId},{"fieldPath",v.fieldPath}});
                variables.append(QJsonObject{{"name",v.name},{"enabled",v.enabled},{"id",++index},{"collection",v.collection},
                    {"entityId",v.entityId},{"fieldPath",v.fieldPath},{"unit",v.unit},{"linkedTargets",links},
                    {"initialValue",v.initialValue},{"lowerBound",v.lowerBound},{"upperBound",v.upperBound}});
            }
            auto block=storedStudy;
            block.remove("result");
            block["config"]=config;block["variables"]=variables;
            return block;
        };
        auto saveStudy=[=](MotionOcc::NativeMotionDocument& doc) {
            auto data=doc.root.value("motionData").toObject();
            auto block=settings();
            if(st->hasResult)block["result"]=st->result.toJson();
            data["designOptimization"]=block;
            doc.root["motionData"]=data;
        };
        auto layoutHash=[=] {
            return m_host.assemblyDoc?MxMotionCore::motionAssemblySignature(*m_host.assemblyDoc,m_motionDoc,comboInt(cmbScenario,-1)):QString();
        };
        auto updateResultInfo=[=] {
            resultInfo->setVisible(st->hasResult);
            if(!st->hasResult)return;
            auto text=st->result.summary();
            if(st->stale)text+="\n模型或条件已改变，请重新寻优。";
            resultSummary->setText(text);resultSummary->setToolTip(text);
            resultSummary->setMinimumHeight(resultSummary->fontMetrics().lineSpacing()*(st->stale?6:5)+4);
            resultInfo->refreshLayout();
        };
        auto sameStudy=[=] {
            return st->result.modelHash==optimizationModelHash(m_motionDoc.root) &&
                st->result.settingsHash==optimizationSettingsHash(settings()) &&
                (st->result.assemblyHash.isEmpty() || st->result.assemblyHash==layoutHash());
        };
        connect(btnSaveCfg,&QPushButton::clicked,panel,[=] {
            auto next=m_motionDoc;
            saveStudy(next);
            commitMotionDocument(std::move(next),"保存寻优设置");
            if(st->hasResult) {
                st->stale=!sameStudy();
                btnApplyBest->setEnabled(!st->stale && !st->result.applied && st->result.candidate.feasible);
                updateResultInfo();
            }
            lblOptStatus->setText("寻优设置已写入当前工程。");
        });
        connect(btnCheck,&QPushButton::clicked,panel,[=] {
            const auto active=collectActiveVars();
            QVector<double> x;
            for(const auto& v:active) x.push_back(v.initialValue);
            auto snapshot=captureOptEvalSnapshot();
            OptEvalMetrics result;
            MxUi::AsyncTaskOptions options;
            options.parent=m_host.mainWindow;options.cancellable=true;
            options.title="评估初始方案";options.initialStage="正在计算全行程指标…";
            MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext& task){
                result=evaluateCandidateFromSnapshot(snapshot,active,x,task.cancelFlag);
                return !task.isCancelRequested();
            });
            // 评估初值只更新初值列，不覆盖已保存的候选参数、轨迹及复算依据。
            btnApplyBest->setEnabled(false);
            refreshCompareTable(&result);
            const QString summary=result.feasible?QString("初值满足约束，目标值 J 为 %1。").arg(result.objective,0,'g',7):
                (result.calculated?"初值不满足约束。":"初值未完成。")+result.issue;
            lblOptStatus->setText(summary.trimmed());
            lblOptStatus->setToolTip(st->hasResult?"打开方案对比可查看上次寻优结果。":"单击开始寻优生成候选。");
            logMessage("[寻优] "+summary);
        });
        auto runSensitivityAnalysis = [=] {
            const auto actVars = collectActiveVars();
            if (actVars.isEmpty() || !m_host.assemblyDoc || !m_host.prototypeMeshes) return;
            QVector<double> x0(actVars.size());
            for (int i = 0; i < actVars.size(); ++i)
                x0[i] = std::clamp(actVars[i].initialValue, actVars[i].lowerBound, actVars[i].upperBound);

            OptEvalSnapshot snap = captureOptEvalSnapshot();
            const double pctRatio = std::max(0.001, spSensPerturb->value() * 0.01);
            QVector<OptSensitivityItem> localSens;

            MxUi::AsyncTaskOptions sensOpts;
            sensOpts.title = QStringLiteral("参数灵敏度差分扫描");
            sensOpts.initialStage = QStringLiteral("正在后台评估基准点与 %1 项设计变量摄动响应...").arg(actVars.size());
            sensOpts.cancellable = true;
            sensOpts.indeterminate = false;
            sensOpts.parent = m_host.mainWindow;

            MxUi::runAsyncWithProgress(sensOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                ctx.setProgress(5);
                const OptEvalMetrics baseM = evaluateCandidateFromSnapshot(snap, actVars, x0, ctx.cancelFlag);
                if (ctx.isCancelRequested())
                    return false;
                double sumAbs = 1.0e-12;
                for (int i = 0; i < actVars.size(); ++i)
                {
                    if (ctx.isCancelRequested())
                        return false;
                    ctx.setStage(QStringLiteral("正在评估变量 %1/%2：%3 ...").arg(i + 1).arg(actVars.size()).arg(actVars[i].name));
                    const double span = std::max(1.0e-6, actVars[i].upperBound - actVars[i].lowerBound);
                    QVector<double> xp = x0;
                    xp[i] = std::clamp(x0[i] + pctRatio * span, actVars[i].lowerBound, actVars[i].upperBound);
                    const double du = std::max(1.0e-9, (xp[i] - x0[i]) / span);
                    const OptEvalMetrics mp = evaluateCandidateFromSnapshot(snap, actVars, xp, ctx.cancelFlag);
                    if (ctx.isCancelRequested())
                        return false;

                    if(!mp.calculated || !baseM.calculated || xp[i]==x0[i]) continue;
                    OptSensitivityItem item;
                    item.variableName     = actVars[i].name;
                    item.baseValue        = x0[i];
                    item.gradObjective    = (mp.objective - baseM.objective) / du;
                    item.gradTransmission = (mp.minTransmissionDeg - baseM.minTransmissionDeg) / du;
                    item.gradTrajectory   = (mp.trajectoryRmseMm - baseM.trajectoryRmseMm) / du;
                    item.gradEffort       = (mp.peakActuatorEffort - baseM.peakActuatorEffort) / du;
                    item.gradVibration    = (mp.vibBandPeakDb - baseM.vibBandPeakDb) / du;
                    sumAbs += std::abs(item.gradObjective);
                    localSens.push_back(item);
                    ctx.setProgress(10 + static_cast<int>(std::lround(90.0 * (i + 1) / actVars.size())));
                }
                for (auto& item : localSens)
                    item.contributionPct = (item.gradObjective / sumAbs) * 100.0;
                return true;
            });

            if (!localSens.isEmpty())
            {
                st->sensitivities = std::move(localSens);
                tornadoChart->setData(st->sensitivities, cmbSensMetric->currentIndex());
            }
        };

        auto runDoeSampling = [=](int sampleCount) {
            const auto actVars = collectActiveVars();
            if (actVars.isEmpty() || !m_host.assemblyDoc || !m_host.prototypeMeshes) return;
            const int nS = std::max(2, sampleCount);
            const int seed = spDoeSeed->value();
            const bool isOa = (cmbDoeMethod->currentIndex() == 1);
            const int levels = std::max(2, static_cast<int>(std::round(std::sqrt(double(nS)))));

            OptEvalSnapshot snap = captureOptEvalSnapshot();
            QVector<OptDoeRow> localRows;
            int localBestIdx = -1;
            double bestObj = 1.0e30;

            MxUi::AsyncTaskOptions doeOpts;
            doeOpts.title = QStringLiteral("参数化试验设计 DOE 批量评估");
            doeOpts.initialStage = QStringLiteral("正在后台采样评估 %1 组多体仿真试验样本...").arg(nS);
            doeOpts.cancellable = true;
            doeOpts.indeterminate = false;
            doeOpts.parent = m_host.mainWindow;

            MxUi::runAsyncWithProgress(doeOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                for (int s = 0; s < nS; ++s)
                {
                    if (ctx.isCancelRequested())
                        return false;
                    ctx.setStage(QStringLiteral("正在评估 DOE 样本 %1 / %2...").arg(s + 1).arg(nS));
                    QVector<double> xs(actVars.size());
                    for (int i = 0; i < actVars.size(); ++i)
                    {
                        double u = 0.5;
                        if (isOa)
                        {
                            const int lv = ((s / std::max(1, i == 0 ? 1 : levels)) + s * i) % levels;
                            u = (levels <= 1) ? 0.5 : (double(lv) / double(levels - 1));
                        }
                        else
                        {
                            const int perm = latinHypercubeBin(s,i,nS,seed,11);
                            u = (double(perm) + 0.5) / double(nS);
                        }
                        xs[i] = actVars[i].lowerBound + u * (actVars[i].upperBound - actVars[i].lowerBound);
                    }
                    OptDoeRow row;
                    row.sampleIndex = s + 1;
                    row.params = xs;
                    row.metrics = evaluateCandidateFromSnapshot(snap, actVars, xs, ctx.cancelFlag);
                    if (ctx.isCancelRequested())
                        return false;
                    if (row.metrics.feasible && row.metrics.objective < bestObj)
                    {
                        bestObj = row.metrics.objective;
                        localBestIdx = s;
                    }
                    localRows.push_back(row);
                    ctx.setProgress(static_cast<int>(std::lround(100.0 * (s + 1) / nS)));
                }
                return true;
            });

            if (!localRows.isEmpty())
            {
                st->doeRows = std::move(localRows);
                st->bestDoeIdx = localBestIdx;
                refreshDoeTable();
            }
        };

        connect(btnRunDoe, &QPushButton::clicked, panel, [=] {
            runDoeSampling(spDoeSamples->value());
            logMessage(QStringLiteral("[试验设计 DOE] 已完成 %1 组样本评估").arg(st->doeRows.size()));
        });
        connect(btnRunSens, &QPushButton::clicked, panel, [=] {
            runSensitivityAnalysis();
            logMessage(QStringLiteral("[参数灵敏度] 已更新 %1 项设计变量龙卷风图").arg(st->sensitivities.size()));
        });
        connect(cmbSensMetric, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            tornadoChart->setData(st->sensitivities, idx);
        });
        connect(btnExpSensImg, &QPushButton::clicked, panel, [=] {
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                m_host.mainWindow, tornadoChart, QStringLiteral("sensitivity_tornado"), QStringLiteral("灵敏度"));
        });

        // -------------------- 独立 880x580 无边框五页签优化报告窗 --------------------
        auto openReportDialog = [=](int initialTab) {
            if(st->hasResult) {
                st->stale=!sameStudy();
                updateResultInfo();
                refreshCompareTable();
                btnApplyBest->setEnabled(st->hasBest && !st->stale && !st->result.applied && st->bestMetrics.feasible);
            }
            if (st->reportDlg)
                st->reportDlg->close();

            auto* dlg = new MechMainWindow::mFramelessDialog(m_host.mainWindow);
            dlg->setObjectName(QStringLiteral("mxOptReportDialog"));
            dlg->setAttribute(Qt::WA_DeleteOnClose, true);
            dlg->setWindowTitle(st->stale?"寻优结果（历史方案）":"机构寻优结果");
            st->reportDlg = dlg;

            auto* rootLay = new QVBoxLayout();
            const int inset = MxFunctions::UiMetrics::windowInset();
            rootLay->setContentsMargins(inset, inset, inset, inset);
            rootLay->setSpacing(MxFunctions::UiMetrics::rowGap());

            auto* tabs = new QTabWidget(dlg);
            tabs->setObjectName(QStringLiteral("mxOptReportTabs"));

            // Tab 0: 归一化灵敏度龙卷风图
            auto* tabSens = new QWidget(tabs);
            auto* t0Lay = new QVBoxLayout(tabSens);
            auto* wideTornado = new OptTornadoChartWidget(tabSens);
            wideTornado->setData(st->sensitivities, cmbSensMetric->currentIndex());
            t0Lay->addWidget(wideTornado, 3);
            auto* tblSens = new QTableWidget(st->sensitivities.size(), 6, tabSens);
            styleCompactDesignTable(tblSens, 130);
            tblSens->setEditTriggers(QAbstractItemView::NoEditTriggers);
            tblSens->setHorizontalHeaderLabels({
                QStringLiteral("设计变量"), QStringLiteral("基准值"), QStringLiteral("目标梯度 dJ"),
                QStringLiteral("最小传动角灵敏度 / °"), QStringLiteral("轨迹RMSE灵敏度 / mm"), QStringLiteral("归一化贡献率 / %")
            });
            tblSens->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            for (int i = 0; i < st->sensitivities.size(); ++i)
            {
                const auto& s = st->sensitivities[i];
                tblSens->setItem(i, 0, new QTableWidgetItem(s.variableName));
                tblSens->setItem(i, 1, new QTableWidgetItem(QString::number(s.baseValue, 'g', 4)));
                tblSens->setItem(i, 2, new QTableWidgetItem(QString::number(s.gradObjective, 'f', 3)));
                tblSens->setItem(i, 3, new QTableWidgetItem(QString::number(s.gradTransmission, 'f', 3)));
                tblSens->setItem(i, 4, new QTableWidgetItem(QString::number(s.gradTrajectory, 'f', 3)));
                tblSens->setItem(i, 5, new QTableWidgetItem(QString::number(s.contributionPct, 'f', 1)));
            }
            t0Lay->addWidget(tblSens, 2);
            tabs->addTab(tabSens, QStringLiteral("灵敏度"));

            // Tab 1: 寻优迭代收敛曲线
            auto* tabConv = new QWidget(tabs);
            auto* t1Lay = new QVBoxLayout(tabConv);
            auto* wideConv = new OptConvergenceChartWidget(tabConv);
            wideConv->setHistory(st->history, spMinGamma->value(),st->bestMetrics.hasTransmission);
            t1Lay->addWidget(wideConv, 3);
            auto* tblHist = new QTableWidget(st->history.size(), 6, tabConv);
            styleCompactDesignTable(tblHist, 130);
            tblHist->setEditTriggers(QAbstractItemView::NoEditTriggers);
            tblHist->setHorizontalHeaderLabels({
                QStringLiteral("迭代步"), QStringLiteral("累计评估"), QStringLiteral("综合目标 J"),
                QStringLiteral("最小传动角 / °"), QStringLiteral("奇异值 σ_min"), QStringLiteral("轨迹RMSE / mm")
            });
            tblHist->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            for (int i = 0; i < st->history.size(); ++i)
            {
                const auto& h = st->history[i];
                tblHist->setItem(i, 0, new QTableWidgetItem(QString::number(h.iteration)));
                tblHist->setItem(i, 1, new QTableWidgetItem(QString::number(h.evalCount)));
                tblHist->setItem(i, 2, new QTableWidgetItem(QString::number(h.objectiveValue, 'g', 5)));
                tblHist->setItem(i, 3, new QTableWidgetItem(QString::number(h.minTransmissionDeg, 'f', 2)));
                tblHist->setItem(i, 4, new QTableWidgetItem(QString::number(h.minSingularValue, 'f', 4)));
                tblHist->setItem(i, 5, new QTableWidgetItem(QString::number(h.trajectoryRmseMm, 'g', 7)));
            }
            tblHist->verticalHeader()->hide();
            tblHist->setColumnHidden(3,!st->bestMetrics.hasTransmission);
            tblHist->setColumnHidden(4,!st->bestMetrics.hasTransmission);
            tblHist->setColumnHidden(5,!st->bestMetrics.hasPathError);
            t1Lay->addWidget(tblHist, 2);
            tabs->addTab(tabConv, QStringLiteral("收敛历程"));

            // Tab 2: 空间轨迹拟合对比
            auto* tabTraj = new QWidget(tabs);
            auto* t2Lay = new QVBoxLayout(tabTraj);
            auto* trajPlot = new OptTrajectoryCompareWidget(tabTraj);
            if(!st->bestMetrics.matchedPath.empty()) {
                for(const auto& row:st->bestMetrics.matchedPath)
                    trajPlot->targetPts.append(QVector3D(row[5],row[6],row[7]));
            } else if(!st->stale)trajPlot->targetPts = st->targetTrajectoryMm;
            trajPlot->setObjectName("mxSpaceTrajectory");
            trajPlot->before=st->initMetrics.matchedPath;
            trajPlot->after=st->bestMetrics.matchedPath;
            trajPlot->initPts   = st->initMetrics.simulatedPathMm;
            trajPlot->bestPts   = st->bestMetrics.simulatedPathMm;
            t2Lay->addWidget(trajPlot, 1);
            tabs->addTab(tabTraj, QStringLiteral("空间轨迹"));

            // Tab 3: DOE 试验设计全表
            auto* tabDoeW = new QWidget(tabs);
            auto* t3Lay = new QVBoxLayout(tabDoeW);
            const auto actVars = collectActiveVars();
            const int nV = actVars.size();
            auto* wideDoeTbl = new QTableWidget(st->doeRows.size(), nV + 6, tabDoeW);
            styleCompactDesignTable(wideDoeTbl, 220);
            wideDoeTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
            QStringList doeHdr{QStringLiteral("样本#")};
            for (const auto& v : actVars) doeHdr << v.name;
            doeHdr << QStringLiteral("目标 J") << QStringLiteral("最小传动角 / °")
                   << QStringLiteral("最小奇异值") << QStringLiteral("轨迹RMSE / mm") << QStringLiteral("载荷余量 / %");
            wideDoeTbl->setHorizontalHeaderLabels(doeHdr);
            for (int i = 0; i < st->doeRows.size(); ++i)
            {
                const auto& r = st->doeRows[i];
                wideDoeTbl->setItem(i, 0, new QTableWidgetItem(QString::number(r.sampleIndex)));
                for (int c = 0; c < nV && c < r.params.size(); ++c)
                    wideDoeTbl->setItem(i, c + 1, new QTableWidgetItem(QString::number(r.params[c], 'g', 4)));
                wideDoeTbl->setItem(i, nV + 1, new QTableWidgetItem(QString::number(r.metrics.objective, 'g', 5)));
                wideDoeTbl->setItem(i, nV + 2, new QTableWidgetItem(QString::number(r.metrics.minTransmissionDeg, 'f', 2)));
                wideDoeTbl->setItem(i, nV + 3, new QTableWidgetItem(QString::number(r.metrics.minSingularValue, 'f', 4)));
                wideDoeTbl->setItem(i, nV + 4, new QTableWidgetItem(QString::number(r.metrics.trajectoryRmseMm, 'f', 3)));
                wideDoeTbl->setItem(i, nV + 5, new QTableWidgetItem(QString::number(r.metrics.effortMarginPct, 'f', 1)));
            }
            t3Lay->addWidget(wideDoeTbl, 1);
            tabs->addTab(tabDoeW, QStringLiteral("试验设计"));

            // Tab 4: 频域减振频响对比 (FRF)
            auto* tabVib = new QWidget(tabs);
            auto* t4Lay = new QVBoxLayout(tabVib);
            auto* vibPlot = new OptVibrationFrfCompareWidget(tabVib);
            vibPlot->initFreq = st->initMetrics.vibFreqHz;
            vibPlot->initDb   = st->initMetrics.vibMagDb;
            vibPlot->bestFreq = st->bestMetrics.vibFreqHz;
            vibPlot->bestDb   = st->bestMetrics.vibMagDb;
            vibPlot->bandMinHz    = spVibFMin->value();
            vibPlot->bandMaxHz    = spVibFMax->value();
            vibPlot->maxAllowedDb = spMaxPeakDb->value();
            t4Lay->addWidget(vibPlot, 1);
            tabs->addTab(tabVib, QStringLiteral("频率响应"));

            auto* pref=tabs->widget(std::clamp(initialTab,0,4));
            const auto hideIf=[&](QWidget* widget,bool empty){
                if(empty)tabs->setTabVisible(tabs->indexOf(widget),false);
            };
            hideIf(tabSens,st->sensitivities.isEmpty());
            hideIf(tabConv,st->history.isEmpty());
            hideIf(tabTraj,trajPlot->initPts.isEmpty() && trajPlot->bestPts.isEmpty());
            hideIf(tabDoeW,st->doeRows.isEmpty());
            hideIf(tabVib,!st->bestMetrics.hasVibration && !st->initMetrics.hasVibration);
            if(st->hasResult) {
                auto* comparison=optimizationComparison(st->result,tabs,settings(),st->stale);
                tabs->insertTab(0,comparison,"方案对比");
                if(!st->result.trials.isEmpty())
                    tabs->addTab(optimizationTrials(st->result,tabs),"逐次评估");
                if(initialTab==5 || !tabs->isTabVisible(tabs->indexOf(pref)))pref=comparison;
            }
            if(tabs->isTabVisible(tabs->indexOf(pref)))tabs->setCurrentIndex(tabs->indexOf(pref));
            else {
                bool found=false;
                for(int i=0;i<tabs->count();++i)if(tabs->isTabVisible(i)){tabs->setCurrentIndex(i);found=true;break;}
                if(!found) {
                    auto* placeholder=new QLabel("暂无分析结果",tabs);
                    placeholder->setToolTip("完成试验设计、灵敏度分析或寻优后可查看结果。");
                    placeholder->setAlignment(Qt::AlignCenter);
                    tabs->setCurrentIndex(tabs->addTab(placeholder,"结果"));
                }
            }
            rootLay->addWidget(tabs, 1);

            auto* btmRow = new QHBoxLayout();
            btmRow->addStretch(1);
            auto* btnExpImg = new QPushButton(QStringLiteral("导出当前图表"), dlg);
            auto* btnClose  = new QPushButton(QStringLiteral("关闭"), dlg);
            btnExpImg->setToolTip(QStringLiteral("将当前报告页签中的图表导出为图片或 PDF"));
            btnClose->setToolTip(QStringLiteral("关闭机构设计与多目标寻优分析报告窗口"));
            MxMotionExt::styleMotionSecondaryButton(btnExpImg, true);
            MxMotionExt::styleMotionPrimaryButton(btnClose, true);
            if(st->hasResult) {
                auto* exportTable=new QPushButton("导出数据…",dlg);
                exportTable->setObjectName("mxOptReportCsv");
                MxMotionExt::styleMotionSecondaryButton(exportTable,true);
                btmRow->addWidget(exportTable);
                connect(exportTable,&QPushButton::clicked,dlg,[dlg,snapshot=st->result] {
                    const auto path=QFileDialog::getSaveFileName(dlg,"导出寻优结果","寻优结果.csv","CSV 文件 (*.csv)");
                    if(path.isEmpty())return;
                    QString issue;
                    if(!snapshot.writeCsv(path,issue))QMessageBox::warning(dlg,"未能导出寻优结果",issue);
                });
            }
            btmRow->addWidget(btnExpImg);
            btmRow->addWidget(btnClose);
            rootLay->addLayout(btmRow);

            connect(btnExpImg, &QPushButton::clicked, dlg, [=] {
                QWidget* w = tabs->currentWidget();
                if(w==tabSens)w=wideTornado;
                else if(w==tabConv)w=wideConv;
                else if(w==tabTraj)w=trajPlot;
                else if(w==tabVib)w=vibPlot;
                MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                    dlg, w, QStringLiteral("optimization_report_chart"), QStringLiteral("机构设计与寻优分析报告"));
            });
            connect(btnClose, &QPushButton::clicked, dlg, &QDialog::close);

            dlg->setExternalLayout(rootLay, true);
            dlg->resize(940, 666);
            dlg->show();
            dlg->raise();
            dlg->activateWindow();
        };

        connect(btnPopDoe,    &QPushButton::clicked, panel, [=] { openReportDialog(3); });
        connect(btnPopReport, &QPushButton::clicked, panel, [=] { openReportDialog(st->hasResult?5:1); });
        connect(showComparison,&QPushButton::clicked,panel,[=] {
            if(!st->hasResult)return;
            openReportDialog(5);
        });

        auto exportOptCsvReport = [=] {
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出机构优化、灵敏度与 DOE 分析报告"),
                QStringLiteral("motion_optimization_report.csv"), QStringLiteral("CSV 分析报告 (*.csv)"));
            if (outPath.isEmpty()) return;
            QFile f(outPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                f.write("\xEF\xBB\xBF");
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                ts << QStringLiteral("报告章节,名称/序号,初值/基准,最优值/梯度,贡献率或说明\n");
                const auto actVars = collectActiveVars();
                for (int i = 0; i < actVars.size(); ++i)
                {
                    const double bVal = (i < st->bestParams.size()) ? st->bestParams[i] : actVars[i].initialValue;
                    ts << QStringLiteral("设计变量,") << "\"" << actVars[i].name << "\","
                       << actVars[i].initialValue << "," << bVal << "," << actVars[i].unit << "\n";
                }
                for (const auto& s : st->sensitivities)
                {
                    ts << QStringLiteral("灵敏度,") << "\"" << s.variableName << "\","
                       << s.baseValue << "," << s.gradObjective << "," << s.contributionPct << "%\n";
                }
                for (const auto& h : st->history)
                {
                    ts << QStringLiteral("收敛迭代,") << h.iteration << ","
                       << h.evalCount << "," << h.objectiveValue << "," << h.minTransmissionDeg << "\n";
                }
                logMessage(QStringLiteral("[参数寻优] 已导出 CSV 报告：%1").arg(outPath));
            }
        };
        connect(btnExpDoeCsv,  &QPushButton::clicked, panel, exportOptCsvReport);
        connect(btnExpSensCsv, &QPushButton::clicked, panel, exportOptCsvReport);
        connect(btnExpOptCsv,&QPushButton::clicked,panel,[=] {
            if(!st->hasResult) {exportOptCsvReport();return;}
            const auto path=QFileDialog::getSaveFileName(m_host.mainWindow,"导出寻优结果","寻优结果.csv","CSV 文件 (*.csv)");
            if(path.isEmpty())return;
            QString error;
            lblOptStatus->setText(st->result.writeCsv(path,error)?"方案、逐次参数和曲线已导出。":error);
        });

        // -------------------- 开始寻优（后台多线程：LHS 热启动 + 单纯形法与有界坐标搜索） --------------------
        connect(btnRunOpt, &QPushButton::clicked, panel, [=] {
            st->hasBest=false;btnApplyBest->setEnabled(false);
            st->hasRollbackSnapshot=false;st->rollbackAssembly.reset();btnRollback->setEnabled(false);
            const auto actVars = collectActiveVars();
            if(actVars.isEmpty() || !m_host.assemblyDoc || !m_host.prototypeMeshes) {
                lblOptStatus->setText("请选择至少一个有效设计变量。");return;
            }
            for(const auto& v:actVars) if(!(v.lowerBound<v.upperBound)) {
                lblOptStatus->setText(v.name+" 的下限必须小于上限。");return;
            }
            st->solvedModel=m_motionDoc.root;st->solvedSettings=settings();
            const auto assemblyAtStart=layoutHash();
            QJsonArray trials;

            barOpt->setVisible(true);
            barOpt->setValue(5);
            const int n = actVars.size();
            QVector<double> x0(n);
            for (int i = 0; i < n; ++i)
                x0[i] = std::clamp(actVars[i].initialValue, actVars[i].lowerBound, actVars[i].upperBound);

            OptEvalSnapshot snap = captureOptEvalSnapshot();
            const double sensFrac = std::max(0.005, spSensPerturb->value() * 0.01);
            const bool doWarmLhs  = chkWarmLhs->isChecked();
            const int warmCnt     = std::clamp(spDoeSamples->value(), 2, 12);
            const int doeSeed     = spDoeSeed->value();
            const int maxIters    = std::max(2, spMaxIters->value());
            const double tol      = spFuncTol->value();
            const bool usePowell  = (cmbOptAlgo->currentIndex() == 1);

            OptEvalMetrics outInitM, outBestM;
            QVector<double> outBestParams = x0;
            QVector<OptIterRecord> outHistory;
            QVector<OptSensitivityItem> outSens;
            QVector<OptDoeRow> outDoeRows;
            int outBestDoeIdx = -1;
            int evalCnt = 0;
            bool wasCancelled = false;

            MxUi::AsyncTaskOptions optOpts;
            optOpts.title = QStringLiteral("机构多目标参数化自动寻优");
            optOpts.initialStage = QStringLiteral("正在后台评估初值与差分灵敏度...");
            optOpts.cancellable = true;
            optOpts.indeterminate = false;
            optOpts.parent = m_host.mainWindow;

            MxUi::runAsyncWithProgress(optOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                auto evalCounted = [&](const QVector<double>& x) -> OptEvalMetrics {
                    ++evalCnt;
                    auto metric=evaluateCandidateFromSnapshot(snap,actVars,x,ctx.cancelFlag);
                    QJsonArray params;for(double value:x)params.append(value);
                    trials.append(QJsonObject{{"index",evalCnt},{"values",params},{"calculated",metric.calculated},
                        {"feasible",metric.feasible},{"objective",metric.calculated?QJsonValue(metric.objective):QJsonValue()},
                        {"issue",metric.issue}});
                    return metric;
                };

                auto recordBest = [&](int iteration) {
                    if(!outBestM.calculated || (!outHistory.isEmpty() && outHistory.back().evalCount==evalCnt))
                        return;
                    outHistory.push_back({iteration,evalCnt,outBestM.objective,outBestM.minTransmissionDeg,
                                          outBestM.minSingularValue,outBestM.trajectoryRmseMm});
                };
                ctx.setProgress(5);
                outInitM = evalCounted(x0);
                outBestM = outInitM;
                outBestParams = x0;
                recordBest(0);
                if (ctx.isCancelRequested())
                    return false;

                double sumAbsGrad = 1.0e-12;
                for (int i = 0; i < n; ++i)
                {
                    if (ctx.isCancelRequested())
                        return false;
                    const double span = std::max(1.0e-6, actVars[i].upperBound - actVars[i].lowerBound);
                    QVector<double> xp = x0;
                    xp[i] = std::clamp(x0[i] + sensFrac * span, actVars[i].lowerBound, actVars[i].upperBound);
                    const OptEvalMetrics mp = evalCounted(xp);
                    if (ctx.isCancelRequested())
                        return false;
                    const double du=(xp[i]-x0[i])/span;
                    if(!mp.calculated || std::abs(du)<1.e-12) continue;
                    if(!outInitM.calculated) {
                        if(mp.searchCost<outBestM.searchCost) {outBestM=mp;outBestParams=xp;}
                        continue;
                    }

                    OptSensitivityItem si;
                    si.variableName     = actVars[i].name;
                    si.baseValue        = x0[i];
                    si.gradObjective    = (mp.objective - outInitM.objective) / du;
                    si.gradTransmission = (mp.minTransmissionDeg - outInitM.minTransmissionDeg) / du;
                    si.gradTrajectory   = (mp.trajectoryRmseMm - outInitM.trajectoryRmseMm) / du;
                    si.gradEffort       = (mp.peakActuatorEffort - outInitM.peakActuatorEffort) / du;
                    si.gradVibration    = (mp.vibBandPeakDb - outInitM.vibBandPeakDb) / du;
                    sumAbsGrad += std::abs(si.gradObjective);
                    outSens.push_back(si);

                    if (mp.calculated && mp.searchCost < outBestM.searchCost)
                    {
                        outBestM = mp;
                        outBestParams = xp;
                    }
                }
                for (auto& si : outSens)
                    si.contributionPct = (si.gradObjective / sumAbsGrad) * 100.0;
                ctx.setProgress(20);

                if (doWarmLhs)
                {
                    for (int s = 0; s < warmCnt; ++s)
                    {
                        if (ctx.isCancelRequested())
                            return false;
                        ctx.setStage(QStringLiteral("正在执行 LHS 热启动预探 %1/%2...").arg(s + 1).arg(warmCnt));
                        QVector<double> xs(n);
                        for (int i = 0; i < n; ++i)
                        {
                            const int perm = latinHypercubeBin(s,i,warmCnt,doeSeed);
                            const double u = (double(perm) + 0.5) / double(warmCnt);
                            xs[i] = actVars[i].lowerBound + u * (actVars[i].upperBound - actVars[i].lowerBound);
                        }
                        const OptEvalMetrics ms = evalCounted(xs);
                        if (ctx.isCancelRequested())
                            return false;
                        outDoeRows.push_back({s + 1, xs, ms});
                        if (ms.calculated && ms.searchCost < outBestM.searchCost)
                        {
                            outBestM = ms;
                            outBestParams = xs;
                            outBestDoeIdx = s;
                        }
                        ctx.setProgress(20 + static_cast<int>(std::lround(15.0 * (s + 1) / warmCnt)));
                    }
                }
                ctx.setProgress(35);

                if (!usePowell)
                {
                    struct Vertex { QVector<double> x; OptEvalMetrics m; };
                    std::vector<Vertex> simplex(static_cast<std::size_t>(n + 1));
                    simplex[0] = {outBestParams, outBestM};
                    for (int i = 0; i < n; ++i)
                    {
                        if (ctx.isCancelRequested())
                            return false;
                        QVector<double> xi = outBestParams;
                        const double step = 0.18 * (actVars[i].upperBound - actVars[i].lowerBound);
                        xi[i] = (xi[i] + step <= actVars[i].upperBound)
                            ? (xi[i] + step)
                            : std::clamp(xi[i] - step, actVars[i].lowerBound, actVars[i].upperBound);
                        simplex[static_cast<std::size_t>(i + 1)] = {xi, evalCounted(xi)};
                    }

                    auto clampVec = [&](QVector<double> v) {
                        for (int i = 0; i < n; ++i)
                            v[i] = std::clamp(v[i], actVars[i].lowerBound, actVars[i].upperBound);
                        return v;
                    };

                    auto updateSimplexBest = [&] {
                        std::sort(simplex.begin(), simplex.end(), [](const Vertex& a, const Vertex& b) {
                            return a.m.searchCost < b.m.searchCost;
                        });
                        if (simplex.front().m.calculated && simplex.front().m.searchCost < outBestM.searchCost)
                        {
                            outBestM = simplex.front().m;
                            outBestParams = simplex.front().x;
                        }
                    };
                    updateSimplexBest();
                    for (int it = 1; it <= maxIters; ++it)
                    {
                        if (ctx.isCancelRequested())
                            return false;
                        if (std::abs(simplex.back().m.searchCost - simplex.front().m.searchCost) <= tol) {
                            recordBest(it);
                            break;
                        }
                        ctx.setStage(QStringLiteral("Nelder-Mead 寻优迭代 %1/%2 · 当前最优 J*=%3...")
                            .arg(it).arg(maxIters).arg(outBestM.objective, 0, 'g', 4));
                        ctx.setProgress(35 + static_cast<int>(std::round(65.0 * it / maxIters)));

                        QVector<double> centroid(n, 0.0);
                        for (int k = 0; k < n; ++k)
                            for (int i = 0; i < n; ++i)
                                centroid[i] += simplex[static_cast<std::size_t>(k)].x[i] / double(n);

                        QVector<double> xr(n);
                        for (int i = 0; i < n; ++i)
                            xr[i] = 2.0 * centroid[i] - simplex.back().x[i];
                        xr = clampVec(xr);
                        const OptEvalMetrics mr = evalCounted(xr);
                        if (ctx.isCancelRequested())
                            return false;

                        if (mr.searchCost < simplex.front().m.searchCost)
                        {
                            QVector<double> xe(n);
                            for (int i = 0; i < n; ++i)
                                xe[i] = centroid[i] + 2.0 * (xr[i] - centroid[i]);
                            xe = clampVec(xe);
                            const OptEvalMetrics me = evalCounted(xe);
                            simplex.back() = (me.searchCost < mr.searchCost) ? Vertex{xe, me} : Vertex{xr, mr};
                        }
                        else if (mr.searchCost < simplex[static_cast<std::size_t>(n - 1)].m.searchCost)
                        {
                            simplex.back() = {xr, mr};
                        }
                        else
                        {
                            QVector<double> xc(n);
                            for (int i = 0; i < n; ++i)
                                xc[i] = centroid[i] + 0.5 * (simplex.back().x[i] - centroid[i]);
                            xc = clampVec(xc);
                            const OptEvalMetrics mc = evalCounted(xc);
                            if (mc.searchCost < simplex.back().m.searchCost)
                            {
                                simplex.back() = {xc, mc};
                            }
                            else
                            {
                                for (std::size_t k = 1; k <= static_cast<std::size_t>(n); ++k)
                                {
                                    if (ctx.isCancelRequested())
                                        return false;
                                    for (int i = 0; i < n; ++i)
                                        simplex[k].x[i] = 0.5 * (simplex[0].x[i] + simplex[k].x[i]);
                                    simplex[k].x = clampVec(simplex[k].x);
                                    simplex[k].m = evalCounted(simplex[k].x);
                                }
                            }
                        }
                        // 完成本轮所有反射、扩张或收缩后再记收敛点，含迭代上限处的新最优解。
                        updateSimplexBest();
                        recordBest(it);
                    }
                }
                else
                {
                    double stepFrac = 0.22;
                    for (int it = 1; it <= maxIters; ++it)
                    {
                        if (ctx.isCancelRequested())
                            return false;
                        const double prevObj = outBestM.searchCost;
                        bool improved = false;
                        for (int i = 0; i < n; ++i)
                        {
                            if (ctx.isCancelRequested())
                                return false;
                            const double delta = stepFrac * (actVars[i].upperBound - actVars[i].lowerBound);
                            for (double dir : {-1.0, 1.0})
                            {
                                QVector<double> cand = outBestParams;
                                cand[i] = std::clamp(outBestParams[i] + dir * delta, actVars[i].lowerBound, actVars[i].upperBound);
                                const OptEvalMetrics mc = evalCounted(cand);
                                if (mc.calculated && mc.searchCost + 1.0e-9 < outBestM.searchCost)
                                {
                                    outBestM = mc;
                                    outBestParams = cand;
                                    improved = true;
                                    break;
                                }
                            }
                        }
                        recordBest(it);
                        ctx.setStage(QStringLiteral("有界坐标搜索迭代 %1/%2 · 当前最优 J*=%3...")
                            .arg(it).arg(maxIters).arg(outBestM.objective, 0, 'g', 4));
                        ctx.setProgress(35 + static_cast<int>(std::round(65.0 * it / maxIters)));
                        if (!improved)
                            stepFrac *= 0.5;
                        if (stepFrac < 0.005 || (improved && std::abs(prevObj - outBestM.searchCost) <= tol))
                            break;
                    }
                }
                ctx.setProgress(100);
                return true;
            }, &wasCancelled);

            barOpt->setVisible(false);
            if (!outHistory.isEmpty())
            {
                st->initMetrics = outInitM;
                st->bestMetrics = outBestM;
                st->bestParams  = outBestParams;
                st->history     = std::move(outHistory);
                if (!outSens.isEmpty())
                {
                    st->sensitivities = std::move(outSens);
                    tornadoChart->setData(st->sensitivities, cmbSensMetric->currentIndex());
                }
                if (!outDoeRows.isEmpty())
                {
                    st->doeRows = std::move(outDoeRows);
                    st->bestDoeIdx = outBestDoeIdx;
                    refreshDoeTable();
                }
                OptimizationResult completed;
                for(const auto& v:st->solvedSettings["variables"].toArray())
                    if(v.toObject()["enabled"].toBool(true))completed.variables.append(v);
                completed.baseline=outInitM;completed.candidate=outBestM;
                completed.initialValues=x0;completed.values=st->bestParams;
                completed.cancelled=wasCancelled;completed.evaluations=evalCnt;
                completed.trials=trials;completed.history=st->history;
                completed.title=cmbObjective->currentText();
                if(outBestM.hasSensor) {
                    completed.curveTitle=studySensor->currentText()+" / "+outBestM.sensorUnit;
                    if(snap.objKind==6 || snap.objKind==7)
                        completed.title=(snap.objKind==6?QString("降低峰值  "):QString("提高下限  "))+completed.curveTitle;
                } else if(outBestM.hasTransmission) completed.curveTitle="传动角 / °";
                completed.modelHash=optimizationModelHash(st->solvedModel);
                completed.settingsHash=optimizationSettingsHash(st->solvedSettings);
                completed.assemblyHash=assemblyAtStart;
                st->result=std::move(completed);
                st->hasBest=st->hasResult=true;
                st->stale=!sameStudy();updateResultInfo();
                btnApplyBest->setEnabled(outBestM.feasible && !st->stale);
                if(!st->stale) {
                    auto saved=m_motionDoc;
                    saveStudy(saved);
                    commitMotionDocument(std::move(saved),"保存寻优结果");
                    st->solvedModel=m_motionDoc.root;
                }
                convChart->setHistory(st->history, spMinGamma->value(),st->bestMetrics.hasTransmission);
                refreshCompareTable();
                syncDualTrajectoryToViewport();

                if(!outBestM.feasible) {
                    const QString reason="未找到满足约束的方案。"+outBestM.issue;
                    lblOptStatus->setText(reason);lblOptStatus->setToolTip(reason);logMessage("[寻优] "+reason);
                    return;
                }
                lblOptStatus->setText(st->stale?"工程已改变，请重新寻优。":wasCancelled?"已中止，保留已完成的候选。":"计算结束，候选方案尚未写回。");
                lblOptStatus->setToolTip(lblOptStatus->text());
            } else {
                lblOptStatus->setText(wasCancelled?"已停止，尚无已完成候选。":"没有完整候选。"+outInitM.issue);
                lblOptStatus->setToolTip(lblOptStatus->text());
            }
        });

        // Parameter values, the current result and the entire set of affected poses form one undo step.
        auto commitCandidate=[this](MotionOcc::NativeMotionDocument next,
                std::shared_ptr<MxGeo::AssemblyPositionSnapshot> positions,const QString& title) {
            if(!positions || !m_host.assemblyDoc) {
                commitMotionDocument(std::move(next),title);return;
            }
            const auto before=m_motionDoc;
            const auto old=std::make_shared<MxGeo::AssemblyPositionSnapshot>(m_host.assemblyDoc->capturePositions());
            auto apply=[this](const MotionOcc::NativeMotionDocument& doc,const MxGeo::AssemblyPositionSnapshot& poses) {
                m_host.assemblyDoc->restorePositions(poses);
                applyMotionDocumentDirect(doc);
                if(m_host.primaryViewport)m_host.primaryViewport->update();
                if(m_host.secondaryViewport)m_host.secondaryViewport->update();
            };
            if(m_host.undoStack) m_host.undoStack->push(title,[=]{apply(next,*positions);},[=]{apply(before,*old);});
            else apply(next,*positions);
        };

        connect(btnApplyBest, &QPushButton::clicked, panel, [=] {
            if(!st->hasBest || !st->bestMetrics.feasible || st->bestParams.empty()) return;
            const auto actVars=collectActiveVars();
            if(!st->hasResult || st->result.applied || !sameStudy() || actVars.size()!=st->bestParams.size()) {
                lblOptStatus->setText("模型或寻优条件已变化，请重新寻优。");btnApplyBest->setEnabled(false);return;
            }
            auto check=captureOptEvalSnapshot();
            MxUi::AsyncTaskOptions options;options.parent=m_host.mainWindow;
            options.title="复算候选方案";options.initialStage="按当前工况全程复算，核对约束和目标…";
            options.cancellable=true;
            OptEvalMetrics verified;
            bool stopped=false;
            const bool checked=MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext& task) {
                verified=evaluateCandidateFromSnapshot(check,actVars,st->bestParams,task.cancelFlag);
                return !task.isCancelRequested();
            },&stopped);
            if(!checked || stopped || !verified.feasible || !sameStudy() ||
               std::abs(verified.objective-st->bestMetrics.objective)>1.e-6*std::max(1.,std::abs(st->bestMetrics.objective))) {
                lblOptStatus->setText(stopped?"已取消复算，原模型未修改。":"复算结果与候选不一致，原模型未修改。"+verified.issue);
                return;
            }
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            for (int i = 0; i < actVars.size() && i < st->bestParams.size(); ++i)
            {
                const auto& v = actVars[i];
                writeEntityNumericField(next, v.collection, v.entityId, v.fieldPath, st->bestParams[i]);
                if (v.linkedEntityId >= 0 && v.linkedEntityId != v.entityId)
                    writeEntityNumericField(next, v.collection, v.linkedEntityId, v.fieldPath, st->bestParams[i]);

            }
            std::shared_ptr<MxGeo::AssemblyPositionSnapshot> placed;
            int changedParts=0;
            st->rollbackAssembly.reset();
            if(MxMotionCore::hasJointPlacements(next) && m_host.assemblyDoc) {
                auto assembly=*m_host.assemblyDoc;
                QString reason;
                if(!MxMotionCore::placeJointParts(assembly,&m_motionDoc,next,reason,&changedParts)) {
                    lblOptStatus->setText(reason);return;
                }
                if(changedParts) {
                    placed=std::make_shared<MxGeo::AssemblyPositionSnapshot>(assembly.capturePositions());
                    st->rollbackAssembly=std::make_shared<MxGeo::AssemblyPositionSnapshot>(m_host.assemblyDoc->capturePositions());
                    st->result.assemblyHash=MxMotionCore::motionAssemblySignature(assembly,next,comboInt(cmbScenario,-1));
                }
            }
            st->rollbackDoc=m_motionDoc;st->hasRollbackSnapshot=true;
            btnRollback->setEnabled(true);
            for(auto& sv:st->vars)
                readEntityNumericField(next,sv.collection,sv.entityId,sv.fieldPath,sv.initialValue);
            st->result.applied=true;
            st->result.modelHash=optimizationModelHash(next.root);
            st->result.settingsHash=optimizationSettingsHash(settings());
            saveStudy(next);
            commitCandidate(std::move(next),placed,QStringLiteral("写回寻优参数与装配位置"));
            updateResultInfo();
            st->appliedModel=m_motionDoc.root;
            btnApplyBest->setEnabled(false);
            lblOptStatus->setText(changedParts?QString("已写回参数并更新 %1 个零件的位置。可整体撤销。").arg(changedParts)
                                  :QString("全程复算通过，已写回参数。可撤销写回。"));
            refreshVarTable();
            logMessage(QStringLiteral("[参数寻优] 已将最优设计参数写回当前三维多体工程"));
        });

        connect(btnRollback, &QPushButton::clicked, panel, [=] {
            if (!st->hasRollbackSnapshot) return;
            if(st->appliedModel!=m_motionDoc.root || st->result.assemblyHash!=layoutHash()) {
                lblOptStatus->setText("写回后模型已修改。请依次撤销后续编辑，以免覆盖新修改。");return;
            }
            commitCandidate(st->rollbackDoc,st->rollbackAssembly,QStringLiteral("撤销写回寻优参数与装配位置"));
            st->hasRollbackSnapshot = false;
            btnRollback->setEnabled(false);
            for (auto& sv : st->vars)
                readEntityNumericField(m_motionDoc, sv.collection, sv.entityId, sv.fieldPath, sv.initialValue);
            refreshVarTable();
            st->result.load(m_motionDoc.root["motionData"].toObject()["designOptimization"].toObject()["result"].toObject());
            st->stale=!sameStudy();updateResultInfo();
            btnApplyBest->setEnabled(!st->stale && st->result.candidate.feasible);
            lblOptStatus->setText("已恢复写回前的参数。");
        });

        if(storedStudy.contains("result") && st->result.load(storedStudy["result"].toObject())) {
            st->hasBest=st->hasResult=true;
            st->initMetrics=st->result.baseline;st->bestMetrics=st->result.candidate;
            st->history=st->result.history;st->bestParams=st->result.values;
            st->solvedModel=m_motionDoc.root;st->solvedSettings=settings();
            st->stale=!sameStudy();
            btnApplyBest->setEnabled(!st->stale && !st->result.applied && st->bestMetrics.feasible);
            convChart->setHistory(st->history,spMinGamma->value(),st->bestMetrics.hasTransmission);
            updateResultInfo();refreshCompareTable();
            lblOptStatus->setText(st->stale?"当前模型已改变。":st->result.applied?"候选方案已写回。":"已载入上次寻优结果。");
            if(initialMode==5) QTimer::singleShot(0,panel,[=]{openReportDialog(5);});
        } else if(storedStudy.contains("result")) {
            lblOptStatus->setText("未能读取上次寻优结果。请检查参数范围并重新寻优。");
        }

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    bool MxMotionWorkbench::buildParameterizedDrivetrainTemplate(int drivetrainKind,
                                                                 const QVector<double>& params,
                                                                 QString* outError)
    {
        if (!m_host.assemblyDoc)
        {
            if (outError)
                *outError = QStringLiteral("装配几何文档尚未初始化");
            return false;
        }

        auto argOr = [&](int idx, double fallback) -> double {
            return (idx >= 0 && idx < params.size()) ? params[idx] : fallback;
        };

        m_animTimer.stop();
        m_hasSolvedResult = false;
        m_resultsByScenario.clear();
        m_inputsByScenario.clear();
        m_host.clearAllMeshes();

        if (drivetrainKind == 2) // 精密行星齿轮减速器总成
        {
            const double inputRpm = argOr(3, 60.0);
            m_host.assemblyDoc->buildPlanetaryGearboxShowcase();
            m_motionDoc = MotionOcc::NativeMotionDocument{};
            MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
            createBodiesOneKey(false);
            createCoaxialJointsOneKey(QStringLiteral("Revolute"));
            const int drvId = createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity"), false);
            if (drvId >= 0)
            {
                QJsonObject drv = m_motionDoc.entity(QStringLiteral("drives"), drvId);
                const double omegaDeg = inputRpm * 6.0;
                drv[QStringLiteral("constantValue")] = omegaDeg;
                drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                upsertMotionEntityLive(QStringLiteral("drives"), drv);
            }
        }
        else if (drivetrainKind == 0 || drivetrainKind == 1)
        {
            m_host.assemblyDoc->clear();
            MotionOcc::NativeMotionDocument doc;
            MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(doc);
            const uint32_t rootId = m_host.assemblyDoc->rootNodeId();
            QString gErr;

            auto upsertFresh = [&](const QString& col, QJsonObject obj) -> int {
                obj[QStringLiteral("id")] = MxMotionCore::MxNextMotionBridge::allocateEntityId(doc, col);
                MotionOcc::completeNativeTypedRecord(obj, col, doc);
                return MxMotionCore::MxNextMotionBridge::upsertEntity(doc, col, obj);
            };

            auto addBoxBody = [&](const QString& name, double dx, double dy, double dz,
                                  const QVector3D& minCorner, const QColor& col, bool isFixed) -> int {
                MxGeo::ParametricPrimitiveSpec sp{MxGeo::PrimitiveKind::Box, dx, dy, dz};
                QMatrix4x4 tr;
                tr.translate(minCorner.x() + 0.5f * float(dx),
                             minCorner.y() + 0.5f * float(dy),
                             minCorner.z());
                const uint32_t nid = m_host.assemblyDoc->createPrimitivePart(rootId, name, sp, tr, col, gErr);
                double massKg = 1.0;
                QVector3D com = minCorner + 0.5f * QVector3D(float(dx), float(dy), float(dz));
                std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
                computeAssignedPartsMassProps({nid}, massKg, com, iner);

                QJsonObject b = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
                b[QStringLiteral("name")]         = name;
                b[QStringLiteral("isFixed")]      = isFixed;
                b[QStringLiteral("mass")]         = std::max(0.05, massKg);
                b[QStringLiteral("centerOfMass")] = makeVec3Json(com);
                b[QStringLiteral("inertia")]      = QJsonArray{iner[0], iner[1], iner[2], iner[3], iner[4], iner[5]};
                const int bid = upsertFresh(QStringLiteral("bodies"), b);
                doc.bodyPartBindings[bid] = QVector<int>{static_cast<int>(nid)};
                return bid;
            };

            auto addCylBody = [&](const QString& name, double radius, double height,
                                  const QVector3D& baseCenter, const QColor& col, bool isFixed) -> int {
                MxGeo::ParametricPrimitiveSpec sp{MxGeo::PrimitiveKind::Cylinder, radius, height, 0.0};
                QMatrix4x4 tr;
                tr.translate(baseCenter);
                const uint32_t nid = m_host.assemblyDoc->createPrimitivePart(rootId, name, sp, tr, col, gErr);
                double massKg = 1.0;
                QVector3D com = baseCenter + QVector3D(0, 0, float(0.5 * height));
                std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
                computeAssignedPartsMassProps({nid}, massKg, com, iner);

                QJsonObject b = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
                b[QStringLiteral("name")]         = name;
                b[QStringLiteral("isFixed")]      = isFixed;
                b[QStringLiteral("mass")]         = std::max(0.05, massKg);
                b[QStringLiteral("centerOfMass")] = makeVec3Json(com);
                b[QStringLiteral("inertia")]      = QJsonArray{iner[0], iner[1], iner[2], iner[3], iner[4], iner[5]};
                const int bid = upsertFresh(QStringLiteral("bodies"), b);
                doc.bodyPartBindings[bid] = QVector<int>{static_cast<int>(nid)};
                return bid;
            };

            auto addJoint = [&](const QString& name, const QString& jType, int actB, int baseB,
                                const QVector3D& orig, const QVector3D& ax) -> int {
                QJsonObject j = buildDefaultEntityObject(QStringLiteral("joints"), jType);
                j[QStringLiteral("name")]         = name;
                j[QStringLiteral("jointType")]    = jType;
                j[QStringLiteral("actionBodyId")] = actB;
                j[QStringLiteral("baseBodyId")]   = baseB;
                j[QStringLiteral("origin")]       = makeVec3Json(orig);
                j[QStringLiteral("axis")]         = makeVec3Json(ax);
                return upsertFresh(QStringLiteral("joints"), j);
            };

            if (drivetrainKind == 0) // 平行轴外啮合齿轮副传动
            {
                const double r1       = std::max(10.0, 0.5 * argOr(0, 60.0));
                const double r2       = std::max(12.0, 0.5 * argOr(1, 150.0));
                const double widthB   = std::max(6.0,  argOr(2, 18.0));
                const double omegaDeg = argOr(3, 180.0);
                const double loadTorq = argOr(4, 0.0);

                const int bHousing = addBoxBody(QStringLiteral("齿轮箱壳体"), r1 + r2 + 70.0, std::max(r1, r2) * 2.0, 12.0,
                                                QVector3D(float(-r1 - 20.0), float(-std::max(r1, r2)), -12.0f), QColor(146, 156, 168), true);
                const int bGear1   = addCylBody(QStringLiteral("主动小齿轮"), r1, widthB, QVector3D(0, 0, 0), QColor(227, 193, 164), false);
                const int bGear2   = addCylBody(QStringLiteral("从动大齿轮"), r2, widthB, QVector3D(float(r1 + r2), 0, 0), QColor(127, 213, 166), false);

                const int j1 = addJoint(QStringLiteral("输入轴旋转副"), QStringLiteral("Revolute"), bGear1, bHousing, QVector3D(0, 0, float(0.5 * widthB)), QVector3D(0, 0, 1));
                const int j2 = addJoint(QStringLiteral("输出轴旋转副"), QStringLiteral("Revolute"), bGear2, bHousing, QVector3D(float(r1 + r2), 0, float(0.5 * widthB)), QVector3D(0, 0, 1));

                QJsonObject cp = buildDefaultEntityObject(QStringLiteral("couplings"), QStringLiteral("Gear"));
                cp[QStringLiteral("name")]          = QStringLiteral("外啮合齿轮副耦合");
                cp[QStringLiteral("couplingType")]  = QStringLiteral("Gear");
                cp[QStringLiteral("firstJointId")]  = j1;
                cp[QStringLiteral("secondJointId")] = j2;
                cp[QStringLiteral("joint1Id")]      = j1;
                cp[QStringLiteral("joint2Id")]      = j2;
                cp[QStringLiteral("gearRatio")]     = (r1 / r2);
                cp[QStringLiteral("ratio")]         = (r1 / r2);
                upsertFresh(QStringLiteral("couplings"), cp);

                QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                drv[QStringLiteral("name")]          = QStringLiteral("小齿轮输入转速");
                drv[QStringLiteral("targetJointId")] = j1;
                drv[QStringLiteral("constantValue")] = omegaDeg;
                drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                upsertFresh(QStringLiteral("drives"), drv);

                if (std::abs(loadTorq) > 1.0e-9)
                {
                    QJsonObject tq = buildDefaultEntityObject(QStringLiteral("vectorForces"), QStringLiteral("Torque"));
                    tq[QStringLiteral("name")]        = QStringLiteral("输出轴工作负载矩");
                    tq[QStringLiteral("loadType")]    = QStringLiteral("Torque");
                    tq[QStringLiteral("bodyId")]      = bGear2;
                    tq[QStringLiteral("actionPoint")] = makeVec3Json(r1 + r2, 0.0, 0.5 * widthB);
                    tq[QStringLiteral("direction")]   = makeVec3Json(0.0, 0.0, 1.0);
                    tq[QStringLiteral("magnitude")]   = loadTorq;
                    upsertFresh(QStringLiteral("vectorForces"), tq);
                }
            }
            else // drivetrainKind == 1: 齿轮齿条直线转换传动
            {
                const double rPinion  = std::max(10.0, 0.5 * argOr(0, 60.0));
                const double L2       = std::max(60.0, argOr(1, 150.0));
                const double widthB   = std::max(6.0,  argOr(2, 16.0));
                const double omegaDeg = argOr(3, 180.0);
                const double loadN    = argOr(4, 0.0);

                const int bBase   = addBoxBody(QStringLiteral("齿条导轨机架"), L2 * 2.0, 30.0, 12.0, QVector3D(float(-L2), -25.0f, -12.0f), QColor(146, 156, 168), true);
                const int bPinion = addCylBody(QStringLiteral("驱动齿轮"), rPinion, widthB, QVector3D(0, float(rPinion), 0), QColor(227, 193, 164), false);
                const int bRack   = addBoxBody(QStringLiteral("直线齿条"), L2 * 1.5, widthB, widthB, QVector3D(float(-0.75 * L2), float(-widthB), 0.0f), QColor(127, 213, 166), false);

                const int j1 = addJoint(QStringLiteral("齿轮旋转副"), QStringLiteral("Revolute"),      bPinion, bBase, QVector3D(0, float(rPinion), float(0.5 * widthB)), QVector3D(0, 0, 1));
                const int j2 = addJoint(QStringLiteral("齿条移动副"), QStringLiteral("Translational"), bRack,   bBase, QVector3D(0, float(-0.5 * widthB), float(0.5 * widthB)), QVector3D(1, 0, 0));

                QJsonObject cp = buildDefaultEntityObject(QStringLiteral("couplings"), QStringLiteral("GearRack"));
                cp[QStringLiteral("name")]          = QStringLiteral("齿轮齿条啮合副");
                cp[QStringLiteral("couplingType")]  = QStringLiteral("GearRack");
                cp[QStringLiteral("firstJointId")]  = j1;
                cp[QStringLiteral("secondJointId")] = j2;
                cp[QStringLiteral("joint1Id")]      = j1;
                cp[QStringLiteral("joint2Id")]      = j2;
                cp[QStringLiteral("radius")]        = rPinion;
                cp[QStringLiteral("ratio")]         = rPinion * 3.14159265358979323846 / 180.0;
                upsertFresh(QStringLiteral("couplings"), cp);

                QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                drv[QStringLiteral("name")]          = QStringLiteral("齿轮驱动转速");
                drv[QStringLiteral("targetJointId")] = j1;
                drv[QStringLiteral("constantValue")] = omegaDeg;
                drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                upsertFresh(QStringLiteral("drives"), drv);

                if (std::abs(loadN) > 1.0e-9)
                {
                    QJsonObject fc = buildDefaultEntityObject(QStringLiteral("vectorForces"), QStringLiteral("Force"));
                    fc[QStringLiteral("name")]        = QStringLiteral("齿条轴向负载");
                    fc[QStringLiteral("loadType")]    = QStringLiteral("Force");
                    fc[QStringLiteral("bodyId")]      = bRack;
                    fc[QStringLiteral("actionPoint")] = makeVec3Json(0.0, -0.5 * widthB, 0.5 * widthB);
                    fc[QStringLiteral("direction")]   = makeVec3Json(1.0, 0.0, 0.0);
                    fc[QStringLiteral("magnitude")]   = loadN;
                    upsertFresh(QStringLiteral("vectorForces"), fc);
                }
            }

            QJsonObject scen = buildDefaultEntityObject(QStringLiteral("scenarios"), QStringLiteral("Dynamic"));
            scen[QStringLiteral("id")]       = 0;
            scen[QStringLiteral("name")]     = QStringLiteral("传动标准仿真方案");
            scen[QStringLiteral("endTime")]  = 0.4;
            scen[QStringLiteral("stepSize")] = 0.008;
            MotionOcc::completeNativeTypedRecord(scen, QStringLiteral("scenarios"), doc);
            MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("scenarios"), scen);

            commitMotionDocument(std::move(doc), QStringLiteral("生成参数化传动总成"));
        }
        else
        {
            if (outError)
                *outError = QStringLiteral("未知传动模板类型：%1").arg(drivetrainKind);
            return false;
        }

        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(*m_host.assemblyDoc);
        if (m_host.primaryViewport)
        {
            m_host.primaryViewport->renderSettings().showFiniteElementMesh = false;
            m_host.primaryViewport->fitAll();
        }
        if (m_host.secondaryViewport)
        {
            m_host.secondaryViewport->renderSettings().showFiniteElementMesh = false;
            m_host.secondaryViewport->fitAll();
        }
        MxRender::MxBgfxContext::instance().requestFrame();
        if (m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();
        syncViewportSymbolsAndPostFrame();
        return true;
    }

    // =========================================================================
    // 3. 参数化机构与精密传动模板库 + 多体模型库保存与复用面板
    // =========================================================================
    void MxMotionWorkbench::openTemplateLibraryPanel(int category)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("标准机构模板与模型库"), false);
        panel->setObjectName(QStringLiteral("mMotionTemplateLibraryPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // -------------------- 1. 参数化机构与精密传动模板 --------------------
        auto* foldTpl = new MechMainWindow::FoldSection(QStringLiteral("参数化机构与精密传动模板"), panel->bodyWidget());
        auto* cmbTpl = makeCompactCombo(foldTpl);
        cmbTpl->setObjectName(QStringLiteral("mxTemplateKindCombo"));
        cmbTpl->addItem(QStringLiteral("1. 平面铰链四杆机构 · 曲柄摇杆"));
        cmbTpl->addItem(QStringLiteral("2. 曲柄滑块往复活塞机构 · 含复位弹簧"));
        cmbTpl->addItem(QStringLiteral("3. 平行轴外啮合齿轮副传动"));
        cmbTpl->addItem(QStringLiteral("4. 齿轮齿条直线转换传动机构"));
        cmbTpl->addItem(QStringLiteral("5. 行星齿轮减速器总成 · 刚柔耦合标杆"));
        cmbTpl->addItem(QStringLiteral("6. 电液伺服油缸驱动摆臂多物理场回路"));
        cmbTpl->setCurrentIndex(std::clamp(category, 0, 5));
        foldTpl->addRow(QStringLiteral("模板类型:"), cmbTpl);

        std::array<PanelLabel*, 5> paramLabels{};
        std::array<MxFunctions::mCalcLineEdit*, 5> paramEdits{};
        for (int i = 0; i < 5; ++i)
        {
            paramLabels[static_cast<std::size_t>(i)] = new PanelLabel(QStringLiteral("参数 %1:").arg(i + 1), foldTpl);
            auto* ed = makeCalcEdit(0.0, QString(), false, foldTpl);
            ed->setMinimumWidth(48);
            ed->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            paramEdits[static_cast<std::size_t>(i)] = ed;
            foldTpl->addRow(paramLabels[static_cast<std::size_t>(i)], ed);
        }

        auto* lblGrashof = new QLabel(foldTpl);
        lblGrashof->setObjectName(QStringLiteral("mxTemplateGrashofLbl"));
        lblGrashof->setWordWrap(true);
        foldTpl->addRow(lblGrashof);

        auto* btnGen = new QPushButton(QStringLiteral("一键生成参数化模型"), foldTpl);
        btnGen->setObjectName(QStringLiteral("mxTemplateGenerateBtn"));
        btnGen->setToolTip(QStringLiteral("按当前输入参数自动构建三维几何装配、运动体、运动副与驱动激励"));
        styleCompactDesignButton(btnGen, true, 64);
        foldTpl->addRow(btnGen);
        panel->addSection(foldTpl);

        // -------------------- 2. 多体模型库保存与复用 --------------------
        auto* foldLib = new MechMainWindow::FoldSection(QStringLiteral("多体模型库保存与复用"), panel->bodyWidget());

        auto* saveRow = new QWidget(foldLib);
        auto* saveLay = new QHBoxLayout(saveRow);
        saveLay->setContentsMargins(0, 0, 0, 0);
        saveLay->setSpacing(4);
        auto* btnSaveLib    = new QPushButton(QStringLiteral("存入模型库"), saveRow);
        auto* btnRefreshLib = new QPushButton(QStringLiteral("刷新库"), saveRow);
        btnSaveLib->setToolTip(QStringLiteral("将当前多体工程模型归档保存至本地模型库目录"));
        btnRefreshLib->setToolTip(QStringLiteral("重新扫描本地模型库与内置示例目录刷新列表"));
        styleCompactDesignButton(btnSaveLib, true, 52);
        styleCompactDesignButton(btnRefreshLib, false, 42);
        saveLay->addWidget(btnSaveLib, 2);
        saveLay->addWidget(btnRefreshLib, 1);
        foldLib->addRow(saveRow);

        auto* listLib = new QListWidget(foldLib);
        listLib->setObjectName(QStringLiteral("mxModelLibraryList"));
        listLib->setMinimumHeight(96);
        listLib->setMaximumHeight(160);
        listLib->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        listLib->setStyleSheet(QStringLiteral(
            "QListWidget { background-color:%1; color:%2; border:1px solid %3; padding:2px; }"
            "QListWidget::item { min-height:22px; padding:1px 4px; }"
            "QListWidget::item:selected { background-color:%4; color:%2; }")
            .arg(MxFunctions::UiPalette::surfaceHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex(),
                 MxFunctions::UiPalette::selectedHex()));
        foldLib->addRow(listLib);

        auto* loadRow = new QWidget(foldLib);
        auto* loadLay = new QHBoxLayout(loadRow);
        loadLay->setContentsMargins(0, 0, 0, 0);
        loadLay->setSpacing(4);
        auto* btnLoadLib   = new QPushButton(QStringLiteral("加载选中模型"), loadRow);
        auto* btnBrowseLib = new QPushButton(QStringLiteral("浏览文件…"), loadRow);
        btnLoadLib->setToolTip(QStringLiteral("载入模型库列表中当前选中的多体模型"));
        btnBrowseLib->setToolTip(QStringLiteral("从磁盘浏览选择外部 .motion.json、.mxmotion 或 .zip 模型文件并载入"));
        styleCompactDesignButton(btnLoadLib, true, 56);
        styleCompactDesignButton(btnBrowseLib, false, 48);
        loadLay->addWidget(btnLoadLib, 2);
        loadLay->addWidget(btnBrowseLib, 1);
        foldLib->addRow(loadRow);
        panel->addSection(foldLib);

        auto resolveLibraryDir = []() -> QString {
            const QString dir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/ModelLibrary")).absolutePath();
            QDir().mkpath(dir);
            return dir;
        };

        auto refreshLibraryList = [=] {
            listLib->clear();
            const QString appDir = QCoreApplication::applicationDirPath();
            const QStringList searchDirs{
                resolveLibraryDir(),
                QDir(appDir + QStringLiteral("/../docs/examples")).absolutePath(),
                QDir(appDir + QStringLiteral("/../../docs/examples")).absolutePath(),
                QStringLiteral("E:/codex/UG/mxmotion/docs/examples")
            };
            QSet<QString> seen;
            for (const QString& d : searchDirs)
            {
                QDir dir(d);
                if (!dir.exists()) continue;
                const QFileInfoList files = dir.entryInfoList(
                    {QStringLiteral("*.motion.json"), QStringLiteral("*.mxmotion")},
                    QDir::Files | QDir::Readable, QDir::Time);
                for (const QFileInfo& fi : files)
                {
                    const QString canon = fi.canonicalFilePath();
                    if (canon.isEmpty() || seen.contains(canon)) continue;
                    seen.insert(canon);
                    QString disp = fi.fileName();
                    if (disp.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                        disp.chop(12);
                    else if (disp.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
                        disp.chop(9);
                    auto* it = new QListWidgetItem(disp, listLib);
                    it->setData(Qt::UserRole, fi.absoluteFilePath());
                    it->setToolTip(QDir::toNativeSeparators(fi.absoluteFilePath()));
                }
            }
        };

        auto updateGrashofCheck = [=] {
            if (cmbTpl->currentIndex() != 0)
            {
                foldTpl->setRowVisible(lblGrashof, false);
                foldTpl->refreshLayout();
                return;
            }
            foldTpl->setRowVisible(lblGrashof, true);
            const double L1 = std::max(1.0, paramEdits[0]->value());
            const double L2 = std::max(1.0, paramEdits[1]->value());
            const double L3 = std::max(1.0, paramEdits[2]->value());
            const double L0 = std::max(1.0, paramEdits[3]->value());
            const double diag = std::hypot(L0, L1);
            const bool closed = (L2 + L3 >= diag - 1.0e-3) && (std::abs(L2 - L3) <= diag + 1.0e-3);
            const double s = std::min({L1, L2, L3, L0});
            const double l = std::max({L1, L2, L3, L0});
            const double pq = (L1 + L2 + L3 + L0) - s - l;
            const bool grashof = (s + l <= pq + 1.0e-6);

            if (!closed)
            {
                lblGrashof->setText(QStringLiteral("装配校核: 当前杆长无法闭合，需满足闭合不等式约束"));
                lblGrashof->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(220,38,38,16); border:1px solid rgba(220,38,38,85); border-radius:3px; padding:3px 6px; ")
                    .arg(MxFunctions::UiPalette::error().name()));
            }
            else if (grashof)
            {
                lblGrashof->setText(QStringLiteral("Grashof 判据通过: s+l=%1 ≤ p+q=%2 mm，曲柄可 360° 连续整周回转")
                    .arg(s + l, 0, 'f', 1).arg(pq, 0, 'f', 1));
                lblGrashof->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(22,163,74,16); border:1px solid rgba(22,163,74,85); border-radius:3px; padding:3px 6px; ")
                    .arg(MxFunctions::UiPalette::success().name()));
            }
            else
            {
                lblGrashof->setText(QStringLiteral("双摇杆构型: s+l=%1 > p+q=%2 mm，初始装配闭合，受限于摆动行程")
                    .arg(s + l, 0, 'f', 1).arg(pq, 0, 'f', 1));
                lblGrashof->setStyleSheet(QStringLiteral(
                    "color:%1; background:rgba(217,119,6,16); border:1px solid rgba(217,119,6,85); border-radius:3px; padding:3px 6px; ")
                    .arg(MxFunctions::UiPalette::warning().name()));
            }
            foldTpl->refreshLayout();
        };

        auto refreshTemplateFields = [=](int kind) {
            struct RowSpec { QString lbl; double val; QString unit; bool nonNeg; };
            std::array<RowSpec, 5> rows;
            QString desc;
            QString defSaveName;

            if (kind == 0)
            {
                rows = {{
                    {QStringLiteral("曲柄长 L1:"), 60.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("连杆长 L2:"), 150.0, QStringLiteral("mm"),  true},
                    {QStringLiteral("摇杆长 L3:"), 60.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("机架距 L0:"), 150.0, QStringLiteral("mm"),  true},
                    {QStringLiteral("驱动角速:"),  180.0, QStringLiteral("°/s"), false}
                }};
                desc = QStringLiteral("拓扑构成：4 构件含机架支座、主动曲柄、传动连杆与从动摇杆，4 无冗余空间运动副含 2 旋转副、1 球面副与 1 圆柱副，1 恒速驱动与 1 连杆中点轨迹测点。");
                defSaveName = QStringLiteral("平面铰链四杆机构");
            }
            else if (kind == 1)
            {
                rows = {{
                    {QStringLiteral("曲柄半径 R:"), 60.0,  QStringLiteral("mm"),     true},
                    {QStringLiteral("连杆长度 L:"), 150.0, QStringLiteral("mm"),     true},
                    {QStringLiteral("驱动角速:"),   180.0, QStringLiteral("°/s"),    false},
                    {QStringLiteral("弹簧刚度 K:"), 18.0,  QStringLiteral("N/mm"),   true},
                    {QStringLiteral("弹簧阻尼 C:"), 0.4,   QStringLiteral("N·s/mm"), true}
                }};
                desc = QStringLiteral("拓扑构成：导轨机架、主动曲柄、活塞连杆与往复滑块，配旋转副、球面副与直线移动副，内置滑块缓冲复位弹簧阻尼器。");
                defSaveName = QStringLiteral("曲柄滑块往复活塞机构");
            }
            else if (kind == 2)
            {
                rows = {{
                    {QStringLiteral("小轮节圆直径:"), 60.0,  QStringLiteral("mm"),   true},
                    {QStringLiteral("大轮节圆直径:"), 150.0, QStringLiteral("mm"),   true},
                    {QStringLiteral("齿宽厚度 B:"),   18.0,  QStringLiteral("mm"),   true},
                    {QStringLiteral("输入角速度:"),   180.0, QStringLiteral("°/s"),  false},
                    {QStringLiteral("输出负载矩:"),   0.0,   QStringLiteral("N·mm"), false}
                }};
                desc = QStringLiteral("拓扑构成：齿轮箱壳体、主动小齿轮与从动大齿轮，自动装配双轴旋转副、精确传动比齿轮副耦合及输入轴转速激励。");
                defSaveName = QStringLiteral("平行轴外啮合齿轮副");
            }
            else if (kind == 3)
            {
                rows = {{
                    {QStringLiteral("齿轮节圆直径:"), 60.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("齿条导程长度:"), 150.0, QStringLiteral("mm"),  true},
                    {QStringLiteral("齿轮齿条宽度:"), 16.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("驱动角速度:"),   180.0, QStringLiteral("°/s"), false},
                    {QStringLiteral("齿条轴向负载:"), 0.0,   QStringLiteral("N"),   false}
                }};
                desc = QStringLiteral("拓扑构成：齿条导轨机架、驱动小齿轮与直线运动齿条，自动配置旋转-移动齿轮齿条啮合副耦合与驱动激励。");
                defSaveName = QStringLiteral("齿轮齿条直线传动机构");
            }
            else if (kind == 4)
            {
                rows = {{
                    {QStringLiteral("太阳轮齿数:"),   18.0,   QString(),              true},
                    {QStringLiteral("行星轮齿数:"),   27.0,   QString(),              true},
                    {QStringLiteral("法向模数 m:"),   2.0,    QStringLiteral("mm"),   true},
                    {QStringLiteral("输入转速:"),     60.0,   QStringLiteral("rpm"),  false},
                    {QStringLiteral("负载力矩:"),     -500.0, QStringLiteral("N·mm"), false}
                }};
                desc = QStringLiteral("拓扑构成：完整三维行星齿轮减速器总成，含箱体、太阳轮、行星轮组、行星架及紧固螺栓组，一键同轴识别轴承旋转副与输入驱动。");
                defSaveName = QStringLiteral("行星齿轮减速器总成");
            }
            else
            {
                rows = {{
                    {QStringLiteral("油缸缸径 D:"),   32.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("摆臂长度 L:"),   150.0, QStringLiteral("mm"),  true},
                    {QStringLiteral("活塞杆径 d:"),   18.0,  QStringLiteral("mm"),  true},
                    {QStringLiteral("泵源压力 P:"),   16.0,  QStringLiteral("MPa"), true},
                    {QStringLiteral("阀芯开度指令:"), 0.85,  QString(),             false}
                }};
                desc = QStringLiteral("拓扑构成：液压支座机架、负载摆臂及主铰旋转副，耦合恒压泵源、回油箱、A/B 腔室节点、四通比例换向阀与双作用液压缸回路。");
                defSaveName = QStringLiteral("电液伺服油缸驱动摆臂");
            }

            for (std::size_t i = 0; i < 5; ++i)
            {
                paramLabels[i]->setText(rows[i].lbl);
                paramEdits[i]->setNonNegative(rows[i].nonNeg);
                paramEdits[i]->setUnit(rows[i].unit);
                paramEdits[i]->setValue(rows[i].val);
            }
            cmbTpl->setToolTip(desc);
            if (kind >= 0 && kind < cmbTpl->count())
                cmbTpl->setItemData(kind, desc, Qt::ToolTipRole);
            cmbTpl->setProperty("libraryEntryTitle", defSaveName);
            updateGrashofCheck();
        };

        refreshTemplateFields(cmbTpl->currentIndex());
        refreshLibraryList();

        connect(cmbTpl, qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshTemplateFields);
        for (int i = 0; i < 4; ++i)
        {
            connect(paramEdits[static_cast<std::size_t>(i)], &QLineEdit::textChanged, panel, [=](const QString&) {
                if (cmbTpl->currentIndex() == 0)
                    updateGrashofCheck();
            });
        }

        connect(btnGen, &QPushButton::clicked, panel, [=] {
            if (!m_host.assemblyDoc)
                return;
            const int kind = cmbTpl->currentIndex();
            const double p0 = paramEdits[0]->value();
            const double p1 = paramEdits[1]->value();
            const double p2 = paramEdits[2]->value();
            const double p3 = paramEdits[3]->value();
            const double p4 = paramEdits[4]->value();

            m_animTimer.stop();
            m_hasSolvedResult = false;
            m_resultsByScenario.clear();
            m_host.clearAllMeshes();

            if (kind == 4)
            {
                m_host.assemblyDoc->buildPlanetaryGearboxShowcase();
                m_motionDoc = MotionOcc::NativeMotionDocument{};
                MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
                createBodiesOneKey(false);
                createCoaxialJointsOneKey(QStringLiteral("Revolute"));
                const int drvId = createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity"), false);
                if (drvId >= 0)
                {
                    QJsonObject drv = m_motionDoc.entity(QStringLiteral("drives"), drvId);
                    const double omegaDeg = p3 * 6.0;
                    drv[QStringLiteral("constantValue")] = omegaDeg;
                    drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                    upsertMotionEntityLive(QStringLiteral("drives"), drv);
                }
            }
            else
            {
                m_host.assemblyDoc->clear();
                MotionOcc::NativeMotionDocument doc;
                MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(doc);
                const uint32_t rootId = m_host.assemblyDoc->rootNodeId();
                QString gErr;

                auto upsertFresh = [&](const QString& col, QJsonObject obj) -> int {
                    obj[QStringLiteral("id")] = MxMotionCore::MxNextMotionBridge::allocateEntityId(doc, col);
                    MotionOcc::completeNativeTypedRecord(obj, col, doc);
                    return MxMotionCore::MxNextMotionBridge::upsertEntity(doc, col, obj);
                };

                auto addBoxBody = [&](const QString& name, double dx, double dy, double dz,
                                      const QVector3D& minCorner, const QColor& col, bool isFixed) -> int {
                    MxGeo::ParametricPrimitiveSpec sp{MxGeo::PrimitiveKind::Box, dx, dy, dz};
                    QMatrix4x4 tr;
                    tr.translate(minCorner.x() + 0.5f * float(dx),
                                 minCorner.y() + 0.5f * float(dy),
                                 minCorner.z());
                    const uint32_t nid = m_host.assemblyDoc->createPrimitivePart(rootId, name, sp, tr, col, gErr);
                    double massKg = 1.0;
                    QVector3D com = minCorner + 0.5f * QVector3D(float(dx), float(dy), float(dz));
                    std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
                    computeAssignedPartsMassProps({nid}, massKg, com, iner);

                    QJsonObject b = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
                    b[QStringLiteral("name")] = name;
                    b[QStringLiteral("isFixed")] = isFixed;
                    b[QStringLiteral("mass")] = std::max(0.05, massKg);
                    b[QStringLiteral("centerOfMass")] = makeVec3Json(com);
                    b[QStringLiteral("inertia")] = QJsonArray{iner[0], iner[1], iner[2], iner[3], iner[4], iner[5]};
                    const int bid = upsertFresh(QStringLiteral("bodies"), b);
                    doc.bodyPartBindings[bid] = QVector<int>{static_cast<int>(nid)};
                    return bid;
                };

                auto addCylBody = [&](const QString& name, double radius, double height,
                                      const QVector3D& baseCenter, const QColor& col, bool isFixed) -> int {
                    MxGeo::ParametricPrimitiveSpec sp{MxGeo::PrimitiveKind::Cylinder, radius, height, 0.0};
                    QMatrix4x4 tr;
                    tr.translate(baseCenter);
                    const uint32_t nid = m_host.assemblyDoc->createPrimitivePart(rootId, name, sp, tr, col, gErr);
                    double massKg = 1.0;
                    QVector3D com = baseCenter + QVector3D(0, 0, float(0.5 * height));
                    std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
                    computeAssignedPartsMassProps({nid}, massKg, com, iner);

                    QJsonObject b = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
                    b[QStringLiteral("name")] = name;
                    b[QStringLiteral("isFixed")] = isFixed;
                    b[QStringLiteral("mass")] = std::max(0.05, massKg);
                    b[QStringLiteral("centerOfMass")] = makeVec3Json(com);
                    b[QStringLiteral("inertia")] = QJsonArray{iner[0], iner[1], iner[2], iner[3], iner[4], iner[5]};
                    const int bid = upsertFresh(QStringLiteral("bodies"), b);
                    doc.bodyPartBindings[bid] = QVector<int>{static_cast<int>(nid)};
                    return bid;
                };

                auto addJoint = [&](const QString& name, const QString& jType, int actB, int baseB,
                                    const QVector3D& orig, const QVector3D& ax) -> int {
                    QJsonObject j = buildDefaultEntityObject(QStringLiteral("joints"), jType);
                    j[QStringLiteral("name")]         = name;
                    j[QStringLiteral("jointType")]    = jType;
                    j[QStringLiteral("actionBodyId")] = actB;
                    j[QStringLiteral("baseBodyId")]   = baseB;
                    j[QStringLiteral("origin")]       = makeVec3Json(orig);
                    j[QStringLiteral("axis")]         = makeVec3Json(ax);
                    return upsertFresh(QStringLiteral("joints"), j);
                };

                if (kind == 0) // 平面铰链四杆机构 (4 bodies, 4 joints, 1 drive, 1 marker)
                {
                    const double L1 = std::max(15.0, p0);
                    const double L2 = std::max(20.0, p1);
                    const double L3 = std::max(15.0, p2);
                    const double L0 = std::max(20.0, p3);
                    const double omegaDeg = p4;

                    double xB = L0;
                    double yB = L1;
                    if (std::abs(L3 - L1) > 1.0e-3 || std::abs(L0 - L2) > 1.0e-3)
                    {
                        // 曲柄初始竖直 A=(0, L1)，支座 O4=(L0, 0)，精确求两圆上交点 B=(xB, yB)
                        const double dx = L0;
                        const double dy = -L1;
                        const double d = std::max(1.0e-3, std::hypot(dx, dy));
                        const double a = (L2 * L2 - L3 * L3 + d * d) / (2.0 * d);
                        const double h = std::sqrt(std::max(0.0, L2 * L2 - a * a));
                        const double xm = (a / d) * dx;
                        const double ym = L1 + (a / d) * dy;
                        const double rx = (-dy / d) * h;
                        const double ry = (dx / d) * h;
                        xB = xm + rx;
                        yB = ym + ry;
                        if (yB < 0.0)
                        {
                            xB = xm - rx;
                            yB = ym - ry;
                        }
                    }

                    const int bGround  = addBoxBody(QStringLiteral("机架支座"), L0 + 40.0, 18.0, 14.0,
                                                    QVector3D(-20.0f, -9.0f, -14.0f), QColor(118, 128, 142), true);
                    const int bCrank   = addBoxBody(QStringLiteral("主动曲柄"), 14.0, L1, 10.0,
                                                    QVector3D(-7.0f, 0.0f, 2.0f), QColor(224, 96, 68), false);
                    const int bCoupler = addBoxBody(QStringLiteral("传动连杆"), std::max(20.0, std::abs(xB)), 14.0, 10.0,
                                                    QVector3D(float(std::min(0.0, xB)), float(0.5 * (L1 + yB) - 7.0), 14.0f),
                                                    QColor(56, 142, 232), false);
                    const int bRocker  = addBoxBody(QStringLiteral("从动摇杆"), 14.0, std::max(15.0, std::abs(yB)), 10.0,
                                                    QVector3D(float(0.5 * (L0 + xB) - 7.0), float(std::min(0.0, yB)), 2.0f),
                                                    QColor(64, 176, 112), false);

                    const int j1 = addJoint(QStringLiteral("曲柄支座旋转副"), QStringLiteral("Revolute"),    bCrank,   bGround, QVector3D(0, 0, 6),                 QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("曲柄连杆铰接副"),                QStringLiteral("Revolute"),    bCoupler, bCrank,  QVector3D(0, float(L1), 12),        QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("连杆摇杆球铰副"),                QStringLiteral("Spherical"),   bCoupler, bRocker, QVector3D(float(xB), float(yB), 12), QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("摇杆支座圆柱副"),                QStringLiteral("Cylindrical"), bRocker,  bGround, QVector3D(float(L0), 0, 6),         QVector3D(0, 0, 1));

                    QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                    drv[QStringLiteral("name")]          = QStringLiteral("曲柄恒速输入驱动");
                    drv[QStringLiteral("targetJointId")] = j1;
                    drv[QStringLiteral("constantValue")] = omegaDeg;
                    drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                    upsertFresh(QStringLiteral("drives"), drv);

                    QJsonObject mk = buildDefaultEntityObject(QStringLiteral("markers"), QString());
                    mk[QStringLiteral("name")]          = QStringLiteral("连杆中点轨迹测点");
                    mk[QStringLiteral("bodyId")]        = bCoupler;
                    mk[QStringLiteral("localPosition")] = makeVec3Json(0.5 * xB, 0.5 * (L1 + yB), 18.0);
                    upsertFresh(QStringLiteral("markers"), mk);
                }
                else if (kind == 1) // 曲柄滑块机构
                {
                    const double L1 = std::max(15.0, p0);
                    const double L2 = std::max(L1 * 1.3, p1);
                    const double omegaDeg = p2;
                    const double kStiff   = std::max(0.0, p3);
                    const double cDamp    = std::max(0.0, p4);
                    const double xSlider  = std::sqrt(std::max(100.0, L2 * L2 - L1 * L1));

                    const int bBase   = addBoxBody(QStringLiteral("导轨机架"), L2 + L1 + 60.0, 20.0, 12.0, QVector3D(-20.0f, -10.0f, -12.0f), QColor(118, 128, 142), true);
                    const int bCrank  = addBoxBody(QStringLiteral("主动曲柄"), 14.0, L1, 10.0, QVector3D(-7.0f, 0.0f, 2.0f), QColor(224, 96, 68), false);
                    const int bRod    = addBoxBody(QStringLiteral("活塞连杆"), float(xSlider), 12.0, 10.0, QVector3D(0.0f, float(0.5 * L1 - 6.0), 14.0f), QColor(56, 142, 232), false);
                    const int bSlider = addBoxBody(QStringLiteral("往复滑块"), 32.0, 24.0, 18.0, QVector3D(float(xSlider - 16.0), -12.0f, 0.0f), QColor(232, 166, 48), false);

                    const int j1 = addJoint(QStringLiteral("主轴旋转副"), QStringLiteral("Revolute"), bCrank, bBase, QVector3D(0, 0, 6), QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("曲柄销旋转副"), QStringLiteral("Revolute"),      bRod,    bCrank,  QVector3D(0, float(L1), 12),      QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("活塞销球面副"), QStringLiteral("Spherical"),     bRod,    bSlider, QVector3D(float(xSlider), 0, 12), QVector3D(0, 0, 1));
                    addJoint(QStringLiteral("滑块导轨移动副"), QStringLiteral("Translational"), bSlider, bBase,   QVector3D(float(xSlider), 0, 6),  QVector3D(1, 0, 0));

                    QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                    drv[QStringLiteral("name")]          = QStringLiteral("曲柄转速驱动");
                    drv[QStringLiteral("targetJointId")] = j1;
                    drv[QStringLiteral("constantValue")] = omegaDeg;
                    drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                    upsertFresh(QStringLiteral("drives"), drv);

                    QJsonObject sp = buildDefaultEntityObject(QStringLiteral("springs"), QStringLiteral("BodyPoint"));
                    sp[QStringLiteral("name")]      = QStringLiteral("滑块缓冲复位弹簧");
                    sp[QStringLiteral("bodyIId")]   = bSlider;
                    sp[QStringLiteral("bodyJId")]   = bBase;
                    sp[QStringLiteral("localI")]    = makeVec3Json(xSlider + 16.0, 0.0, 9.0);
                    sp[QStringLiteral("localJ")]    = makeVec3Json(xSlider + 66.0, 0.0, 9.0);
                    sp[QStringLiteral("freeValue")] = 50.0;
                    sp[QStringLiteral("stiffness")] = kStiff;
                    sp[QStringLiteral("damping")]   = cDamp;
                    upsertFresh(QStringLiteral("springs"), sp);
                }
                else if (kind == 2) // 平行轴齿轮副传动
                {
                    const double r1       = std::max(10.0, 0.5 * p0);
                    const double r2       = std::max(12.0, 0.5 * p1);
                    const double widthB   = std::max(6.0, p2);
                    const double omegaDeg = p3;
                    const double loadTorq = p4;

                    const int bHousing = addBoxBody(QStringLiteral("齿轮箱壳体"), r1 + r2 + 70.0, std::max(r1, r2) * 2.0, 12.0,
                                                    QVector3D(float(-r1 - 20.0), float(-std::max(r1, r2)), -12.0f), QColor(146, 156, 168), true);
                    const int bGear1   = addCylBody(QStringLiteral("主动小齿轮"), r1, widthB, QVector3D(0, 0, 0), QColor(227, 193, 164), false);
                    const int bGear2   = addCylBody(QStringLiteral("从动大齿轮"), r2, widthB, QVector3D(float(r1 + r2), 0, 0), QColor(127, 213, 166), false);

                    const int j1 = addJoint(QStringLiteral("输入轴旋转副"), QStringLiteral("Revolute"), bGear1, bHousing, QVector3D(0, 0, float(0.5 * widthB)), QVector3D(0, 0, 1));
                    const int j2 = addJoint(QStringLiteral("输出轴旋转副"), QStringLiteral("Revolute"), bGear2, bHousing, QVector3D(float(r1 + r2), 0, float(0.5 * widthB)), QVector3D(0, 0, 1));

                    QJsonObject cp = buildDefaultEntityObject(QStringLiteral("couplings"), QStringLiteral("Gear"));
                    cp[QStringLiteral("name")]          = QStringLiteral("外啮合齿轮副耦合");
                    cp[QStringLiteral("couplingType")]  = QStringLiteral("Gear");
                    cp[QStringLiteral("firstJointId")]  = j1;
                    cp[QStringLiteral("secondJointId")] = j2;
                    cp[QStringLiteral("joint1Id")]      = j1;
                    cp[QStringLiteral("joint2Id")]      = j2;
                    cp[QStringLiteral("gearRatio")]     = (r1 / r2);
                    cp[QStringLiteral("ratio")]         = (r1 / r2);
                    upsertFresh(QStringLiteral("couplings"), cp);

                    QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                    drv[QStringLiteral("name")]          = QStringLiteral("小齿轮输入转速");
                    drv[QStringLiteral("targetJointId")] = j1;
                    drv[QStringLiteral("constantValue")] = omegaDeg;
                    drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                    upsertFresh(QStringLiteral("drives"), drv);

                    if (std::abs(loadTorq) > 1.0e-9)
                    {
                        QJsonObject tq = buildDefaultEntityObject(QStringLiteral("vectorForces"), QStringLiteral("Torque"));
                        tq[QStringLiteral("name")]        = QStringLiteral("输出轴工作负载矩");
                        tq[QStringLiteral("loadType")]    = QStringLiteral("Torque");
                        tq[QStringLiteral("bodyId")]      = bGear2;
                        tq[QStringLiteral("actionPoint")] = makeVec3Json(r1 + r2, 0.0, 0.5 * widthB);
                        tq[QStringLiteral("direction")]   = makeVec3Json(0.0, 0.0, 1.0);
                        tq[QStringLiteral("magnitude")]   = loadTorq;
                        upsertFresh(QStringLiteral("vectorForces"), tq);
                    }
                }
                else if (kind == 3) // 齿轮齿条传动
                {
                    const double rPinion  = std::max(10.0, 0.5 * p0);
                    const double L2       = std::max(60.0, p1);
                    const double widthB   = std::max(6.0, p2);
                    const double omegaDeg = p3;
                    const double loadN    = p4;

                    const int bBase   = addBoxBody(QStringLiteral("齿条导轨机架"), L2 * 2.0, 30.0, 12.0, QVector3D(float(-L2), -25.0f, -12.0f), QColor(118, 128, 142), true);
                    const int bPinion = addCylBody(QStringLiteral("驱动齿轮"), rPinion, widthB, QVector3D(0, float(rPinion), 0), QColor(224, 96, 68), false);
                    const int bRack   = addBoxBody(QStringLiteral("直线齿条"), L2 * 1.5, widthB, widthB, QVector3D(float(-0.75 * L2), float(-widthB), 0.0f), QColor(56, 142, 232), false);

                    const int j1 = addJoint(QStringLiteral("齿轮旋转副"), QStringLiteral("Revolute"),      bPinion, bBase, QVector3D(0, float(rPinion), float(0.5 * widthB)), QVector3D(0, 0, 1));
                    const int j2 = addJoint(QStringLiteral("齿条移动副"), QStringLiteral("Translational"), bRack,   bBase, QVector3D(0, float(-0.5 * widthB), float(0.5 * widthB)), QVector3D(1, 0, 0));

                    QJsonObject cp = buildDefaultEntityObject(QStringLiteral("couplings"), QStringLiteral("GearRack"));
                    cp[QStringLiteral("name")]          = QStringLiteral("齿轮齿条啮合副");
                    cp[QStringLiteral("couplingType")]  = QStringLiteral("GearRack");
                    cp[QStringLiteral("firstJointId")]  = j1;
                    cp[QStringLiteral("secondJointId")] = j2;
                    cp[QStringLiteral("joint1Id")]      = j1;
                    cp[QStringLiteral("joint2Id")]      = j2;
                    cp[QStringLiteral("radius")]        = rPinion;
                    cp[QStringLiteral("ratio")]         = rPinion * 3.14159265358979323846 / 180.0;
                    upsertFresh(QStringLiteral("couplings"), cp);

                    QJsonObject drv = buildDefaultEntityObject(QStringLiteral("drives"), QStringLiteral("Velocity"));
                    drv[QStringLiteral("name")]          = QStringLiteral("齿轮驱动转速");
                    drv[QStringLiteral("targetJointId")] = j1;
                    drv[QStringLiteral("constantValue")] = omegaDeg;
                    drv[QStringLiteral("expression")]    = QString::number(omegaDeg, 'g', 8);
                    upsertFresh(QStringLiteral("drives"), drv);

                    if (std::abs(loadN) > 1.0e-9)
                    {
                        QJsonObject fc = buildDefaultEntityObject(QStringLiteral("vectorForces"), QStringLiteral("Force"));
                        fc[QStringLiteral("name")]        = QStringLiteral("齿条轴向负载");
                        fc[QStringLiteral("loadType")]    = QStringLiteral("Force");
                        fc[QStringLiteral("bodyId")]      = bRack;
                        fc[QStringLiteral("actionPoint")] = makeVec3Json(0.0, -0.5 * widthB, 0.5 * widthB);
                        fc[QStringLiteral("direction")]   = makeVec3Json(1.0, 0.0, 0.0);
                        fc[QStringLiteral("magnitude")]   = loadN;
                        upsertFresh(QStringLiteral("vectorForces"), fc);
                    }
                }
                else // kind == 5: 电液伺服油缸驱动摆臂多物理场回路
                {
                    const double pistonD  = std::max(8.0, p0);
                    const double L2       = std::max(60.0, p1);
                    const double rodD     = std::clamp(p2, 4.0, pistonD - 2.0);
                    const double pumpMPa  = std::max(0.5, p3);
                    const double valveCmd = std::clamp(p4, -1.0, 1.0);

                    const int bBase = addBoxBody(QStringLiteral("液压支座机架"), 80.0, 40.0, 16.0, QVector3D(-40.0f, -20.0f, -16.0f), QColor(118, 128, 142), true);
                    const int bArm  = addBoxBody(QStringLiteral("液压负载摆臂"), L2, 20.0, 16.0, QVector3D(0.0f, -10.0f, 4.0f), QColor(56, 142, 232), false);
                    addJoint(QStringLiteral("摆臂主铰旋转副"), QStringLiteral("Revolute"), bArm, bBase, QVector3D(0, 0, 12), QVector3D(0, 1, 0));

                    QJsonObject pSrc = buildDefaultEntityObject(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource"));
                    pSrc[QStringLiteral("name")]               = QStringLiteral("恒压泵源 · %1 MPa").arg(pumpMPa, 0, 'g', 4);
                    pSrc[QStringLiteral("pressureMPa")]        = pumpMPa;
                    pSrc[QStringLiteral("pressureExpression")] = QString::number(pumpMPa, 'g', 6);
                    const int nPump = upsertFresh(QStringLiteral("hydraulicNodes"), pSrc);

                    QJsonObject pTank = buildDefaultEntityObject(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank"));
                    pTank[QStringLiteral("name")]        = QStringLiteral("回油箱 · 0.1 MPa");
                    pTank[QStringLiteral("pressureMPa")] = 0.1;
                    const int nTank = upsertFresh(QStringLiteral("hydraulicNodes"), pTank);

                    QJsonObject pChA = buildDefaultEntityObject(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber"));
                    pChA[QStringLiteral("name")]               = QStringLiteral("无杆腔节点 A");
                    pChA[QStringLiteral("initialPressureMPa")] = 8.5;
                    const int nA = upsertFresh(QStringLiteral("hydraulicNodes"), pChA);

                    QJsonObject pChB = buildDefaultEntityObject(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber"));
                    pChB[QStringLiteral("name")]               = QStringLiteral("有杆腔节点 B");
                    pChB[QStringLiteral("initialPressureMPa")] = 2.0;
                    const int nB = upsertFresh(QStringLiteral("hydraulicNodes"), pChB);

                    QJsonObject valve = buildDefaultEntityObject(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve"));
                    valve[QStringLiteral("name")]              = QStringLiteral("四通比例换向阀");
                    valve[QStringLiteral("componentType")]     = QStringLiteral("DirectionalValve");
                    valve[QStringLiteral("portPNodeId")]       = nPump;
                    valve[QStringLiteral("portTNodeId")]       = nTank;
                    valve[QStringLiteral("portANodeId")]       = nA;
                    valve[QStringLiteral("portBNodeId")]       = nB;
                    valve[QStringLiteral("commandExpression")] = QString::number(valveCmd, 'g', 6);
                    upsertFresh(QStringLiteral("hydraulicComponents"), valve);

                    QJsonObject cyl = buildDefaultEntityObject(QStringLiteral("hydraulicCylinders"), QString());
                    cyl[QStringLiteral("name")]             = QStringLiteral("双作用驱动液压缸");
                    cyl[QStringLiteral("mountMode")]        = QStringLiteral("Points");
                    cyl[QStringLiteral("supplyMode")]       = QStringLiteral("ExternalCircuit");
                    cyl[QStringLiteral("pistonDiameter")]   = pistonD;
                    cyl[QStringLiteral("rodDiameter")]      = rodD;
                    cyl[QStringLiteral("stroke")]           = 120.0;
                    cyl[QStringLiteral("initialStroke")]    = 40.0;
                    cyl[QStringLiteral("initialPressureA")] = 8.5;
                    cyl[QStringLiteral("initialPressureB")] = 2.0;
                    cyl[QStringLiteral("bodyIId")]          = bBase;
                    cyl[QStringLiteral("bodyJId")]          = bArm;
                    cyl[QStringLiteral("localI")]           = makeVec3Json(20.0, 0.0, -8.0);
                    cyl[QStringLiteral("localJ")]           = makeVec3Json(0.55 * L2, 0.0, 12.0);
                    cyl[QStringLiteral("portANodeId")]      = nA;
                    cyl[QStringLiteral("portBNodeId")]      = nB;
                    upsertFresh(QStringLiteral("hydraulicCylinders"), cyl);
                }

                QJsonObject scen = buildDefaultEntityObject(QStringLiteral("scenarios"), QStringLiteral("Dynamic"));
                scen[QStringLiteral("id")]       = 0;
                scen[QStringLiteral("name")]     = QStringLiteral("模板标准仿真方案");
                scen[QStringLiteral("endTime")]  = 0.4;
                scen[QStringLiteral("stepSize")] = 0.008;
                MotionOcc::completeNativeTypedRecord(scen, QStringLiteral("scenarios"), doc);
                MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("scenarios"), scen);

                m_resultsByScenario.clear();
                m_inputsByScenario.clear();
                m_hasSolvedResult = false;
                commitMotionDocument(std::move(doc), QStringLiteral("由模板库生成 %1").arg(cmbTpl->currentText()));
            }

            if (m_host.primaryViewport)
            {
                m_host.primaryViewport->renderSettings().showFiniteElementMesh = false;
                m_host.primaryViewport->fitAll();
            }
            if (m_host.secondaryViewport)
            {
                m_host.secondaryViewport->renderSettings().showFiniteElementMesh = false;
                m_host.secondaryViewport->fitAll();
            }
            MxRender::MxBgfxContext::instance().requestFrame();
            if (m_host.requestTreeRefresh)
                m_host.requestTreeRefresh();
            syncViewportSymbolsAndPostFrame();
            logMessage(QStringLiteral("[机构模板库] 已生成三维几何与多体模型：%1").arg(cmbTpl->currentText()));
        });

        connect(btnSaveLib, &QPushButton::clicked, panel, [=] {
            if (m_motionDoc.collection(QStringLiteral("bodies")).isEmpty())
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("存入模型库"), QStringLiteral("当前工程尚无运动体定义，请先创建或生成模型。"));
                return;
            }
            QString safeName = cmbTpl->property("libraryEntryTitle").toString();
            if (safeName.isEmpty())
                safeName = QStringLiteral("多体机构模型");
            safeName.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));
            const QDir dir(resolveLibraryDir());
            QString outPath = dir.filePath(safeName + QStringLiteral(".motion.json"));
            for (int n = 2; QFile::exists(outPath); ++n)
                outPath = dir.filePath(safeName + QStringLiteral("_%1.motion.json").arg(n));
            QString err;
            if (!exportMotionModelFile(outPath, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("存入模型库失败"), err);
                return;
            }
            refreshLibraryList();
            logMessage(QStringLiteral("[模型库] 已归档多体模型至：%1").arg(outPath));
        });

        connect(btnRefreshLib, &QPushButton::clicked, panel, refreshLibraryList);

        connect(btnLoadLib, &QPushButton::clicked, panel, [=] {
            auto* cur = listLib->currentItem();
            if (!cur)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("加载模型"), QStringLiteral("请先在模型库列表中选择一项模型。"));
                return;
            }
            const QString filePath = cur->data(Qt::UserRole).toString();
            QString err;
            if (!importMotionModelFile(filePath, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("加载模型失败"), err);
            else
                logMessage(QStringLiteral("[模型库] 已载入模型：%1").arg(filePath));
        });

        connect(btnBrowseLib, &QPushButton::clicked, panel, [=] {
            const QString filePath = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("从外部文件加载多体模型"),
                resolveLibraryDir(),
                QStringLiteral("多体模型文件 (*.motion.json *.mxmotion *.zip *.json);;所有文件 (*.*)"));
            if (filePath.isEmpty()) return;
            QString err;
            if (!importMotionModelFile(filePath, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("加载模型失败"), err);
            else
                logMessage(QStringLiteral("[模型库] 已载入外部模型：%1").arg(filePath));
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 4. 双折叠栈全局参数表与模型实体直编 + Python/批处理自动化控制台面板
    // =========================================================================
    void MxMotionWorkbench::openScriptAutomationPanel(int initialTab)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("全局参数表与脚本自动化"), false);
        panel->setObjectName(QStringLiteral("mMotionScriptAutomationPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        struct AutomationSession
        {
            bool rebuildingEntityTable = false;
            QStringList recordedMacros;
        };
        auto sess = std::make_shared<AutomationSession>();

        // -------------------- 1. 全局参数表与模型实体参数直编 --------------------
        auto* foldParams = new MechMainWindow::FoldSection(
            QStringLiteral("全局参数表与模型实体参数直编"), panel->bodyWidget());

        auto* paramTbl = new QTableWidget(0, 4, foldParams);
        paramTbl->setObjectName(QStringLiteral("mxGlobalParameterTable"));
        styleCompactDesignTable(paramTbl, 92, 132);
        paramTbl->setHorizontalHeaderLabels({
            QStringLiteral("参数符号"), QStringLiteral("数值 / 公式"), QStringLiteral("绑定路径"), QStringLiteral("单位")
        });
        paramTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        paramTbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        paramTbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        paramTbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        paramTbl->horizontalHeaderItem(2)->setToolTip("留空时仅供函数引用。绑定格式为 集合:编号:字段，例如 bodies:1:mass。");
        paramTbl->horizontalHeaderItem(3)->setToolTip("仅填写数值时采用此单位。引用前面的参数时按单位换算，例如 20[N/mm]。");

        const QJsonArray savedParams = m_motionDoc.root.value(QStringLiteral("globalParameters")).toArray();
        if (!savedParams.isEmpty())
        {
            paramTbl->setRowCount(savedParams.size());
            for (int i = 0; i < savedParams.size(); ++i)
            {
                const QJsonObject po = savedParams[i].toObject();
                paramTbl->setItem(i, 0, new QTableWidgetItem(po.value(QStringLiteral("name")).toString()));
                paramTbl->item(i,0)->setData(Qt::UserRole,po.value("name").toString());
                paramTbl->setItem(i, 1, new QTableWidgetItem(po.value("formula").toString(QString::number(po.value("value").toDouble(),'g',16))));
                paramTbl->setItem(i, 3, new QTableWidgetItem(po.value("unit").toString()));
                paramTbl->setItem(i, 2, new QTableWidgetItem(po.value(QStringLiteral("binding")).toString()));
            }
        }
        else
        {
            paramTbl->setRowCount(2);
            paramTbl->setItem(0, 0, new QTableWidgetItem(QStringLiteral("omega_rpm")));
            paramTbl->setItem(0, 1, new QTableWidgetItem(QStringLiteral("30")));
            paramTbl->setItem(0, 2, new QTableWidgetItem(QString()));
            paramTbl->setItem(1, 0, new QTableWidgetItem(QStringLiteral("omega_deg")));
            paramTbl->setItem(1, 1, new QTableWidgetItem(QStringLiteral("omega_rpm * 6")));
            paramTbl->setItem(1, 2, new QTableWidgetItem);
            for(int i=0;i<2;++i) paramTbl->setItem(i,3,new QTableWidgetItem);
        }
        foldParams->addRow(paramTbl);

        auto* fBtnRow = new QWidget(foldParams);
        auto* fBtnLay = new QHBoxLayout(fBtnRow);
        fBtnLay->setContentsMargins(0, 0, 0, 0);
        fBtnLay->setSpacing(4);
        auto* btnAddParam   = new QPushButton(QStringLiteral("+新增变量"), fBtnRow);
        auto* btnApplyParam = new QPushButton(QStringLiteral("同步公式参数"), fBtnRow);
        btnAddParam->setObjectName(QStringLiteral("mxParamAddRowBtn"));
        btnApplyParam->setObjectName(QStringLiteral("mxParamApplyAllBtn"));
        btnAddParam->setToolTip(QStringLiteral("在全局参数表中新增一行符号变量与公式定义"));
        btnApplyParam->setToolTip(QStringLiteral("顺序求值全局公式参数并同步更新已绑定的多体实体字段"));
        styleCompactDesignButton(btnAddParam, false, 48);
        styleCompactDesignButton(btnApplyParam, true, 64);
        auto* removeParam=new QPushButton("删行",fBtnRow);
        removeParam->setToolTip("删除当前行。同步公式参数时检查引用。");
        styleCompactDesignButton(removeParam,false,40);
        connect(removeParam,&QPushButton::clicked,panel,[=]{if(paramTbl->currentRow()>=0) paramTbl->removeRow(paramTbl->currentRow());});
        fBtnLay->addWidget(btnAddParam, 1);
        fBtnLay->addWidget(removeParam);
        fBtnLay->addWidget(btnApplyParam, 2);
        foldParams->addRow(fBtnRow);

        auto* entityTbl = new QTableWidget(0, 3, foldParams);
        entityTbl->setObjectName(QStringLiteral("mxEntityLiveParamTable"));
        styleCompactDesignTable(entityTbl, 118, 178);
        entityTbl->setHorizontalHeaderLabels({
            QStringLiteral("对象"), QStringLiteral("参数"), QStringLiteral("数值")
        });
        entityTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        entityTbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        entityTbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        foldParams->addRow(entityTbl);

        auto* eBtnRow = new QWidget(foldParams);
        auto* eBtnLay = new QHBoxLayout(eBtnRow);
        eBtnLay->setContentsMargins(0, 0, 0, 0);
        eBtnLay->setSpacing(4);
        auto* btnRefreshEntity = new QPushButton(QStringLiteral("刷新参数表"), eBtnRow);
        auto* btnSnapMacro     = new QPushButton(QStringLiteral("生成快照宏"), eBtnRow);
        btnRefreshEntity->setToolTip(QStringLiteral("重新读取当前模型各实体的可调数值参数刷新直编表"));
        btnSnapMacro->setToolTip(QStringLiteral("将当前实体参数表全部数值导出为可复现的 Python 命令流快照脚本"));
        styleCompactDesignButton(btnRefreshEntity, false, 52);
        styleCompactDesignButton(btnSnapMacro, false, 52);
        eBtnLay->addWidget(btnRefreshEntity, 1);
        eBtnLay->addWidget(btnSnapMacro, 1);
        foldParams->addRow(eBtnRow);
        panel->addSection(foldParams);

        // -------------------- 2. Python 命令流与批处理自动化控制台 --------------------
        auto* foldScript = new MechMainWindow::FoldSection(
            QStringLiteral("Python 命令流与批处理自动化控制台"), panel->bodyWidget());

        auto* cmbScriptMode = makeCompactCombo(foldScript);
        cmbScriptMode->setObjectName(QStringLiteral("mxScriptModeCombo"));
        cmbScriptMode->addItem(QStringLiteral("自动识别"),        0);
        cmbScriptMode->addItem(QStringLiteral("Python 命令流"),   1);
        cmbScriptMode->addItem(QStringLiteral("批处理指令"),      2);
        foldScript->addRow(QStringLiteral("脚本模式:"), cmbScriptMode);

        auto* scriptEdit = new QPlainTextEdit(foldScript);
        scriptEdit->setObjectName(QStringLiteral("mxScriptEditor"));
        scriptEdit->setMinimumHeight(132);
        scriptEdit->setMaximumHeight(190);
        scriptEdit->setPlainText(QStringLiteral(
            "# MxSim.Motion Python 命令流与批处理自动化脚本\n"
            "set_param(\"scenarios\", 0, \"endTime\", 0.35)\n"
            "set_param(\"scenarios\", 0, \"stepSize\", 0.01)\n"
            "diagnose()\n"
            "solve()\n"));
        foldScript->addRow(scriptEdit);

        auto* sRow1 = new QWidget(foldScript);
        auto* sLay1 = new QHBoxLayout(sRow1);
        sLay1->setContentsMargins(0, 0, 0, 0);
        sLay1->setSpacing(4);
        auto* btnRunScript  = new QPushButton(QStringLiteral("运行脚本"), sRow1);
        auto* btnOpenScript = new QPushButton(QStringLiteral("打开脚本…"), sRow1);
        btnRunScript->setObjectName(QStringLiteral("mxScriptRunBtn"));
        btnRunScript->setToolTip(QStringLiteral("执行脚本编辑器中的 Python 命令流或批处理指令"));
        btnOpenScript->setToolTip(QStringLiteral("从本地加载 .py 或 .txt 自动化脚本文件"));
        styleCompactDesignButton(btnRunScript, true, 56);
        styleCompactDesignButton(btnOpenScript, false, 52);
        sLay1->addWidget(btnRunScript, 1);
        sLay1->addWidget(btnOpenScript, 1);
        foldScript->addRow(sRow1);

        auto* sRow2 = new QWidget(foldScript);
        auto* sLay2 = new QHBoxLayout(sRow2);
        sLay2->setContentsMargins(0, 0, 0, 0);
        sLay2->setSpacing(4);
        auto* btnPyDemo = new QPushButton(QStringLiteral("Python示例"), sRow2);
        auto* btnExpSdk = new QPushButton(QStringLiteral("导出脚本…"), sRow2);
        btnExpSdk->setObjectName(QStringLiteral("mxExportPythonSdkBtn"));
        btnPyDemo->setToolTip(QStringLiteral("在编辑器中填入参数步长扫描、模型诊断与自动求解 Python 示例"));
        btnExpSdk->setToolTip(QStringLiteral("将当前编辑器中的自动化命令流保存为 .py 或 .txt 脚本文件"));
        styleCompactDesignButton(btnPyDemo, false, 52);
        styleCompactDesignButton(btnExpSdk, false, 52);
        sLay2->addWidget(btnPyDemo, 1);
        sLay2->addWidget(btnExpSdk, 1);
        foldScript->addRow(sRow2);

        auto* outConsole = new QPlainTextEdit(foldScript);
        outConsole->setObjectName(QStringLiteral("mxScriptOutputConsole"));
        outConsole->setReadOnly(true);
        outConsole->setMinimumHeight(96);
        outConsole->setMaximumHeight(138);
        outConsole->setPlaceholderText(QStringLiteral("Python 命令流与批处理诊断/求解输出日志..."));
        foldScript->addRow(outConsole);
        panel->addSection(foldScript);

        constexpr int kRoleCol   = Qt::UserRole + 1;
        constexpr int kRoleId    = Qt::UserRole + 2;
        constexpr int kRoleField = Qt::UserRole + 3;

        auto refreshEntityParamTable = [=] {
            sess->rebuildingEntityTable = true;
            entityTbl->setRowCount(0);

            struct FieldRule { const char* col; const char* field; const char* label; };
            static const FieldRule kRules[] = {
                {"bodies",             "mass",              "质量 · kg"},
                {"springs",            "stiffness",         "刚度"},
                {"springs",            "damping",           "阻尼"},
                {"springs",            "preload",           "预载"},
                {"vectorForces",       "magnitude",         "载荷幅值"},
                {"couplings",          "gearRatio",         "传动比"},
                {"couplings",          "radius",            "节圆半径 · mm"},
                {"drives",             "constantValue",     "设定幅值"},
                {"drives",             "effortLimit",       "出力上限"},
                {"controllers",        "kp",                "比例增益Kp"},
                {"controllers",        "ki",                "积分增益Ki"},
                {"controllers",        "kd",                "微分增益Kd"},
                {"electricMotors",     "torqueConstant",    "转矩常数"},
                {"electricMotors",     "windingResistance", "绕组电阻 · Ω"},
                {"hydraulicCylinders", "pistonDiameter",    "缸径 · mm"},
                {"hydraulicCylinders", "rodDiameter",       "杆径 · mm"},
                {"hydraulicCylinders", "stroke",            "行程 · mm"},
                {"scenarios",          "endTime",           "仿真时长 · s"},
                {"scenarios",          "stepSize",          "输出步长 · s"}
            };

            for (const auto& rule : kRules)
            {
                const QString col   = QString::fromLatin1(rule.col);
                const QString field = QString::fromLatin1(rule.field);
                const QString label = QString::fromUtf8(rule.label);
                for (const auto& v : m_motionDoc.collection(col))
                {
                    const QJsonObject obj = v.toObject();
                    if (!obj.contains(field) || !obj.value(field).isDouble())
                        continue;
                    if (col == QLatin1String("bodies") && obj.value(QStringLiteral("isFixed")).toBool(false))
                        continue;
                    const int id = obj.value(QStringLiteral("id")).toInt(-1);
                    const QString nm = obj.value(QStringLiteral("name")).toString(QStringLiteral("%1#%2").arg(col).arg(id));
                    const double val = obj.value(field).toDouble();

                    const int r = entityTbl->rowCount();
                    entityTbl->insertRow(r);

                    auto* itObj = new QTableWidgetItem(nm);
                    itObj->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                    itObj->setToolTip(QStringLiteral("%1.%2.%3").arg(col).arg(id).arg(field));

                    auto* itProp = new QTableWidgetItem(label);
                    itProp->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

                    auto* itVal = new QTableWidgetItem(QString::number(val, 'g', 8));
                    itVal->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                    itVal->setData(kRoleCol, col);
                    itVal->setData(kRoleId, id);
                    itVal->setData(kRoleField, field);

                    entityTbl->setItem(r, 0, itObj);
                    entityTbl->setItem(r, 1, itProp);
                    entityTbl->setItem(r, 2, itVal);
                }
            }
            sess->rebuildingEntityTable = false;
        };
        refreshEntityParamTable();

        connect(btnRefreshEntity, &QPushButton::clicked, panel, refreshEntityParamTable);

        connect(entityTbl, &QTableWidget::itemChanged, panel, [=](QTableWidgetItem* item) {
            if (sess->rebuildingEntityTable || !item || item->column() != 2)
                return;
            double val = 0.0;
            if (!MxMotionExt::evalMotionCalcText(item->text().trimmed(), val) || !std::isfinite(val))
            {
                refreshEntityParamTable();
                return;
            }
            const QString col   = item->data(kRoleCol).toString();
            const int id        = item->data(kRoleId).isValid() ? item->data(kRoleId).toInt() : -1;
            const QString field = item->data(kRoleField).toString();
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            if (writeEntityNumericField(next, col, id, field, val))
            {
                commitMotionDocument(std::move(next), QStringLiteral("参数表直编更新 %1").arg(field));
                const QString macroLine = QStringLiteral("set_param(\"%1\", %2, \"%3\", %4)")
                    .arg(col).arg(id).arg(field).arg(val, 0, 'g', 10);
                sess->recordedMacros.push_back(macroLine);
                outConsole->appendPlainText(QStringLiteral("[宏录制] %1").arg(macroLine));
            }
        });

        connect(btnSnapMacro, &QPushButton::clicked, panel, [=] {
            QStringList lines;
            lines << QStringLiteral("# 自动导出的当前多体模型实体参数快照宏");
            for (int r = 0; r < entityTbl->rowCount(); ++r)
            {
                auto* itVal = entityTbl->item(r, 2);
                if (!itVal) continue;
                lines << QStringLiteral("set_param(\"%1\", %2, \"%3\", %4)")
                    .arg(itVal->data(kRoleCol).toString())
                    .arg(itVal->data(kRoleId).toInt())
                    .arg(itVal->data(kRoleField).toString(), itVal->text().trimmed());
            }
            lines << QStringLiteral("diagnose()") << QStringLiteral("solve()");
            scriptEdit->setPlainText(lines.join(QLatin1Char('\n')));
        });

        connect(btnAddParam, &QPushButton::clicked, panel, [=] {
            const int r = paramTbl->rowCount();
            paramTbl->insertRow(r);
            paramTbl->setItem(r, 0, new QTableWidgetItem(QStringLiteral("p_%1").arg(r + 1)));
            paramTbl->setItem(r, 1, new QTableWidgetItem(QStringLiteral("10.0")));
            paramTbl->setItem(r, 2, new QTableWidgetItem(QString()));
            paramTbl->setItem(r, 3, new QTableWidgetItem);
        });

        connect(btnApplyParam, &QPushButton::clicked, panel, [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            QJsonArray paramArr;
            int appliedCount=0;
            auto issue=[=](int r,const QString& reason) {
                if(r>=0) paramTbl->setCurrentCell(r,1);
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"全局参数未同步",
                    (r>=0?QString("第 %1 行 · ").arg(r+1):QString())+reason);
            };
            for(int r=0;r<paramTbl->rowCount();++r) {
                auto field=[&](int c){return paramTbl->item(r,c)?paramTbl->item(r,c)->text().trimmed():QString();};
                paramArr.append(QJsonObject{{"name",field(0)},{"formula",field(1)},{"binding",field(2)},{"unit",field(3)},
                    {"originalName",paramTbl->item(r,0)?paramTbl->item(r,0)->data(Qt::UserRole).toString():QString()}});
            }
            int badRow=-1;
            QString error;
            if(!MotionOcc::applyGlobalParameters(next,paramArr,error,badRow)) { issue(badRow,error);return; }
            const auto resolved=next.root.value("globalParameters").toArray();
            QSet<QString> bindings;
            for(int r=0;r<resolved.size();++r) {
                const auto row=resolved[r].toObject();
                const auto binding=row.value("binding").toString();
                if(binding.isEmpty()) continue;
                const auto tk=binding.split(':');
                bool ok=false;
                const int id=tk.value(1).toInt(&ok);
                const auto col=tk.value(0),field=tk.value(2);
                const auto obj=next.entity(col,id);
                double raw=0;
                if(!ok || id<0 || tk.size()!=3 || field=="id" || field.endsWith("Id") || bindings.contains(binding) ||
                   !readEntityNumericField(next,col,id,field,raw)) {
                    issue(r,"绑定字段不存在、不可修改或重复绑定。请检查 集合:编号:字段。");
                    return;
                }
                bindings.insert(binding);
                double val=row.value("value").toDouble();
                const auto unit=row.value("unit").toString();
                if(!unit.isEmpty()) {
                    QString target;
                    if(col=="bodies" && field=="mass") target="kg";
                    if(field.startsWith("origin.") || field.startsWith("localPosition.") || field.startsWith("position.") ||
                       field=="radius" || field=="stroke" || field.endsWith("Diameter")) target="mm";
                    if(col=="scenarios" && (field=="endTime" || field=="stepSize")) target="s";
                    if(col=="electricMotors" && field=="windingResistance") target="Ohm";
                    if(col=="vectorForces" && field=="magnitude") target=obj.value("loadType")=="Torque"?"N*mm":"N";
                    if(col=="springs") {
                        const bool torsion=obj.value("springType")=="Torsional";
                        if(field=="stiffness") target=torsion?"N*mm/deg":"N/mm";
                        if(field=="damping") target=torsion?"N*mm*s/deg":"N*s/mm";
                        if(field=="preload") target=torsion?"N*mm":"N";
                        if(field=="freeValue" || field=="installValue") target=torsion?"deg":"mm";
                    }
                    if(col=="drives" && (field=="constantValue" || field=="effortLimit")) {
                        const bool rotate=obj.value("motionType")=="Rotation";
                        const auto mode=obj.value("controlMode").toString();
                        if(mode=="Force" || mode=="Torque" || field=="effortLimit") target=rotate?"N*mm":"N";
                        else {target=rotate?"deg":"mm";if(mode=="Velocity") target+="/s";}
                    }
                    if(target.isEmpty() || !MotionOcc::convertPhysicalValue(val,unit,target,val)) {
                        issue(r,target.isEmpty()?"此字段暂不支持带单位绑定。":"绑定字段需要 "+target+"，请核对单位。");
                        return;
                    }
                }
                if(!writeEntityNumericField(next,col,id,field,val)) {issue(r,"无法更新绑定字段。"); return;}
                ++appliedCount;
            }
            for(int r=0;r<resolved.size();++r) {
                const auto row=resolved[r].toObject();
                paramTbl->item(r,0)->setData(Qt::UserRole,row.value("name").toString());
                paramTbl->item(r,1)->setText(row.value("formula").toString());
                paramTbl->item(r,1)->setToolTip(QString::number(row.value("value").toDouble(),'g',12)+" "+row.value("unit").toString());
            }
            commitMotionDocument(std::move(next), QStringLiteral("同步全局参数化变量表"));
            refreshEntityParamTable();
            logMessage(QStringLiteral("[参数化变量] 已求值 %1 个参数，同步更新 %2 处实体字段")
                .arg(resolved.size()).arg(appliedCount));
        });

        connect(btnOpenScript, &QPushButton::clicked, panel, [=] {
            const QString filePath = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("打开 Python 或批处理脚本"),
                QString(), QStringLiteral("脚本文件 (*.py *.txt);;所有文件 (*.*)"));
            if (filePath.isEmpty()) return;
            QFile f(filePath);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                scriptEdit->setPlainText(QString::fromUtf8(f.readAll()));
                if (filePath.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive))
                    cmbScriptMode->setCurrentIndex(1);
            }
        });

        connect(btnPyDemo, &QPushButton::clicked, panel, [=] {
            cmbScriptMode->setCurrentIndex(1);
            scriptEdit->setPlainText(QStringLiteral(
                "import mxmotion\n"
                "print(mxmotion.info())\n"
                "for dt in [0.01, 0.008]:\n"
                "    mxmotion.set_param(\"scenarios\", 0, \"stepSize\", dt)\n"
                "mxmotion.diagnose()\n"
                "mxmotion.solve()\n"));
        });

        connect(btnExpSdk, &QPushButton::clicked, panel, [=] {
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出 Python 参数化命令流脚本与 SDK"),
                QStringLiteral("mxsim_motion_automation.py"),
                QStringLiteral("Python 脚本 (*.py);;批处理指令 (*.txt)"));
            if (outPath.isEmpty()) return;
            QFile f(outPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                ts << "#!/usr/bin/env python3\n"
                   << "# -*- coding: utf-8 -*-\n"
                   << "\"\"\"MxSim.Motion Python 命令流与多体建模自动化脚本\"\"\"\n\n"
                   << scriptEdit->toPlainText() << "\n";
                logMessage(QStringLiteral("[脚本自动化] 已导出自动化脚本：%1").arg(outPath));
            }
        });

        connect(btnRunScript, &QPushButton::clicked, panel, [=] {
            outConsole->clear();
            const QStringList rawLines = scriptEdit->toPlainText().split(
                QRegularExpression(QStringLiteral("[\r\n]+")), Qt::KeepEmptyParts);

            QMap<QString, double> pyVars;
            for (const auto& pv : m_motionDoc.root.value(QStringLiteral("globalParameters")).toArray())
            {
                const QJsonObject po = pv.toObject();
                if (!po.value(QStringLiteral("name")).toString().isEmpty())
                    pyVars[po.value(QStringLiteral("name")).toString()] = po.value(QStringLiteral("value")).toDouble();
            }

            // 展开简单的单层 Python for 循环块，统一交给内置命令解释器执行
            QStringList expandedLines;
            const QRegularExpression reForList(QStringLiteral("^for\\s+([A-Za-z_][A-Za-z0-9_]*)\\s+in\\s+\\[(.*)\\]\\s*:$"));
            const QRegularExpression reForRange(QStringLiteral("^for\\s+([A-Za-z_][A-Za-z0-9_]*)\\s+in\\s+range\\(([^)]*)\\)\\s*:$"));
            for (int li = 0; li < rawLines.size(); ++li)
            {
                const QString trimmed = rawLines[li].trimmed();
                const auto mList  = reForList.match(trimmed);
                const auto mRange = reForRange.match(trimmed);
                if (mList.hasMatch() || mRange.hasMatch())
                {
                    const QString varName = mList.hasMatch() ? mList.captured(1) : mRange.captured(1);
                    QVector<double> loopVals;
                    if (mList.hasMatch())
                    {
                        for (const QString& tok : mList.captured(2).split(QLatin1Char(','), Qt::SkipEmptyParts))
                        {
                            double v = 0.0;
                            if (MxMotionExt::evalMotionCalcText(tok.trimmed(), v))
                                loopVals.push_back(v);
                        }
                    }
                    else
                    {
                        const QStringList rArgs = mRange.captured(2).split(QLatin1Char(','), Qt::SkipEmptyParts);
                        const int start = (rArgs.size() >= 2) ? rArgs[0].trimmed().toInt() : 0;
                        const int stop  = (rArgs.size() >= 2) ? rArgs[1].trimmed().toInt() : rArgs.value(0).trimmed().toInt();
                        const int step  = (rArgs.size() >= 3) ? std::max(1, rArgs[2].trimmed().toInt()) : 1;
                        for (int k = start; k < stop && loopVals.size() < 64; k += step)
                            loopVals.push_back(double(k));
                    }

                    QStringList body;
                    while (li + 1 < rawLines.size())
                    {
                        const QString& nextRaw = rawLines[li + 1];
                        if (nextRaw.trimmed().isEmpty()) { ++li; continue; }
                        if (nextRaw.startsWith(QLatin1Char(' ')) || nextRaw.startsWith(QLatin1Char('\t')))
                        {
                            body.push_back(nextRaw.trimmed());
                            ++li;
                        }
                        else
                        {
                            break;
                        }
                    }
                    for (double lv : loopVals)
                    {
                        expandedLines.push_back(QStringLiteral("%1 = %2").arg(varName).arg(lv, 0, 'g', 12));
                        for (const QString& bLn : body)
                            expandedLines.push_back(bLn);
                    }
                }
                else
                {
                    expandedLines.push_back(trimmed);
                }
            }

            auto substVars = [&](QString expr) -> QString {
                for (auto it = pyVars.cbegin(); it != pyVars.cend(); ++it)
                {
                    expr.replace(QRegularExpression(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(it.key()))),
                                 QString::number(it.value(), 'g', 12));
                }
                return expr;
            };

            const QRegularExpression reSetDsl(QStringLiteral("^set\\s+([A-Za-z0-9_]+)\\.(\\d+)\\.([A-Za-z0-9_.]+)\\s*=\\s*(.+)$"),
                                              QRegularExpression::CaseInsensitiveOption);
            const QRegularExpression reAssign(QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.+)$"));
            const QRegularExpression reCall(QStringLiteral("^(?:mxmotion\\.)?([A-Za-z0-9_]+)\\s*\\((.*)\\)$"));

            int executed = 0;
            for (const QString& ln : expandedLines)
            {
                if (ln.isEmpty() || ln.startsWith(QLatin1Char('#')) || ln.startsWith(QStringLiteral("//")))
                    continue;
                if (ln.startsWith(QStringLiteral("import ")) || ln.startsWith(QStringLiteral("from ")))
                {
                    outConsole->appendPlainText(QStringLiteral("[Python] 已加载内置 mxmotion 模块绑定"));
                    ++executed;
                    continue;
                }

                // DSL: set col.id.field = val
                const auto mDslSet = reSetDsl.match(ln);
                if (mDslSet.hasMatch())
                {
                    double numVal = 0.0;
                    MotionOcc::NativeMotionDocument next = m_motionDoc;
                    if (MxMotionExt::evalMotionCalcText(substVars(mDslSet.captured(4).trimmed()), numVal) &&
                        writeEntityNumericField(next, mDslSet.captured(1), mDslSet.captured(2).toInt(), mDslSet.captured(3), numVal))
                    {
                        commitMotionDocument(std::move(next), QStringLiteral("脚本更新参数"));
                        outConsole->appendPlainText(QStringLiteral("[OK] %1[%2].%3 = %4")
                            .arg(mDslSet.captured(1), mDslSet.captured(2), mDslSet.captured(3)).arg(numVal));
                        ++executed;
                    }
                    continue;
                }

                if (ln.compare(QStringLiteral("solve all"), Qt::CaseInsensitive) == 0)
                {
                    int okCnt = 0;
                    for (const auto& sv : m_motionDoc.collection(QStringLiteral("scenarios")))
                    {
                        QString err;
                        if (runSolveScenario(sv.toObject().value(QStringLiteral("id")).toInt(-1), &err))
                            ++okCnt;
                    }
                    outConsole->appendPlainText(QStringLiteral("[求解完成] 批量完成 %1 个工况，当前帧数 %2")
                        .arg(okCnt).arg(m_lastResult.frames.size()));
                    ++executed;
                    continue;
                }

                // Python print(...)
                if (ln.startsWith(QStringLiteral("print(")) && ln.endsWith(QLatin1Char(')')))
                {
                    const QString inner = ln.mid(6, ln.size() - 7).trimmed();
                    if (inner.contains(QStringLiteral("mxmotion.info()")))
                    {
                        outConsole->appendPlainText(QStringLiteral("[模型信息] 构件=%1, 运动副=%2, 驱动=%3, 力元/弹簧=%4, 方案=%5")
                            .arg(m_motionDoc.collection(QStringLiteral("bodies")).size())
                            .arg(m_motionDoc.collection(QStringLiteral("joints")).size())
                            .arg(m_motionDoc.collection(QStringLiteral("drives")).size())
                            .arg(m_motionDoc.collection(QStringLiteral("springs")).size() + m_motionDoc.collection(QStringLiteral("vectorForces")).size())
                            .arg(m_motionDoc.collection(QStringLiteral("scenarios")).size()));
                    }
                    else
                    {
                        outConsole->appendPlainText(substVars(inner));
                    }
                    ++executed;
                    continue;
                }

                // 变量赋值（如 dt = 0.01 或 res = mxmotion.solve()）
                QString callExpr = ln;
                const auto mAsg = reAssign.match(ln);
                if (mAsg.hasMatch() && !ln.contains(QStringLiteral("==")))
                {
                    const QString lhs = mAsg.captured(1);
                    const QString rhs = mAsg.captured(2).trimmed();
                    double v = 0.0;
                    if (MxMotionExt::evalMotionCalcText(substVars(rhs), v))
                    {
                        pyVars[lhs] = v;
                        ++executed;
                        continue;
                    }
                    callExpr = rhs;
                }

                const auto m = reCall.match(callExpr);
                if (!m.hasMatch())
                {
                    outConsole->appendPlainText(QStringLiteral("[跳过] 未识别语句: %1").arg(ln));
                    continue;
                }

                const QString fn = m.captured(1);
                QStringList args;
                for (QString a : m.captured(2).split(QLatin1Char(','), Qt::SkipEmptyParts))
                {
                    a = a.trimmed();
                    if ((a.startsWith(QLatin1Char('"')) && a.endsWith(QLatin1Char('"'))) ||
                        (a.startsWith(QLatin1Char('\'')) && a.endsWith(QLatin1Char('\''))))
                    {
                        if (a.size() >= 2)
                            a = a.mid(1, a.size() - 2);
                    }
                    else
                    {
                        a = substVars(a);
                    }
                    args.push_back(a);
                }

                if (fn == QLatin1String("info"))
                {
                    outConsole->appendPlainText(QStringLiteral("[模型信息] 构件=%1, 运动副=%2, 驱动=%3, 方案=%4")
                        .arg(m_motionDoc.collection(QStringLiteral("bodies")).size())
                        .arg(m_motionDoc.collection(QStringLiteral("joints")).size())
                        .arg(m_motionDoc.collection(QStringLiteral("drives")).size())
                        .arg(m_motionDoc.collection(QStringLiteral("scenarios")).size()));
                    ++executed;
                }
                else if (fn == QLatin1String("set_param") && args.size() >= 4)
                {
                    MotionOcc::NativeMotionDocument next = m_motionDoc;
                    double numVal = 0.0;
                    if (MxMotionExt::evalMotionCalcText(args[3], numVal) &&
                        writeEntityNumericField(next, args[0], args[1].toInt(), args[2], numVal))
                    {
                        commitMotionDocument(std::move(next), QStringLiteral("脚本更新参数"));
                        outConsole->appendPlainText(QStringLiteral("[OK] %1[%2].%3 = %4")
                            .arg(args[0], args[1], args[2]).arg(numVal));
                        ++executed;
                    }
                }
                else if (fn == QLatin1String("create_entity") && !args.isEmpty())
                {
                    const int id = createDefaultEntity(args[0], args.value(1), false);
                    outConsole->appendPlainText(QStringLiteral("[OK] 已创建 %1 #%2").arg(args[0]).arg(id));
                    ++executed;
                }
                else if (fn == QLatin1String("diagnose"))
                {
                    const auto rep = runFullDiagnostics(-1);
                    outConsole->appendPlainText(QStringLiteral("[诊断] 构件=%1, 运动副=%2, 有效自由度=%3, 错误=%4, 警告=%5")
                        .arg(rep.totalBodies).arg(rep.activeJoints).arg(rep.effectiveDofs)
                        .arg(rep.errorCount).arg(rep.warningCount));
                    ++executed;
                }
                else if (fn == QLatin1String("solve"))
                {
                    const int sid = args.isEmpty() ? -1 : args[0].toInt();
                    QString err;
                    if (runSolveScenario(sid, &err))
                        outConsole->appendPlainText(QStringLiteral("[求解完成] 共 %1 帧").arg(m_lastResult.frames.size()));
                    else
                        outConsole->appendPlainText(QStringLiteral("[求解提示] %1").arg(err));
                    ++executed;
                }
                else if (fn == QLatin1String("linearize"))
                {
                    MotionOcc::LinearizedStateSpaceResult ss;
                    MotionOcc::FrequencyResponseResult frf;
                    QString err;
                    if (runLinearizationAndFrf(ss, frf, &err))
                    {
                        m_lastStateSpace = std::move(ss);
                        m_lastFrf = std::move(frf);
                        outConsole->appendPlainText(QStringLiteral("[线性化完成] 状态维数=%1, 模态阶数=%2")
                            .arg(m_lastStateSpace.A.rows()).arg(m_lastStateSpace.modes.size()));
                    }
                    else
                    {
                        outConsole->appendPlainText(QStringLiteral("[线性化提示] %1").arg(err));
                    }
                    ++executed;
                }
                else if (fn == QLatin1String("export_model") && !args.isEmpty())
                {
                    QString err;
                    exportMotionModelFile(args[0], &err);
                    outConsole->appendPlainText(QStringLiteral("[导出模型] %1").arg(args[0]));
                    ++executed;
                }
                else if (fn == QLatin1String("export_result") && !args.isEmpty())
                {
                    QString err;
                    exportMotionResultArchive(args[0], -1, &err);
                    outConsole->appendPlainText(QStringLiteral("[导出结果] %1").arg(args[0]));
                    ++executed;
                }
            }
            refreshEntityParamTable();
            logMessage(QStringLiteral("[脚本自动化] 已成功执行 %1 条命令").arg(executed));
        });

        if (initialTab == 1)
            scriptEdit->setFocus();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 5. 四列彩色分级全模型约束/自由度/回路无边框诊断窗 (820x520，双击跳回实体编辑面板)
    // =========================================================================
    void MxMotionWorkbench::showDiagnosticsDialog(int scenarioId)
    {
        const auto rep = runFullDiagnostics(scenarioId);

        if (m_host.mainWindow)
        {
            if (auto* prev = m_host.mainWindow->findChild<QDialog*>(QStringLiteral("mxMotionDiagnosticsDialog")))
                prev->close();
        }

        auto* dlg = new MechMainWindow::mFramelessDialog(m_host.mainWindow);
        dlg->setObjectName(QStringLiteral("mxMotionDiagnosticsDialog"));
        dlg->setAttribute(Qt::WA_DeleteOnClose, true);
        dlg->setWindowTitle(QStringLiteral("多体机构约束、雅可比自由度与模型完整性诊断"));

        auto* lay = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset();
        lay->setContentsMargins(inset, inset, inset, inset);
        lay->setSpacing(MxFunctions::UiMetrics::rowGap());

        auto* lblKpi = new QLabel(
            QStringLiteral("运动体: %1 · 活动 %2 / 固定 %3 / 柔性体 %4 | 运动副: %5 | 驱动: %6 | 力元/执行器: %7\n"
                           "雅可比秩: %8 / 约束方程 %9 | 真实有效自由度: %10 · 冗余约束 %11 | 最大初始装配残差: %12 | 错误: %13  警告: %14")
                .arg(rep.totalBodies).arg(rep.movingBodies).arg(rep.fixedBodies).arg(rep.flexBodies)
                .arg(rep.activeJoints).arg(rep.activeDrives).arg(rep.activeForces)
                .arg(rep.jacobianRank).arg(rep.constraintEquations).arg(rep.effectiveDofs).arg(rep.redundantEquations)
                .arg(rep.maxInitialViolation, 0, 'e', 2).arg(rep.errorCount).arg(rep.warningCount),
            dlg);
        lblKpi->setObjectName(QStringLiteral("mxDiagnosticsSummaryLbl"));
        lblKpi->setWordWrap(true);
        lblKpi->setStyleSheet(QStringLiteral(
            "padding:8px; background-color:%1; color:%2; border:1px solid %3; border-radius:%4px; font-weight:600;")
            .arg(MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex())
            .arg(MxFunctions::UiMetrics::zoneRadius()));
        lay->addWidget(lblKpi);

        auto* tbl = new QTableWidget(rep.items.size(), 4, dlg);
        tbl->setObjectName(QStringLiteral("mxDiagnosticsItemsTable"));
        styleCompactDesignTable(tbl, 240);
        tbl->setHorizontalHeaderLabels({
            QStringLiteral("级别"), QStringLiteral("类别"),
            QStringLiteral("对象 · 双击定位编辑"), QStringLiteral("诊断说明")
        });
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);

        for (int i = 0; i < rep.items.size(); ++i)
        {
            const auto& item = rep.items[i];
            QString sevTxt = QStringLiteral("通过");
            QColor sevCol = MxFunctions::UiPalette::success();
            if (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Warning)
            {
                sevTxt = QStringLiteral("警告");
                sevCol = MxFunctions::UiPalette::warning();
            }
            else if (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Error)
            {
                sevTxt = QStringLiteral("错误");
                sevCol = MxFunctions::UiPalette::error();
            }

            auto* itSev = new QTableWidgetItem(sevTxt);
            itSev->setForeground(sevCol);
            itSev->setData(Qt::UserRole, item.collection);
            itSev->setData(Qt::UserRole + 1, item.entityId);
            tbl->setItem(i, 0, itSev);
            tbl->setItem(i, 1, new QTableWidgetItem(item.category));
            tbl->setItem(i, 2, new QTableWidgetItem(item.entityName.isEmpty() ? QStringLiteral("全局拓扑") : item.entityName));
            tbl->setItem(i, 3, new QTableWidgetItem(item.message));
        }
        lay->addWidget(tbl, 1);

        connect(tbl, &QTableWidget::cellDoubleClicked, dlg, [this, tbl](int row, int) {
            auto* it = tbl->item(row, 0);
            if (!it) return;
            const QString col = it->data(Qt::UserRole).toString();
            const int id = it->data(Qt::UserRole + 1).isValid() ? it->data(Qt::UserRole + 1).toInt() : -1;
            if (!col.isEmpty() && id >= 0)
                openEntityEditorPanel(col, id);
        });

        tbl->setToolTip(QStringLiteral("双击任意关联条目可直接打开对应实体编辑面板并高亮三维构件"));
        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch(1);
        auto* btnClose = new QPushButton(QStringLiteral("关闭"), dlg);
        btnClose->setToolTip(QStringLiteral("关闭多体模型完整性与自由度诊断窗口"));
        MxMotionExt::styleMotionSecondaryButton(btnClose, true);
        connect(btnClose, &QPushButton::clicked, dlg, &QDialog::close);
        btnRow->addWidget(btnClose);
        lay->addLayout(btnRow);

        dlg->setExternalLayout(lay, true);
        dlg->resize(820, 520);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
    }

    // =========================================================================
    // 6. 无边框高清运动与云图动画导出对话框 (mFramelessDialog)
    // =========================================================================
    void MxMotionWorkbench::openVideoExportDialog()
    {
        if (!m_hasSolvedResult || m_lastResult.frames.size() < 2)
        {
            MechMainWindow::mFramelessMessageBox::warning(
                m_host.mainWindow, QStringLiteral("导出动画视频"), QStringLiteral("请先完成求解再导出动画视频。"));
            return;
        }

        const double tMin = m_lastResult.frames.front().seconds;
        const double tMax = m_lastResult.frames.back().seconds;

        MechMainWindow::mFramelessDialog dlg(m_host.mainWindow);
        dlg.setObjectName(QStringLiteral("mxVideoExportDialog"));
        dlg.setWindowTitle(QStringLiteral("导出多体动力学与云图动画"));
        dlg.setMinimumWidth(430);

        auto* rootLay = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset();
        rootLay->setContentsMargins(inset, inset, inset, inset);
        rootLay->setSpacing(MxFunctions::UiMetrics::rowGap());

        auto* form = new QFormLayout();
        form->setSpacing(MxFunctions::UiMetrics::rowGap());

        auto* leStart = makeCalcEdit(tMin, QStringLiteral("s"), true, &dlg);
        auto* leEnd   = makeCalcEdit(tMax, QStringLiteral("s"), true, &dlg);

        auto* cmbSpeed = new QComboBox(&dlg);
        cmbSpeed->addItem(QStringLiteral("0.25x 慢动作细节"), 0.25);
        cmbSpeed->addItem(QStringLiteral("0.5x 半速回放"),   0.5);
        cmbSpeed->addItem(QStringLiteral("1.0x 物理等时"),   1.0);
        cmbSpeed->addItem(QStringLiteral("2.0x 二倍速"),     2.0);
        cmbSpeed->addItem(QStringLiteral("5.0x 快速浏览"),   5.0);
        cmbSpeed->setCurrentIndex(2);

        auto* cmbRes = new QComboBox(&dlg);
        cmbRes->addItem(QStringLiteral("当前视口"),           0);
        cmbRes->addItem(QStringLiteral("720p · 1280×720"),    1);
        cmbRes->addItem(QStringLiteral("1080p · 1920×1080"),  2);
        cmbRes->addItem(QStringLiteral("1440p · 2560×1440"),  3);
        cmbRes->addItem(QStringLiteral("自定义 W×H"),         4);

        auto* customResRow = new QWidget(&dlg);
        auto* customResLay = new QHBoxLayout(customResRow);
        customResLay->setContentsMargins(0, 0, 0, 0);
        customResLay->setSpacing(4);
        auto* spCustomW = new QSpinBox(customResRow);
        auto* spCustomH = new QSpinBox(customResRow);
        spCustomW->setRange(160, 7680);
        spCustomH->setRange(120, 4320);
        spCustomW->setValue(1920);
        spCustomH->setValue(1080);
        customResLay->addWidget(spCustomW, 1);
        customResLay->addWidget(new QLabel(QStringLiteral("×"), customResRow));
        customResLay->addWidget(spCustomH, 1);
        customResRow->setVisible(false);

        connect(cmbRes, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [customResRow](int idx) {
            customResRow->setVisible(idx == 4);
        });

        auto* spFps = new QSpinBox(&dlg);
        spFps->setRange(5, 60);
        spFps->setValue(25);

        auto* cmbFmt = new QComboBox(&dlg);
        cmbFmt->addItem(QStringLiteral("GIF 动态图 · .gif"),           QStringLiteral(".gif"));
        cmbFmt->addItem(QStringLiteral("AVI 无损视频 · .avi"),         QStringLiteral(".avi"));
        cmbFmt->addItem(QStringLiteral("PNG 序列 · .png"),             QStringLiteral(".png"));
        cmbFmt->addItem(QStringLiteral("MP4 高清视频 · H.264 .mp4"), QStringLiteral(".mp4"));

        auto* chkStamp = new QCheckBox(QStringLiteral("叠加仿真时间戳"), &dlg);
        chkStamp->setChecked(true);

        const QString defaultFile = QDir(QDir::tempPath()).filePath(
            QStringLiteral("motion_animation_%1.gif").arg(QDateTime::currentDateTime().toString(QStringLiteral("HHmmss"))));
        auto* pathRow = new QWidget(&dlg);
        auto* pathLay = new QHBoxLayout(pathRow);
        pathLay->setContentsMargins(0, 0, 0, 0);
        pathLay->setSpacing(4);
        auto* edPath    = new QLineEdit(defaultFile, pathRow);
        auto* btnBrowse = new QPushButton(QStringLiteral("浏览…"), pathRow);
        btnBrowse->setToolTip(QStringLiteral("选择动画视频或图像序列的输出保存路径"));
        MxMotionExt::styleMotionSecondaryButton(btnBrowse, true);
        pathLay->addWidget(edPath, 1);
        pathLay->addWidget(btnBrowse);

        connect(cmbFmt, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [=](int) {
            const QString ext = cmbFmt->currentData().toString();
            QString cur = edPath->text().trimmed();
            const int dot = cur.lastIndexOf(QLatin1Char('.'));
            if (dot > cur.lastIndexOf(QLatin1Char('/')) && dot > cur.lastIndexOf(QLatin1Char('\\')))
                cur = cur.left(dot) + ext;
            else if (!cur.isEmpty())
                cur += ext;
            edPath->setText(cur);
        });

        connect(btnBrowse, &QPushButton::clicked, &dlg, [&] {
            const QString ext = cmbFmt->currentData().toString();
            const QString chosen = QFileDialog::getSaveFileName(
                &dlg, QStringLiteral("选择动画保存路径"),
                edPath->text().trimmed(),
                QStringLiteral("动画文件 (*%1);;所有文件 (*.*)").arg(ext));
            if (!chosen.isEmpty())
                edPath->setText(chosen);
        });

        form->addRow(QStringLiteral("起始时刻:"),   leStart);
        form->addRow(QStringLiteral("终止时刻:"),   leEnd);
        form->addRow(QStringLiteral("回放倍速:"),   cmbSpeed);
        form->addRow(QStringLiteral("分辨率预设:"), cmbRes);
        form->addRow(QStringLiteral("自定义尺寸:"), customResRow);
        form->addRow(QStringLiteral("帧率 FPS:"),   spFps);
        form->addRow(QStringLiteral("输出格式:"),   cmbFmt);
        form->addRow(QString(),                     chkStamp);
        form->addRow(QStringLiteral("输出路径:"),   pathRow);
        rootLay->addLayout(form);

        auto* btnLay = new QHBoxLayout();
        btnLay->addStretch(1);
        auto* btnOk     = new QPushButton(QStringLiteral("导出动画"), &dlg);
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), &dlg);
        btnOk->setToolTip(QStringLiteral("按设定时间区间、分辨率、帧率与编码格式渲染导出三维动画"));
        btnCancel->setToolTip(QStringLiteral("取消动画导出并关闭对话框"));
        MxMotionExt::styleMotionPrimaryButton(btnOk, true);
        MxMotionExt::styleMotionSecondaryButton(btnCancel, true);
        btnLay->addWidget(btnOk);
        btnLay->addWidget(btnCancel);
        rootLay->addLayout(btnLay);

        connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
        connect(btnOk, &QPushButton::clicked, &dlg, [&] {
            QString outPath = edPath->text().trimmed();
            const QString ext = cmbFmt->currentData().toString();
            if (outPath.isEmpty())
            {
                outPath = QFileDialog::getSaveFileName(
                    &dlg, QStringLiteral("保存仿真动画"),
                    QStringLiteral("motion_animation") + ext,
                    QStringLiteral("动画文件 (*%1)").arg(ext));
            }
            if (outPath.isEmpty())
                return;

            const double t0 = std::clamp(leStart->value(), tMin, tMax);
            const double t1 = std::max(t0 + 1.0e-4, std::clamp(leEnd->value(), tMin, tMax));
            const double speed = std::max(0.05, cmbSpeed->currentData().toDouble());
            const int fps = spFps->value();
            const int totalFrames = std::clamp(
                static_cast<int>(std::round(((t1 - t0) / speed) * fps)) + 1, 2, 1800);

            int targetW = 0, targetH = 0;
            switch (cmbRes->currentData().toInt())
            {
            case 1: targetW = 1280; targetH = 720;  break;
            case 2: targetW = 1920; targetH = 1080; break;
            case 3: targetW = 2560; targetH = 1440; break;
            case 4: targetW = spCustomW->value(); targetH = spCustomH->value(); break;
            default: break;
            }

            setAnimationPlaying(false);
            const double savedTime = m_currentAnimTimeSec;

            MxMotionExt::AnimationExportOptions opts;
            opts.filePath          = outPath;
            opts.fps               = fps;
            opts.totalOutputFrames = totalFrames;
            opts.targetWidth       = targetW;
            opts.targetHeight      = targetH;
            opts.scaleFactor       = 1.0;
            opts.startTimeSec      = t0;
            opts.endTimeSec        = t1;
            opts.overlayTimeStamp  = chkStamp->isChecked();
            opts.overlayPrefix     = m_lastPreparedInput.scenario.name;

            QString err;
            QVector<QImage> capturedFrames;
            const int totalOut = std::clamp(opts.totalOutputFrames, 2, 3600);
            capturedFrames.reserve(totalOut);

            bool captureCancelled = false;
            bool captureOk = true;
            {
                MechMainWindow::mFramelessDialog grabDlg(&dlg);
                grabDlg.setProperty("mxAsyncProgressDialog", true);
                grabDlg.setWindowTitle(QStringLiteral("抓取三维视口动画帧"));
                grabDlg.setFixedSize(400, 134);
                auto* gl = new QVBoxLayout();
                gl->setContentsMargins(16, 12, 16, 12);
                gl->setSpacing(8);
                auto* lblGrab = new QLabel(QStringLiteral("正在渲染离屏三维帧 0 / %1...").arg(totalOut), &grabDlg);
                auto* barGrab = new QProgressBar(&grabDlg);
                barGrab->setRange(0, totalOut);
                barGrab->setValue(0);
                barGrab->setFixedHeight(14);
                auto* btnRow = new QHBoxLayout();
                btnRow->addStretch(1);
                auto* btnStopGrab = new QPushButton(QStringLiteral("中止"), &grabDlg);
                btnStopGrab->setToolTip(QStringLiteral("中止当前离屏三维视口动画帧抓取"));
                btnStopGrab->setFixedSize(72, 24);
                connect(btnStopGrab, &QPushButton::clicked, &grabDlg, [&] {
                    captureCancelled = true;
                });
                btnRow->addWidget(btnStopGrab);
                gl->addWidget(lblGrab);
                gl->addWidget(barGrab);
                gl->addLayout(btnRow);
                grabDlg.setExternalLayout(gl, false);
                grabDlg.show();

                const double spanT = std::max(0.0, opts.endTimeSec - opts.startTimeSec);
                for (int i = 0; i < totalOut; ++i)
                {
                    QApplication::processEvents();
                    if (captureCancelled)
                    {
                        err = QStringLiteral("用户已中止动画帧抓取。");
                        captureOk = false;
                        break;
                    }
                    const double alpha = (totalOut > 1) ? (static_cast<double>(i) / static_cast<double>(totalOut - 1)) : 0.0;
                    const double simT = opts.startTimeSec + alpha * spanT;
                    seekAnimationTime(simT);
                    QImage frame = MxMotionExt::MotionMediaExporter::captureActiveViewportImage(
                        opts.scaleFactor, opts.targetWidth, opts.targetHeight);
                    if (frame.isNull())
                    {
                        err = QStringLiteral("抓取第 %1 / %2 帧三维画面失败。").arg(i + 1).arg(totalOut);
                        captureOk = false;
                        break;
                    }
                    if (opts.overlayTimeStamp)
                    {
                        const QString prefix = opts.overlayPrefix.trimmed();
                        const QString stamp = prefix.isEmpty()
                            ? QStringLiteral("t = %1 s  |  %2 / %3").arg(simT, 0, 'f', 3).arg(i + 1).arg(totalOut)
                            : QStringLiteral("%1  |  t = %2 s  |  %3 / %4").arg(prefix).arg(simT, 0, 'f', 3).arg(i + 1).arg(totalOut);
                        MxMotionExt::MotionMediaExporter::stampOverlayBadge(frame, stamp);
                    }
                    capturedFrames.push_back(std::move(frame));
                    barGrab->setValue(i + 1);
                    lblGrab->setText(QStringLiteral("正在渲染离屏三维帧 %1 / %2...").arg(i + 1).arg(totalOut));
                    MxUi::MxAsyncTaskRunner::reportStatusProgress(
                        true, static_cast<int>(std::lround(100.0 * (i + 1) / totalOut)), false, lblGrab->text());
                }
                MxUi::MxAsyncTaskRunner::reportStatusProgress(false);
                grabDlg.close();
            }
            seekAnimationTime(savedTime);

            bool ok = captureOk;
            if (ok)
            {
                MxUi::AsyncTaskOptions encOpts;
                encOpts.title = QStringLiteral("编码并写入动画视频文件");
                encOpts.initialStage = QStringLiteral("正在后台多线程编码 %1 帧画面至 %2 ...")
                    .arg(capturedFrames.size()).arg(QFileInfo(opts.filePath).fileName());
                encOpts.cancellable = false;
                encOpts.indeterminate = true;
                encOpts.parent = &dlg;

                ok = MxUi::runAsyncWithProgress(encOpts, [&](MxUi::AsyncTaskContext&) -> bool {
                    return MxMotionExt::MotionMediaExporter::writeFramesToVideoFile(
                        opts.filePath, capturedFrames, opts.fps, &err);
                });
            }

            if (!ok)
                MechMainWindow::mFramelessMessageBox::warning(&dlg, QStringLiteral("动画导出失败"), err);
            else
            {
                logMessage(QStringLiteral("[动画导出] 已完成动画编码输出：%1").arg(outPath));
                dlg.accept();
            }
        });

        dlg.setExternalLayout(rootLay, true);
        dlg.exec();
    }
} // namespace MxMotionUi
