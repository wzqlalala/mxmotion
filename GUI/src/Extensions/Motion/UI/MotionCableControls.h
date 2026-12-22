#pragma once
#pragma execution_character_set("utf-8")
#include "MotionUiHelpers.h"
#include "UiMetrics.h"
#include <QPushButton>
#include <QLineEdit>
#include <algorithm>

namespace MxMotionExt {
// 可选上限的空文本表示不限。保留用户输入的量纲和错误表达式，检查时按字段单位求值。
inline QLineEdit* cableLimitEdit(QWidget* parent,const char* name,const QString& hint,const QString& placeholder={}) {
    auto* w=new QLineEdit(parent);
    w->setObjectName(name);
    w->setPlaceholderText(placeholder);
    w->setToolTip(hint);
    w->setMinimumWidth(0);
    w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    w->setProperty("mxKeepInvalidQuantity",true);
    return w;
}

// 表单行按外框高度排布，样式表的 min-height 却是内容高度，两边各留一个边框像素。
inline void styleCableRowAction(QPushButton* button,int pad=2,bool primary=false) {
    if (primary) styleMotionPrimaryButton(button);
    else styleMotionSecondaryButton(button);
    const int h=std::max(button->fontMetrics().height()+4,MxFunctions::UiMetrics::controlHeight());
    button->setProperty("mxBtnNoTheme",true);
    button->setProperty("mxBtnNoMinCap",true);
    button->setStyleSheet(button->styleSheet()+QStringLiteral(
        "QPushButton { width:auto; min-width:0px; padding:0px %1px; min-height:%2px; max-height:%2px; }").arg(pad).arg(h-2));
    // 使用按钮外框排版，避免系统按钮布局边距在固定高度行中将按钮向下移。
    button->setAttribute(Qt::WA_LayoutUsesWidgetRect,true);
    button->setFixedHeight(h);
    button->setMinimumWidth(0);
    button->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
}
} // namespace MxMotionExt
