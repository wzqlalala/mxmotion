#pragma execution_character_set("utf-8")

#include "UI/MotionFloatingTheme.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <DockWidgetTab.h>

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMainWindow>
#include <QObject>
#include <QPalette>
#include <QPointer>
#include <QScrollArea>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>

#include <algorithm>

namespace MxMotionExt
{
    namespace
    {
        QPointer<QMainWindow> g_themedMainWindow;
        bool g_hookRegistered = false;

        enum class FloatingTone
        {
            Light = 0,
            Dark = 1,
            EyeCare = 2
        };

        struct IslandPalette
        {
            QString workspace;
            QString panel;
            QString surface;
            QString surfaceTop;
            QString surfaceBot;
            QString header;
            QString border;
            QString borderStr;
            QString text;
            QString label;
            QString muted;
            QString primary;
            QString accentCyan;
            QString action;
            QString actionHov;
            QString hover;
            QString selected;
            QString selText;
            QString tableAlt;
            QString vpRim;
            QString scrollThumb;
            QString scrollHov;
        };

        FloatingTone detectActiveTone()
        {
            const QColor surf = MxFunctions::UiPalette::surface();
            if (surf.lightness() < 128)
                return FloatingTone::Dark;
            // 护眼主题底色偏柔绿（G 明显高于 R 与 B）
            if (surf.green() - surf.red() >= 6 && surf.green() - surf.blue() >= 6)
                return FloatingTone::EyeCare;
            return FloatingTone::Light;
        }

        // Concept B: 钛银冷光 · 航空精密悬浮舱（浅色 / 深色 / 护眼三主题权威色板）
        IslandPalette resolvePalette(FloatingTone tone)
        {
            IslandPalette p;
            if (tone == FloatingTone::Dark)
            {
                p.workspace   = QStringLiteral("#171c23");
                p.panel       = QStringLiteral("#131921");
                p.surface     = QStringLiteral("#1f2834");
                p.surfaceTop  = QStringLiteral("#25303f");
                p.surfaceBot  = QStringLiteral("#1b232e");
                p.header      = QStringLiteral("#263242");
                p.border      = QStringLiteral("#35455a");
                p.borderStr   = QStringLiteral("#4c607a");
                p.text        = QStringLiteral("#edf3fa");
                p.label       = QStringLiteral("#ccd7e4");
                p.muted       = QStringLiteral("#95a7bc");
                p.primary     = QStringLiteral("#38bdf8");
                p.accentCyan  = QStringLiteral("#0ea5e9");
                p.action      = QStringLiteral("#1677ff");
                p.actionHov   = QStringLiteral("#2589ff");
                p.hover       = QStringLiteral("#293c52");
                p.selected    = QStringLiteral("#1f4263");
                p.selText     = QStringLiteral("#93d5ff");
                p.tableAlt    = QStringLiteral("#232e3c");
                p.vpRim       = QStringLiteral("#3a5472");
                p.scrollThumb = QStringLiteral("#42546a");
                p.scrollHov   = QStringLiteral("#5c7593");
            }
            else if (tone == FloatingTone::EyeCare)
            {
                p.workspace   = QStringLiteral("#e0eddf");
                p.panel       = QStringLiteral("#d5e5d2");
                p.surface     = QStringLiteral("#eff7ec");
                p.surfaceTop  = QStringLiteral("#f6fbf4");
                p.surfaceBot  = QStringLiteral("#e6f1e2");
                p.header      = QStringLiteral("#e3efe0");
                p.border      = QStringLiteral("#b6cbb0");
                p.borderStr   = QStringLiteral("#97b28f");
                p.text        = QStringLiteral("#253b2b");
                p.label       = QStringLiteral("#3b5642");
                p.muted       = QStringLiteral("#58735e");
                p.primary     = QStringLiteral("#2f7d4b");
                p.accentCyan  = QStringLiteral("#3d9460");
                p.action      = QStringLiteral("#2c7546");
                p.actionHov   = QStringLiteral("#235f38");
                p.hover       = QStringLiteral("#e2f0dd");
                p.selected    = QStringLiteral("#d2e8cc");
                p.selText     = QStringLiteral("#1f5932");
                p.tableAlt    = QStringLiteral("#e9f3e5");
                p.vpRim       = QStringLiteral("#9db897");
                p.scrollThumb = QStringLiteral("#a7bfa0");
                p.scrollHov   = QStringLiteral("#84a47b");
            }
            else
            {
                // Light: Titanium Aero Mist Glass（钛银冷光 · 悬浮玻璃岛）
                p.workspace   = QStringLiteral("#dfe7f0");
                p.panel       = QStringLiteral("#d4dfec");
                p.surface     = QStringLiteral("#f7fafd");
                p.surfaceTop  = QStringLiteral("#fdfeff");
                p.surfaceBot  = QStringLiteral("#edf3f9");
                p.header      = QStringLiteral("#eaf2fa");
                p.border      = QStringLiteral("#bdd0e4");
                p.borderStr   = QStringLiteral("#a3bdd8");
                p.text        = QStringLiteral("#10243b");
                p.label       = QStringLiteral("#263f5b");
                p.muted       = QStringLiteral("#526c88");
                p.primary     = QStringLiteral("#1677ff");
                p.accentCyan  = QStringLiteral("#0ea5e9");
                p.action      = QStringLiteral("#1677ff");
                p.actionHov   = QStringLiteral("#0958d9");
                p.hover       = QStringLiteral("#e8f3ff");
                p.selected    = QStringLiteral("#dceeff");
                p.selText     = QStringLiteral("#0b57c4");
                p.tableAlt    = QStringLiteral("#f2f7fc");
                p.vpRim       = QStringLiteral("#aec7e0");
                p.scrollThumb = QStringLiteral("#b4c7dc");
                p.scrollHov   = QStringLiteral("#88a6c7");
            }
            return p;
        }

