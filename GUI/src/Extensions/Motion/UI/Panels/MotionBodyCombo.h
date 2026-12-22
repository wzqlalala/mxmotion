#pragma once
#pragma execution_character_set("utf-8")
#include "UiMetrics.h"
#include "MxMateJointRules.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QStyleOptionComboBox>
#include <QStylePainter>

namespace MxMotionUi {
// 选体框只改变显示文字，绑定仍按 Qt::UserRole 中的运动体编号查找。
class MotionBodyCombo final : public QComboBox
{
public:
    MotionBodyCombo()
    {
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setMinimumContentsLength(4);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
        view()->setTextElideMode(Qt::ElideRight);
    }

    static void addBody(QComboBox* box, const QString& name, int id)
    {
        const auto title = MxMateJoints::cleanLabel(name,QStringLiteral("运动体"));
        const int key = Qt::UserRole + 51;
        box->addItem(title, id);
        box->setItemData(box->count()-1, title, key);
        QMap<int,QString> originals;
        for(int i=0;i<box->count();++i)
            if(box->itemData(i,key).toString()==title)originals.insert(i,title);
        const auto labels=MxMateJoints::distinctLabels(originals);
        for(auto it=labels.cbegin();it!=labels.cend();++it){
            box->setItemText(it.key(),it.value());
            box->setItemData(it.key(),it.value(),Qt::ToolTipRole);
        }
        auto* list = box->view();
        list->setMinimumWidth(qMax(list->minimumWidth(), qMin(500, box->fontMetrics().horizontalAdvance(title) + 40)));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        // 工程回填时会屏蔽 currentIndexChanged，提示仍须与实际选中项同步。
        QStyleOptionComboBox opt;
        initStyleOption(&opt);
        if (toolTip() != opt.currentText) setToolTip(opt.currentText);
        const auto field = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
        opt.currentText = fontMetrics().elidedText(opt.currentText, Qt::ElideRight, qMax(0, field.width() - 4));
        QStylePainter painter(this);
        painter.drawComplexControl(QStyle::CC_ComboBox, opt);
        painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
    }
};
}
