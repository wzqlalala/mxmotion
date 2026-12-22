#pragma once
#include <QComboBox>
#include <QPlainTextEdit>
#include <QTextCursor>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QSignalBlocker>
#include <QStringList>
#include <QAbstractItemView>
#include <algorithm>

namespace MxFormulaUi {
// 有量纲表达式和普通标量表达式保留各自的参数规则。选择函数时只列当前可以求值的签名。
inline void functionChoices(QComboBox* box,int group,bool typed,bool state)
{
    const auto previous=box->currentText().section('(',0,0);
    QSignalBlocker block(box);box->clear();
    box->setProperty("physicalCatalog",typed);
    box->setProperty("stateCatalog",state);
    int selected=0,width=0;
    auto add=[&](const QString& label,const QString& text,const QString& tip) {
        const int i=box->count(),paren=text.indexOf('(');
        const int back=paren<0?0:text.size()-paren-1;
        box->addItem(label,QStringList{text,QString::number(back)});
        box->setItemData(i,label+"\n"+tip,Qt::ToolTipRole);
        if(previous==label.section('(',0,0))selected=i;
        width=qMax(width,box->fontMetrics().horizontalAdvance(label)+44);
    };
    if(group==0){
        add("sin(x)","sin()","正弦。角度可带 ° 或 rad，无量纲输入按弧度计算。");
        add("cos(x)","cos()","余弦。角度可带 ° 或 rad，无量纲输入按弧度计算。");
        add("tan(x)","tan()","正切。角度可带 ° 或 rad，无量纲输入按弧度计算。");
        add("asin(x)","asin()","反正弦。输入为 −1 至 1 的无量纲数。");
        add("acos(x)","acos()","反余弦。输入为 −1 至 1 的无量纲数。");
        add("atan(x)","atan()","反正切。输入为无量纲数。");
        add("atan2(y, x)","atan2(, )","方向角。依次输入 Y、X，两者量纲一致，不能同时为零。");
        add("sqrt(x)","sqrt()","平方根。输入应非负，量纲指数须为偶数。");
        add("abs(x)","abs()","绝对值，保留原单位。");
        add("exp(x)","exp()","指数函数。指数为无量纲数。");
        add("log(x)","log()","自然对数。输入须为正的无量纲数。");
        add("min(a, b)","min(, )","取两个同量纲值中较小的一个。");
        add("max(a, b)","max(, )","取两个同量纲值中较大的一个。");
        if(typed) {
            add("clamp(x, a, b)","clamp(, , )","将 x 限制在下限 a 与上限 b 之间，三者量纲须相同。");
            add("if_pos(x, a, b)","if_pos(, , )","x 大于零时取 a，否则取 b。a 和 b 须同量纲。");
        }
        add("step(x, x0, h0, x1, h1)","step(, , , , )","从 h0 平滑过渡到 h1。x0 和 x1 与 x 同量纲，x1 大于 x0。");
        if(typed)add("lerp(x, x0, h0, x1, h1)","lerp(, , , , )","从 h0 线性过渡到 h1。x1 大于 x0，区间外维持端值。");
        else {
            add("log10(x)","log10()","常用对数，仅用于无单位的普通表达式。");
            add("pow(a, b)","pow(, )","乘方。含单位或模型变量时用 ^ 和整数指数。");
        }
    }else if(group==1){
        add("t · 时间","t","当前仿真时间，单位为 s。");
        add("pi · 圆周率","pi","圆周率，无量纲。");
        if(state){
            add("x · 变形量","x","当前元件的变形量。");
            add("v · 变形速度","v","当前元件的变形速度。");
        }
    }
    if(box->count())box->setCurrentIndex(selected);
    box->view()->setMinimumWidth(width);
    box->setToolTip(box->currentData(Qt::ToolTipRole).toString());
}

inline void insertTemplate(QPlainTextEdit* edit,const QString& text)
{
    if(!edit || text.isEmpty())return;
    auto cursor=edit->textCursor();
    const auto start=cursor.selectionStart();
    const QString selection=cursor.selectedText();
    static const QRegularExpression gap(QStringLiteral(R"((?:\(|,)\s*(?=,|\))|\s+(?=\)))"));
    const auto m=gap.match(text);
    auto content=text;
    if(m.hasMatch() && !selection.isEmpty())content.insert(m.capturedEnd(),selection);
    cursor.insertText(content);
    if(m.hasMatch())cursor.setPosition(start+m.capturedEnd()+selection.size());
    edit->setTextCursor(cursor);edit->setFocus();
}
inline bool matches(const QString& title,const QString& text)
{
    const auto query=text.simplified();
    if(query.isEmpty())return true;
    for(const auto& word:query.split(' '))if(!title.contains(word,Qt::CaseInsensitive))return false;
    return true;
}
inline bool selectable(const QTreeWidgetItem* row)
{
    if(!row || !row->parent() || row->isHidden())return false;
    return !row->parent()->isHidden() && row->parent()->isExpanded();
}
inline void filterInputs(QTreeWidget* tree,const QString& query)
{
    const QString text=query.trimmed();
    QTreeWidgetItem* first=nullptr;
    for(int i=0;i<tree->topLevelItemCount();++i) {
        auto* group=tree->topLevelItem(i);
        int found=0;
        for(int j=0;j<group->childCount();++j) {
            auto* row=group->child(j);
            const bool match=matches(group->text(0)+" "+row->text(0)+" "+row->text(1)+" "+row->text(2),text);
            row->setHidden(!match);
            if(match){++found;if(!first)first=row;}
        }
        group->setHidden(!found);
        group->setExpanded(!text.isEmpty() || group->text(0)=="测量" || group->text(0)=="本元件");
    }
    if(!selectable(tree->currentItem()))tree->setCurrentItem(text.isEmpty()?nullptr:first);
}
}