        void applyPaletteTokens(QString& css, const IslandPalette& p, int bodyPx, int helperPx, int hdrH)
        {
            css.replace(QStringLiteral("%WORKSPACE%"), p.workspace);
            css.replace(QStringLiteral("%PANEL%"), p.panel);
            css.replace(QStringLiteral("%SURFACE%"), p.surface);
            css.replace(QStringLiteral("%SURFACE_TOP%"), p.surfaceTop);
            css.replace(QStringLiteral("%SURFACE_BOT%"), p.surfaceBot);
            css.replace(QStringLiteral("%HEADER%"), p.header);
            css.replace(QStringLiteral("%BORDER%"), p.border);
            css.replace(QStringLiteral("%BORDER_STR%"), p.borderStr);
            css.replace(QStringLiteral("%TEXT%"), p.text);
            css.replace(QStringLiteral("%LABEL%"), p.label);
            css.replace(QStringLiteral("%MUTED%"), p.muted);
            css.replace(QStringLiteral("%PRIMARY%"), p.primary);
            css.replace(QStringLiteral("%ACCENT_CYAN%"), p.accentCyan);
            css.replace(QStringLiteral("%ACTION%"), p.action);
            css.replace(QStringLiteral("%ACTION_HOV%"), p.actionHov);
            css.replace(QStringLiteral("%HOVER%"), p.hover);
            css.replace(QStringLiteral("%SELECTED%"), p.selected);
            css.replace(QStringLiteral("%SEL_TEXT%"), p.selText);
            css.replace(QStringLiteral("%TABLE_ALT%"), p.tableAlt);
            css.replace(QStringLiteral("%VP_RIM%"), p.vpRim);
            css.replace(QStringLiteral("%SCROLL_THUMB%"), p.scrollThumb);
            css.replace(QStringLiteral("%SCROLL_HOV%"), p.scrollHov);
            css.replace(QStringLiteral("%BODY%"), QString::number(bodyPx));
            css.replace(QStringLiteral("%HELPER%"), QString::number(helperPx));
            css.replace(QStringLiteral("%HDR_H%"), QString::number(hdrH));
        }

        void repolishWidget(QWidget* w)
        {
            if (!w)
                return;
            if (QStyle* st = w->style())
            {
                st->unpolish(w);
                st->polish(w);
            }
            w->update();
        }

        void setStyleWithMarker(QWidget* w, const QString& marker, const QString& suffix)
        {
            if (!w)
                return;
            const QString cur = w->styleSheet();
            const int pos = cur.indexOf(marker);
            const QString base = (pos >= 0) ? cur.left(pos) : cur;
            const QString next = base + QStringLiteral("\n") + marker + QStringLiteral("\n") + suffix;
            if (cur != next)
                w->setStyleSheet(next);
        }

