#pragma once

#include "UiMetrics.h"
#include "UiPalette.h"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QtMath>
#include <QComboBox>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolButton>

namespace XiaoMaiUi {

using Metrics = MxFunctions::UiMetrics;
using Colors = MxFunctions::UiPalette;

inline QFont bodyFont()
{
    QFont font(Metrics::uiFontFamily());
    font.setPixelSize(Metrics::bodyFontSize());
    return font;
}

// 与运动副面板共用字体、控件高度和主题。仅在小迈窗口内应用，不覆盖下拉箭头及弹出列表的绘制。
inline QString controls()
{
    return QStringLiteral(
        "QWidget, QToolTip { font-family:'%1'; font-size:%2px; color:%3; }"
        "QLabel { background:transparent; border:none; }"
        "QPushButton, QToolButton, QLineEdit, QComboBox, QAbstractSpinBox, QPlainTextEdit {"
        " background:%4; border:1px solid %5; border-radius:4px; padding:0 %6px; }"
        "QComboBox QLineEdit, QAbstractSpinBox QLineEdit { background:transparent; border:none; padding:0; }"
        "QPushButton:hover, QToolButton:hover { background:%7; border-color:%8; }"
        "QPushButton:checked, QPushButton:pressed { background:%9; color:%10; border-color:%8; }"
        "QPushButton:focus, QToolButton:focus, QLineEdit:focus, QComboBox:focus,"
        " QAbstractSpinBox:focus, QPlainTextEdit:focus { border-color:%8; }"
        "QPushButton[primary='true']:enabled { background:%11; color:%12; border-color:%11; }"
        "QPushButton[primary='true']:enabled:hover { background:%13; }"
        "QPushButton[canceling='true']:enabled { background:%4; color:%14; border-color:%14; }"
        "QPushButton:disabled, QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled {"
        " background:%15; color:%16; border-color:%5; }"
        "QCheckBox:disabled { color:%16; }"
        "QListWidget, QComboBox QAbstractItemView, QTableWidget { background:%4; alternate-background-color:%15;"
        " border:1px solid %5; selection-background-color:%9; selection-color:%10; }"
        "QListWidget::item { padding:%6px; border-bottom:1px solid %5; }"
        "QListWidget::item:selected { background:%9; color:%10; }"
        "QToolTip { background:%4; border:1px solid %5; padding:4px; }")
        .arg(Metrics::uiFontFamily(), QString::number(Metrics::bodyFontSize()), Colors::textHex(),
             Colors::surfaceHex(), Colors::borderHex(), QString::number(Metrics::rowGap()),
             Colors::hoverHex(), Colors::focusHex())
        .arg(Colors::selectedHex(), Colors::selectedTextHex(),
             Colors::actionHex(), Colors::onActionHex(), Colors::actionHoverHex(), Colors::errorHex(),
             Colors::panelHex(), Colors::disabledHex());
}

inline void setupCombo(QComboBox* combo)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(4);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    combo->setMaxVisibleItems(8);
    combo->view()->setTextElideMode(Qt::ElideRight);
    combo->setFixedHeight(Metrics::controlHeight());
}

inline void applyConfig(QWidget* dialog)
{
    dialog->setFont(bodyFont());
    dialog->setStyleSheet(controls() + QStringLiteral(
        "QDialog { background:%1; }"
        "QScrollArea, QScrollArea > QWidget > QWidget { background:%2; border:none; }"
        "QTabWidget::pane { background:%2; border:1px solid %3; }"
        "QTabBar::tab { background:%1; border:1px solid %3; border-bottom:none; padding:0 %4px; height:%5px; }"
        "QTabBar::tab:selected { background:%2; color:%6; }"
        "QTableWidget { gridline-color:%3; }"
        "QHeaderView::section { background:%7; border:none; border-right:1px solid %3; border-bottom:1px solid %3; padding:0 %4px; }"
        "QPlainTextEdit { padding:4px; }")
        .arg(Colors::panelHex(), Colors::surfaceHex(), Colors::borderHex(), QString::number(Metrics::columnGap()),
             QString::number(Metrics::controlHeight()), Colors::selectedTextHex(), Colors::headerHex()));
    for (auto* combo : dialog->findChildren<QComboBox*>())
        setupCombo(combo);
    for (auto* edit : dialog->findChildren<QLineEdit*>())
        if (!qobject_cast<QComboBox*>(edit->parentWidget()) && !qobject_cast<QAbstractSpinBox*>(edit->parentWidget()))
            edit->setFixedHeight(Metrics::controlHeight());
    for (auto* spin : dialog->findChildren<QAbstractSpinBox*>())
        spin->setFixedHeight(Metrics::controlHeight());
    for (auto* button : dialog->findChildren<QPushButton*>()) {
        button->setAutoDefault(false);
        button->setFixedHeight(Metrics::controlHeight());
    }
}

