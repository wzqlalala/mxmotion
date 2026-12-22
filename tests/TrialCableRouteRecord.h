#pragma once
#pragma execution_character_set("utf-8")

#include <QApplication>
#include <QAbstractButton>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QTextStream>
#include <QVector3D>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {
// 录制入口只在独立测试进程中显式调用。画面来自实际窗口及三维帧缓冲。
// 不移动桌面鼠标。与其它操作记录相同，用本次投递的 Qt 事件热点显示指针和按下状态。
template<class Capture,class Wait,class Test,class Project,class Read,class Fit>
bool recordCableRoute(QWidget* host,QWidget* surface,const QDir& out,Capture capture,Wait wait,Test test,
                      Project project,Read read,Fit fit) {
    const auto original=read(1);
    if (!host || !surface || original.isEmpty() || !out.mkdir("steps")) return false;
    QDir folder(out.filePath("steps"));
    QFile log(out.filePath("pointer.tsv"));
    if (!log.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream index(&log);index.setCodec("UTF-8");
    index<<"frame\tms\ttype\tx\ty\tdown\ttarget\tlength_mm\tradius_mm\tgap_mm\n";
    auto widget=[](const QString& name)->QWidget* {
        for (auto* w:QApplication::allWidgets())
            if (w->isVisible() && (w->objectName()==name || w->property("mxActionId").toString()==name))
                return w;
        return nullptr;
    };
    auto field=[&](const QString& name){return widget("mxCableRoute"+name);};
    auto readout=[&](const QString& key) {
        auto* w=field("After"+key);
        return w ? w->property("mm").toString():QString();
    };
    fit();wait(275);
    auto pointer=host->mapFromGlobal(surface->mapToGlobal(surface->rect().center()));
    bool held=false,good=true;
    int seq=0;
    auto frame=[&](int ms,const QString& event,const QString& target={}) {
        auto img=capture();
        if (img.isNull()) {good=false;return;}
        const auto ratio=img.devicePixelRatioF();
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(pointer);
        if (held) {
            p.setPen(QPen(QColor(15,95,170,220),2));
            p.setBrush(QColor(35,144,231,64));
            p.drawEllipse(QPoint(0,0),17,17);
        }
        QPainterPath arrow;arrow.moveTo(0,0);arrow.lineTo(0,23);arrow.lineTo(6,17);
        arrow.lineTo(10,27);arrow.lineTo(15,25);arrow.lineTo(10,15);arrow.lineTo(19,15);arrow.closeSubpath();
        p.setPen(QPen(QColor(28,32,37),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::white);p.drawPath(arrow);p.end();
        auto path=folder.filePath(QString("%1.png").arg(++seq,5,10,QChar('0')));
        if (!img.save(path,"PNG",15)) {good=false;return;}
        index<<seq<<'\t'<<ms<<'\t'<<event<<'\t'<<qRound(pointer.x()*ratio)<<'\t'<<qRound(pointer.y()*ratio)
             <<'\t'<<int(held)<<'\t'<<target<<'\t'<<readout("Length")<<'\t'<<readout("Radius")<<'\t'<<readout("Clearance")<<'\n';
        index.flush();
    };
    auto position=[&](QWidget* w,QPoint at) {return host->mapFromGlobal(w->mapToGlobal(at));};
    auto send=[&](QWidget* w,QEvent::Type type) {
        const auto global=host->mapToGlobal(pointer);
        held=type==QEvent::MouseButtonPress || (type!=QEvent::MouseButtonRelease && held);
        QMouseEvent ev(type,w->mapFromGlobal(global),w->window()->mapFromGlobal(global),global,
                       type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                       held?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(w,&ev);
    };
    auto move=[&](QWidget* w,const QPoint& finish,int steps) {
        const auto from=pointer;
        for (int i=1;i<=steps && good;++i) {
            const double r=double(i)/steps;
            pointer=from+(finish-from)*(r*r*(3.-2.*r));
            auto* at=host->childAt(pointer);
            send(held || i==steps || !at ? w:at,QEvent::MouseMove);
            wait(12);
            frame(50,held?"drag":"move",w->objectName());
        }
    };
    auto activate=[&](const QString& action,int after) {
        QPointer<QAbstractButton> b=qobject_cast<QAbstractButton*>(widget(action));
        if (!b || !b->isEnabled() || !good) return false;
        for (auto* up=b->parentWidget();up;up=up->parentWidget())
            if (auto* area=qobject_cast<QScrollArea*>(up)) area->ensureWidgetVisible(b);
        wait(60);
        auto hot=b->rect().center();
        if (qobject_cast<QCheckBox*>(b.data())) hot.setX(b->fontMetrics().height()/2);
        move(b,position(b,hot),15);
        if (!b || !b->isEnabled()) return false;
        frame(350,"hover",action);
        send(b,QEvent::MouseButtonPress);wait(50);frame(150,"press",action);
        if (!b) return false;
        send(b,QEvent::MouseButtonRelease);wait(100);frame(after,"release",action);
        return true;
    };
    frame(1150,"hold");
    if (!activate("mxRouteDragAction",800)) return false;
    wait(220);frame(800,"hold");
    QPoint start,end;
    if (!field("Z") || !project({80,5,91},start) || !project({80,5,32},end) ||
        !surface->rect().contains(start) || !surface->rect().contains(end)) return false;
    move(surface,position(surface,start),18);
    frame(350,"hover","via2");
    send(surface,QEvent::MouseButtonPress);wait(65);frame(450,"press","via2");
    move(surface,position(surface,end),42);
    frame(1650,"hold","via2");
    const bool hit=readout("Clearance").toDouble()<0. && read(1)==original;
    test(hit,"拖动中记录干涉",readout("Clearance"));
    move(surface,position(surface,start+((end-start)*.12)),36);
    send(surface,QEvent::MouseButtonRelease);wait(120);frame(1300,"release","via2");
    const bool free=readout("Clearance").toDouble()>=2. && readout("Radius").toDouble()>=15. && read(1)==original;
    test(free,"拖回可行位置",readout("Radius"));
    if (!activate("mxCableOptimizeRoute",1750) || !activate("mxCableRouteCompute",200)) return false;
    QElapsedTimer timer;timer.start();
    while (auto* b=qobject_cast<QAbstractButton*>(field("Compute"))) {
        if (b->text()=="计算路径" || timer.elapsed()>60000) break;
        wait(55);frame(100,"search");
    }
    wait(140);frame(2500,"comparison");
    const bool valid=read(1)==original && field("Apply") && field("Apply")->isEnabled() &&
                     readout("Length").toDouble()<253.34 && readout("Clearance").toDouble()>=2. &&
                     readout("Radius").toDouble()>=15.;
    test(valid,"交互路径继续优化",readout("Length"));
    if (!valid || !activate("mxCableRouteNearest",1800) || !activate("mxCableRouteApply",250)) return false;
    wait(170);frame(1800,"hold");
    const auto changed=read(1);
    return good && hit && free && original!=changed && !changed.isEmpty() &&
           original.value("localI")==changed.value("localI") && original.value("localJ")==changed.value("localJ");
}
}
