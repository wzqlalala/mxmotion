#pragma once
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "mPanelHostProvider.h"
#include "mFoldSection.h"
#include <QComboBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <QLineEdit>
#include <QScrollArea>
#include <QTimer>
#include <QAbstractItemView>

namespace MxMotionExt::Trial {
// 与运动副面板共用折叠分组、控件高度、字体和宿主滚动区域。
class PropertyDock : public QWidget {
    QVBoxLayout* root;
public:
    using Fold=MechMainWindow::FoldSection;
    explicit PropertyDock(const QString& title,const QString& id) {
        setObjectName(id);setWindowTitle(title);
        root=new QVBoxLayout(this);root->setSpacing(MxFunctions::UiMetrics::rowGap());
        root->setContentsMargins(6,5,6,6);
    }
    Fold* section(const QString& title) {
        auto* box=new Fold(title,this);root->addWidget(box);return box;
    }
    QWidget* line(std::initializer_list<QWidget*> children,bool even=false) {
        auto* holder=new QWidget(this);auto* l=new QHBoxLayout(holder);
        l->setContentsMargins(0,0,0,0);l->setSpacing(MxFunctions::UiMetrics::rowGap());
        for(auto* w:children)l->addWidget(w,even?1:0);
        if(!even)l->addStretch(1);
        return holder;
    }
    QLabel* message(Fold* box,const QString& id) {
        auto* lbl=new QLabel(box);lbl->setObjectName(id);lbl->setWordWrap(true);
        lbl->setTextFormat(Qt::PlainText);lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lbl->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);box->addRow(lbl);return lbl;
    }
    static void compact(QComboBox* box) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(4);box->setMinimumWidth(0);
        box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        box->setMaxVisibleItems(16);
        int width=0;
        for(int i=0;i<box->count();++i) {
            const auto text=box->itemText(i);
            width=std::max(width,box->fontMetrics().horizontalAdvance(text)+44);
            if(!box->itemData(i,Qt::ToolTipRole).isValid())box->setItemData(i,text,Qt::ToolTipRole);
        }
        if(width>0)box->view()->setMinimumWidth(qMin(width,36*MxFunctions::UiMetrics::bodyFontSize()));
    }
    static void reveal(QWidget* widget) {
        QTimer::singleShot(0,widget,[widget] {
            for(auto* w=widget->parentWidget();w;w=w->parentWidget())
                if(auto* scroll=qobject_cast<QScrollArea*>(w)){scroll->ensureWidgetVisible(widget,0,20);break;}
        });
    }
    static void dismiss(){if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();}
    void present(bool withClose=true,QWidget* expanding=nullptr) {
        if(withClose) {
            auto* close=new QPushButton("关闭",this);close->setObjectName("mxPropertyClose");
            connect(close,&QPushButton::clicked,this,[]{dismiss();});
            root->addWidget(close,0,Qt::AlignRight);
        }
        if(expanding) root->setStretchFactor(expanding,1);
        else root->addStretch(1);
        for(auto* b:findChildren<QComboBox*>())compact(b);
        for(auto* b:findChildren<QPushButton*>()){
            if(!b->isCheckable()){
                b->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
                b->setAutoDefault(false);
            }
        }
        MotionPanelHub::instance()->mountMotionEditor(this);
    }
};
}
