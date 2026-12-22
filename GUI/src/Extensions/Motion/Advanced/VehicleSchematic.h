#pragma once
#ifdef _MSC_VER
#pragma execution_character_set("utf-8")
#endif
// 独立于模型和求解器的只读图元，供车辆属性栏与航空试验共用。
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <utility>

namespace MxVehicleView {
struct Tire {
    double radius=0, camberDeg=0, clearance=0, normalN=0, stiffness=0;
    int forward=1;
    bool detailed=false, mounted=false;
    QString detail;
};
struct Road {
    QString title, description, length, height;
    // 每行是沿里程排列的一个断面，首末行分别为横坐标最小和最大处。
    QVector<double> station, lateral, z;
    int profile=-1;
};
inline QString number(double v,int digits=6) {
    return QString::number(std::abs(v)<1e-9?0.:v,'g',digits);
}

class Diagram final:public QWidget {
    struct Palette {
        QColor paper, edge, steel, light, shade, ink, blue, force, contact;
        explicit Palette(const QPalette& q) {
            const bool dark=q.color(QPalette::Base).lightness()<115;
            paper=dark?QColor(36,45,53):QColor(246,249,251);
            edge=dark?QColor(74,92,106):QColor(211,222,230);
            steel=dark?QColor(166,185,198):QColor(80,105,124);
            light=dark?QColor(65,79,91):QColor(224,235,242);
            shade=dark?QColor(54,93,117):QColor(194,216,232);
            blue=dark?QColor(120,194,252):QColor(15,97,159);
            force=dark?QColor(92,208,193):QColor(0,116,108);
            contact=dark?QColor(253,185,109):QColor(187,89,14);
            ink=q.color(QPalette::Text);
        }
    };
    struct Canvas {
        QPainter& p;
        const Palette& c;
        int h;
        void label(const QRectF& r,const QString& value,QColor color,Qt::Alignment align=Qt::AlignCenter) {
            if(r.width()<1)return;
            p.setPen(color);
            p.drawText(r,align,p.fontMetrics().elidedText(value,Qt::ElideRight,int(r.width())));
        }
        void text(QPointF at,const QString& value,QColor color) {
            const double w=p.fontMetrics().horizontalAdvance(value)+4;
            label(QRectF(at.x()-w*.5,at.y()-.625*h,w,1.25*h),value,color);
        }
        void line(QPointF from,QPointF to,QColor pen,double width=1,Qt::PenStyle style=Qt::SolidLine) {
            p.setPen(QPen(pen,width,style,Qt::RoundCap));p.drawLine(from,to);
        }
        void arrow(QPointF from,QPointF to,QColor pen,double width=1.55) {
            const double length=QLineF(from,to).length();
            if(length<1.)return;
            const QPointF u=(to-from)/length;
            const double a=std::min(double(h)*.45,length*.31);
            const QPointF v(-u.y()*.42*a,u.x()*.42*a);
            line(from,to-u*(a*.65),pen,width);
            p.setPen(Qt::NoPen);p.setBrush(pen);
            p.drawPolygon(QPolygonF()<<to<<to-u*a+v<<to-u*a-v);
        }
        void circle(QPointF at,double r,QColor fill,QColor edge,double w=1) {
            p.setPen(QPen(edge,w));p.setBrush(fill);p.drawEllipse(at,r,r);
        }
    };
    int unit;
    bool tirePage;
    Tire tire;
    Road road;
    QString issue;