inline void applyChat(QFrame* card, QFrame* header, const QString& extraRules = QString())
{
    card->setFont(bodyFont());
    card->setStyleSheet(controls() + QStringLiteral(
        "QFrame#%1 { background:%2; border:1px solid %3; }"
        "QFrame#%4 { background:%5; border-bottom:1px solid %3; }"
        "QFrame#%4 QPushButton, QFrame#%4 QToolButton { border-color:transparent; background:transparent; padding:0 %6px; }"
        "QFrame#%4 QPushButton:hover, QFrame#%4 QToolButton:hover { background:%2; }"
        "QFrame#%4 QPushButton:focus, QFrame#%4 QToolButton:focus { border-color:%7; }"
        "QScrollArea, QScrollArea > QWidget > QWidget { background:%2; border:none; }"
        "QTextBrowser { background:transparent; border:none; padding:0; }"
        "QTextBrowser[question='true'] { background:%8; color:%9; border-radius:4px; }"
        "QTextBrowser[detail='true'] { background:%10; }"
        "QLabel[status='true'] { color:%9; }"
        "QPushButton[square='true'] { padding:0; }")
        .arg(card->objectName(), Colors::surfaceHex(), Colors::borderHex(), header->objectName(),
             Colors::headerHex(), QString::number(Metrics::choiceGap()), Colors::focusHex())
        .arg(Colors::selectedHex(), Colors::selectedTextHex(), Colors::panelHex()) + extraRules);
    const int h = Metrics::controlHeight();
    const int g = Metrics::rowGap();
    header->setFixedHeight(Metrics::windowHeaderHeight());
    header->layout()->setContentsMargins(Metrics::windowInset(), 0, Metrics::choiceGap(), 0);
    header->layout()->setSpacing(0);
    for (auto* button : card->findChildren<QPushButton*>()) {
        if (button->parentWidget() == header)
            button->setFixedHeight(Metrics::windowHeaderControl());
        else if (button->property("square").toBool())
            button->setFixedSize(h, h);
        else
            button->setFixedHeight(h);
    }
    for (auto* edit : card->findChildren<QLineEdit*>())
        edit->setFixedHeight(h);
    for (auto* combo : card->findChildren<QComboBox*>())
        setupCombo(combo);
    for (auto* layout : card->findChildren<QLayout*>())
        if (layout->spacing() > 0)
            layout->setSpacing(g);
}

// 用同一 QTextDocument 排版和测量消息，连续路径可在任意字符处换行，宽表仅在消息内横滚。
class MessageView final : public QTextBrowser
{
public:
    explicit MessageView(int width, QWidget* parent)
        : QTextBrowser(parent), m_width(width)
    {
        setFrameShape(QFrame::NoFrame);
        setOpenLinks(false);
        setOpenExternalLinks(false);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setLineWrapMode(QTextEdit::FixedPixelWidth);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setPlainContent(const QString& text, bool question = false)
    {
        m_question = question;
        setProperty(question ? "question" : "detail", true);
        setPlainText(text);
        syncHeight();
    }

    void setHtmlContent(const QString& html)
    {
        setHtml(html);
        syncHeight();
    }

    void setBubbleWidth(int width)
    {
        if (width == m_width && m_level == Metrics::level())
            return;
        m_width = width;
        syncHeight();
    }

    void syncHeight()
    {
        m_level = Metrics::level();
        document()->setDefaultFont(bodyFont());
        document()->setDocumentMargin(Metrics::rowGap());
        int width = qMax(80, m_width);
        setLineWrapColumnOrWidth(width);
        document()->setTextWidth(width);
        if (m_question) {
            width = qMin(width, qCeil(document()->idealWidth()) + 2);
            setLineWrapColumnOrWidth(width);
            document()->setTextWidth(width);
        }
        const int extra = document()->size().width() > width ? horizontalScrollBar()->sizeHint().height() : 0;
        setFixedSize(width, qCeil(document()->size().height()) + extra + 1);
    }

private:
    int m_width;
    int m_level = 0;
    bool m_question = false;
};

} // namespace XiaoMaiUi
