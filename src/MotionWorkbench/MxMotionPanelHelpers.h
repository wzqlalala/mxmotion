#pragma once

#include "MotionWorkbench/MxMotionBodyPickerWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "UiShell/MxParamWidgets.h"

#include "MotionUiHelpers.h"
#include "MotionVelocityCurveForce.h"
#include "NativeMotionTypedPanels.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mCalcLineEdit.h"
#include "mFoldSection.h"
#include "mFramelessMessageBox.h"

#include <QComboBox>
#include <QHeaderView>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector3D>

#include <array>
#include <cmath>

namespace MxMotionUi::Detail
{
    inline QIcon iconRes(const char* rel)
    {
        return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(rel));
    }

    inline QJsonObject makeVec3Json(double x, double y, double z)
    {
        return QJsonObject{
            {QStringLiteral("x"), x},
            {QStringLiteral("y"), y},
            {QStringLiteral("z"), z}
        };
    }

    inline QJsonObject makeVec3Json(const QVector3D& v)
    {
        return makeVec3Json(v.x(), v.y(), v.z());
    }

    inline QVector3D readVec3Json(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
    {
        if (v.isObject())
        {
            const QJsonObject o = v.toObject();
            return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                             static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                             static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
        }
        if (v.isArray())
        {
            const QJsonArray a = v.toArray();
            if (a.size() >= 3)
            {
                return QVector3D(static_cast<float>(a[0].toDouble(fallback.x())),
                                 static_cast<float>(a[1].toDouble(fallback.y())),
                                 static_cast<float>(a[2].toDouble(fallback.z())));
            }
        }
        return fallback;
    }

    inline MxFunctions::mCalcLineEdit* makeCalcEdit(double initialValue,
                                                    const QString& unit = QString(),
                                                    bool nonNegative = false,
                                                    QWidget* parent = nullptr)
    {
        auto* le = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, parent);
        le->setNonNegative(nonNegative);
        if (!unit.isEmpty())
            le->setUnit(unit);
        le->setValue(initialValue);
        return le;
    }

    inline int comboInt(const QComboBox* cmb, int fallback = -1)
    {
        if (!cmb || !cmb->currentData().isValid())
            return fallback;
        bool ok = false;
        const int v = cmb->currentData().toInt(&ok);
        return ok ? v : fallback;
    }

    inline int comboInt(const MxMotionBodyPickerWidget* picker, int fallback = -1)
    {
        return picker ? picker->bodyId(fallback) : fallback;
    }

    inline void populateBodyCombo(QComboBox* cmb,
                                  const MotionOcc::NativeMotionDocument& doc,
                                  bool allowGround,
                                  int selectedId)
    {
        if (!cmb)
            return;
        cmb->clear();
        if (allowGround)
            cmb->addItem(iconRes("Motion/FixedDeputy.png"), QStringLiteral("大地"), -1);
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject o = v.toObject();
            const int bid = o.value(QStringLiteral("id")).toInt(-1);
            const bool fixed = o.value(QStringLiteral("isFixed")).toBool(false);
            QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid + 1));
            if (fixed)
                name += QStringLiteral(" · 固定");
            cmb->addItem(iconRes(fixed ? "Motion/FixedDeputy.png" : "Motion/movingBody.png"), name, bid);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
        else if (cmb->count() > 0)
            cmb->setCurrentIndex(0);
    }

    inline void populateBodyComboWithNullOption(QComboBox* cmb,
                                                const MotionOcc::NativeMotionDocument& doc,
                                                const QString& minusOneText,
                                                int selectedId,
                                                bool excludeFixed = false)
    {
        if (!cmb)
            return;
        cmb->clear();
        if (!minusOneText.isEmpty())
        {
            const char* ic = (minusOneText == QLatin1String("大地")) ? "Motion/FixedDeputy.png" : "Motion/movingBody.png";
            cmb->addItem(iconRes(ic), minusOneText, -1);
        }
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject o = v.toObject();
            const int bid = o.value(QStringLiteral("id")).toInt(-1);
            const bool fixed = o.value(QStringLiteral("isFixed")).toBool(false);
            if (excludeFixed && fixed)
                continue;
            QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid + 1));
            if (fixed)
                name += QStringLiteral(" · 固定");
            cmb->addItem(iconRes(fixed ? "Motion/FixedDeputy.png" : "Motion/movingBody.png"), name, bid);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
        else if (cmb->count() > 0)
            cmb->setCurrentIndex(0);
    }

    inline std::function<void(const QString&)> attachDynamicAlarmSection(MxUi::MxActionPanelFrame* panel)
    {
        if (!panel)
            return [](const QString&) {};
        auto* foldAlarm = new MechMainWindow::FoldSection(QStringLiteral("参数告警"), panel->bodyWidget());
        auto* lblAlarm  = new QLabel(foldAlarm);
        lblAlarm->setWordWrap(true);
        lblAlarm->setStyleSheet(QStringLiteral(
            "color:#C62828; background:rgba(198,40,40,16); border:1px solid rgba(198,40,40,90);"
            " border-radius:3px; padding:4px 6px; font-size:12px;"));
        foldAlarm->addRow(lblAlarm);
        foldAlarm->setVisible(false);
        panel->addSection(foldAlarm);
        return [foldAlarm, lblAlarm](const QString& issue) {
            const QString trimmed = issue.trimmed();
            lblAlarm->setText(trimmed);
            foldAlarm->setVisible(!trimmed.isEmpty());
        };
    }

    inline void populateJointCombo(QComboBox* cmb,
                                   const MotionOcc::NativeMotionDocument& doc,
                                   int selectedId)
    {
        if (!cmb)
            return;
        cmb->clear();
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const QJsonObject o = v.toObject();
            const int jid = o.value(QStringLiteral("id")).toInt(-1);
            const QString jt = o.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
            const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid + 1));
            cmb->addItem(QStringLiteral("%1 · %2").arg(name, jt), jid);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
        else if (cmb->count() > 0)
            cmb->setCurrentIndex(0);
    }

    inline void populateDriveCombo(QComboBox* cmb,
                                   const MotionOcc::NativeMotionDocument& doc,
                                   int selectedId)
    {
        if (!cmb)
            return;
        cmb->clear();
        for (const auto& v : doc.collection(QStringLiteral("drives")))
        {
            const QJsonObject o = v.toObject();
            const int did = o.value(QStringLiteral("id")).toInt(-1);
            const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("关节驱动_%1").arg(did + 1));
            cmb->addItem(iconRes("Motion/drive.png"), name, did);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
        else if (cmb->count() > 0)
            cmb->setCurrentIndex(0);
    }

    inline void populateSensorCombo(QComboBox* cmb,
                                    const MotionOcc::NativeMotionDocument& doc,
                                    int selectedId,
                                    bool allowNone = true)
    {
        if (!cmb)
            return;
        cmb->clear();
        if (allowNone)
            cmb->addItem(QStringLiteral("无反馈传感器"), -1);
        for (const auto& v : doc.collection(QStringLiteral("sensors")))
        {
            const QJsonObject o = v.toObject();
            const int sid = o.value(QStringLiteral("id")).toInt(-1);
            const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("传感器_%1").arg(sid + 1));
            cmb->addItem(iconRes("Motion/sensor_displacement.png"), name, sid);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
    }

    inline void populateControlInputCombo(QComboBox* cmb,
                                          const MotionOcc::NativeMotionDocument& doc,
                                          int selectedId,
                                          bool allowManual = true)
    {
        if (!cmb)
            return;
        cmb->clear();
        if (allowManual)
            cmb->addItem(QStringLiteral("面板给定常值目标"), -1);
        for (const auto& v : doc.collection(QStringLiteral("controlInputs")))
        {
            const QJsonObject o = v.toObject();
            const int cid = o.value(QStringLiteral("id")).toInt(-1);
            const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("控制输入_%1").arg(cid + 1));
            cmb->addItem(iconRes("Motion/controlInput.png"), name, cid);
        }
        const int idx = cmb->findData(selectedId);
        if (idx >= 0)
            cmb->setCurrentIndex(idx);
    }

    // 通用前处理两列样条/查表编辑控件（自带 Ctrl+C/V Excel 粘贴、CSV 导入导出、自动排序与抗锯齿迷你曲线预览）
    class MxTwoColumnCurveWidget final : public QWidget
    {
    public:
        std::function<void()> onPointsMutated;

        MxTwoColumnCurveWidget(const QString& colXTitle,
                               const QString& colYTitle,
                               QWidget* parent = nullptr)
            : QWidget(parent)
            , m_colX(colXTitle)
            , m_colY(colYTitle)
        {
            auto* lay = new QVBoxLayout(this);
            lay->setContentsMargins(0, 0, 0, 0);
            lay->setSpacing(4);

            m_table = new QTableWidget(0, 2, this);
            m_table->setHorizontalHeaderLabels({colXTitle, colYTitle});
            m_table->setMinimumHeight(112);
            m_table->setMaximumHeight(168);
            if (auto* vh = m_table->verticalHeader())
            {
                vh->setVisible(false);
                vh->setDefaultSectionSize(22);
            }
            lay->addWidget(m_table);

            auto notifyChange = [this] {
                refreshMiniPreview();
                if (onPointsMutated && !m_suppress)
                    onPointsMutated();
            };

            if (auto* toolsLay = MxMotionExt::attachMotionTwoColumnTableTools(
                    m_table, this, notifyChange, colXTitle, colYTitle, true))
            {
                lay->addLayout(toolsLay);
            }

            class MiniPreviewCanvas final : public QWidget
            {
            public:
                QVector<double> xs, ys;
                explicit MiniPreviewCanvas(QWidget* p) : QWidget(p) { setFixedHeight(64); }
            protected:
                void paintEvent(QPaintEvent*) override
                {
                    QPainter p(this);
                    p.setRenderHint(QPainter::Antialiasing, true);
                    const QRect r = rect().adjusted(2, 2, -2, -2);
                    p.fillRect(r, MxFunctions::UiPalette::surface());
                    p.setPen(QPen(MxFunctions::UiPalette::border(), 1.0));
                    p.drawRoundedRect(r, 3, 3);
                    if (xs.size() < 2 || xs.size() != ys.size())
                    {
                        p.setPen(MxFunctions::UiPalette::muted());
                        p.drawText(r, Qt::AlignCenter, QStringLiteral("无曲线数据"));
                        return;
                    }
                    double x0 = xs.front(), x1 = xs.front(), y0 = ys.front(), y1 = ys.front();
                    for (int i = 0; i < xs.size(); ++i)
                    {
                        x0 = std::min(x0, xs[i]); x1 = std::max(x1, xs[i]);
                        y0 = std::min(y0, ys[i]); y1 = std::max(y1, ys[i]);
                    }
                    if (x1 - x0 < 1e-9) { x0 -= 0.5; x1 += 0.5; }
                    if (y1 - y0 < 1e-9) { y0 -= 0.5; y1 += 0.5; }
                    const QRectF pr = QRectF(r).adjusted(8, 8, -8, -8);
                    QPainterPath path;
                    for (int i = 0; i < xs.size(); ++i)
                    {
                        const qreal px = pr.left() + ((xs[i] - x0) / (x1 - x0)) * pr.width();
                        const qreal py = pr.bottom() - ((ys[i] - y0) / (y1 - y0)) * pr.height();
                        if (i == 0) path.moveTo(px, py);
                        else path.lineTo(px, py);
                    }
                    p.setPen(QPen(QColor(24, 132, 242), 1.8));
                    p.drawPath(path);
                    p.setBrush(QColor(24, 132, 242));
                    p.setPen(QPen(Qt::white, 1.0));
                    for (int i = 0; i < xs.size(); ++i)
                    {
                        const qreal px = pr.left() + ((xs[i] - x0) / (x1 - x0)) * pr.width();
                        const qreal py = pr.bottom() - ((ys[i] - y0) / (y1 - y0)) * pr.height();
                        p.drawEllipse(QPointF(px, py), 2.5, 2.5);
                    }
                }
            };
            auto* pv = new MiniPreviewCanvas(this);
            m_preview = pv;
            m_updatePreviewFn = [pv](const QVector<double>& x, const QVector<double>& y) {
                pv->xs = x;
                pv->ys = y;
                pv->update();
            };
            lay->addWidget(pv);
            m_error=new QLabel(this);
            m_error->setObjectName("mxCurveTableIssue");
            m_error->setWordWrap(true);
            m_error->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            m_error->setMinimumHeight(m_error->fontMetrics().lineSpacing()*3+3);
            m_error->setStyleSheet("color:"+MxFunctions::UiPalette::errorHex());
            m_error->setTextFormat(Qt::PlainText);
            m_error->hide();
            lay->addWidget(m_error);

            QObject::connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem*) {
                if (m_suppress) return;
                refreshMiniPreview();
                if (onPointsMutated) onPointsMutated();
            });
        }

        void setPoints(const QVector<double>& xs, const QVector<double>& ys)
        {
            m_suppress = true;
            const int n = std::min(xs.size(), ys.size());
            m_table->setRowCount(n);
            for (int i = 0; i < n; ++i)
            {
                m_table->setItem(i, 0, new QTableWidgetItem(QString::number(xs[i], 'g', QLocale::FloatingPointShortest)));
                m_table->setItem(i, 1, new QTableWidgetItem(QString::number(ys[i], 'g', QLocale::FloatingPointShortest)));
            }
            m_suppress = false;
            refreshMiniPreview();
        }

        void setFromJsonArrays(const QJsonArray& xa, const QJsonArray& ya,
                               const QVector<double>& defX = {0.0, 0.5, 1.0},
                               const QVector<double>& defY = {0.0, 45.0, 90.0})
        {
            QVector<double> xs, ys;
            const int n = std::min(xa.size(), ya.size());
            if (n >= 2)
            {
                for (int i = 0; i < n; ++i)
                {
                    xs.push_back(xa[i].toDouble());
                    ys.push_back(ya[i].toDouble());
                }
            }
            else
            {
                xs = defX;
                ys = defY;
            }
            setPoints(xs, ys);
        }

        bool points(QVector<double>& outXs, QVector<double>& outYs) const
        {
            QString error;
            return MxMotionExt::readCurveCells(m_table,outXs,outYs,error);
        }

        bool valid() const
        {
            QVector<double> x,y;
            return points(x,y);
        }

        void setHeaders(const QString& x,const QString& y)
        {
            if(m_colX==x && m_colY==y) return;
            m_colX=x; m_colY=y;
            MxMotionExt::setCurveHeaders(m_table,x,y);
            refreshMiniPreview();
        }

        bool writeToJsonArrays(QJsonObject& dst, const QString& keyX, const QString& keyY) const
        {
            QVector<double> xs, ys;
            if(!points(xs, ys)) return false;
            QJsonArray xa, ya;
            for (double v : xs) xa.append(v);
            for (double v : ys) ya.append(v);
            dst[keyX] = xa;
            dst[keyY] = ya;
            return true;
        }

        QTableWidget* tableWidget() const { return m_table; }

    private:
        void refreshMiniPreview()
        {
            if (!m_updatePreviewFn) return;
            QVector<double> xs, ys;
            QString error;
            const bool valid=MxMotionExt::readCurveCells(m_table,xs,ys,error);
            m_error->setText(valid?QString():error+" 当前修改未写入。");
            m_error->setVisible(!valid);
            m_preview->setVisible(valid);
            m_updatePreviewFn(xs, ys);
        }

        QLabel* m_error = nullptr;
        QString m_colX, m_colY;
        QTableWidget* m_table = nullptr;
        QWidget* m_preview = nullptr;
        std::function<void(const QVector<double>&, const QVector<double>&)> m_updatePreviewFn;
        bool m_suppress = false;
    };
} // namespace MxMotionUi::Detail
