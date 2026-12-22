#pragma once
#include "TrialDesktopActions.h"
#include <QApplication>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>

namespace MxMotionExt::Trial {
// 在练习 21 的参数栏中完成一次有取消、替换和恢复的操作，核对实际绑定。
template<class Binding>
bool parameterSession(QWidget* window,const QDir& out,QTableWidget* params,Binding binding,QString& note)
{
    DesktopActions mouse(window,out,"21-parameter",note);
    const QString first="hydraulicCylinders:1:pistonDiameter",second="hydraulicCylinders:2:pistonDiameter";
    auto* change=window->findChild<QPushButton*>("mxChooseParameterTarget");
    auto* apply=window->findChild<QPushButton*>("mxTargetApply");
    auto* cancel=window->findChild<QPushButton*>("mxTargetCancel");
    auto* remove=window->findChild<QPushButton*>("mxUnbindParameter");
    auto* search=window->findChild<QLineEdit*>("mxTargetSearch");
    auto* tree=window->findChild<QTreeWidget*>("mxTargetTree");
    auto* open=window->findChild<QPushButton*>("mxElectroPopoutBtn");
    if(!change || !apply || !cancel || !remove || !search || !tree || !open)return false;
    auto click=[&](QWidget* w,QPoint where=QPoint(-1,-1)){
        const auto p=where.x()<0?w->rect().center():where;
        if(!w->isVisible() || !w->visibleRegion().contains(p) || !mouse.tap(w,p)){
            note+=" 点击失败 "+w->objectName()+QString(" (%1,%2)").arg(p.x()).arg(p.y());
            return false;
        }
        mouse.wait(100);
        return true;
    };
    auto pick=[&](const QString& key){
        if(!click(change) || !mouse.replaceText(search,"缸径"))return false;
        mouse.settle(580);
        for(QTreeWidgetItemIterator i(tree);*i;++i)if((*i)->data(0,Qt::UserRole).toString()==key){
            if(!click(tree->viewport(),tree->visualItemRect(*i).center()))return false;
            mouse.settle(1120);
            return apply->isEnabled();
        }
        return false;
    };
    mouse.settle(850);
    if(!click(params->viewport(),params->visualItemRect(params->item(0,0)).center()) || binding()!=first)return false;
    mouse.settle(740);
    if(!pick(second) || !mouse.save("candidate") || !click(cancel) || binding()!=first)return false;
    mouse.settle(1080);
    if(!pick(second) || !click(apply) || binding()!=second || !mouse.save("replacement"))return false;
    mouse.settle(1110);
    if(!click(remove) || !binding().isEmpty())return false;
    mouse.settle(1120);
    if(!pick(first) || !click(apply) || binding()!=first)return false;
    mouse.settle(970);
    // 对话框在点击展开时进入事件循环。关闭前核对六个换算值所在的真实窗口。
    bool closed=false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer,&QTimer::timeout,window,[&]{
        auto* w=QApplication::activeModalWidget();
        if(!w)return;
        auto* table=w->findChild<QTableWidget*>("mxParameterDetails");
        if(table){
            mouse.settle(2300);
            for(auto* b:w->findChildren<QPushButton*>())if(b->isVisible() && b->text()=="关闭"){
                closed=mouse.save("overview") && click(b);
                break;
            }
        }
        if(!closed)w->close();
    });
    timer.start(1250);
    if(!click(open) || !closed)return false;
    mouse.settle(760);
    return mouse.good && binding()==first;
}
} // namespace MxMotionExt::Trial
