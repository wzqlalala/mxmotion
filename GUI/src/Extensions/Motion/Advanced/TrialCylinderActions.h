#pragma once

#include "TrialDesktopActions.h"
#include "MotionMeasurementPanels.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QScrollBar>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTableView>
#include <QToolButton>
#include <QTreeView>
#include <cmath>

namespace MxMotionExt::Trial {

// 练习 21 使用已求解的正反装双缸。树节点单击进入即时编辑，仅读取方向，不写回模型。
inline bool cylinderActions(QWidget* main,int id,const QDir& out,QString& notes) {
    if(!main || id!=21)return false;
    DesktopActions ui(main,out,"21-cylinder",notes);
    const auto original=measurementDocument();
    const auto fail=[&](const QString& reason){
        notes+=" "+reason+"。";ui.save("check");return false;
    };
    const auto view=[&](const QString& tag,int ms=1550){
        ui.settle(ms);return ui.save(tag);
    };
    // 功能区“液压缸”会新建对象。查看已有安装方向从模型树进入。
    if(!ui.ribbon("机电液","液压缸"))return fail("未找到机电液页");
    ui.settle(600);
    const auto findNode=[](const auto& self,QAbstractItemModel* model,QModelIndex parent,
                           const QString& name,int depth)->QModelIndex {
        for(int r=0;r<model->rowCount(parent);++r) {
            const auto idx=model->index(r,0,parent);
            if(idx.data().toString()==name)return idx;
            if(depth>0 && model->hasChildren(idx)) {
                const auto child=self(self,model,idx,name,depth-1);
                if(child.isValid())return child;
            }
        }
        return {};
    };
    const auto inspect=[&](int n) {
        const auto cylinder=original.entity("hydraulicCylinders",n);
        const auto name=cylinder["name"].toString();
        if(name.isEmpty())return false;
        QTreeView* tree=nullptr;
        QModelIndex node;
        for(auto* t:main->findChildren<QTreeView*>()){
            if(!t->isVisible() || !t->model())continue;
            node=findNode(findNode,t->model(),t->rootIndex(),name,4);
            if(node.isValid()){tree=t;break;}
        }
        if(!tree){notes+=" 模型树缺少"+name;return false;}
        const auto clickRow=[&](const QModelIndex& idx){
            auto* area=tree->viewport();
            auto rect=tree->visualRect(idx);
            // 高清小窗口下分组可能在可见区域下方，使用滚动条的翻页区。
            for(int page=0;page<5 && !rect.isEmpty() && !area->rect().contains(rect.center());++page){
                auto* scroll=tree->verticalScrollBar();
                const int margin=scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent,nullptr,scroll)+2;
                const auto y=rect.center().y()<0?margin:scroll->height()-margin;
                const auto before=scroll->value();
                if(!ui.tap(scroll,{scroll->width()/2,y}) || scroll->value()==before)return false;
                rect=tree->visualRect(idx);
            }
            const auto visible=rect.intersected(area->rect());
            if(visible.isEmpty())return false;
            return ui.tap(area,{qMin(visible.left()+54,visible.center().x()),visible.center().y()});
        };
        QList<QModelIndex> chain;
        for(auto p=node.parent();p.isValid() && p!=tree->rootIndex();p=p.parent())chain.prepend(p);
        for(const auto& parent:chain)if(!tree->isExpanded(parent)){
            if(!clickRow(parent))return false;
            if(!tree->isExpanded(parent))ui.key(tree,Qt::Key_Right);
            ui.wait(250);
            if(!tree->isExpanded(parent))return false;
        }
        if(!clickRow(node))return false;
        ui.wait(270);
        auto* sign=qobject_cast<QComboBox*>(ui.visible("native_extensionDirection"));
        auto* joint=qobject_cast<QComboBox*>(ui.visible("native_targetJointId"));
        if(!sign || !joint || sign->visibleRegion().isEmpty() ||
            joint->currentData().toInt()!=cylinder["targetJointId"].toInt(-1) ||
            sign->currentData().toString()!=(n==1?"AlongAxis":"AgainstAxis") ||
            !sign->toolTip().contains(n==1?"同时增加":"减少"))return false;
        notes+=" "+name+" "+sign->currentText()+"。";
        if(!view(n==1?"along":"against",1850))return false;
        if(n==2){
            // 打开方向选项后按 Esc 取消，不触发即时编辑和结果失效。
            if(!ui.tap(sign,{sign->width()-10,sign->height()/2}))return false;
            auto* choices=sign->view();
            if(!choices || !choices->isVisible())return false;
            const bool saved=view("options",950);
            ui.key(choices,Qt::Key_Escape);
            if(!saved || choices->isVisible() || sign->currentData()!="AgainstAxis")return false;
        }
        return true;
    };
    if(!inspect(1) || !inspect(2))return fail("无法核对两种安装方向");
    auto* monitor=ui.ribbon("运动结果","mxOpenNumericalMonitor");
    ui.settle(530);
    if(!ui.tap(monitor))return fail("数值监测未打开");
    const auto check=[&](const QString& key,bool on){
        auto* box=qobject_cast<QCheckBox*>(ui.visible(key));
        return box && (box->isChecked()==on ||
                       (ui.tap(box,{8,box->height()/2}) && box->isChecked()==on));
    };
    if(!check("mxCurrentOnly",true) || !check("mxOnlyWatched",true) || !check("mxInlineCurve",true))
        return fail("未显示关注项与同屏曲线");
    auto* table=qobject_cast<QTableView*>(ui.visible("mxReadoutTable"));
    auto* units=qobject_cast<QComboBox*>(ui.visible("mxMonitorUnits"));
    auto* search=qobject_cast<QLineEdit*>(ui.visible("mxMonitorSearch"));
    if(!table || !table->model() || !units || !search || !ui.visible("mxReadoutTrend"))
        return fail("监测表或曲线不可见");
    auto* play=ui.ribbon("运动结果","动画与柔性云图");
    ui.settle(520);
    if(!ui.tap(play))return fail("回放面板未打开");
    ui.wait(370);
    auto* bar=qobject_cast<QSlider*>(ui.visible("mxAnimationTimeline"));
    if(!bar || !bar->isEnabled() || bar->maximum()!=360 || !ui.choose(bar->window(),"适应全程运动范围"))
        return fail("未获得双缸全程 361 帧");
    ui.wait(320);
    const auto select=[&](const QString& variable,int n){
        const auto key=QString("hydraulicCylinders/%1/%2/0").arg(n).arg(variable);
        for(int i=0;i<table->model()->rowCount();++i){
            const auto row=table->model()->index(i,1);
            if(row.data(Qt::UserRole)!=key)continue;
            const auto target=table->visualRect(row).center();
            return table->viewport()->rect().contains(target) && ui.tap(table->viewport(),target) &&
                table->currentIndex().row()==i;
        }
        notes+=" 未找到 "+key;return false;
    };
    const auto drag=[&](int frame){
        QStyleOptionSlider opt;opt.initFrom(bar);opt.orientation=bar->orientation();
        opt.minimum=bar->minimum();opt.maximum=bar->maximum();opt.upsideDown=bar->invertedAppearance();
        opt.sliderPosition=opt.sliderValue=bar->value();
        const auto handle=bar->style()->subControlRect(QStyle::CC_Slider,&opt,QStyle::SC_SliderHandle,bar);
        const int x=handle.width()/2+QStyle::sliderPositionFromValue(0,bar->maximum(),frame,
            bar->width()-handle.width(),opt.upsideDown);
        if(!ui.slide(bar,handle.center(),{x,handle.center().y()},ui.isRecording()?62:14))return false;
        for(int k=0;k<6 && bar->value()!=frame;++k)ui.key(bar,bar->value()<frame?Qt::Key_Right:Qt::Key_Left);
        ui.wait(270);
        auto* clock=qobject_cast<QLabel*>(ui.visible("mxReadoutClock"));
        return bar->value()==frame && clock && clock->text().contains(QString("第 %1 / 361").arg(frame+1));
    };
    // 仅在监测表中读取实算数值。与同一练习独立复算的两帧对照，国际单位按比例核对。
    const auto pair=[&](const QString& var,const QString& unit,double expected,bool opposite=true){
        double readings[2]{};
        for(int n=1;n<=2;++n){
            const auto key=QString("hydraulicCylinders/%1/%2/0").arg(n).arg(var);
            bool valid=false;
            for(int row=0;row<table->model()->rowCount();++row){
                if(table->model()->index(row,1).data(Qt::UserRole)!=key)continue;
                if(table->model()->index(row,4).data()!=unit)return false;
                readings[n-1]=table->model()->index(row,3).data().toString().toDouble(&valid);
                break;
            }
            if(!valid || !std::isfinite(readings[n-1]))return false;
        }
        notes+=QString(" %1 s %2 正装 %3，反装 %4 %5。").arg(bar->value()/1000.).arg(var)
            .arg(readings[0],0,'g',9).arg(readings[1],0,'g',9).arg(unit);
        const double tol=unit=="m"?.00001:.01;
        return std::abs(readings[0]-expected)<tol && std::abs(readings[1]-(opposite?-expected:expected))<tol;
    };
    const auto changeUnits=[&](int index){
        if(!ui.tap(units,{units->width()-10,units->height()/2}))return false;
        auto* list=units->view();
        if(!list || !list->isVisible() || index<0 || index>=units->count())return false;
        ui.settle(550);
        // 下拉视图的布局宽度可能超过弹出框。只点可见且命中目标行的区域；
        // 如果无法命中，用已展开列表的方向键选中同一行，确认后再核对单位和读数。
        auto* viewport=list->viewport();
        const auto item=list->model()->index(index,units->modelColumn(),list->rootIndex());
        const auto rect=list->visualRect(item).intersected(viewport->rect());
        if(!rect.isEmpty() && list->indexAt(rect.center())==item)
            ui.tap(viewport,rect.center());
        if(list->isVisible()){
            if(list->currentIndex()!=item)
                ui.key(list,index==0?Qt::Key_Home:Qt::Key_End);
            if(list->currentIndex()==item)ui.key(list,Qt::Key_Return);
        }
        if(list->isVisible())ui.key(list,Qt::Key_Escape);
        const bool changed=!list->isVisible() && units->currentIndex()==index;
        if(!changed)notes+=QString(" 切换单位 %1 失败，当前为 %2。").arg(units->itemText(index),units->currentText());
        return changed;
    };
    if(!select("AxisDisplacement",1) || !view("initial",950) || !drag(159) ||
       !pair("AxisDisplacement","mm",15.224834) || !view("extension") ||
       !select("AxisDisplacement",2) || !view("reverse"))
        return fail("伸出段沿副轴位移未通过核对");
    if(!check("mxOnlyWatched",false) || !ui.replaceText(search,"沿副轴速度") || !select("AxisVelocity",1) ||
       !pair("AxisVelocity","mm/s",79.596169) || !view("out-speed") || !drag(310) ||
       !pair("AxisVelocity","mm/s",-70.479325) || !view("return-speed",2100))
        return fail("伸出与回缩速度未通过核对");
    if(!ui.replaceText(search,"行程") || !select("Stroke",1) || !pair("Stroke","mm",83.239451,false) ||
       !view("stroke") || !changeUnits(1) || !select("Stroke",2) || !pair("Stroke","m",.083239451,false) ||
       !view("metres",2100) || !changeUnits(0))return fail("双缸实际行程或单位换算未通过核对");
    if(!ui.replaceText(search,"沿副轴推力") || !select("AxisForce",1) ||
       !pair("AxisForce","N",16.729170) || !view("force",2100))return fail("回缩段轴向推力未通过核对");
    const auto after=measurementDocument();
    if(after.collection("hydraulicCylinders")!=original.collection("hydraulicCylinders") ||
       after.root.value("measurementView")!=original.root.value("measurementView"))return fail("安装参数或关注项发生变化");
    return ui.good;
}
}
