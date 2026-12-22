#pragma once
#pragma execution_character_set("utf-8")
#include "TrialCableDynamics.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include <QCheckBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QTextStream>

namespace MxMotionExt::TrialHarness {

// 由独立的试验进程使用。投递标准鼠标事件，同一热点用于录像指针，不移动系统鼠标。
// 三维画面由工作台的截图接口读取。临时窗口只合入真实弹出的列表与求解进度。
template<class Capture,class Wait,class GetResult>
bool record(QWidget* host,const QDir& out,Capture capture,Wait wait,GetResult result,QString& reason,
            const QString& profile={}) {
    if (!host || !out.mkdir("steps")) return false;
    QDir folder(out.filePath("steps"));
    QFile trace(out.filePath("pointer.tsv"));
    if (!trace.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream log(&trace);log.setCodec("UTF-8");
    log<<"frame\tms\ttype\tx\ty\tdown\ttarget\tindex\treading\n";
    const bool quick=qEnvironmentVariableIsSet("MX_CABLE_RECORD_CHECK");
    const auto find=[](const QString& name)->QWidget* {
        for (auto* w:QApplication::allWidgets()) {
            if (!w->isVisible()) continue;
            if (w->objectName()==name || w->property("mxActionId").toString()==name) return w;
            if (name=="立即求解") {
                auto* b=qobject_cast<QToolButton*>(w);
                if (b && b->text().simplified()==name) return b;
            }
        }
        return nullptr;
    };
    auto slider=[&]()->QSlider* {
        auto* bar=qobject_cast<QSlider*>(find("mxAnimationTimeline"));
        return bar?bar:qobject_cast<QSlider*>(find("mxAnimFrameSlider"));
    };
    auto value=[&](const QString& name) {
        auto* w=qobject_cast<QLabel*>(find(name));
        return w?w->text().simplified():QString();
    };
    auto point=[&](QWidget* w,QPoint p){return host->mapFromGlobal(w->mapToGlobal(p));};
    auto pointer=QPoint(host->width()*3/4,host->height()/2);
    bool held=false,good=true;
    int seq=0;
    auto frame=[&](int ms,const QString& kind,const QString& action=QString()) {
        auto img=capture();
        if (img.isNull()) {good=false;return;}
        const auto ratio=img.devicePixelRatioF();
        QPainter painter(&img);
        for (auto* popup:{QApplication::activeModalWidget(),QApplication::activePopupWidget()}) {
            if (!popup || popup==host || !popup->isVisible()) continue;
            painter.drawPixmap(point(popup,{0,0}),popup->grab());
        }
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(pointer);
        if (held) {
            painter.setPen(QPen(QColor(15,95,170,220),2));
            painter.setBrush(QColor(35,144,231,64));
            painter.drawEllipse(QPoint(0,0),17,17);
        }
        QPainterPath arrow;arrow.moveTo(0,0);arrow.lineTo(0,23);arrow.lineTo(6,17);
        arrow.lineTo(10,27);arrow.lineTo(15,25);arrow.lineTo(10,15);arrow.lineTo(19,15);arrow.closeSubpath();
        painter.setPen(QPen(QColor(28,32,37),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        painter.setBrush(Qt::white);painter.drawPath(arrow);painter.end();
        const auto file=folder.filePath(QString("%1.png").arg(++seq,5,10,QChar('0')));
        if (!img.save(file,"PNG",12)) {good=false;return;}
        auto* bar=slider();
        log<<seq<<'\t'<<ms<<'\t'<<kind<<'\t'<<qRound(pointer.x()*ratio)<<'\t'<<qRound(pointer.y()*ratio)
           <<'\t'<<int(held)<<'\t'<<action<<'\t'<<(bar?bar->value():-1)<<'\t'
           <<(value("mxCableStudyReading")+value("mxArchReport")+value("mxCableStudyIssue")).simplified()<<'\n';
        log.flush();
    };
    auto fail=[&](const QString& info) {
        reason=info;frame(500,"error",info);return false;
    };
    auto send=[&](QWidget* w,QEvent::Type type) {
        const auto global=host->mapToGlobal(pointer);
        held=type==QEvent::MouseButtonPress || (held && type!=QEvent::MouseButtonRelease);
        QMouseEvent ev(type,w->mapFromGlobal(global),w->window()->mapFromGlobal(global),global,
                       type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                       held?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(w,&ev);
    };
    auto move=[&](QWidget* w,const QPoint& finish,int steps,int delay=15) {
        if (quick) steps=held?9:2;
        const auto from=pointer;
        for (int i=1;i<=steps && good;++i) {
            const double u=double(i)/steps;
            pointer=from+(finish-from)*(held?u:u*u*(3.-2.*u));
            auto* at=host->childAt(pointer);
            send(held || i==steps || !at || QApplication::activePopupWidget()?w:at,QEvent::MouseMove);
            wait(delay);
            frame(50,held?"drag":"move",w->objectName());
        }
    };
    auto reach=[&](QWidget* w,const QPoint& hotspot) {
        for (auto* up=w->parentWidget();up;up=up->parentWidget())
            if (auto* scroll=qobject_cast<QScrollArea*>(up))
                scroll->ensureWidgetVisible(w,2,5);
        wait(60);
        const auto target=point(w,hotspot);
        if (!host->rect().contains(target)) return false;
        move(w,target,std::clamp((pointer-target).manhattanLength()/28,9,19));
        return good;
    };
    auto press=[&](QWidget* w,const QString& name) {
        frame(300,"hover",name);
        send(w,QEvent::MouseButtonPress);
        wait(65);frame(150,"press",name);
    };
    auto release=[&](QWidget* w,const QString& name,int duration) {
        send(w,QEvent::MouseButtonRelease);
        wait(230);frame(duration,"release",name);
    };
    auto click=[&](const QString& action,int ms) {
        QPointer<QAbstractButton> b=qobject_cast<QAbstractButton*>(find(action));
        if (!b || !b->isEnabled() || !reach(b,qobject_cast<QCheckBox*>(b.data())?QPoint(8,b->height()/2):b->rect().center())) return fail(action+" 未就绪");
        press(b,action);
        if (!b) return fail(action+" 按钮已关闭");
        release(b,action,ms);
        return good;
    };
    auto select=[&](const QString& name,const QString& text) {
        QPointer<QComboBox> box=qobject_cast<QComboBox*>(find(name));
        if (!box || !box->isEnabled()) return fail(name+" 不可用");
        const int k=box->findText(text);
        if (k<0) return fail(name+" 缺少 "+text);
        if (box->currentIndex()==k) return true;
        if (!reach(box,{box->width()-12,box->height()/2})) return fail(name+" 位置无效");
        press(box,name);
        release(box,name,400);
        auto* list=box->view();
        if (!list->isVisible()) return fail(name+" 列表未打开");
        const auto item=box->model()->index(k,box->modelColumn(),box->rootModelIndex());
        list->scrollTo(item,QAbstractItemView::EnsureVisible);
        wait(80);
        auto* view=list->viewport();
        const auto itemBox=list->visualRect(item).intersected(view->rect());
        if (itemBox.isEmpty()) return fail(name+" 列表项不可见 "+QString("%1 %2 %3 %4")
            .arg(list->visualRect(item).x()).arg(list->visualRect(item).y()).arg(view->width()).arg(view->height()));
        const auto pos=itemBox.center();
        move(view,point(view,pos),12);
        press(view,text);
        release(view,text,900);
        if (!box || box->currentIndex()!=k) return fail(name+" 选择失败");
        return good;
    };
    const int intervals=profile.isEmpty()?650:profile=="35"?1000:2100;
    auto scan=[&](int n,double start=0.) {
        QPointer<QSlider> bar=slider();
        if (!bar || !bar->isEnabled() || bar->maximum()!=intervals) return fail("时间轴不可用");
        QStyleOptionSlider o;
        o.initFrom(bar);
        o.orientation=Qt::Horizontal;
        o.minimum=bar->minimum();o.maximum=bar->maximum();o.upsideDown=false;
        o.sliderValue=o.sliderPosition=bar->value();
        o.subControls=QStyle::SC_SliderHandle;
        auto center=bar->style()->subControlRect(QStyle::CC_Slider,&o,QStyle::SC_SliderHandle,bar).center();
        if (!reach(bar,center)) return fail("无法定位时间轴");
        press(bar,"时间轴");
        if (!bar->isSliderDown()) return fail("未选中时间轴滑块");
        const int pos=qRound((bar->width()-1)*start);
        if (std::abs(bar->value()-qRound(intervals*start))>5)
            move(bar,point(bar,{pos,center.y()}),start>0.?32:19,40);
        move(bar,point(bar,{bar->width()-1,center.y()}),n,45);
        release(bar,"时间轴",900);
        if (bar->value()<intervals-1) return fail("时间轴未到结束位置");
        return good;
    };
    // 在独立桌面内从已载入的工程开始。所有数值和回放帧均由当前求解产生。
    if (!profile.isEmpty()) {
        const bool car=profile=="35";
        const bool surface=profile=="36" || profile=="37";
        if (!car && !surface && profile!="38") return fail("未识别的线束练习");
        const auto box=[&](const char* key) {return qobject_cast<QComboBox*>(find(key));};
        const auto reading=[&]{return value("mxCableStudyReading");};
        const auto fill=[&](const char* name,const QString& input) {
            QPointer<QLineEdit> w=qobject_cast<QLineEdit*>(find(name));
            if (!w || !w->isEnabled() || !reach(w,w->rect().center())) return fail(QString(name)+" 不可编辑");
            press(w,name);release(w,name,180);
            if (!w) return fail("输入框已关闭");
            auto key=[&](int code,const QString& text,Qt::KeyboardModifiers flags=Qt::NoModifier) {
                for (auto type:{QEvent::KeyPress,QEvent::KeyRelease}) {
                    if (!w) break;
                    QKeyEvent k(type,code,flags,text);
                    QApplication::sendEvent(w,&k);
                }
            };
            if (!w->text().isEmpty()) {
                key(Qt::Key_A,{},Qt::ControlModifier);wait(40);frame(160,"select",name);
            }
            if (input!=QString::fromLatin1(input.toLatin1())) {
                QInputMethodEvent ime;
                ime.setCommitString(input);
                QApplication::sendEvent(w,&ime);
            } else for (int i=0;i<input.size();++i) {
                key(input.at(i).toUpper().unicode(),input.mid(i,1));
                if (!w) return fail("数值框失效");
                wait(15);frame(90,"input",name);
            }
            wait(380);frame(650,"input-end",name);
            if (!w || w->text()!=input) return fail(QString(name)+" 输入不符");
            return good;
        };
        auto plot=[&](bool open) {
            auto* w=qobject_cast<QPushButton*>(find("mxCableStudyHistory"));
            if (!w || !w->isEnabled()) return fail("时程操作不可用");
            return (w->text().contains("还原")==open) || click("mxCableStudyHistory",1100);
        };
        const auto jump=[&] {return click("mxCableStudyLocate",2400);};
        const auto focus=[&] {return click("mxCableFrameLine",1800);};
        const auto quantity=[&](const QString& text) {
            if (!select("mxCableStudyQuantity",text) || !plot(true) || !jump()) return false;
            return true;
        };
        const auto finish=[&] {
            if (!click("mxCableFrameScene",1900)) return false;
            reason=QString("已记录 %1 帧").arg(seq);
            return good;
        };
        wait(460);frame(1900,"initial",profile);
        QElapsedTimer watch;
        QString lastRun;
        const auto runCase=[&] {
            if (!click("立即求解",450)) return false;
            watch.start();
            while ((!result() || result()->runId==lastRun || !result()->complete()) && watch.elapsed()<240000) {
                wait(quick?750:350);frame(115,"solve","立即求解");
            }
            wait(620);
            const auto* r=result();
            if (!r || !r->complete() || r->runId==lastRun || r->frames.size()!=std::size_t(intervals+1))
                return fail("未获得完整的新结果");
            lastRun=r->runId;
            frame(1250,"solved",QString::number(r->frames.size()));
            return good;
        };
        if (!runCase()) return false;
        if (car) {
            if (!click("mxRouteVibration",850) || !click("mxCableFrameHarness",1800) ||
                !select("mxWireStation","节点 13") || !fill("mxWireFrom","500 ms") ||
                !fill("mxWireTo","1 s") || !fill("mxWireFrequency","20 Hz")) return false;
            if (!reading().contains("同频幅值") || !reading().contains("世界坐标")) return fail(reading());
            if (!plot(true) || !jump() || !scan(164,.50)) return false;
            if (!select("mxWireReference","末端 J") || !plot(true) || !jump()) return false;
            if (!reading().contains("末端 J") || !reading().contains("同频幅值")) return fail(reading());
            if (!focus() || !scan(182,.50) || !jump() || !click("mxCableFrameHarness",2450)) return false;
            return finish();
        }
        if (surface) {
            const auto checkPost=[&](const QString& file) {
                if (!click("mxRoutePartGap",1300)) return false;
                auto* carrier=box("mxCableStudyCarrier");
                if (!carrier) return fail("缺少运动体");
                const int j=carrier->findData(0);
                if (j<0 || !select("mxCableStudyCarrier",carrier->itemText(j)) ||
                    !fill("mxCablePartFilter","橙色检查柱") || !fill("mxCableGapLimit","2 mm")) return false;
                auto* part=box("mxCableStudyPart");
                if (!part || part->count()!=1 || part->currentIndex()<0 || !part->currentText().contains("检查柱")) return fail("检查柱筛选失败");
                if (!click("mxCableGapRun",450)) return false;
                auto* cmd=find("mxCableGapRun");
                watch.restart();
                while (cmd && !cmd->isEnabled() && watch.elapsed()<180000) {
                    wait(quick?750:400);frame(160,"check","检查净距");
                }
                wait(260);
                if (!focus() || !jump() || !click("mxCableGapPlot",1350) || !jump()) return false;
                frame(2350,"clearance",profile);
                auto* owner=find("motionCableStudy");
                if (!owner) return fail("没有找到检查区");
                for (auto* part:owner->children()) {
                    if (auto* study=dynamic_cast<MotionCableStudyPanel*>(part)) {
                        QString error;
                        if (!study->saveGapFrames(out.filePath(file),error)) return fail(error);
                        return good;
                    }
                }
                return fail("净距时程不可用");
            };
            if (!checkPost("gap-original.csv")) return false;
            if (profile=="36" && qEnvironmentVariable("MX_TRIAL_CHANGE_ARCH")=="1") {
                if (!scan(115) || !jump() || !click("mxCableStudyKeep",1250)) return false;
                if (!value("mxCableStudyDelta").contains("已设为基准")) return fail("未保留净距基准");
                if (!click("mxCableGapPlot",500) || !click("mxRouteClampAction",1250)) return false;
                wait(240);
                const auto* key=find("native_archHeight")?"native_archHeight":"mxCable_archHeight";
                if (!fill(key,"36")) return false;
                auto* edit=qobject_cast<QLineEdit*>(find(key));
                if (!edit) return fail("找不到拱高");
                QKeyEvent confirm(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,QStringLiteral("\r"));
                QApplication::sendEvent(edit,&confirm);
                wait(540);frame(1550,"apply","拱高");
                if (!runCase() || !checkPost("gap-comparison.csv")) return false;
                const auto message=value("mxCableStudyDelta");
                if (!message.contains("相对基准")) return fail("没有可比的净距结果 "+message);
                frame(2700,"comparison",message);
            }
            if (!scan(116) || !jump() || !select("mxCableStudyMode","应变与疲劳") ||
                !fill("mxWireFloor","0.00002") || !plot(true) || !jump()) return false;
            if (!reading().contains("应变幅")) return fail(reading());
            frame(1350,"peak",profile);
            return finish();
        }
        if (!click("mxRouteCycles",1000) || !fill("mxWireFloor","0.00002") ||
            !plot(true) || !scan(165) || !focus() || !scan(180) || !jump()) return false;
        if (!reading().contains("应变幅")) return fail(reading());
        if (!select("mxWireSignal","正应力") || !plot(true) || !jump() ||
            !fill("mxWireFrom","2.2 s") || !fill("mxWireTo","4.2 s") ||
            !click("mxWireRepeat",1300) || !plot(true) || !jump()) return false;
        if (!reading().contains("块内雨流循环")) return fail("重复载荷块 "+reading());
        if (!plot(false) || !select("mxCableStudyMode","弯曲与载荷") ||
            !quantity("接触法向力总和") || !scan(175) || !jump() ||
            !quantity("零件接触合力") || !quantity("最大等效应力")) return false;
        return finish();
    }
    auto solve=[&](bool changed) {
        const auto* previous=result();
        const auto run=previous?previous->runId:QString();
        if (!click("立即求解",450)) return false;
        QElapsedTimer watch;watch.start();
        while ((!result() || result()->runId==run) && watch.elapsed()<120000) {
            wait(230);
            frame(150,"solve","立即求解");
        }
        wait(400);
        const auto* r=result();
        if (!r || r->runId==run || !(changed?verifyUpdated(*r,out,reason):verify(*r,false,reason)))
            return fail("求解结果核验失败 "+reason);
        QString error;
        if (!changed && !MotionOcc::CableField::exportCsv(*r,0,out.filePath("31-segments.csv"),error)) return fail(error);
        frame(1100,"solved",changed?"优化后":"原路径");
        return true;
    };

    wait(470);frame(1350,"initial");
    if (!solve(false) || !click("mxRouteCableDynamics",1050) || !scan(126) ||
        !click("mxCableGapFirst",1400) || !click("mxCableStudyLocate",1550) ||
        !click("mxCableFrameLine",2000)) return false;
    if (!value("mxCableStudyReading").contains("111.04%")) return fail("没有显示最危险时刻");
    if (!select("mxCableStudyMode","弯曲与载荷") || !select("mxCableStudyQuantity","夹具受力")) return false;
    if (auto* history=qobject_cast<QPushButton*>(find("mxCableStudyHistory")))
        if (history->text().contains("查看") && !click("mxCableStudyHistory",900)) return false;
    if (!click("mxCableStudyLocate",2300)) return false;
    frame(1150,"load","首端");
    if (!click("mxCableFrameScene",900) || !select("mxCableStudyMode","余量优化") ||
        !click("mxArchRun",450)) return false;
    QElapsedTimer watch;watch.start();
    auto* run=qobject_cast<QAbstractButton*>(find("mxArchRun"));
    if (!run) return fail("未找到计算按钮");
    while (run->text()=="停止计算" && watch.elapsed()<300000) {
        wait(quick?2000:850);frame(150,"search","余量优化");
    }
    wait(420);
    const auto summary=value("mxArchReport");
    if (!summary.contains("98.847") || !summary.contains("68.121")) return fail("未生成推荐结果 "+summary);
    frame(3300,"proposal","方案 6");
    if (!click("mxArchApply",1300) || !solve(true) || !click("mxRouteCableDynamics",1100) ||
        !click("mxCableStudyLocate",1500) || !click("mxCableFrameLine",2200)) return false;
    if (!value("mxCableStudyReading").contains("未超限")) return fail("没有显示复算结果");
    if (!scan(115) || !click("mxCableStudyLocate",2000)) return false;
    if (!select("mxCableStudyMode","弯曲与载荷") || !select("mxCableStudyQuantity","夹具受力")) return false;
    if (auto* history=qobject_cast<QPushButton*>(find("mxCableStudyHistory")))
        if (history->text().contains("查看") && !click("mxCableStudyHistory",700)) return false;
    if (!click("mxCableStudyLocate",2500)) return false;
    frame(1000,"load","复算首端");
    if (!click("mxCableFrameScene",1500)) return false;
    reason=QString("已记录 %1 帧").arg(seq);
    return good;
}
} // namespace MxMotionExt::TrialHarness
