#pragma once
#pragma execution_character_set("utf-8")
#include "UiMetrics.h"
#include <QAction>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QStyle>
#include <QToolButton>

namespace MxUi {
// 分屏时优先保留适屏、拾取和分屏开关。折叠的操作仍调用原按钮，以免两套状态漂移。
class ViewportToolStrip final : public QWidget
{
public:
    explicit ViewportToolStrip(QWidget* parent) : QWidget(parent) {
        setObjectName("mxViewportTopBar");
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
    void finish(QHBoxLayout* row, QComboBox* pick, QComboBox* projection, QToolButton* split) {
        m_pick = pick;
        m_projection = projection;
        m_split = split;
        m_more = new QToolButton(this);
        m_more->setObjectName("mxVpMore");
        m_more->setIcon(style()->standardIcon(QStyle::SP_ToolBarHorizontalExtensionButton));
        m_more->setToolTip("更多视图操作");
        m_more->setPopupMode(QToolButton::InstantPopup);
        m_more->setAutoRaise(true);
        auto* menu = new QMenu(m_more);
        m_more->setMenu(menu);
        connect(menu,&QMenu::aboutToShow,this,[this,menu] {
            menu->clear();
            bool separator = false;
            for (auto* w : m_items) {
                if (qobject_cast<QFrame*>(w)) { separator = !menu->isEmpty(); continue; }
                auto* button = qobject_cast<QToolButton*>(w);
                if (!button || !button->isHidden()) continue;
                if (separator) { menu->addSeparator(); separator = false; }
                auto* action = menu->addAction(button->icon(),button->toolTip().section('\n',0,0),button,&QToolButton::click);
                action->setEnabled(button->isEnabled());
                action->setCheckable(button->isCheckable());
                action->setChecked(button->isChecked());
            }
            for (auto* c : {m_pick,m_projection}) if (c->isHidden()) {
                auto* sub = menu->addMenu(c==m_pick ? "拾取方式" : "投影方式");
                for (int i = 0; i < c->count(); ++i) {
                    auto* action = sub->addAction(c->itemIcon(i),c->itemText(i),c,[c,i]{ c->setCurrentIndex(i); });
                    action->setCheckable(true);
                    action->setChecked(c->currentIndex()==i);
                }
            }
        });
        int position = 0;
        while (position<row->count() && row->itemAt(position)->widget())
            m_items << row->itemAt(position++)->widget();
        row->insertWidget(position,m_more);
        refresh();
    }
    void refresh() {
        if (!m_more) return;
        const int h = qMax(24,MxFunctions::UiMetrics::controlHeight());
        setFixedHeight(h+6);
        for (auto* b : findChildren<QToolButton*>(QString(),Qt::FindDirectChildrenOnly)) {
            b->setFixedSize(h,h);
            b->setIconSize(QSize(h-6,h-6));
        }
        for (auto* c : {m_pick,m_projection}) {
            const int unit = MxFunctions::UiMetrics::bodyFontSize();
            c->setFixedHeight(h);
            c->setFixedWidth(c==m_pick ? 5*unit+50 : 4*unit+42);
        }
        arrange();
    }
protected:
    void resizeEvent(QResizeEvent* e) override { QWidget::resizeEvent(e); arrange(); }
    void showEvent(QShowEvent* e) override { QWidget::showEvent(e); arrange(); }
private:
    void arrange() {
        if (!m_more) return;
        // 留出外边距、下拉控件间距、分隔线与分屏按钮。
        int room = width()-34-m_split->width();
        const int unit = m_more->width()+1;
        const bool pick = room >= 2*unit+m_pick->width();
        if (pick) room-=m_pick->width();
        const bool projection = pick && room >= 4*unit+m_projection->width();
        if (projection) room-=m_projection->width();
        m_pick->setVisible(pick);
        m_projection->setVisible(projection);
        int need = 0;
        for (auto* w : m_items) need += qobject_cast<QFrame*>(w) ? 6 : unit;
        const bool folded = !projection || need>room;
        m_more->setVisible(folded);
        if (folded) room-=unit;
        bool full = false;
        for (auto* w : m_items) {
            const bool sep = qobject_cast<QFrame*>(w);
            if (room<(sep ? unit+6 : unit)) full=true;
            w->setVisible(!full);
            room -= sep ? 6 : unit;
        }
    }
    QComboBox* m_pick = nullptr;
    QComboBox* m_projection = nullptr;
    QToolButton* m_split = nullptr;
    QToolButton* m_more = nullptr;
    QList<QWidget*> m_items;
};
} // namespace MxUi