        // 1. 停靠区悬浮玻璃岛核心样式（覆盖宿主 1px 分割线与旧式平铺框）
        QString buildFloatingDockCss(const IslandPalette& p, int bodyPx, int helperPx, int hdrH)
        {
            QString css = QString::fromUtf8(R"(
/* === Concept B: Titanium-Glass Floating Dock Islands === */
ads--CDockManager,
ads--CDockContainerWidget {
    background-color: %PANEL%;
    border: none;
}
ads--CDockContainerWidget ads--CDockSplitter::handle,
ads--CDockSplitter::handle {
    background-color: %PANEL%;
    border: none;
}
ads--CDockContainerWidget ads--CDockSplitter::handle:horizontal,
ads--CDockSplitter::handle:horizontal {
    width: 6px;
    background-color: %PANEL%;
    border: none;
}
ads--CDockContainerWidget ads--CDockSplitter::handle:vertical,
ads--CDockSplitter::handle:vertical {
    height: 6px;
    background-color: %PANEL%;
    border: none;
}
ads--CDockContainerWidget ads--CDockSplitter::handle:horizontal:hover,
ads--CDockSplitter::handle:horizontal:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 %PANEL%, stop:0.28 %PANEL%, stop:0.32 %PRIMARY%, stop:0.68 %PRIMARY%, stop:0.72 %PANEL%, stop:1 %PANEL%);
}
ads--CDockContainerWidget ads--CDockSplitter::handle:vertical:hover,
ads--CDockSplitter::handle:vertical:hover {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 %PANEL%, stop:0.28 %PANEL%, stop:0.32 %PRIMARY%, stop:0.68 %PRIMARY%, stop:0.72 %PANEL%, stop:1 %PANEL%);
}
ads--CDockAreaWidget {
    background-color: %SURFACE_TOP%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
}
ads--CDockAreaWidget[focused="true"] {
    border: 1px solid %VP_RIM%;
}
ads--CDockAreaTitleBar {
    background-color: %HEADER%;
    border: none;
    border-bottom: 1px solid %BORDER%;
    border-top-left-radius: 8px;
    border-top-right-radius: 8px;
    min-height: %HDR_H%px;
    max-height: %HDR_H%px;
    padding: 0px 8px;
}
ads--CDockAreaTabBar,
ads--CDockAreaTabBar QWidget,
ads--CDockAreaTabBar QScrollArea,
ads--CDockAreaTabBar QScrollArea > QWidget {
    background-color: %HEADER%;
    border: none;
}
ads--CElidingLabel {
    background: transparent;
    border: none;
}
ads--CDockAreaTitleBar ads--CTitleBarButton {
    background: transparent;
    border: none;
    border-radius: 5px;
    padding: 2px;
}
ads--CDockAreaTitleBar ads--CTitleBarButton:hover {
    background-color: %HOVER%;
}
ads--CDockWidget {
    background-color: %SURFACE_TOP%;
    border: none;
    border-bottom-left-radius: 9px;
    border-bottom-right-radius: 9px;
}
ads--CDockWidget > QScrollArea {
    border: none;
    background-color: %SURFACE_TOP%;
}

/* 模型树玻璃岛内部美化 */
ads--CDockManager QTreeView,
ads--CDockManager QTreeWidget {
    background-color: %SURFACE%;
    alternate-background-color: %TABLE_ALT%;
    color: %TEXT%;
    border: none;
    outline: none;
    show-decoration-selected: 1;
    font-size: %BODY%px;
}
ads--CDockManager QTreeView::item,
ads--CDockManager QTreeWidget::item {
    min-height: 23px;
    padding: 1px 4px;
    border-radius: 5px;
    color: %TEXT%;
}
ads--CDockManager QTreeView::item:hover,
ads--CDockManager QTreeWidget::item:hover {
    background-color: %HOVER%;
}
ads--CDockManager QTreeView::item:selected,
ads--CDockManager QTreeWidget::item:selected {
    background-color: %SELECTED%;
    color: %SEL_TEXT%;
    font-weight: 600;
}

/* 停靠岛内统一冷光输入控件、按钮与表格 */
ads--CDockManager QLineEdit,
ads--CDockManager QComboBox,
ads--CDockManager QSpinBox,
ads--CDockManager QDoubleSpinBox {
    background-color: %SURFACE_TOP%;
    color: %TEXT%;
    border: 1px solid %BORDER_STR%;
    border-radius: 6px;
    padding: 2px 7px;
}
ads--CDockManager QLineEdit:hover,
ads--CDockManager QComboBox:hover,
ads--CDockManager QSpinBox:hover,
ads--CDockManager QDoubleSpinBox:hover {
    border-color: %PRIMARY%;
}
ads--CDockManager QLineEdit:focus,
ads--CDockManager QComboBox:focus,
ads--CDockManager QSpinBox:focus,
ads--CDockManager QDoubleSpinBox:focus {
    border: 1.5px solid %PRIMARY%;
}
ads--CDockManager QComboBox QAbstractItemView {
    background-color: %SURFACE_TOP%;
    color: %TEXT%;
    border: 1px solid %BORDER_STR%;
    selection-background-color: %SELECTED%;
    selection-color: %SEL_TEXT%;
    outline: none;
}
ads--CDockManager QTableView,
ads--CDockManager QTableWidget {
    background-color: %SURFACE_TOP%;
    alternate-background-color: %TABLE_ALT%;
    color: %TEXT%;
    border: none;
    gridline-color: %BORDER%;
    selection-background-color: %SELECTED%;
    selection-color: %SEL_TEXT%;
}
ads--CDockManager QTableCornerButton::section {
    background-color: %HEADER%;
    border: none;
    border-right: 1px solid %BORDER%;
    border-bottom: 1px solid %BORDER%;
}
ads--CDockManager QHeaderView::section {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %SURFACE_TOP%, stop:1 %HEADER%);
    color: %LABEL%;
    border: none;
    border-right: 1px solid %BORDER%;
    border-bottom: 1px solid %BORDER_STR%;
    padding: 4px 7px;
    font-size: %HELPER%px;
    font-weight: 600;
}
ads--CDockManager QGroupBox {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 8px;
    margin-top: 10px;
    padding: 10px 8px 8px 8px;
    font-weight: 600;
    color: %TEXT%;
}
ads--CDockManager QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 10px;
    padding: 0px 6px;
    color: %SEL_TEXT%;
    background-color: %SURFACE%;
}

