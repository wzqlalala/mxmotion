#pragma once
#pragma execution_character_set("utf-8")

#include "UiMetrics.h"
#include "UiPalette.h"
#include <functional>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPalette>
#include <QScreen>
#include <QWindow>
#include <QScrollArea>
#include <QTimer>
#include <QLayout>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTreeWidget>

namespace MxPreferences {
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

class OnShow final : public QObject
{
    std::function<void()> reload;
public:
    OnShow(QWidget* widget, const std::function<void()>& f) : QObject(widget), reload(f) {
        widget->installEventFilter(this);
    }
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Show) reload();
        return false;
    }
};

// 只有鼠标页的手势和旋转中心设置可能同时超出屏幕。滚动页面时保留底部操作区。
inline QScrollArea* mousePage(QWidget* body)
{
    auto* scroll = new QScrollArea(body->parentWidget());
    scroll->setObjectName(QStringLiteral("mxPrefMouseScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    body->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    return scroll;
}

inline void fitDialog(QWidget* dialog)
{
    if (!dialog->isVisible() || dialog->isMaximized() || !dialog->windowHandle() || !dialog->windowHandle()->screen()) return;
    const QRect area = dialog->windowHandle()->screen()->availableGeometry().adjusted(8, 8, -8, -8);
    if (!area.isValid()) return;
    const QSize frame = dialog->frameGeometry().size() - dialog->size();
    const QSize limit = area.size() - frame;
    QSize wanted = dialog->size();
    if (auto* scroll = dialog->findChild<QScrollArea*>("mxPrefMouseScroll")) {
        // 屏幕足够高时优先显示完整页面。屏幕较小时允许手势表随页面一起滚动。
        const int extra = scroll->widget()->minimumSizeHint().height() - scroll->viewport()->height();
        if (scroll->isVisible() && extra > 0) wanted.rheight() += extra;
    }
    dialog->resize(wanted.boundedTo(limit));
    const auto bounds = dialog->frameGeometry();
    const QPoint target(qMax(area.left(), qMin(bounds.left(), area.right() - bounds.width() + 1)),
                        qMax(area.top(), qMin(bounds.top(), area.bottom() - bounds.height() + 1)));
    if (bounds.topLeft() != target) dialog->move(target);
}

inline void polish(QWidget* content)
{
    auto* dialog = content->window();
    QTimer::singleShot(0,dialog,[dialog] { fitDialog(dialog); });
    const int px = UiMetrics::bodyFontSize();
    const int h = qMax(px + 12, UiMetrics::controlHeight());
    // 与工作台统一使用同一组文字 / 背景。列表行采用成对的选中颜色，主按钮按底色取前景。
    // 分数缩放时滚动区域可能露出父窗口的擦除背景。窗口与控件使用相同的前景和底色。
    QPalette panel = content->window()->palette();
    const QColor surface(UiPalette::surfaceHex()), text(UiPalette::textHex());
    panel.setColor(QPalette::Window, surface);
    panel.setColor(QPalette::Base, surface);
    panel.setColor(QPalette::AlternateBase, surface);
    panel.setColor(QPalette::WindowText, text);
    panel.setColor(QPalette::Text, text);
    panel.setColor(QPalette::Highlight, QColor(UiPalette::selectedHex()));
    panel.setColor(QPalette::HighlightedText, QColor(UiPalette::selectedTextHex()));
    content->window()->setPalette(panel);
    content->setPalette(panel);
    const QColor accent(UiPalette::primaryHex());
    const QString onAccent = accent.lightness() >= 154 ? QStringLiteral("#122033") : QStringLiteral("#ffffff");
    content->setStyleSheet(QStringLiteral(
        "QWidget#mxPrefContent { background:%1; color:%2; }"
        "QScrollArea#mxPrefMouseScroll, QScrollArea#mxPrefMouseScroll > QWidget { background:%9; border:none; }"
        "QLabel, QCheckBox, QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QTreeWidget,"
        "QTableWidget, QHeaderView, QPushButton { color:%2; font-family:'%3'; font-size:%4px; }"
        "QLabel, QCheckBox { background:transparent; border:none; }"
        "QLabel#mxPrefSectionTitle { font-weight:600; }"
        "QLabel#mxPrefConflict { color:%15; }"
        "QLineEdit, QComboBox, QDoubleSpinBox, QSpinBox { background:%1; border:1px solid %5;"
        " border-radius:%6px; min-height:%7px; padding:0 6px; selection-background-color:%11; selection-color:%12; }"
        "QLineEdit:hover, QComboBox:hover, QDoubleSpinBox:hover, QSpinBox:hover,"
        "QLineEdit:focus, QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus { border:1px solid %8; }"
        "QTreeWidget, QTableWidget { background:%1; border:1px solid %5; gridline-color:%5;"
        " selection-background-color:%11; selection-color:%12; outline:none; }"
        "QTreeWidget::item { height:%7px; padding-left:3px; }"
        "QTableWidget::item { padding:0 6px; }"
        "QTreeWidget::item:hover, QTableWidget::item:hover { background:%10; color:%2; }"
        "QTreeWidget::item:selected, QTableWidget::item:selected { background:%11; color:%12; }"
        "QHeaderView::section { background:%9; color:%2; border:none; border-bottom:1px solid %5;"
        " border-right:1px solid %5; padding:4px 6px; }"
        "QPushButton { min-width:52px; min-height:%7px; padding:0 10px; background:%1;"
        " border:1px solid %5; border-radius:%6px; }"
        "QPushButton:hover, QPushButton:focus { background:%10; color:%2; border-color:%8; }"
        "QPushButton:pressed { background:%11; color:%12; }"
        "QPushButton#mxPrimaryDlgBtn { background:%8; color:%13; border:1px solid %8; }"
        "QPushButton#mxPrimaryDlgBtn:hover, QPushButton#mxPrimaryDlgBtn:focus { border-color:%2; }"
        "QPushButton:disabled, QCheckBox:disabled, QLineEdit:disabled, QComboBox:disabled, QDoubleSpinBox:disabled { color:%14; }")
        .arg(UiPalette::surfaceHex(),UiPalette::textHex(),UiMetrics::uiFontFamily())
        .arg(px).arg(UiPalette::borderHex()).arg(UiMetrics::zoneRadius()).arg(h-2)
        .arg(UiPalette::primaryHex(),UiPalette::panelHex(),UiPalette::hoverHex(),
             UiPalette::selectedHex(),UiPalette::selectedTextHex(),onAccent,UiPalette::disabledHex(),
             UiPalette::theme()==UiPalette::Theme::Dark ? QStringLiteral("#ffaca6") : QStringLiteral("#a5261f")));
    if (auto* tree = content->findChild<QTreeWidget*>("mxPrefNavTree"))
        tree->parentWidget()->setFixedWidth(qMax(164, px * 13));
    for (auto* table : content->findChildren<QTableWidget*>()) {
        table->verticalHeader()->setMinimumSectionSize(h);
        table->verticalHeader()->setDefaultSectionSize(h);
        table->horizontalHeader()->setMinimumHeight(h);
        if (table->objectName() == "mxPrefGestureTable") {
            const int header = qMax(h,table->horizontalHeader()->sizeHint().height());
            table->setFixedHeight(6*h + header + 2*table->frameWidth() + 2);
        }
    }
    for (auto* button : content->findChildren<QPushButton*>()) {
        button->setAutoDefault(false);
        button->setDefault(false);
    }
}

// 叶节点保存页号，兼容工作台启动后加入的页面。鼠标、键盘和搜索共用当前项。
inline void setupNavigation(QTreeWidget* tree, QLineEdit* search, QStackedWidget* pages, QPushButton* resetPage)
{
    search->setObjectName(QStringLiteral("mxPrefSearch"));
    search->setPlaceholderText(QStringLiteral("搜索首选项"));
    search->setClearButtonEnabled(true);
    tree->setObjectName(QStringLiteral("mxPrefNavTree"));
    tree->setHeaderHidden(true);
    tree->setIndentation(14);
    tree->setUniformRowHeights(true);
    tree->expandAll();
    pages->setObjectName(QStringLiteral("mxPrefStack"));
    auto* empty = new QLabel(QStringLiteral("没有匹配的首选项"), pages);
    empty->setAlignment(Qt::AlignCenter);
    empty->setObjectName(QStringLiteral("mxPrefEmpty"));
    pages->addWidget(empty);
    const auto showPage = [pages, empty, resetPage](QTreeWidgetItem* current) {
        if (current && current->childCount()) {
            auto* group = current;
            current = nullptr;
            for (int j = 0; j < group->childCount(); ++j)
                if (!group->child(j)->isHidden()) { current = group->child(j); break; }
        }
        const int id = current && !current->isHidden() ? current->data(0,Qt::UserRole).toInt() : -1;
        resetPage->setEnabled(id >= 0);
        if (id >= 0) pages->setCurrentIndex(id);
        else pages->setCurrentWidget(empty);
    };
    QObject::connect(tree, &QTreeWidget::currentItemChanged, pages, showPage);
    QObject::connect(search, &QLineEdit::textChanged, pages, [tree, showPage](const QString& text) {
        const QString term = text.trimmed();
        auto* before = tree->currentItem();
        QTreeWidgetItem* first = nullptr;
        QTreeWidgetItem* keep = nullptr;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* group = tree->topLevelItem(i);
            bool any = false;
            for (int j = 0; j < group->childCount(); ++j) {
                auto* page = group->child(j);
                const bool visible = term.isEmpty() || group->text(0).contains(term,Qt::CaseInsensitive)
                    || page->text(0).contains(term,Qt::CaseInsensitive)
                    || page->data(0,Qt::UserRole+1).toString().contains(term,Qt::CaseInsensitive);
                page->setHidden(!visible);
                if (!visible) continue;
                any = true;
                if (!first) first = page;
                if (page == before) keep = page;
            }
            group->setHidden(!any);
            if (any) group->setExpanded(true);
        }
        tree->setCurrentItem(keep ? keep : first);
        showPage(tree->currentItem());
    });
}

inline void buttons(QPushButton* all, QPushButton* page, QPushButton* ok, QPushButton* cancel, QPushButton* apply) {
    all->setObjectName(QStringLiteral("mxPrefResetAll"));
    all->setText(QStringLiteral("全部默认"));
    all->setToolTip(QStringLiteral("重置所有页面，点击应用或确定后生效"));
    page->setObjectName(QStringLiteral("mxPrefResetPage"));
    page->setText(QStringLiteral("本页默认"));
    page->setToolTip(QStringLiteral("仅重置本页，点击应用或确定后生效"));
    ok->setObjectName(QStringLiteral("mxPrimaryDlgBtn"));
    ok->setToolTip(QStringLiteral("应用所有修改并关闭"));
    cancel->setObjectName(QStringLiteral("mxPrefCancel"));
    cancel->setToolTip(QStringLiteral("放弃尚未应用的修改"));
    apply->setObjectName(QStringLiteral("mxPrefApply"));
    apply->setToolTip(QStringLiteral("应用所有页面的修改"));
}
} // namespace MxPreferences
