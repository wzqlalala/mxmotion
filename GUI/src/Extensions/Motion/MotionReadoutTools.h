#pragma once

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QToolButton>

namespace MxMotionUi {

// 读数与诊断保留全文，防止帧号变长时把区间编辑器挤出窗口。
class ReadoutStatus final : public QLabel {
public:
    ReadoutStatus() {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
    void setText(const QString& value, const QString& brief = {}) {
        if (value == line && fallback == brief) return;
        line = value;
        fallback = brief;
        details.clear();
        refresh();
    }
    void setToolTip(const QString& value) {
        if (value == details) return;
        details = value;
        refresh();
    }
protected:
    void resizeEvent(QResizeEvent* e) override {
        QLabel::resizeEvent(e);
        refresh();
    }
private:
    QString line, details, fallback;
    void refresh() {
        const int room = contentsRect().width();
        const auto& value = !fallback.isEmpty() && fontMetrics().horizontalAdvance(line) > room ? fallback : line;
        const auto text = fontMetrics().elidedText(value, Qt::ElideRight, room);
        if (text != QLabel::text()) QLabel::setText(text);
        QLabel::setToolTip(text == line ? details : line + (details.isEmpty() ? QString() : "\n" + details));
    }
};

// 窄栏仍保留通道、查询、关注、区间和导出。菜单转发到原控件，避免两套状态。
class ReadoutOverflow final : public QToolButton {
public:
    ReadoutOverflow(QWidget* panel, QHBoxLayout* tools, QHBoxLayout* strip,
                    QCheckBox* currentOnly, QCheckBox* inlineCurve, QCheckBox* labels,
                    QComboBox* units, QPushButton* curve, QPushButton* copy,
                    QPushButton* format, QPushButton* arrows)
        : QToolButton(panel), top(tools), bottom(strip) {
        setObjectName("mxReadoutMore");
        setText("更多");
        setToolTip("显示、单位、标注和所选行操作");
        setToolButtonStyle(Qt::ToolButtonTextOnly);
        setPopupMode(QToolButton::InstantPopup);
        setMinimumWidth(fontMetrics().horizontalAdvance(text()) + 32);
        setFixedHeight(qMax(curve->minimumHeight(), curve->sizeHint().height()));
        auto* list = new QMenu(this);
        setMenu(list);
        auto link = [&](QAbstractButton* button) {
            folded.append(button);
            auto* action = list->addAction(button->text());
            action->setObjectName(button->objectName() + "Action");
            action->setCheckable(button->isCheckable());
            action->setToolTip(button->toolTip());
            connect(list, &QMenu::aboutToShow, action, [button, action] {
                action->setChecked(button->isChecked());
                action->setEnabled(button->isEnabled());
            });
            connect(action, &QAction::triggered, button, &QAbstractButton::click);
        };
        link(curve);
        link(copy);
        list->addSeparator();
        link(currentOnly);
        link(inlineCurve);
        link(labels);
        if (arrows) link(arrows);
        link(format);
        list->addSeparator();
        folded.append(units);
        for (int i = 0; i < units->count(); ++i) {
            auto* action = list->addAction(units->itemText(i));
            action->setCheckable(true);
            connect(list, &QMenu::aboutToShow, action, [units, action, i] {
                action->setChecked(i == units->currentIndex());
            });
            connect(action, &QAction::triggered, units, [units, i] { units->setCurrentIndex(i); });
        }
        tools->insertWidget(tools->count() - 1, this);
        hide();
        panel->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (obj == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
                                      event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)) {
            const auto required = [&](QHBoxLayout* row) {
                int sum = 0;
                for (int i = 0; i < row->count(); ++i) {
                    auto* w = row->itemAt(i)->widget();
                    if (!w || w == this) continue;
                    int size = qMax(w->minimumWidth(), w->sizeHint().width());
                    if (w->sizePolicy().horizontalPolicy() == QSizePolicy::Ignored) size = 156;
                    sum += qMin(size, w->maximumWidth()) + row->spacing();
                }
                return sum;
            };
            const auto margins = parentWidget()->layout()->contentsMargins();
            const int available = parentWidget()->width() - margins.left() - margins.right();
            const bool more = available < qMax(required(top), required(bottom));
            if (more == isHidden()) {
                for (auto* w : folded) w->setVisible(!more);
                setVisible(more);
            }
        }
        return QToolButton::eventFilter(obj, event);
    }
private:
    QHBoxLayout *top, *bottom;
    QList<QWidget*> folded;
};
} // namespace MxMotionUi
