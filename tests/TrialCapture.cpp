// Opt-in test target. Mouse events go only to this process on an isolated desktop.
#include "UiShell/MxMainWindow.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxBgfxContext.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QScreen>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTabBar>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QTemporaryDir>
#include <QTreeView>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace MxTests {
namespace {
void settle(int ms=55) {
    QEventLoop loop;
    QTimer::singleShot(ms,&loop,&QEventLoop::quit);
    loop.exec();
}

QString widgetText(QWidget* w) {
    if(auto* b=qobject_cast<QAbstractButton*>(w))return b->text().remove('&');
    if(auto* l=qobject_cast<QLabel*>(w))return l->text();
    if(auto* l=qobject_cast<QLineEdit*>(w))return l->text();
    if(auto* l=qobject_cast<QComboBox*>(w))return l->currentText();
    return w->windowTitle();
}

class Recorder : public QObject {
    MxUi::MxMainWindow& main;
    QDir out;
    QJsonObject take;
    QFile events;
    QTextStream log;
    QEventLoop loop;
    QProcess pipe;
    QPointer<QWidget> over;
    QPointer<QWidget> held;
    Qt::MouseButtons buttons=Qt::NoButton;
    bool preview=qEnvironmentVariableIntValue("MX_TRIAL_PREVIEW")!=0;
    bool movie=false,done=false;
    int index=0,frame=0,fps=25,code=0;
    QPoint pos{945,610};
    QImage scene;
    QJsonArray steps;
    QPoint at(QWidget* w,QPoint pt={})const {return main.mapFromGlobal(w->mapToGlobal(pt));}
    QList<QWidget*> surfaces() const {
        QList<QWidget*> windows;
        for(auto* w:QApplication::topLevelWidgets())
            if(w!=&main && w->isVisible() && w->width()>1 && w->height()>1 &&
               w->windowType()!=Qt::ToolTip && w->windowType()!=Qt::Desktop &&
               main.rect().intersects(QRect(at(w),w->size()))) windows.append(w);
        auto front=[&](QWidget* w){if(w && windows.removeOne(w))windows.append(w);};
        front(QApplication::activeModalWidget());front(QApplication::activePopupWidget());
        return windows;
    }
    QWidget* target(QPoint where) const {
        const auto global=main.mapToGlobal(where);
        auto windows=surfaces();
        windows.prepend(&main);
        while(!windows.isEmpty()) {
            auto* window=windows.takeLast();
            const auto local=window->mapFromGlobal(global);
            if(!window->rect().contains(local))continue;
            if(auto* hit=window->childAt(local))return hit;
            return window;
        }
        return nullptr;
    }
    QString describe(QWidget* w) const {
        if(!w)return "-";
        auto s=widgetText(w).simplified().left(64);
        return QString::fromLatin1(w->metaObject()->className())+" "+w->objectName()+" "+s;
    }
    void trace(const QString& op,const QString& what) {
        log<<frame<<"\t"<<QString::number(double(frame)/fps,'f',3)<<"\t"<<pos.x()<<"\t"<<pos.y()<<"\t"<<op<<"\t"<<what<<"\n";
        log.flush();
    }
    void dump(const QString& name) {
        QFile file(out.filePath(name+".tsv"));
        file.open(QIODevice::WriteOnly); QTextStream s(&file);s.setCodec("UTF-8");
        auto windows=surfaces();windows.prepend(&main);
        for(auto* top:windows) {
            auto list=top->findChildren<QWidget*>(); list.prepend(top);
            for(auto* w:list)if(w->isVisible() && w->width() && w->height() && !w->visibleRegion().isEmpty()) {
                const auto pt=at(w);
                auto row=[&](QRect rect,const QString& title) {
                    s<<rect.x()<<"\t"<<rect.y()<<"\t"<<rect.width()<<"\t"<<rect.height()<<"\t"<<
                        (w->isEnabled()?"+":"-")<<"\t"<<title<<"\t"<<w->toolTip().simplified().left(80)<<"\n";
                };
                row(QRect(pt,w->size()),describe(w));
                if(auto* tabs=qobject_cast<QTabBar*>(w))
                    for(int i=0;i<tabs->count();++i)row(tabs->tabRect(i).translated(pt),"Tab "+tabs->tabText(i));
                if(auto* m=qobject_cast<QMenu*>(w))
                    for(auto* a:m->actions())row(m->actionGeometry(a).translated(pt),"Action "+a->text());
            }
        }
    }
    QImage viewport()const {
        auto* vp=main.motionWorkbench()->hostBindings().primaryViewport;
        if(!vp || !vp->isVisible())return {};
        return vp->grabFramebufferImage();
    }
    void grab() {
        scene=main.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        scene.setDevicePixelRatio(1.);
        if(scene.size()!=main.size())scene=scene.scaled(main.size());
        QPainter p(&scene);
        const auto* wb=main.motionWorkbench();
        auto* vp=wb->hostBindings().primaryViewport;
        if(vp && vp->isVisible()) {
            const auto img=viewport();
            if(!img.isNull()) {
                p.save();
                auto clip=vp->visibleRegion().translated(at(vp));
                if(!clip.isEmpty())p.setClipRegion(clip);
                p.drawImage(QRect(at(vp),vp->size()),img);
                p.restore();
            }
        }
        for(auto* w:surfaces()) {
            const auto location=at(w);
            if(w->isWindow() && qobject_cast<QDialog*>(w))
                p.fillRect(QRect(location+QPoint(4,5),w->size()),QColor(18,28,38,35));
            p.drawPixmap(location,w->grab());
        }
    }
    void still(const QString& name) {
        if(name=="events" || name.contains('/') || name.contains('\\'))return;
        grab();scene.save(out.filePath(name+".png"));dump(name);
        const auto img=viewport();if(!img.isNull())img.save(out.filePath(name+"-view.png"));
        trace("capture",name);
    }
    bool fail(const QString& issue) {
        if(done)return false;
        trace("error",issue);code=3;
        still("error");finish();return false;
    }
    void finish() {
        if(done)return;
        done=true;
        if(movie) {
            pipe.closeWriteChannel();
            if(!pipe.waitForFinished(45000) || pipe.exitCode()!=0) {
                trace("encoding",QString::fromLocal8Bit(pipe.readAllStandardError()).right(512));code=4;
            }
        }
        trace("done",QString::number(code));
        for(auto* w:surfaces())if(auto* menu=qobject_cast<QMenu*>(w))menu->close();
        for(auto* w:surfaces())if(auto* dialog=qobject_cast<QDialog*>(w))dialog->reject();
        loop.quit();
    }
    static void cursor(QImage& img,QPoint where,bool down,Qt::MouseButtons which) {
        QPainter p(&img);p.setRenderHint(QPainter::Antialiasing);
        p.translate(where);
        if(down) {
            const QColor edge=which.testFlag(Qt::MiddleButton)?QColor(26,112,195):QColor(225,109,12);
            p.setBrush(QColor(edge.red(),edge.green(),edge.blue(),46));p.setPen(QPen(Qt::white,4));p.drawEllipse(QPoint(0,0),16,16);
            p.setBrush(Qt::NoBrush);p.setPen(QPen(edge,2));p.drawEllipse(QPoint(0,0),16,16);
        }
        if(which.testFlag(Qt::MiddleButton) && down) {
            QString hint="中键";
            if(which.testFlag(Qt::LeftButton))hint+=" + 左键";
            if(which.testFlag(Qt::RightButton))hint+=" + 右键";
            QFont font=QApplication::font();font.setPixelSize(14);p.setFont(font);
            const auto width=p.fontMetrics().horizontalAdvance(hint)+18;
            QRect box(where.x()+width+24<img.width()?23:-width-23,4,width,24);
            p.setBrush(QColor(26,40,55,221));p.setPen(Qt::NoPen);p.drawRoundedRect(box,3,3);
            p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,hint);
        }
        QPainterPath arrow;
        arrow.moveTo(0,0);arrow.lineTo(0,23);arrow.lineTo(5.8,17.5);arrow.lineTo(10,26);
        arrow.lineTo(14,24.2);arrow.lineTo(10,15.4);arrow.lineTo(18,15.4);arrow.closeSubpath();
        p.setBrush(QColor(20,24,28));p.setPen(QPen(Qt::white,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(arrow);
    }
    void emitFrames(int n=1,bool pressed=false) {
        if(!movie || done){frame+=n;return;}
        if(scene.isNull())grab();
        QImage img=scene.copy();
        if(take["cursor"].toBool(true))cursor(img,pos,pressed || buttons!=Qt::NoButton,buttons);
        for(int j=0;j<n;++j) {
            if(img.size()!=main.size() || img.size()!=QSize(take["width"].toInt(1600),take["height"].toInt(900))) {
                fail("unstable frame size");return;
            }
            qint64 left=img.sizeInBytes(),off=0;
            while(left>0) {
                const auto count=pipe.write(reinterpret_cast<const char*>(img.constBits())+off,left);
                if(count<=0) {fail("encoder write");return;}
                left-=count;off+=count;
                while(pipe.bytesToWrite()>img.sizeInBytes()*2)
                    if(!pipe.waitForBytesWritten(18000)){fail("encoder timeout");return;}
            }
        }
        frame+=n;
    }
    void hold(int frames) {
        if(frames<=0)return;
        if(movie)grab();
        emitFrames(frames);
    }
    void mouseEvent(QWidget* widget,QEvent::Type type,Qt::MouseButton button) {
        if(!widget)return;
        auto global=main.mapToGlobal(pos);
        auto local=widget->mapFromGlobal(global);
        auto window=widget->window()->mapFromGlobal(global);
        if(type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick)buttons|=button;
        if(type==QEvent::MouseButtonRelease)buttons&=~button;
        QMouseEvent ev(type,QPointF(local),QPointF(window),QPointF(global),button,buttons,Qt::NoModifier);
        ev.setTimestamp(static_cast<ulong>(1000.+40.*frame));
        QApplication::sendEvent(widget,&ev);
    }
    void navigate(QPoint dest,int frames=-1) {
        const auto start=pos;
        if(frames<0)frames=std::clamp(6+int(QLineF(start,dest).length()/42),7,27);
        if(preview && !held)frames=1;
        if(movie)grab();
        for(int i=1;i<=frames && !done;++i) {
            const double t=double(i)/frames;
            const double eased=t*t*(3.-2.*t);
            pos=(QPointF(start)+(QPointF(dest)-start)*eased).toPoint();
            auto* hit=held?held.data():target(pos);
            if(!held && over!=hit) {
                if(over){QEvent leave(QEvent::Leave);QApplication::sendEvent(over,&leave);}
                over=hit;
                if(over){QEvent enter(QEvent::Enter);QApplication::sendEvent(over,&enter);}
            }
            if(hit)mouseEvent(hit,QEvent::MouseMove,Qt::NoButton);
            if(movie && (held || i==frames || qobject_cast<QMenu*>(hit)))grab();
            if(held)trace("drag",describe(hit));
            emitFrames();
        }
    }
    void again(int ms=70){QTimer::singleShot(ms,this,[this]{next();});}
    void click(const QJsonObject& s) {
        const QPoint where(s["x"].toInt(),s["y"].toInt());
        navigate(where,s["frames"].toInt(-1));
        if(done)return;
        if(s["op"]=="hover") {trace("hover",describe(target(pos)));hold(s["pause"].toInt(10));again();return;}
        auto* widget=target(pos);
        if(!widget || !widget->isEnabled()){fail("invalid target "+describe(widget));return;}
        const auto expect=s["expect"].toString();
        if(!expect.isEmpty() && !describe(widget).contains(expect)){fail("expected "+expect+" / "+describe(widget));return;}
        const auto button=s["button"]=="middle"?Qt::MiddleButton:s["button"]=="right"?Qt::RightButton:Qt::LeftButton;
        const auto op=s["op"].toString("click");
        if(op=="up") {
            if(held)widget=held;
            trace("release",describe(widget));if(buttons==button)held.clear();
            again(s["wait"].toInt(95));mouseEvent(widget,QEvent::MouseButtonRelease,button);return;
        }
        hold(s["pause"].toInt(3));
        held=widget;
        // 直接向控件发事件时没有平台层的鼠标焦点转移，按 Qt 的 ClickFocus 策略补齐。
        if(button==Qt::LeftButton) {
            for(auto* focus=widget;focus;focus=focus->parentWidget()) {
                if(focus->focusPolicy()&Qt::ClickFocus) {focus->setFocus(Qt::MouseFocusReason);break;}
                if(focus->isWindow())break;
            }
        }
        if(!held){fail("target destroyed while focusing");return;}
        trace("press",describe(widget));
        if(op=="down" || s["onPress"].toBool()) {
            emitFrames(4,true);
            if(s["onPress"].toBool()){
                held.clear();
                QPointer<QWidget> pressed=widget;
                QTimer::singleShot(25,this,[this,pressed,button]{
                    if(pressed) {
                        trace("release",describe(pressed));
                        mouseEvent(pressed,QEvent::MouseButtonRelease,button);
                    } else buttons&=~button;
                });
            }
            again(s["wait"].toInt(95));mouseEvent(widget,QEvent::MouseButtonPress,button);
            return;
        }
        mouseEvent(widget,QEvent::MouseButtonPress,button);
        if(!held || done)return;
        hold(4);
        if(op=="double") {
            mouseEvent(widget,QEvent::MouseButtonRelease,button);
            if(!held || done)return;
            hold(2);
            trace("double",describe(widget));
            again(s["wait"].toInt(140));
            held.clear();
            QPointer<QWidget> current(widget);
            mouseEvent(widget,QEvent::MouseButtonDblClick,button);
            if(current && !done)mouseEvent(current,QEvent::MouseButtonRelease,button);
            buttons=Qt::NoButton;
            return;
        }
        trace("release",describe(widget));
        held.clear();
        // Release may open a modal loop, so post the next event before dispatch.
        again(s["wait"].toInt(95));
        mouseEvent(widget,QEvent::MouseButtonRelease,button);
    }
    void next() {
        if(done)return;
        if(index>=steps.size()){hold(24);still("last");finish();return;}
        auto step=steps[index++].toObject();
        const auto op=step["op"].toString("click");
        if(op=="still") {
            still(step["name"].toString("frame"));
            emitFrames(step["frames"].toInt(30));again();return;
        }
        if(op=="wait") {hold(step["frames"].toInt(16));again(step["ms"].toInt(100));return;}
        if(op=="wheel") {
            navigate({step["x"].toInt(),step["y"].toInt()});
            const auto delta=step["amount"].toInt();
            for(int i=0;i<std::abs(delta);++i) {
                auto* w=target(pos);
                if(!w){fail("invalid scroll target");return;}
                auto world=main.mapToGlobal(pos);auto local=w->mapFromGlobal(world);
                QWheelEvent e(local,world,{},QPoint(0,delta>0?120:-120),buttons,Qt::NoModifier,Qt::NoScrollPhase,false);
                trace("wheel",describe(w));QApplication::sendEvent(w,&e);
                if(!e.isAccepted()) {
                    for(auto* parent=w->parentWidget();parent;parent=parent->parentWidget()) {
                        if(parent->objectName()!="qt_scrollarea_viewport")continue;
                        QWheelEvent scroll(parent->mapFromGlobal(world),world,{},QPoint(0,delta>0?120:-120),buttons,Qt::NoModifier,Qt::NoScrollPhase,false);
                        QApplication::sendEvent(parent,&scroll);
                        if(scroll.isAccepted())break;
                    }
                }
                hold(4);
            }
            again();return;
        }
        if(op=="type" || op=="key") {
            QPointer<QWidget> w=QApplication::focusWidget();
            if(auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget()))w=menu;
            if(!w){fail("no focus");return;}
            trace(op,describe(w));
            auto press=[&](int code,Qt::KeyboardModifiers mods,const QString& value) {
                if(!w)return;
                QKeyEvent down(QEvent::KeyPress,code,mods,value);
                QKeyEvent up(QEvent::KeyRelease,code,mods,value);
                QApplication::sendEvent(w,&down);
                if(w)QApplication::sendEvent(w,&up);
            };
            if(op=="type") {
                if(step["replace"].toBool(true)) {press(Qt::Key_A,Qt::ControlModifier,"a");hold(4);}
                for(const auto c:step["text"].toString()) {
                    press(c.isLetterOrNumber()?c.toUpper().unicode():0,Qt::NoModifier,QString(c));
                    hold(step["frames"].toInt(3));
                }
                again();
            } else {
                const QKeySequence key(step["key"].toString());
                again(step["wait"].toInt(90));
                press(key[0]&~Qt::KeyboardModifierMask,Qt::KeyboardModifiers(key[0]&Qt::KeyboardModifierMask),{});
            }
            return;
        }
        if(op=="animate") {
            auto* wb=main.motionWorkbench();
            const auto* r=wb->lastSolvedResult();
            if(!r || r->frames.empty()){fail("no frames");return;}
            const int n=step["frames"].toInt(125);
            const auto from=step["start"].toDouble(r->frames.front().seconds);
            const auto to=step["end"].toDouble(r->frames.back().seconds);
            for(int i=0;i<=n && !done;++i) {
                wb->seekAnimationTime(from+(to-from)*i/n);
                if(i==0 || i==n || !preview)hold(1);
            }
            trace("result",QString::number(to));again();return;
        }
        click(step);
    }
public:
    Recorder(MxUi::MxMainWindow& w,QDir path):main(w),out(path),events(path.filePath("events.tsv")),log(&events){}
    int run() {
        if(!events.open(QIODevice::WriteOnly|QIODevice::Truncate))return 8;
        log.setCodec("UTF-8");
        log<<"frame\ttime\tx\ty\tevent\twidget\n";
        QFile file(qEnvironmentVariable("MX_TRIAL_TAKE"));
        if(!file.open(QIODevice::ReadOnly))return 2;
        take=QJsonDocument::fromJson(file.readAll()).object();
        if(take.isEmpty())return 2;
        steps=take["steps"].toArray();
        auto* wb=main.motionWorkbench();
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
        main.resize(take["width"].toInt(1600),take["height"].toInt(900));
        const auto desk=QApplication::primaryScreen()->availableGeometry();
        main.move(take["right"].toBool()?desk.x()+desk.width()-main.width():5,
                  take["bottom"].toBool()?desk.y()+desk.height()-main.height():5);
        settle(100);
        qApp->setProperty("mxmotion_silent_ui",true);
        if(take.contains("case")) {
            const auto item=take["case"].toString();
            const auto external=qEnvironmentVariable("MX_TRIAL_CASE_ROOT");
            const auto root=QDir(external.isEmpty()?QCoreApplication::applicationDirPath()+"/../../docs/examples/measurement":external);
            if(item!=QFileInfo(item).fileName() || !root.exists(item)){trace("invalid",item);return 6;}
            QString error;
            if(!wb->importMotionModelFile(root.filePath(item),&error)){trace("open",error);return 6;}
            settle(110);
            if(auto* vp=wb->hostBindings().primaryViewport)vp->fitAll();
            if(take["solve"].toBool() && !wb->runSolveScenario(take["scenario"].toInt(0),&error)){
                trace("solve",error);return 7;
            }
            if(take.contains("time"))wb->seekAnimationTime(take["time"].toDouble());
            trace("open",item);
        }
        settle(255);
        qApp->setProperty("mxmotion_silent_ui",false);
        if(take["video"].toBool() && !preview) {
            auto exe=qEnvironmentVariable("MX_TRIAL_ENCODER");
            if(exe.isEmpty())return 5;
            const auto size=QString("%1x%2").arg(main.width()).arg(main.height());
            pipe.setStandardErrorFile(out.filePath("encoding.log"));
            pipe.start(exe,{"-hide_banner","-loglevel","warning","-y","-f","rawvideo","-pix_fmt","bgra","-video_size",size,
                 "-framerate",QString::number(fps),"-i","pipe:0","-an","-c:v","libx264","-threads","4","-pix_fmt","yuv420p",
                 "-crf","14","-preset","veryfast","-movflags","+faststart",out.filePath("take.mp4")});
            if(!pipe.waitForStarted(5000))return 5;
            movie=true;
        }
        // 给保存对话框一个空白工作目录。录制过程只影响本进程，在结束时把实际文件保存在本次素材旁。
        QTemporaryDir stage(QDir::tempPath()+"/试验数据-XXXXXX");
        const auto originalFolder=QDir::currentPath();
        const bool useStage=take["workingFolder"].toBool();
        if(useStage){
            out.makeAbsolute();
            if(!stage.isValid())return 11;
            for(const auto& value:take["inputs"].toArray()){
                const QString name=value.toString();
                if(name.isEmpty() || name!=QFileInfo(name).fileName() ||
                   !QFile::copy(QCoreApplication::applicationDirPath()+"/../../docs/examples/measurement/"+name,stage.filePath(name)))return 12;
            }
            if(!QDir::setCurrent(stage.path()))return 13;
        }
        trace("size",QString("%1x%2").arg(main.width()).arg(main.height()));
        trace("position",QString("%1+%2 on %3x%4").arg(main.x()).arg(main.y()).arg(desk.width()).arg(desk.height()));
        pos=QPoint(take["x"].toInt(895),take["y"].toInt(664));
        still("start");emitFrames(18);
        again(55);
        loop.exec();
        if(useStage) {
            if(!QDir::setCurrent(originalFolder))return 14;
            for(const auto& name:QDir(stage.path()).entryList(QDir::Files)){
                if(take["inputs"].toArray().contains(name))continue;
                const auto dest=out.filePath("files");
                if(!out.mkpath("files") || !QFile::copy(stage.filePath(name),QDir(dest).filePath(name)))return 15;
            }
        }
        qApp->setProperty("mxmotion_silent_ui",true);
        return code;
    }
};
}
int runTrialCapture(MxUi::MxMainWindow& window,const QString& outputDirPath) {
    return Recorder(window,QDir(outputDirPath)).run();
}
}
