#pragma execution_character_set("utf-8")
#include "TrialPlacementGizmo.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Trial {
namespace {
constexpr double r=54.,axisSize=86.,planeLow=14.,planeHigh=31.,pi=3.141592653589793;
double det(QPointF a,QPointF b){return a.x()*b.y()-a.y()*b.x();}
double norm(QPointF p){return std::hypot(p.x(),p.y());}
}
PlacementGizmo::PlacementGizmo(mxr::CCSMRendWidget* v):QWidget(v),view(v) {
    setObjectName("mxPlacementGizmo");
    setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);setGeometry(v->rect());
    hide();qApp->installEventFilter(this);
    auto* clock=new QTimer(this);
    connect(clock,&QTimer::timeout,this,[this]{
        if(!view || !isVisible())return;
        if(geometry()!=view->rect())setGeometry(view->rect());
        Geometry next;
        if(project(next) && (next.pivot!=projected.pivot || next.scale!=projected.scale ||
           !std::equal(next.direction,next.direction+3,projected.direction)))update();
    });
    clock->start(33);
}
void PlacementGizmo::updatePlacement(const QVector3D& p,const QMatrix4x4& axes,bool visible,const QString& label) {
    origin=p;frame=axes;readout=label;
    if(!visible && active<0){hide();return;}
    show();raise();update();
}
bool PlacementGizmo::project(Geometry& g)const {
    if(!view)return false;
    auto camera=view->getCameraController();if(!camera)return false;
    const auto state=camera->getCameraState();
    auto map=[&](QVector3D p){
        const auto xy=camera->worldToScreen({p.x(),p.y(),p.z()});
        return QPointF(xy.x*width()/std::max(state.window_width,1),xy.y*height()/std::max(state.window_height,1));
    };
    g.pivot=map(origin);
    double sum=0.;
    for(int k=0;k<3;++k) {
        g.direction[k]=map(origin+frame.column(k).toVector3D())-g.pivot;
        sum+=QPointF::dotProduct(g.direction[k],g.direction[k]);
    }
    g.scale=std::sqrt(sum*.5);
    if(!std::isfinite(g.scale) || g.scale<1.e-7)return false;
    for(auto& d:g.direction)d/=g.scale;
    return true;
}
bool PlacementGizmo::ringAngle(QPointF p,int k,const Geometry& g,double& value,double& radius)const {
    const auto x=g.direction[(k+1)%3],y=g.direction[(k+2)%3];
    const auto d=det(x,y);
    if(std::abs(d)<.16)return false;
    const auto q=(p-g.pivot)/r;
    const double a=det(q,y)/d,b=det(x,q)/d;
    radius=std::hypot(a,b);value=std::atan2(b,a);return true;
}
int PlacementGizmo::hit(QPointF p) {
    if(!project(base))return -1;
    const auto delta=p-base.pivot;
    if(attach && norm(delta)<=8.)return 9;
    int best=-1;double cost=8.;
    for(int i=0;i<3;++i){
        const auto d=base.direction[i];
        const double len=norm(d);
        if(len<.18)continue;
        const double t=QPointF::dotProduct(d,delta)/(len*len);
        const auto distance=norm(delta-d*t);
        if(t>=12. && t<=axisSize+6. && distance<cost){best=i;cost=distance;}
    }
    if(best>=0)return best;
    // 指南针的三个平面手柄与圆环使用同一组投影轴，接近侧视时隐藏，避免反算放大误差。
    if(movePlane)for(int k=0;k<3;++k){
        const auto x=base.direction[(k+1)%3],y=base.direction[(k+2)%3];
        const auto d=det(x,y);
        if(std::abs(d)<.26)continue;
        const auto a=det(delta,y)/d,b=det(x,delta)/d;
        if(a>=planeLow && a<=planeHigh && b>=planeLow && b<=planeHigh)return k+6;
    }
    cost=.12;
    for(int i=0;i<3;++i) {
        double a=0.,rho=0.;
        if(!ringAngle(p,i,base,a,rho))continue;
        if(std::abs(rho-1.)<cost){cost=std::abs(rho-1.);best=i+3;lastAngle=a;}
    }
    return best;
}
void PlacementGizmo::drag(QPointF p) {
    if(active<0)return;
    if(active==9){movingOrigin=p;update();return;}
    if(active<3) {
        const auto d=base.direction[active];
        const auto mm=QPointF::dotProduct(p-at,d)/(QPointF::dotProduct(d,d)*base.scale);
        if(change)change(active,mm);
    } else if(active>=6){
        const int k=active-6;
        const auto x=base.direction[(k+1)%3],y=base.direction[(k+2)%3];
        const auto d=det(x,y)*base.scale;
        if(movePlane && std::abs(d)>1.e-12)movePlane(k,det(p-at,y)/d,det(x,p-at)/d);
    } else {
        double a=0.,rho=0.;
        if(!ringAngle(p,active-3,base,a,rho) || rho<.1)return;
        angle+=std::remainder(a-lastAngle,2.*pi);
        lastAngle=a;
        if(change)change(active,angle*180./pi);
    }
}
void PlacementGizmo::endDrag(bool accept) {
    if(active<0)return;
    const int handle=active;
    active=hovered=-1;update();
    if(handle==9){
        if(accept && attach && norm(movingOrigin-at)>=QApplication::startDragDistance())attach(movingOrigin.toPoint());
    }else if(finish)finish(accept);
}
bool PlacementGizmo::eventFilter(QObject* obj,QEvent* e) {
    if(!view || !isVisible())return false;
    const auto type=e->type();
    if(active>=0) {
        if(type==QEvent::ApplicationDeactivate || (type==QEvent::WindowDeactivate && obj==view->window()) ||
           ((type==QEvent::Hide || type==QEvent::FocusOut) && (obj==view || obj==view->getOsgWidget()))){
            endDrag(false);return false;
        }
        if(type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick)return true;
        if((type==QEvent::ShortcutOverride || type==QEvent::KeyPress) &&
           static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape){
            e->accept();if(type==QEvent::KeyPress)endDrag(false);return true;
        }
        if(type==QEvent::MouseMove || type==QEvent::MouseButtonRelease) {
            auto* m=static_cast<QMouseEvent*>(e);
            if(type==QEvent::MouseButtonRelease && m->button()!=Qt::LeftButton)return true;
            drag(mapFromGlobal(m->globalPos()));
            if(type==QEvent::MouseButtonRelease)endDrag(true);
            e->accept();return true;
        }
    }
    if((type==QEvent::MouseMove || type==QEvent::Leave) && (obj==view || obj==view->getOsgWidget())){
        int next=-1;
        if(type==QEvent::MouseMove && !QApplication::activeModalWidget() && !qApp->property("mxTrialPicking").toBool()){
            const auto* m=static_cast<QMouseEvent*>(e);
            if(!m->buttons() && !m->modifiers())next=hit(mapFromGlobal(m->globalPos()));
        }
        if(next!=hovered){hovered=next;update();}
        return false;
    }
    if(type!=QEvent::MouseButtonPress || QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
       qApp->property("mxTrialPicking").toBool())return false;
    auto* target=qobject_cast<QWidget*>(obj);
    if(!target || (target!=view && !view->isAncestorOf(target)))return false;
    auto* mouse=static_cast<QMouseEvent*>(e);
    if(mouse->button()!=Qt::LeftButton || mouse->modifiers()!=Qt::NoModifier ||
       (mouse->buttons()&~Qt::LeftButton))return false;
    at=mapFromGlobal(mouse->globalPos());active=hit(at);
    if(active<0)return false;
    angle=0;movingOrigin=at;
    if(start && active!=9)start(active);
    update();e->accept();return true;
}
void PlacementGizmo::paintEvent(QPaintEvent*) {
    if(!project(projected))return;
    QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);
    const auto p=projected.pivot;
    const QColor colors[]={QColor(198,55,48),QColor(33,142,73),QColor(33,100,209)};
    auto pen=[&](int id){return active==id || (active<0 && hovered==id)?QColor(226,138,14):colors[id%3];};
    for(int i=0;i<3;++i) {
        const auto x=projected.direction[(i+1)%3],y=projected.direction[(i+2)%3];
        if(std::abs(det(x,y))<.16)continue;
        if(movePlane && std::abs(det(x,y))>=.26){
            const auto a=p+(x+y)*planeLow,b=p+(x+y)*planeHigh;
            auto fill=pen(6+i);fill.setAlpha(active==6+i || hovered==6+i?155:58);
            painter.setPen(QPen(pen(6+i),1.5));painter.setBrush(fill);
            painter.drawPolygon(QPolygonF()<<a<<(p+x*planeHigh+y*planeLow)<<b<<(p+x*planeLow+y*planeHigh));
            painter.setBrush(Qt::NoBrush);
            if(active<0 && hit((a+b)*.5)==i+6)
                setProperty(i==0?"planeYZ":i==1?"planeZX":"planeXY",((a+b)*.5).toPoint());
        }
        if(i==2 && qApp->property("mxmotion_silent_ui").toBool()) {
            // 取实际可拖动的圆弧，供后台界面回归按屏幕位置投递按下、拖动和释放。
            for(int j=0;j<72 && active<0;++j){
                const double a=j*2*pi/72.;
                auto onRing=[&](double angle){return (p+(x*std::cos(angle)+y*std::sin(angle))*r).toPoint();};
                if(hit(onRing(a))!=5)continue;
                setProperty("ringZ",onRing(a));setProperty("turnZ",onRing(a+pi/6.));break;
            }
        }
        QPainterPath path;path.moveTo(p+x*r);
        for(int j=1;j<=96;++j) {
            const double t=j*2*pi/96.;
            path.lineTo(p+(x*std::cos(t)+y*std::sin(t))*r);
        }
        painter.setPen(QPen(QColor(255,255,255,190),4));painter.drawPath(path);
        painter.setPen(QPen(pen(i+3),active==i+3?3.:1.65));painter.drawPath(path);
    }
    for(int i=0;i<3;++i) {
        const auto arrow=projected.direction[i];
        const auto len=norm(arrow);
        if(len<.18)continue;
        const auto d=arrow/len;const QPointF n(-d.y(),d.x());
        const auto tip=p+arrow*axisSize;
        painter.setPen(QPen(Qt::white,5));painter.drawLine(p,tip);
        painter.setPen(QPen(pen(i),active==i?4.:2.6));painter.drawLine(p,tip);
        painter.setBrush(pen(i));
        painter.drawPolygon(QPolygonF()<<tip<<(tip-d*10.+n*3.8)<<(tip-d*10.-n*3.8));
        const auto axis=tip+d*12.;
        painter.drawText(QRectF(axis.x()-10.,axis.y()-10.,20.,20.),Qt::AlignCenter,QString("XYZ").mid(i,1));
        setProperty(i==0?"handleX":i==1?"handleY":"handleZ",(tip-d*4.).toPoint());
    }
    setProperty("pivotHandle",p.toPoint());
    painter.setBrush(hovered==9 || active==9?QColor(226,138,14):QColor(Qt::white));
    painter.setPen(QPen(QColor(75,84,91),1.5));
    painter.drawEllipse(p,6.,6.);
    if(!readout.isEmpty() && active!=9 && width()>32 && height()>32){
        const int w=std::min(width()-8,painter.fontMetrics().horizontalAdvance(readout)+18);
        const int h=std::min(height()-8,painter.fontMetrics().height()+8);
        const int y=qRound(p.y()+axisSize+24);
        const QRect area(std::clamp(qRound(p.x())-w/2,4,width()-w-4),
                         std::clamp(y+h<height()?y:qRound(p.y()-axisSize-24)-h,4,height()-h-4),w,h);
        painter.setBrush(QColor(255,255,255,235));painter.setPen(QPen(QColor(121,146,164),1));
        painter.drawRect(area);painter.setPen(QColor(29,63,92));
        painter.drawText(area,Qt::AlignCenter,readout);
    }
    if(active==9){
        painter.setPen(QPen(QColor(75,84,91),1.5,Qt::DashLine));painter.drawLine(p,movingOrigin);
        painter.drawEllipse(movingOrigin,5.,5.);
    }
}
}
