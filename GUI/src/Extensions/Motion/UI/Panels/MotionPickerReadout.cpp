#include "mDirectionSelectorWidget.h"
#include <QEvent>
#include <QGridLayout>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QWidget>

#pragma execution_character_set("utf-8")

namespace MechMainWindow {
namespace {
// 只调整运动面板中的通用拾取框。可写坐标始终保留原文，以免显示舍入参与计算。
class PickerReadout final : public QObject {
    QLineEdit* field;
    QGridLayout* grid = nullptr;
    QString status;
    QString originalTip;

    void fitCoordinateRow() {
        if (!grid) return;
        const int index = grid->indexOf(field);
        if (index < 0) return;
        int row, col, rows, cols;
        grid->getItemPosition(index, &row, &col, &rows, &cols);
        if (row != 1 || rows != 1 || (col != 1 && col != 0)) return;
        const int available = field->parentWidget()->contentsRect().width();
        const int minimum = field->fontMetrics().horizontalAdvance("-1234.567, -1234.567, -1234.567") + 24;
        const int label = grid->itemAtPosition(0, 0) ? grid->itemAtPosition(0, 0)->sizeHint().width() : 0;
        const int first = available < label + grid->horizontalSpacing() + minimum ? 0 : 1;
        if (first != col) {
            grid->removeWidget(field);
            grid->addWidget(field, 1, first, 1, col + cols - first, Qt::AlignVCenter);
        }
    }
    void refreshText(const QString& text) {
        if (!field->isReadOnly()) {
            const auto values = text.split(',');
            if (values.size() == 3) {
                field->setToolTip(QStringLiteral("X   %1\nY   %2\nZ   %3")
                    .arg(values[0].trimmed(), values[1].trimmed(), values[2].trimmed()));
            } else {
                field->setToolTip(originalTip);
            }
            return;
        }
        // 只缩写通用控件的只读状态。选集、对象编号和清除按钮均由原拾取器维护。
        if (!text.startsWith(QStringLiteral("已选择"))) {
            if (!status.isEmpty()) {
                field->setToolTip(originalTip);
                field->setAccessibleDescription({});
            }
            status.clear();
            return;
        }
        status = text;
        fitStatus();
    }
    void fitStatus() {
        if (status.isEmpty() || !field->isReadOnly()) return;
        const auto fm = field->fontMetrics();
        const int width = field->contentsRect().width() - 10;
        QString display = status;
        if (fm.horizontalAdvance(display) > width) {
            display = status.mid(3);
            const int colon = display.indexOf(QChar(0xff1a));
            if (colon >= 0) {
                display.replace(colon, 1, QStringLiteral(" "));
                if (fm.horizontalAdvance(display) > width)
                    display = QStringLiteral("#") + display.mid(colon + 1);
            } else if (display.endsWith(QStringLiteral("个"))) {
                const QString count = display.left(display.size() - 1);
                display = QStringLiteral("已选 ") + count;
                if (fm.horizontalAdvance(display) > width)
                    display = count + QStringLiteral("个");
            }
        }
        const QSignalBlocker block(field);
        if (field->text() != display) field->setText(display);
        field->setToolTip(status);
        field->setAccessibleDescription(status);
        field->setCursorPosition(0);
    }
public:
    explicit PickerReadout(QLineEdit* input) : QObject(input), field(input), originalTip(input->toolTip()) {
        if (!field->isReadOnly()) {
            grid = qobject_cast<QGridLayout*>(field->parentWidget()->layout());
            if (grid) {
                field->parentWidget()->installEventFilter(this);
                fitCoordinateRow();
            }
        } else {
            field->installEventFilter(this);
        }
        connect(field, &QLineEdit::textChanged, this, [this](const QString& text){ refreshText(text); });
        refreshText(field->text());
    }
private:
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Show || e->type() == QEvent::Resize || e->type() == QEvent::FontChange) {
            if (grid) fitCoordinateRow();
            else fitStatus();
        }
        return false;
    }
};
}
void installMotionPickerReadout(QWidget* picker) {
    if (!picker || picker->property("mxMotionPickerReadout").toBool()) return;
    picker->setProperty("mxMotionPickerReadout", true);
    const auto installFields = [picker] {
        for (auto* edit : picker->findChildren<QLineEdit*>()) {
            if (edit->property("mxMotionPickerReadout").toBool()) continue;
            edit->setProperty("mxMotionPickerReadout", true);
            new PickerReadout(edit);
        }
    };
    // “选择对象”和“两点”所用的页面会在首次切换后才出现。
    if (auto* direction = qobject_cast<mDirectionSelectorWidget*>(picker))
        QObject::connect(direction, &mDirectionSelectorWidget::layoutRefreshRequested, picker, installFields);
    installFields();
}
} // namespace MechMainWindow
