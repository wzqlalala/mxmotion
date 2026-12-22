#pragma once
#include "MxMateJointRules.h"
#include "mFramelessDialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace MxMateJoints {
inline QVector<int> choose(QWidget* owner,const List& proposals) {
    MechMainWindow::mFramelessDialog dialog(owner);
    dialog.setObjectName("mxMateJoints");
    dialog.setWindowTitle("配合转运动副");
    dialog.resize(820,486);
    auto* pane=new QWidget(&dialog);
    auto* layout=new QVBoxLayout(pane);
    auto* tree=new QTreeWidget(pane);
    tree->setObjectName("mxMateJointList");
    tree->setToolTip("勾选要创建的运动副。保留装配配合和零件位置。");
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setHeaderLabels({"建议","动作体 / 基体","依据或处理建议"});
    tree->setColumnWidth(0,114);
    tree->setColumnWidth(1,244);
    tree->setTextElideMode(Qt::ElideRight);
    auto* message=new QLabel;
    message->setObjectName("mxMateJointDetail");
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    message->setMinimumHeight(message->fontMetrics().lineSpacing()*2);
    int valid=0;
    QTreeWidgetItem* first=nullptr;
    for(const auto& p:proposals) {
        auto* row=new QTreeWidgetItem(tree,QStringList{p.title(),p.label,p.reason});
        if(p.allowed()){
            ++valid;
            row->setCheckState(0,Qt::Unchecked);
            if(!first)first=row;
        } else row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
        auto detail=p.sources.join("、")+"\n"+p.label+"    "+p.reason;
        if(p.allowed()) {
            detail+="\n原点 "+xyz(p.origin)+" mm";
            if(p.type!="Spherical")detail+="    轴向 "+xyz(p.axis);
            detail+=p.reference.isEmpty()?"\n使用当前装配坐标，后续变更请复核。":"\n原点随所选零件几何更新，修改配合后请复核副型。";
        }
        for(int c=0;c<3;++c)row->setToolTip(c,detail.toHtmlEscaped().replace("\n","<br>"));
        row->setData(0,Qt::UserRole,p.allowed()?detail.section("\n",2,2):p.reason);
    }
    auto* bottom=new QHBoxLayout;
    auto* all=new QCheckBox("全选可创建项");
    all->setObjectName("mxMateJointAll");
    auto* count=new QLabel;
    auto* bar=new QDialogButtonBox;
    auto* accept=bar->addButton("创建运动副",QDialogButtonBox::AcceptRole);
    accept->setObjectName("mxCreateMateJoints");
    bar->addButton("取消",QDialogButtonBox::RejectRole);
    bottom->addWidget(all);
    bottom->addWidget(count);
    bottom->addStretch();
    bottom->addWidget(bar);
    layout->addWidget(tree,1);
    layout->addWidget(message);
    layout->addLayout(bottom);
    dialog.setContentWidget(pane);
    QVector<int> selected;
    const auto refresh=[&]{
        selected.clear();
        for(int i=0;i<proposals.size();++i)
            if(proposals[i].allowed() && tree->topLevelItem(i)->checkState(0)==Qt::Checked)selected<<i;
        accept->setEnabled(!selected.isEmpty());
        all->setEnabled(valid>0);
        all->setChecked(valid>0 && selected.size()==valid);
        count->setText(QString("已选 %1 / %2").arg(selected.size()).arg(valid));
    };
    QObject::connect(tree,&QTreeWidget::currentItemChanged,&dialog,[message](QTreeWidgetItem* item){
        if(item)message->setText(item->data(0,Qt::UserRole).toString());
    });
    QObject::connect(tree,&QTreeWidget::itemChanged,&dialog,refresh);
    QObject::connect(all,&QCheckBox::clicked,&dialog,[&](bool on){
        const QSignalBlocker block(tree);
        for(int i=0;i<proposals.size();++i)
            if(proposals[i].allowed())tree->topLevelItem(i)->setCheckState(0,on?Qt::Checked:Qt::Unchecked);
        refresh();
    });
    QObject::connect(bar,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(bar,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(proposals.isEmpty())
        message->setText("没有已启用的装配配合。请先在装配配合中保存同轴或点重合关系。");
    else tree->setCurrentItem(first?first:tree->topLevelItem(0));
    refresh();
    if(dialog.exec()!=QDialog::Accepted)return {};
    return selected;
}
} // namespace MxMateJoints