/* 细柔钛银滚动条 */
ads--CDockManager QScrollBar:vertical {
    background: transparent;
    width: 7px;
    margin: 2px 1px;
}
ads--CDockManager QScrollBar::handle:vertical {
    background: %SCROLL_THUMB%;
    border-radius: 3px;
    min-height: 24px;
}
ads--CDockManager QScrollBar::handle:vertical:hover {
    background: %SCROLL_HOV%;
}
ads--CDockManager QScrollBar::add-line:vertical,
ads--CDockManager QScrollBar::sub-line:vertical,
ads--CDockManager QScrollBar::add-page:vertical,
ads--CDockManager QScrollBar::sub-page:vertical {
    background: transparent;
    height: 0px;
}
ads--CDockManager QScrollBar:horizontal {
    background: transparent;
    height: 7px;
    margin: 1px 2px;
}
ads--CDockManager QScrollBar::handle:horizontal {
    background: %SCROLL_THUMB%;
    border-radius: 3px;
    min-width: 24px;
}
ads--CDockManager QScrollBar::handle:horizontal:hover {
    background: %SCROLL_HOV%;
}
ads--CDockManager QScrollBar::add-line:horizontal,
ads--CDockManager QScrollBar::sub-line:horizontal,
ads--CDockManager QScrollBar::add-page:horizontal,
ads--CDockManager QScrollBar::sub-page:horizontal {
    background: transparent;
    width: 0px;
}
)");
            applyPaletteTokens(css, p, bodyPx, helperPx, hdrH);
            return css;
        }

        // 2. 单个 ADS 页签玻璃书签卡样式（激活白卡顶蓝边 + 非激活柔细竖分隔线，栏间边界清晰分明）
        void styleDockTab(ads::CDockWidgetTab* tab, const IslandPalette& p, int bodyPx, int hdrH)
        {
            if (!tab)
                return;
            const bool active = tab->isActiveTab();
            const int tabH = std::max(27, hdrH - 1);

            QString tabQss;
            if (active)
            {
                tabQss = QStringLiteral(
                    "ads--CDockWidgetTab { "
                    "  background-color:%1; color:%2; "
                    "  border:1px solid %3; border-top:2px solid %4; border-bottom:none; "
                    "  border-top-left-radius:6px; border-top-right-radius:6px; "
                    "  padding:0px 12px; margin-top:2px; margin-right:2px; "
                    "  min-height:%5px; max-height:%5px; }"
                    "ads--CDockWidgetTab ads--CElidingLabel, ads--CDockWidgetTab QLabel { "
                    "  background:transparent; color:%2; "
                    "  font-family:'Microsoft YaHei UI','Segoe UI',sans-serif; font-size:%6px; font-weight:600; border:none; }"
                    "#tabCloseButton { background:transparent; border:none; border-radius:4px; margin-left:6px; padding:1px; }"
                    "#tabCloseButton:hover { background-color:%7; }")
                    .arg(p.surfaceTop, p.selText, p.borderStr, p.primary)
                    .arg(std::max(25, tabH - 2))
                    .arg(bodyPx)
                    .arg(p.selected);
            }
            else
            {
                tabQss = QStringLiteral(
                    "ads--CDockWidgetTab { "
                    "  background-color:%1; color:%2; "
                    "  border:none; border-right:1px solid %3; "
                    "  padding:0px 12px; margin-top:3px; margin-bottom:2px; margin-right:1px; "
                    "  min-height:%4px; max-height:%4px; }"
                    "ads--CDockWidgetTab:hover { "
                    "  background-color:%5; border:1px solid %6; border-bottom:none; "
                    "  border-top-left-radius:6px; border-top-right-radius:6px; margin-bottom:0px; }"
                    "ads--CDockWidgetTab ads--CElidingLabel, ads--CDockWidgetTab QLabel { "
                    "  background:transparent; color:%2; "
                    "  font-family:'Microsoft YaHei UI','Segoe UI',sans-serif; font-size:%7px; font-weight:400; border:none; }"
                    "ads--CDockWidgetTab:hover ads--CElidingLabel, ads--CDockWidgetTab:hover QLabel { color:%8; }"
                    "#tabCloseButton { background:transparent; border:none; border-radius:4px; margin-left:6px; padding:1px; }"
                    "#tabCloseButton:hover { background-color:%9; }")
                    .arg(p.header, p.label, p.borderStr)
                    .arg(std::max(23, tabH - 5))
                    .arg(p.hover, p.border)
                    .arg(bodyPx)
                    .arg(p.text, p.selected);
            }

            if (tab->styleSheet() != tabQss)
            {
                tab->setStyleSheet(tabQss);
                repolishWidget(tab);
                for (QLabel* lb : tab->findChildren<QLabel*>())
                {
                    QPalette lp = lb->palette();
                    lp.setColor(QPalette::WindowText, QColor(active ? p.selText : p.label));
                    lb->setPalette(lp);
                    repolishWidget(lb);
                }
            }
        }

        // 3. 顶部悬浮玻璃 Ribbon 功能舱皮肤
        void styleFloatingRibbon(QMainWindow* mainWindow, const IslandPalette& p, int bodyPx, int helperPx, int hdrH)
        {
            QWidget* menuWrapper = mainWindow ? mainWindow->menuWidget() : nullptr;
            if (!menuWrapper)
                return;

            // 外层容器铺设钛银雾面底板，令 Ribbon 功能舱自然悬浮
            if (menuWrapper->objectName().isEmpty())
                menuWrapper->setObjectName(QStringLiteral("mxFloatingMenuWrapper"));
            setStyleWithMarker(
                menuWrapper,
                QStringLiteral("/*MX_FLOATING_WRAPPER*/"),
                QStringLiteral("#%1 { background-color: %2; }").arg(menuWrapper->objectName(), p.panel));

            // 定位标题栏与功能区主体
            QWidget* menuWidget = menuWrapper->findChild<QWidget*>(QStringLiteral("mMenuWidget"));
            if (menuWidget)
            {
                menuWidget->setAttribute(Qt::WA_StyledBackground, true);
                if (auto* wLay = menuWrapper->layout())
                {
                    wLay->setSpacing(3);
                    wLay->setContentsMargins(0, 0, 0, 0);
                }

                // 为 mMenuWidget 本身赋予 10px 圆角钛银冷光玻璃悬浮顶舱外观
                QString ribCss = QString::fromUtf8(R"(
QWidget#mMenuWidget {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %SURFACE_TOP%, stop:0.30 %HEADER%, stop:0.31 %SURFACE_TOP%, stop:1 %SURFACE_BOT%);
    border: 1px solid %BORDER%;
    border-radius: 10px;
    margin: 2px 6px 0px 6px;
}
QWidget#mMenuWidget > QWidget,
QWidget#mMenuWidget QScrollArea,
QWidget#mMenuWidget QScrollArea > QWidget,
QWidget#mMenuWidget QScrollArea > QWidget > QWidget,
QWidget#mMenuWidget QStackedWidget,
QWidget#mMenuWidget QStackedWidget > QWidget {
    background: transparent;
    border: none;
}
QWidget#mMenuWidget QLabel {
    color: %MUTED%;
    background: transparent;
}
QWidget#mMenuWidget QFrame[frameShape="5"],
QWidget#mMenuWidget QFrame[frameShape="4"] {
    color: %BORDER%;
}
)");
                applyPaletteTokens(ribCss, p, bodyPx, helperPx, hdrH);
                setStyleWithMarker(menuWidget, QStringLiteral("/*MX_FLOATING_RIBBON*/"), ribCss);

                if (auto* innerLay = menuWidget->layout())
                {
                    const QMargins cm = innerLay->contentsMargins();
                    if (cm.left() < 10 || cm.right() < 10)
                        innerLay->setContentsMargins(10, 4, 10, 2);
                }
            }

            // 自绘标题栏：柔和钛银顶带与托盘融为一体（不改按钮几何与自绘）
            for (QWidget* child : menuWrapper->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
            {
                if (!child || child == menuWidget)
                    continue;
                const char* cls = child->metaObject() ? child->metaObject()->className() : "";
                if (QString::fromLatin1(cls).contains(QStringLiteral("TitleBar"), Qt::CaseInsensitive))
                {
                    QPalette tp = child->palette();
                    tp.setColor(QPalette::Window, QColor(p.panel));
                    tp.setColor(QPalette::WindowText, QColor(p.text));
                    child->setPalette(tp);
                    child->setAutoFillBackground(true);
                    if (child->objectName().isEmpty())
                        child->setObjectName(QStringLiteral("mxFloatingTitleBar"));
                    setStyleWithMarker(
                        child,
                        QStringLiteral("/*MX_FLOATING_TITLE*/"),
                        QStringLiteral("#%1 { background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 %2, stop:1 %3); border:none; }")
                            .arg(child->objectName(), p.header, p.panel));
                }
            }
        }

        // 4. 三维视口冷光顶条（与左侧模型/参数 30px 栏头像素级齐平）
        void styleViewportToolBars(ads::CDockManager* dockMgr, const IslandPalette& p, int bodyPx, int helperPx, int hdrH)
        {
            if (!dockMgr)
                return;
            QString tbCss = QString::fromUtf8(R"(
QToolBar {
    background-color: %HEADER%;
    border: none;
    border-bottom: 1px solid %BORDER%;
    min-height: %HDR_H%px;
    padding: 0px 3px;
    spacing: 1px;
}
QToolBar::separator {
    background: %BORDER%;
    width: 1px;
    margin: 5px 3px;
}
QToolBar QToolButton {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 5px;
    padding: 1px;
    color: %TEXT%;
}
QToolBar QToolButton:hover {
    background-color: %HOVER%;
    border-color: %BORDER_STR%;
    color: %SEL_TEXT%;
}
QToolBar QToolButton:checked,
QToolBar QToolButton:pressed {
    background-color: %SELECTED%;
    border-color: %PRIMARY%;
    color: %SEL_TEXT%;
}
QToolBar QComboBox,
QToolBar QDoubleSpinBox,
QToolBar QSpinBox {
    background-color: %SURFACE_TOP%;
    border: 1px solid %BORDER_STR%;
    border-radius: 5px;
    color: %TEXT%;
    min-height: 21px;
    padding: 0px 5px;
}
QToolBar QLabel {
    color: %LABEL%;
    background: transparent;
}
)");
            applyPaletteTokens(tbCss, p, bodyPx, helperPx, hdrH);

            for (QToolBar* tb : dockMgr->findChildren<QToolBar*>())
            {
                if (!tb)
                    continue;
                setStyleWithMarker(tb, QStringLiteral("/*MX_FLOATING_VPTB*/"), tbCss);
            }
        }

        // 5. 底部悬浮冷光玻璃状态胶囊
        void styleFloatingStatusBar(QMainWindow* mainWindow, const IslandPalette& p, int bodyPx, int helperPx, int hdrH)
        {
            QStatusBar* sb = mainWindow ? mainWindow->statusBar() : nullptr;
            if (!sb)
                return;

            // 外壳透明露出雾面托盘，左右下各留 6px / 5px 呼吸缝，内部 container 浮起为圆角玻璃胶囊
            sb->setFixedHeight(32);
            sb->setContentsMargins(6, 0, 6, 5);
            sb->setSizeGripEnabled(false);

            QString sbCss = QString::fromUtf8(R"(
QStatusBar {
    background-color: %PANEL%;
    border: none;
    color: %LABEL%;
    font-size: %HELPER%px;
}
QStatusBar::item {
    border: none;
}
QWidget#mxFloatingStatusPill {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %SURFACE_TOP%, stop:1 %HEADER%);
    border: 1px solid %BORDER_STR%;
    border-radius: 7px;
}
QWidget#mxFloatingStatusPill QLabel {
    color: %LABEL%;
    background: transparent;
    font-size: %HELPER%px;
}
QStatusBar QProgressBar {
    border: 1px solid %BORDER_STR%;
    border-radius: 5px;
    background-color: %SURFACE_TOP%;
    text-align: center;
    font-size: %HELPER%px;
    max-height: 15px;
}
QStatusBar QProgressBar::chunk {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %PRIMARY%, stop:1 %ACCENT_CYAN%);
    border-radius: 4px;
}
)");
            applyPaletteTokens(sbCss, p, bodyPx, helperPx, hdrH);

            for (QWidget* ch : sb->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
            {
                if (!ch || ch->layout() == nullptr)
                    continue;
                ch->setObjectName(QStringLiteral("mxFloatingStatusPill"));
                ch->setAttribute(Qt::WA_StyledBackground, true);
                ch->layout()->setContentsMargins(10, 0, 10, 0);
                break;
            }

            setStyleWithMarker(sb, QStringLiteral("/*MX_FLOATING_SB*/"), sbCss);
        }

        // 6. 刷新所有 ADS 页签与停靠区（排在宿主 singleShot(0) 之后执行）
        void polishAllDockTabsAndAreas(ads::CDockManager* dockMgr)
        {
            if (!dockMgr)
                return;
            const FloatingTone tone = detectActiveTone();
            const IslandPalette pal = resolvePalette(tone);
            const int bodyPx = std::max(12, MxFunctions::UiMetrics::bodyFontSize());
            const int hdrH = std::max(30, MxFunctions::UiMetrics::windowHeaderHeight());

            // 确保每个停靠区标题栏高度齐平 30px 且避开外圆角（左留 8px、右留 6px）
            for (ads::CDockAreaWidget* area : dockMgr->findChildren<ads::CDockAreaWidget*>())
            {
                if (!area)
                    continue;
                if (ads::CDockAreaTitleBar* tb = area->titleBar())
                {
                    tb->setFixedHeight(hdrH);
                    if (QLayout* lay = tb->layout())
                        lay->setContentsMargins(8, 0, 6, 0);
                }
                if (!area->property("mxFloatingAreaHooked").toBool())
                {
                    area->setProperty("mxFloatingAreaHooked", true);
                    QPointer<ads::CDockManager> dmPtr(dockMgr);
                    QObject::connect(area, &ads::CDockAreaWidget::currentChanged, area, [dmPtr](int) {
                        QTimer::singleShot(0, dmPtr.data(), [dmPtr]() {
                            if (dmPtr)
                                polishAllDockTabsAndAreas(dmPtr.data());
                        });
                    });
                }
            }

            // 覆盖每个 CDockWidgetTab 的内联背景，并绑定页签切换回调保持永不退化
            for (ads::CDockWidgetTab* tab : dockMgr->findChildren<ads::CDockWidgetTab*>())
            {
                if (!tab)
                    continue;
                tab->setFixedHeight(std::max(27, hdrH - 1));
                styleDockTab(tab, pal, bodyPx, hdrH);

                if (!tab->property("mxFloatingTabHooked").toBool())
                {
                    tab->setProperty("mxFloatingTabHooked", true);
                    QPointer<ads::CDockWidgetTab> tabGuard(tab);
                    QObject::connect(tab, &ads::CDockWidgetTab::activeTabChanged, tab, [tabGuard]() {
                        // QueuedConnection 确保排在宿主 updateTabBackground 之后再刷一遍蓝底线样式
                        QTimer::singleShot(0, tabGuard.data(), [tabGuard]() {
                            if (!tabGuard)
                                return;
                            const FloatingTone t = detectActiveTone();
                            const IslandPalette p = resolvePalette(t);
                            const int bPx = std::max(12, MxFunctions::UiMetrics::bodyFontSize());
                            const int hPx = std::max(30, MxFunctions::UiMetrics::windowHeaderHeight());
                            styleDockTab(tabGuard.data(), p, bPx, hPx);
                        });
                    });
                }
            }

            // 清理停靠项内联底色与 QScrollArea 灰框，防止与圆角玻璃岛打架
            for (ads::CDockWidget* dock : dockMgr->findChildren<ads::CDockWidget*>())
            {
                if (!dock)
                    continue;
                const QString obj = dock->objectName();
                if (!obj.contains(QStringLiteral("PostWidow"), Qt::CaseInsensitive))
                {
                    const QString cleanDockQss = QStringLiteral(
                        "ads--CDockWidget { background-color: %1; border: none; border-bottom-left-radius: 9px; border-bottom-right-radius: 9px; }")
                        .arg(pal.surfaceTop);
                    if (dock->styleSheet() != cleanDockQss)
                        dock->setStyleSheet(cleanDockQss);
                }
                for (QScrollArea* sa : dock->findChildren<QScrollArea*>())
                {
                    if (sa && sa->frameShape() != QFrame::NoFrame)
                        sa->setFrameShape(QFrame::NoFrame);
                }
            }

            // 同步视口冷光工具条
            const int helperPx = std::max(11, bodyPx - 1);
            styleViewportToolBars(dockMgr, pal, bodyPx, helperPx, hdrH);
        }
    } // namespace

    bool MotionFloatingTheme::isDarkThemeActive()
    {
        return detectActiveTone() == FloatingTone::Dark;
    }

    QString MotionFloatingTheme::modernDialogQss(bool dark)
    {
        const FloatingTone tone = dark ? FloatingTone::Dark : detectActiveTone();
        const IslandPalette p = resolvePalette(dark ? FloatingTone::Dark : tone);
        QString qss = QString::fromUtf8(R"(
QDialog {
    background-color: %PANEL%;
    color: %TEXT%;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QLabel {
    color: %TEXT%;
    background: transparent;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QLabel#MutedHint {
    color: %MUTED%;
    font-size: 11px;
}
QLabel#DialogHeroTitle {
    color: %TEXT%;
    font-size: 15px;
    font-weight: 700;
}
QLabel#DialogBadge {
    color: %SEL_TEXT%;
    background-color: %SELECTED%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
    padding: 2px 9px;
    font-size: 11px;
    font-weight: 600;
}
QListWidget#DialogNavList {
    background-color: %SURFACE_TOP%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
    padding: 6px;
    outline: none;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QListWidget#DialogNavList::item {
    padding: 8px 10px;
    margin: 2px 0px;
    border-radius: 6px;
    color: %LABEL%;
}
QListWidget#DialogNavList::item:hover {
    background-color: %HOVER%;
    color: %TEXT%;
}
QListWidget#DialogNavList::item:selected {
    background-color: %SELECTED%;
    color: %SEL_TEXT%;
    font-weight: 600;
}
QFrame#DialogCardPane,
QFrame#PropCard {
    background-color: %SURFACE_TOP%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
}
QGroupBox {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 8px;
    margin-top: 10px;
    padding: 10px 10px 8px 10px;
    font-weight: 600;
    color: %TEXT%;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 10px;
    padding: 0 6px;
    color: %SEL_TEXT%;
}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit, QTextBrowser {
    background-color: %SURFACE_TOP%;
    color: %TEXT%;
    border: 1px solid %BORDER_STR%;
    border-radius: 6px;
    padding: 4px 8px;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus {
    border: 1.5px solid %PRIMARY%;
}
QComboBox QAbstractItemView {
    background-color: %SURFACE_TOP%;
    color: %TEXT%;
    border: 1px solid %BORDER_STR%;
    selection-background-color: %SELECTED%;
    selection-color: %SEL_TEXT%;
}
QPushButton {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %SURFACE_TOP%, stop:1 %HEADER%);
    color: %TEXT%;
    border: 1px solid %BORDER_STR%;
    border-radius: 6px;
    padding: 5px 12px;
    min-height: 26px;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QPushButton:hover {
    background-color: %HOVER%;
    border-color: %PRIMARY%;
    color: %SEL_TEXT%;
}
QPushButton#PrimaryBtn, QPushButton#PrimaryActionBtn {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %PRIMARY%, stop:1 %ACCENT_CYAN%);
    color: #ffffff;
    border: 1px solid %ACTION_HOV%;
    font-weight: 600;
}
QPushButton#PrimaryBtn:hover, QPushButton#PrimaryActionBtn:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %ACTION_HOV%, stop:1 %PRIMARY%);
    border-color: %ACTION_HOV%;
    color: #ffffff;
}
QPushButton:disabled {
    color: %MUTED%;
    background-color: %SURFACE_BOT%;
    border-color: %BORDER%;
}
QTabWidget::pane {
    border: 1px solid %BORDER%;
    border-radius: 8px;
    background-color: %SURFACE_TOP%;
    top: -1px;
}
QTabBar::tab {
    background-color: %HEADER%;
    color: %MUTED%;
    border: 1px solid %BORDER%;
    border-bottom: none;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    padding: 6px 14px;
    margin-right: 3px;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
QTabBar::tab:selected {
    background-color: %SURFACE_TOP%;
    color: %SEL_TEXT%;
    font-weight: 600;
    border-bottom: 2px solid %PRIMARY%;
}
QCheckBox {
    color: %TEXT%;
    spacing: 6px;
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 12px;
}
)");
        applyPaletteTokens(qss, p, 12, 11, 30);
        return qss;
    }

    void MotionFloatingTheme::applyToMainWindow(QMainWindow* mainWindow)
    {
        if (!mainWindow)
            return;

        QCoreApplication::setAttribute(Qt::AA_DisableWindowContextHelpButton, true);

        const FloatingTone tone = detectActiveTone();
        const IslandPalette pal = resolvePalette(tone);
        const int bodyPx = std::max(12, MxFunctions::UiMetrics::bodyFontSize());
        const int helperPx = std::max(11, bodyPx - 1);
        const int hdrH = std::max(30, MxFunctions::UiMetrics::windowHeaderHeight());

        // 1. 主窗口整体铺设钛银冷光雾面底板（作为所有悬浮玻璃岛的统一托盘）
        if (mainWindow->objectName().isEmpty())
            mainWindow->setObjectName(QStringLiteral("mxFloatingMainWindow"));
        {
            QPalette mp = mainWindow->palette();
            mp.setColor(QPalette::Window, QColor(pal.panel));
            mainWindow->setPalette(mp);
            setStyleWithMarker(
                mainWindow,
                QStringLiteral("/*MX_FLOATING_MAINWIN*/"),
                QStringLiteral("QMainWindow#%1 { background-color: %2; }")
                    .arg(mainWindow->objectName(), pal.panel));
        }

        // 2. 顶部悬浮玻璃 Ribbon 功能舱与柔和冷银标题栏
        styleFloatingRibbon(mainWindow, pal, bodyPx, helperPx, hdrH);

        // 3. 停靠区悬浮玻璃岛阵（外圈 6px 雾面留白 + 岛间 7px 呼吸分隔槽 + 10px 圆角玻璃卡）
        if (ads::CDockManager* dockMgr = mainWindow->findChild<ads::CDockManager*>())
        {
            dockMgr->setContentsMargins(6, 5, 6, 5);
            setStyleWithMarker(
                dockMgr,
                QStringLiteral("/*MX_FLOATING_DOCK_ISLANDS*/"),
                buildFloatingDockCss(pal, bodyPx, helperPx, hdrH));

            // 立即刷一轮，再排队一轮在宿主 mDockLayoutManager::applyTheme 末尾 singleShot(0) 之后兜底覆盖
            polishAllDockTabsAndAreas(dockMgr);
            QPointer<ads::CDockManager> dmGuard(dockMgr);
            QTimer::singleShot(15, dockMgr, [dmGuard]() {
                if (dmGuard)
                    polishAllDockTabsAndAreas(dmGuard.data());
            });
        }

        // 4. 底部悬浮玻璃状态胶囊（同样排队补刷一轮，防宿主 mStatusBar::applyTheme 覆写）
        styleFloatingStatusBar(mainWindow, pal, bodyPx, helperPx, hdrH);
        QPointer<QMainWindow> mwGuard(mainWindow);
        QTimer::singleShot(15, mainWindow, [mwGuard]() {
            if (!mwGuard)
                return;
            const FloatingTone t = detectActiveTone();
            const IslandPalette p = resolvePalette(t);
            const int bPx = std::max(12, MxFunctions::UiMetrics::bodyFontSize());
            styleFloatingStatusBar(mwGuard.data(), p, bPx, std::max(11, bPx - 1), std::max(30, MxFunctions::UiMetrics::windowHeaderHeight()));
        });
    }

    void MotionFloatingTheme::install(QMainWindow* mainWindow)
    {
        if (!mainWindow)
            return;
        g_themedMainWindow = mainWindow;

        if (!g_hookRegistered)
        {
            g_hookRegistered = true;
            MechMainWindow::ThemeManager::addDockThemeExtraApplier([]() {
                if (g_themedMainWindow)
                    MotionFloatingTheme::applyToMainWindow(g_themedMainWindow.data());
            });
        }

        applyToMainWindow(mainWindow);
    }
} // namespace MxMotionExt