    void drawWheel(Canvas& d,QRectF box,bool front) const {
        const auto& c=d.c;
        const double w=box.width(),h=d.h;
        const bool touches=!tire.mounted || tire.clearance<=1.e-9;
        const double r=std::min(w*.177,(box.height()-2.85*h)/2.92);
        if(r<6.)return;
        auto& p=d.p;
        const double ground=box.center().y()+r*1.04;
        const QPointF base(box.center().x(),ground);
        // 微小离地间隙适当放大显示，精确长度见标注。
        const double sag=tire.mounted?(touches?std::min(.16,-tire.clearance/tire.radius):
            -std::clamp(tire.clearance/tire.radius,.15,.28)):0.;
        const QPointF hub=base-QPointF(0,r*(1.-sag));
        const int f=tire.forward;
        d.label({box.left()+.64*h,box.top()+1,w-1.28*h,h*1.36},
            front?"正视　外倾角 "+number(tire.camberDeg,5)+"°":"自由半径 "+number(tire.radius)+" mm",c.ink,Qt::AlignVCenter|Qt::AlignLeft);
        if(touches && !front && tire.mounted && w>12*h)
            d.label({box.right()-5.5*h,box.top()+1,4.8*h,h*1.36},"力正方向",c.force,Qt::AlignVCenter|Qt::AlignRight);
        const auto left=base-QPointF(.425*w,0),right=base+QPointF(.425*w,0);
        d.line(left,right,c.steel,1.2);
        for(double x=left.x()+6;x<right.x();x+=.6*h)d.line({x,ground+1},{x-.29*h,ground+.3*h},c.edge);
        if(front) {
            const double angle=-tire.camberDeg*3.141592653589793/180;
            const double breadth=.27*r;
            const double y=ground-(std::abs(std::cos(angle))*(1.-sag)+.27*std::abs(std::sin(angle)))*r;
            const QPointF mid(hub.x(),y);
            d.line({mid.x(),ground-2.2*r},{mid.x(),ground},c.steel,1,Qt::DashLine);
            p.save();p.translate(mid);p.rotate(-tire.camberDeg);
            p.setBrush(c.light);p.setPen(QPen(c.steel,1.65));
            p.drawRoundedRect(QRectF(-breadth,-r,2*breadth,2*r),.13*r,.13*r);
            for(int j=-1;j<=1;++j)d.line({j*.115*r,-.96*r},{j*.115*r,.96*r},c.steel,1);
            d.line({0,-r*1.17},{0,r},c.blue,1,Qt::DashDotLine);
            d.arrow({-f*.75*r,0},{f*.9*r,0},c.blue);
            d.circle({},r*.07,c.paper,c.blue,1.5);p.restore();
            d.label({box.left()+5,box.bottom()-h*1.4,w-10,h*1.32},tire.detail,c.ink);
            return;
        }

        // 以所在切面作基线，保留自由轮廓；压缩后截面接触边界画成平面。
        p.save();p.setClipRect(QRectF(box.left(),box.top(),w,ground-box.top()),Qt::IntersectClip);
        const QPointF depth(.27*r,-.15*r),center=hub;
        d.circle(center+depth,r,c.shade,c.steel,1.4);
        for(int j=0;j<=18;++j) {
            const double a=-2.02+j*3.141592653589793/18;
            const QPointF v(r*std::cos(a),r*std::sin(a));
            d.line(center+v,center+v+depth,c.steel,.9);
        }
        d.circle(center,r,c.light,c.steel,1.9);
        d.circle(center,.82*r,c.light,c.edge);
        d.circle(center,.61*r,c.paper,c.steel,1.45);
        d.circle(center,.47*r,c.light,c.blue,1.15);
        for(int j=0;j<6;++j) {
            const double a=j*3.141592653589793/3;
            d.circle(center+QPointF(std::cos(a),std::sin(a))*(.345*r),.051*r,c.steel,c.steel);
        }
        d.circle(center,.18*r,c.shade,c.blue,1.2);
        p.restore();
        const auto axisEnd=center+QPointF(-f*1.44*r,-.57*r);
        d.line(center+QPointF(f*.57*r,.23*r),center,c.blue,1,Qt::DashLine);
        d.arrow(center,axisEnd,c.blue);
        d.text(axisEnd-QPointF(0,.65*h),"自转轴",c.blue);
        d.circle(center,2.6,c.paper,c.blue,1.35);
        if(touches) {
            const auto foot=base+QPointF(center.x()-hub.x(),0);
            d.line(foot-QPointF(.25*r,0),foot+QPointF(.25*r,0),c.contact,2.7);
            const auto fx=foot+QPointF(f*1.91*r,0),fz=foot-QPointF(0,.59*r);
            d.arrow(foot,fx,c.force);d.text(fx+QPointF(0,-h*.64),"Fx",c.force);
            const auto leader=fz+QPointF(f*1.32*r,-r*.29);
            d.line(fz,leader,c.paper,3);d.line(fz,leader,c.force,1);
            d.line(foot,fz,c.paper,3.8);d.arrow(foot,fz,c.force,1.8);
            d.text(leader+QPointF(f*.72*h,0),"Fz",c.force);
            if(tire.detailed) {
                const auto fy=foot+QPointF(-f*1.36*r,-.54*r);
                d.arrow(foot,fy,c.force);d.text(fy-QPointF(f*h*.72,0),"Fy",c.force);
            }
            d.circle(foot,3.1,c.contact,c.paper);
        } else {
            const auto bottom=QPointF(center.x(),center.y()+r);
            const auto tick=bottom+QPointF(f*r*1.4,0);
            d.line(bottom,tick,c.steel,1,Qt::DashLine);
            d.arrow(tick-QPointF(0,h),tick,c.contact);
            d.arrow({tick.x(),ground+.62*h},{tick.x(),ground},c.contact);
            d.circle(bottom,2.45,c.contact,c.paper);
        }
        const QString caption=!tire.mounted?"接地点受力正向":
            !touches?"离地间隙 "+number(tire.clearance)+" mm":
            QString("压缩 %1 mm　静载 %2 N").arg(number(-tire.clearance,5),number(tire.normalN,6));
        d.label({box.left()+3,box.bottom()-h*1.4,w-6,h*1.32},caption,c.ink);
    }
    void drawRoad(Canvas& d,QRectF box,bool profile) const {
        const auto& c=d.c;
        auto& p=d.p;
        const double h=d.h,w=box.width();
        const int nx=road.station.size(),ny=road.lateral.size();
        if(nx<2 || ny<2 || road.z.size()!=nx*ny)return;
        const auto lowHigh=std::minmax_element(road.z.cbegin(),road.z.cend());
        const double zmin=*lowHigh.first,zmax=*lowHigh.second,run=road.station.back()-road.station.front();
        const double span=road.lateral.back()-road.lateral.front();
        if(run<=0 || span<=0)return;
        const QRectF body=box.adjusted(.88*h,2.05*h,-.88*h,-2.54*h);
        if(body.width()<24 || body.height()<20)return;
        const double skew=profile?0:std::min(body.width()*.18,body.height()*.56);
        const double depth=profile?0:body.height()*.36;
        const double width=body.width()-skew;
        const double zsize=(zmax-zmin<1.e-10)?0.:std::min(body.height()-depth,
            std::max((body.height()-depth)*.58,width*(zmax-zmin)/run));
        auto point=[&](int i,int j) {
            const double x=(road.station[i]-road.station.front())/run;
            const double y=profile?.5:(road.lateral[j]-road.lateral.front())/span;
            const double z=zsize*(zmax-zmin<1.e-10?0.:(road.z[j*nx+i]-zmin)/(zmax-zmin)-.5);
            return QPointF(body.left()+x*width+skew*y,body.center().y()+depth*(.5-y)-z+h*.26);
        };
        d.label({box.left()+.58*h,box.top()+1,w-1.16*h,h*1.4},
            profile?"纵向剖面　"+road.height:road.title,c.ink,Qt::AlignVCenter|Qt::AlignLeft);
        int center=0;
        for(int j=1;j<ny;++j)if(std::abs(road.lateral[j])<std::abs(road.lateral[center]))center=j;
        if(profile && road.profile>=0 && road.profile<ny)center=road.profile;
        if(profile) {
            const double baseline=body.bottom()+.18*h;
            QPolygonF line;for(int i=0;i<nx;++i)line<<point(i,center);
            d.line({body.left(),baseline},{body.right(),baseline},c.steel);
            for(int i=0;i<=4;++i) {
                const double x=body.left()+body.width()*i/4;
                d.line({x,body.top()},{x,baseline},c.edge);
            }
            QPolygonF fill=line;fill<<QPointF(body.right(),baseline)<<QPointF(body.left(),baseline);
            p.setPen(Qt::NoPen);p.setBrush(c.light);p.drawPolygon(fill);
            p.setPen(QPen(c.blue,1.9));p.setBrush(Qt::NoBrush);p.drawPolyline(line);
            d.label({box.left()+4,box.bottom()-1.4*h,w-8,1.32*h},road.description,c.ink);
            return;
        }
        int stripes=std::min(std::max(1,ny-1),9);
        for(int k=stripes;k>0;--k) {
            const int back=(ny-1)*k/stripes,front=(ny-1)*(k-1)/stripes;
            QPolygonF path;
            for(int i=0;i<nx;++i)path<<point(i,back);
            for(int i=nx;i-->0;)path<<point(i,front);
            p.setPen(QPen(c.steel,.77));p.setBrush(k%2?c.light:c.shade);p.drawPolygon(path);
        }
        auto row=[&](int j,const QColor& pen,double thick,Qt::PenStyle style) {
            QPolygonF line;for(int i=0;i<nx;++i)line<<point(i,j);
            p.setBrush(Qt::NoBrush);p.setPen(QPen(pen,thick,style));p.drawPolyline(line);
        };
        for(int i=0;i<nx;i+=std::max(1,(nx-1)/16)) {
            QPolygonF path;for(int j=0;j<ny;++j)path<<point(i,j);
            p.setPen(QPen(c.steel,.75));p.setBrush(Qt::NoBrush);p.drawPolyline(path);
        }
        row(0,c.blue,1.65,Qt::SolidLine);row(ny-1,c.steel,1.25,Qt::SolidLine);
        if(center && center!=ny-1)row(center,c.blue,1.45,Qt::DashLine);
        int i=0;
        while(i+1<nx && road.station[i]<road.station.front()+.34*run)++i;
        const QPointF at=point(i,center);
        const auto dx=point(std::min(nx-1,i+1),center)-point(std::max(0,i-1),center);
        const double len=std::max(1.e-8,QLineF({},dx).length());
        const QPointF normal(dx.y()/len,-dx.x()/len);
        const double arrowSize=std::min({h*1.7, (at.y()-box.top()-h*.7)/std::max(.1,-normal.y()),
            (at.x()-body.left())*.8,(body.right()-at.x())*.8});
        const auto head=at+normal*std::max(0.,arrowSize);
        d.arrow(at,head,c.force);
        d.circle(at,2.8,c.contact,c.paper);
        d.text(head+QPointF(.61*h,0),"n",c.force);
        const double y=box.bottom()-h*1.83;
        d.arrow({body.left(),y},{body.right(),y},c.blue,1.35);
        d.label({box.left()+3,box.bottom()-1.48*h,w-6,1.36*h},road.length,c.ink);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        Palette colors(palette());p.fillRect(rect(),colors.paper);
        p.setPen(colors.edge);p.drawRect(rect().adjusted(0,0,-1,-1));
        QFont face=font();face.setPixelSize(std::max(12,qRound(unit*.49)));p.setFont(face);
        const int h=p.fontMetrics().height();
        Canvas d{p,colors,h};
        if(!issue.isEmpty()) {
            auto box=rect().adjusted(h,4,-h,-4);
            p.setPen(colors.steel);p.drawText(box,Qt::AlignCenter|Qt::TextWordWrap,issue);return;
        }
        const bool wide=width()>=unit*21;
        const int columns=wide?2:1;
        for(int col=0;col<columns;++col) {
            const double w=double(width())/columns;
            const QRectF box(w*col,0,w,height());
            p.save();p.setClipRect(box);
            if(tirePage)drawWheel(d,box,col);
            else drawRoad(d,box,col);
            p.restore();
        }
        if(wide)d.line({width()*.5,1.},{width()*.5,height()-1.},colors.edge);
    }
  public:
    explicit Diagram(int step,bool wheel,QWidget* parent=nullptr):QWidget(parent),
        unit(std::max(22,step)),tirePage(wheel) {
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        setMinimumHeight(unit*5);setMinimumWidth(0);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    QSize sizeHint() const override {return {10*unit,7*unit};}
    void invalid(const QString& message) {
        issue=message;tire={};road={};setToolTip(message);setAccessibleName(message);update();
    }
    void showTire(Tire next) {
        issue.clear();tire=std::move(next);tirePage=true;
        const QString axes=tire.detailed?"Fx 纵向、Fy 侧向、Fz 法向":"Fx 纵向、Fz 法向";
        auto msg=QString("接地力正方向，%1。箭头不表示大小。%2").arg(axes,tire.detail);
        if(tire.mounted)msg+="\n按初始位姿与零速度计算，微小间隙放大显示。";
        setToolTip(msg);setAccessibleName(msg);update();
    }
    void showRoad(Road next) {
        issue.clear();road=std::move(next);tirePage=false;
        const auto msg=road.title+"　"+road.length+"\n"+road.description+"　"+road.height+
            "\n蓝箭头表示里程正方向，n 表示图示断面法向。高程单独缩放。";
        setToolTip(msg);setAccessibleName(msg);update();
    }
};
}  // namespace MxVehicleView
