#pragma execution_character_set("utf-8")
#include "../MotionViewportImage.h"
#include "TrialDesktopActions.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mMechMainWindow.h"
#include "IRibbonHost.h"
#include <QToolButton>
#include <QPushButton>
#include <QOpenGLWidget>
#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QEventLoop>
#include <QDialog>
#include <QMouseEvent>
#include <QTimer>
#include <QMenu>
#include <QLineEdit>
#include <QTabBar>
#include <QSplitter>
#include <QScrollArea>
#include <cmath>
namespace MxMotionExt::Trial {
QSize trialWindowPixels() {
    const auto parts=qEnvironmentVariable("MX_TRIAL_SIZE").split('x');
    if(parts.size()==2) {
        const QSize px(parts[0].toInt(),parts[1].toInt());
        if(px.width()>=1024 && px.height()>=600 && px.width()<=7680 && px.height()<=4320)return px;
    }
    return QSize(2560,1600);
}
bool trialWindowSizeMatches(QSize actual) {
    // 高分屏按逻辑整数尺寸取整，物理像素至多相差一列或一行。
    const auto d=actual-trialWindowPixels();
    return qAbs(d.width())<=1 && qAbs(d.height())<=1;
}
DesktopActions::DesktopActions(QWidget* main,const QDir& output,const QString& id,QString& note)
    :log(note),window(main),out(output),folder(output.filePath("media-"+id)),prefix(id+"-"){
    const auto ratio=main->devicePixelRatioF();
    main->resize(trialWindowPixels()/ratio);
    wait(100);
    pointer=main->mapToGlobal(QPoint(main->width()/2,main->height()/2));
    recording=qEnvironmentVariableIntValue("MX_TRIAL_CAPTURE")==1;
    if(recording){
        ledger.setFileName(folder.filePath("events.tsv"));
        good=QDir().mkpath(folder.path()) && ledger.open(QIODevice::WriteOnly|QIODevice::Truncate);
        if(good) {
            events.setDevice(&ledger);
            events.setCodec("UTF-8");
            events<<"index\telapsed_ms\tduration_ms\tevent\twidget\tx\ty\tdown\tleft\ttop\twidth\theight\n";
            elapsed.start();
        }else recording=false;
    }
}
void DesktopActions::wait(int ms){
    QEventLoop loop;
    QTimer::singleShot(ms,&loop,&QEventLoop::quit);
    loop.exec();
}
QImage DesktopActions::grab(){
    const auto image=trialWindowImage(window);
    if(!trialWindowSizeMatches(image.size())){log+=QString("窗口 %1×%2。").arg(image.width()).arg(image.height());return {};}
    return image;
}
// 截图和录制共用同一帧。Qt 单独抓取三维子窗口时会用错误的透明度合成视口角标。
QImage trialWindowImage(QWidget* window){
    if(!window)return {};
    auto image=window->grab().toImage().convertToFormat(QImage::Format_RGB32);
    if(image.isNull())return {};
    QPainter p(&image);
    const auto origin=window->mapToGlobal({});
    auto* view=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* surface=view?view->getPreRenderWidget():nullptr;
    auto* gl=surface?qobject_cast<QOpenGLWidget*>(surface->getOsgWidget()):nullptr;
    if(gl && gl->isVisible()){
        auto content=MxMotionViewport::opaqueFrame(gl->grabFramebuffer());
        if(content.isNull())return {};
        content.setDevicePixelRatio(gl->devicePixelRatioF());
        p.drawImage(gl->mapToGlobal({})-origin,content);
        // OpenGL 上方的视口标注与操作手柄均由各自真实控件绘制。
        for(auto* overlay:surface->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly))
            if(overlay->isVisible() && overlay!=gl && !overlay->isAncestorOf(gl) && !overlay->isWindow())
                overlay->render(&p,overlay->mapToGlobal({})-origin,QRegion(),QWidget::DrawChildren);
    }
    QList<QWidget*> overlays;
    for(auto* w:QApplication::topLevelWidgets()){
        if(!w->isVisible() || w==window || w==QApplication::activePopupWidget() || w==QApplication::activeModalWidget())continue;
        if((qobject_cast<QDialog*>(w) || qobject_cast<QMenu*>(w) || w->windowType()==Qt::ToolTip ||
            w->property("mxTrialAssistant").toBool()) && w->isWindow())overlays<<w;
    }
    if(auto* w=QApplication::activeModalWidget())overlays<<w;
    if(auto* w=QApplication::activePopupWidget())overlays<<w;
    for(auto* w:overlays)if(w && w!=window && w->isVisible())p.drawPixmap(w->mapToGlobal({})-origin,w->grab());
    p.end();
    return image;
}
bool DesktopActions::save(const QString& tag){
    const auto shot=grab();
    const bool saved=!shot.isNull() && shot.save(out.filePath(prefix+tag+".png"));
    good=good && saved;
    return saved;
}
void DesktopActions::frame(QWidget* w,const QString& event,int ms){
    if(!recording||!good)return;
    auto image=grab();
    if(image.isNull()){good=false;return;}
    const QPoint pos=window->mapFromGlobal(pointer);
    QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
    p.translate(pos);
    // 窗口抓取不含系统指针。用实际事件热点标记位置，按下期间加描边。
    if(held){
        p.setPen(QPen(QColor(15,95,170,220),2));
        p.setBrush(QColor(35,144,231,64));p.drawEllipse(QPoint(0,0),17,17);
    }
    QPainterPath shape;shape.moveTo(0,0);shape.lineTo(0,23);shape.lineTo(6,17);
    shape.lineTo(10,27);shape.lineTo(15,25);shape.lineTo(10,15);shape.lineTo(19,15);shape.closeSubpath();
    p.setPen(QPen(QColor(28,32,37),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::white);
    p.drawPath(shape);p.end();
    auto filename=folder.filePath(QString("%1.png").arg(++sequence,5,10,QChar('0')));
    if(!image.save(filename,"PNG",15)){log+="写入操作帧失败。";good=false;return;}
    const QPoint local=w?window->mapFromGlobal(w->mapToGlobal({})):QPoint();
    const QString label=qobject_cast<QSplitterHandle*>(w)?QStringLiteral("QSplitterHandle"):
                        w?(w->objectName().isEmpty()?QString(w->metaObject()->className()):w->objectName()):QString();
    const auto r=window->devicePixelRatioF();
    events<<sequence<<'\t'<<elapsed.elapsed()<<'\t'<<ms<<'\t'<<event<<'\t'<<label<<'\t'
          <<qRound(pos.x()*r)<<'\t'<<qRound(pos.y()*r)<<'\t'<<(held?1:0)<<'\t'<<qRound(local.x()*r)<<'\t'
          <<qRound(local.y()*r)<<'\t'<<qRound((w?w->width():0)*r)<<'\t'<<qRound((w?w->height():0)*r)<<'\n';
    events.flush();
}
void DesktopActions::settle(int ms){wait(90);frame(nullptr,"hold",ms);}
void DesktopActions::send(QWidget* widget,QPoint global,QEvent::Type type){
    if(!widget)return;
    QPointer<QWidget> target(widget);
    pointer=global;
    const bool doubleClick=type==QEvent::MouseButtonDblClick;
    const bool down=type==QEvent::MouseButtonPress || doubleClick,up=type==QEvent::MouseButtonRelease;
    if(down||up)held=down;
    const auto local=widget->mapFromGlobal(global);
    QMouseEvent e(type,local,widget->window()->mapFromGlobal(global),global,
                  down||up?Qt::LeftButton:Qt::NoButton,held?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
    // 菜单可能在按下时进入嵌套事件循环，释放也可能打开对话框，先记录实际投递点。
    if(down||up)frame(widget,doubleClick?"double":down?"press":"release",down?120:50);
    QApplication::sendEvent(widget,&e);
    if(target && !down && !up)frame(target,"move",40);
}
void DesktopActions::motion(QWidget* w,QPoint to) {
    const auto from=pointer;
    const int steps=recording?qBound(5,qRound(6.+std::sqrt(double((to-from).manhattanLength()))*.3),23):(held?8:1);
    for(int i=1;i<=steps;++i) {
        const double t=double(i)/steps;
        const auto at=from+(to-from)*(t*t*(3.-2.*t));
        auto* item=w;
        if(i!=steps && !held && !QApplication::activePopupWidget()) {
            auto* top=QApplication::activeModalWidget();
            if(!top || !top->rect().contains(top->mapFromGlobal(at)))top=window;
            if(auto* visible=top->childAt(top->mapFromGlobal(at)))item=visible;
        }
        send(item,at,QEvent::MouseMove);
    }
}
bool DesktopActions::tap(QWidget* w,QPoint local) {
    if(!w || !w->isVisible() || !w->isEnabled())return false;
    if(local.x()<0)local=w->rect().center();
    if(!w->rect().contains(local))return false;
    QPointer<QWidget> check(w);
    for(auto* p=w->parentWidget();p && !p->isWindow();p=p->parentWidget()) {
        auto* area=qobject_cast<QScrollArea*>(p);
        if(!area || !area->widget() || !area->widget()->isAncestorOf(w))continue;
        if(area->viewport()->rect().contains(w->mapTo(area->viewport(),local)))continue;
        // 参数页可滚动。录制时须通过实际滚动操作到达目标，不允许无指针跳转。
        if(recording || (area->horizontalScrollBarPolicy()==Qt::ScrollBarAlwaysOff &&
            area->verticalScrollBarPolicy()==Qt::ScrollBarAlwaysOff))return false;
        area->ensureWidgetVisible(w,6,8);
        wait(70);
        if(!check || !area->viewport()->rect().contains(w->mapTo(area->viewport(),local)))return false;
    }
    const auto to=w->mapToGlobal(local);
    if(!window->rect().contains(window->mapFromGlobal(to)))return false;
    motion(w,to);
    if(!check)return false;
    // 直接投递到子控件不会经过原生窗口的焦点分派。按鼠标策略转移焦点，触发上一字段的提交。
    if((w->focusPolicy()&Qt::ClickFocus)!=0 && !w->hasFocus())w->setFocus(Qt::MouseFocusReason);
    if(!check)return false;
    send(w,to,QEvent::MouseButtonPress);
    if(held && check)send(w,to,QEvent::MouseButtonRelease);
    wait();
    return !held;
}
bool DesktopActions::doubleTap(QWidget* w,QPoint local){
    if(!w || !w->isVisible() || !w->isEnabled() || !w->rect().contains(local))return false;
    auto to=w->mapToGlobal(local);
    if(!window->rect().contains(window->mapFromGlobal(to)))return false;
    QPointer<QWidget> keep=w;
    motion(w,to);
    for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease,QEvent::MouseButtonDblClick,QEvent::MouseButtonRelease}){
        if(!keep)return false;
        send(keep,to,type);
    }
    wait(200);
    return !held;
}
bool DesktopActions::replaceText(QLineEdit* edit,const QString& text){
    if(!edit || edit->isReadOnly() || !tap(edit))return false;
    key(edit,Qt::Key_A,Qt::ControlModifier);
    for(QChar c:text){
        QKeyEvent down(QEvent::KeyPress,c.toUpper().unicode(),Qt::NoModifier,QString(c));
        QKeyEvent up(QEvent::KeyRelease,c.toUpper().unicode(),Qt::NoModifier,QString(c));
        QApplication::sendEvent(edit,&down);QApplication::sendEvent(edit,&up);
        frame(edit,"key",125);
    }
    wait(110);
    return edit->text()==text;
}
bool DesktopActions::slide(QWidget* w,QPoint from,QPoint to,int samples) {
    if(!w || !w->isVisible() || !w->rect().contains(from))return false;
    const auto a=w->mapToGlobal(from),b=w->mapToGlobal(to);
    if(!w->rect().contains(to) && (!qobject_cast<QSplitterHandle*>(w) || !window ||
                                  !window->rect().contains(window->mapFromGlobal(b))))return false;
    motion(w,a);send(w,a,QEvent::MouseButtonPress);
    if(samples>0) {
        for(int i=1;i<=samples;++i) {
            send(w,a+(b-a)*(double(i)/samples),QEvent::MouseMove);
            wait(5);
        }
    }else motion(w,b);
    send(w,b,QEvent::MouseButtonRelease);wait();
    return true;
}
void DesktopActions::key(QWidget* w,int k,Qt::KeyboardModifiers mods){
    if(!w)return;
    QPointer<QWidget> check(w);
    QKeyEvent a(QEvent::KeyPress,k,mods);QApplication::sendEvent(w,&a);
    if(check){QKeyEvent b(QEvent::KeyRelease,k,mods);QApplication::sendEvent(w,&b);}
    wait();
    if(check)frame(check,"key",125);
}
QWidget* DesktopActions::visible(const QString& name)const{
    for(auto* w:QApplication::allWidgets())if(w->isVisible() && w->objectName()==name)return w;
    return nullptr;
}
bool DesktopActions::choose(QWidget* panel,const QString& label){
    if(!panel)return false;
    for(auto* b:panel->findChildren<QAbstractButton*>())if(b->isVisible() && b->text().remove('&')==label)return tap(b);
    return false;
}
bool DesktopActions::closeDialog(QDialog* d){
    if(!d)return false;
    QPointer<QDialog> keep=d;
    if(!choose(d,"取消") && !choose(d,"关闭"))key(d,Qt::Key_Escape);
    if(keep && d->isVisible()){d->reject();return false;}
    return true;
}
QToolButton* DesktopActions::ribbon(const QString& page,const QString& name) {
    auto* host=MechMainWindow::mMechMainWindow::getInstance()->getRibbonHost();
    if(!host)return nullptr;
    if(host->currentTabText()!=page){
        // 录制完整操作时，功能区页签也必须由真实命中位置切换。
        for(auto* tabs:window->findChildren<QTabBar*>()){
            if(!tabs->isVisible())continue;
            for(int i=0;i<tabs->count();++i){
                if(tabs->tabText(i).remove('&')!=page || !tabs->isTabEnabled(i))continue;
                const auto pt=tabs->tabRect(i).center();
                if(!tabs->visibleRegion().contains(pt))continue;
                if(!tap(tabs,pt))return nullptr;
                wait(150);
                break;
            }
            if(host->currentTabText()==page)break;
        }
        if(host->currentTabText()!=page){
            if(recording){log+="没有可见页签 "+page;return nullptr;}
            host->switchToPage(page);
        }
    }
    wait(110);
    for(auto* b:window->findChildren<QToolButton*>())if(b->isVisible() && (b->objectName()==name ||
            b->property("mxActionId").toString()==name || b->text()==name))return b;
    return nullptr;
}
bool DesktopActions::menuItem(QAbstractButton* b,QMenu* menu,int id,const QString& tag,const QString& label) {
    if(!b || !menu)return false;
    bool opened=false,picked=false;
    QObject scope;
    QObject::connect(menu,&QMenu::aboutToShow,&scope,[&]{
        QTimer::singleShot(110,&scope,[&]{
        if(!menu->isVisible())return;
        opened=save(tag);
        QAction* entry=nullptr;
        for(auto* a:menu->actions()){
            if(label.isEmpty() ? a->data().isValid() && a->data().toInt()==id : a->text().remove('&')==label)entry=a;
        }
        if(!entry || !entry->isEnabled()){held=false;menu->close();return;}
        const auto rect=menu->actionGeometry(entry);
        auto to=menu->mapToGlobal(rect.center());
        motion(menu,to);
        if(!held)send(menu,to,QEvent::MouseButtonPress);
        picked=entry==menu->actionAt(rect.center());
        send(menu,to,QEvent::MouseButtonRelease);
        if(menu->isVisible())menu->close();
        });
    });
    const bool shown=tap(b,{b->width()-9,b->height()-13});
    if(menu->isVisible())wait(160);
    if(!opened)log+=QString("箭头区域没有显示菜单 %1×%2。").arg(b->width()).arg(b->height());
    return opened && shown && picked;
}
}
