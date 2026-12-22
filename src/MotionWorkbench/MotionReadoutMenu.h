#pragma once
#include <QMenu>
#include <QGuiApplication>
#include <QScreen>
#include <QShowEvent>

namespace MxMotionUi {
// 将最右侧的导出菜单与按钮右端对齐，窄窗口和浮动面板也保留完整菜单。
class ReadoutExportMenu final : public QMenu
{
public:
    explicit ReadoutExportMenu(QWidget* button) : QMenu(button) {
        setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("关注项与标注坐标…"))+60);
    }
protected:
    void showEvent(QShowEvent* event) override {
        QMenu::showEvent(event);
        auto* button=parentWidget();
        if (!button) return;
        const auto at=button->mapToGlobal(button->rect().center());
        auto* screen=QGuiApplication::screenAt(at);
        if (!screen) return;
        const auto area=screen->availableGeometry();
        const int right=button->mapToGlobal(QPoint(button->width(),0)).x();
        const int x=qBound(area.left(),right-width(),qMax(area.left(),area.right()+1-width()));
        move(x,y());
    }
};
}
