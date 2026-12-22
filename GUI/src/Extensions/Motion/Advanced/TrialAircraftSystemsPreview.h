#pragma once
#include "TrialAircraftSystems.h"
#include <QPainter>
#include "UiMetrics.h"
#include <QMouseEvent>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Trial::Fleet {
// 用当前安装口与轮心坐标做正投影，侧视图单独显示所选支柱及轮架，不重叠其他支承。
class Projection final:public QWidget {
    const sys::Assembly* a=nullptr;
    const Air::Result* data=nullptr;
    int frame=0,selected=0;
    QVector<QPointF> hits;
    double sample(const std::string& name,double initial=0) const {
        if(!data || frame<0 || frame>=int(data->rows.size()))return initial;
        const int i=data->index(name);return i<0?initial:data->rows[size_t(frame)][size_t(i)];
    }
    void mousePressEvent(QMouseEvent* event) override {
        if(event->button()!=Qt::LeftButton)return;
        int k=-1;double distance=fontMetrics().height()*3;
        for(int j=0;j<hits.size();++j) {
            double d=QLineF(hits[j],event->pos()).length();
            if(d<distance){k=j;distance=d;}
        }
        if(k>=0 && onSelect)onSelect(k);
    }
    void paintEvent(QPaintEvent*) override {
        if(!a || a->gears.empty() || height()<60 || width()<160)return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().color(QPalette::Base).lightness()<115;
        const auto ink=palette().color(QPalette::Text);
        const QColor accent=dark?QColor(114,191,255):QColor(24,98,164);
        const QColor gray=dark?QColor(149,163,172):QColor(92,113,128);
        const QColor soft=dark?QColor(70,90,109):QColor(210,228,240);
        const QColor rim=dark?QColor(56,65,73):QColor(226,235,240);
        const QColor base=dark?QColor(36,45,53):QColor(246,249,251);
        p.fillRect(rect(),base);
        QFont face=font();face.setPixelSize(std::max(12,qRound(.55*MxFunctions::UiMetrics::controlHeight())));p.setFont(face);
        const int h=p.fontMetrics().height(),split=width()*57/100;
        p.setPen(rim);p.drawRect(rect().adjusted(0,0,-1,-1));
        p.drawLine(split,0,split,height());
        auto label=[&](const QRectF& box,const QString& name,Qt::Alignment align=Qt::AlignLeft|Qt::AlignVCenter){
            p.setPen(ink);
            p.drawText(box,align,p.fontMetrics().elidedText(name,Qt::ElideRight,std::max(0,int(box.width()))));
        };
        const int active=std::max(0,std::min(selected,int(a->gears.size())-1));
        label({.6*h,0.,double(split-h),1.6*h},"俯视　X 向前　Y 向左");
        label({split+.6*h,0.,double(width()-split-h),1.6*h},"侧视　"+text(a->gears[size_t(active)].name));
        double x0=0,x1=0,ymax=.01;
        auto port=[&](const sys::Gear& g) {
            for(auto& v:a->ports)if(v.name==g.socket)return v.at;
            return sys::Point{};
        };
        for(const auto& g:a->gears) {
            const auto pt=port(g);
            for(auto& w:g.wheels) {
                x0=std::min(x0,pt.x_m+w.at.x_m-w.radius_m);x1=std::max(x1,pt.x_m+w.at.x_m+w.radius_m);
                ymax=std::max(ymax,std::abs(pt.y_m+w.at.y_m)+.5*w.radius_m);
            }
        }
        const double zoom=std::min((split-5.*h)/std::max(.1,x1-x0),(height()-4.*h)/(2*ymax));
        if(zoom<=0)return;
        const QPointF origin((split-(x1+x0)*zoom)*.5,(height()+h)*.5);
        auto plan=[&](double x,double y){return origin+QPointF(x*zoom,-y*zoom);};
        p.setPen(QPen(gray,1,Qt::DashDotLine));
        p.drawLine(QPointF(8,origin.y()),QPointF(split-8,origin.y()));
        p.drawLine(QPointF(origin.x(),1.8*h),QPointF(origin.x(),height()-8.));
        hits.clear();
        const auto heading=sample("yaw_rad");
        const auto cx=sample("x_m"),cy=sample("y_m");
        const auto rotor=std::cos(heading),sine=std::sin(heading);
        const double weight=std::max(1.,sample("normal_N",1));
        QVector<QRectF> occupied;
        for(size_t i=0;i<a->gears.size();++i) {
            const auto& g=a->gears[i];auto pt=port(g);
            const auto timeKey="gear"+std::to_string(i+1)+".";
            QPointF center=plan(pt.x_m,pt.y_m);hits<<center;
            auto color=int(i)==active?accent:gray;
            p.setPen(QPen(color,1.25));p.drawLine(origin,center);
            for(size_t j=0;j<g.wheels.size();++j) {
                const auto& w=g.wheels[j];
                const auto k=timeKey+"wheel"+std::to_string(j+1)+".";
                const double x=sample(k+"x_m",pt.x_m+w.at.x_m)-cx,y=sample(k+"y_m",pt.y_m+w.at.y_m)-cy;
                QPointF wheel=plan(x*rotor+y*sine,y*rotor-x*sine);
                p.drawLine(center,wheel);p.save();p.translate(wheel);
                p.rotate(-sample(timeKey+"steer_rad")*180/3.141592653589793);
                const double u=std::max(2.5,w.radius_m*zoom);
                p.setBrush(int(i)==active?soft:rim);
                p.drawRoundedRect(QRectF(-u,-.32*u,2*u,.64*u),.18*u,.18*u);
                if(data) {
                    const double ratio=std::min(1.,sample(k+"normal_N")/weight*g.wheels.size()*2.);
                    p.fillRect(QRectF(-u,-.22*u,2*u*ratio,.44*u),accent);
                }
                p.restore();
            }
            p.setPen(color);p.setBrush(color);p.drawEllipse(center,3.,3.);
            if(a->gears.size()<=5 || int(i)==active) {
                const auto caption=text(g.socket);
                double half=0.;
                for(const auto& w:g.wheels)half=std::max(half,std::abs(w.at.x_m)+w.radius_m);
                const double gap=half*zoom+.54*h;
                const double tw=std::min(p.fontMetrics().horizontalAdvance(caption)+10,split/3);
                const bool right=center.x()+gap+tw<split-3 && (center.x()<origin.x() || center.x()<gap+tw+3);
                const double left=right?center.x()+gap:center.x()-gap-tw;
                QRectF box(left,center.y()-.58*h,tw,1.16*h);
                if(box.left()<1 || box.right()>split-1) {
                    box.moveLeft(std::max(3.,std::min(split-tw-3.,center.x()-.5*tw)));
                    box.moveTop(center.y()<origin.y()?center.y()+h:center.y()-2.1*h);
                }
                bool free=box.top()>=1.4*h && box.bottom()<height()-1;
                for(const auto& other:occupied)if(other.intersects(box))free=false;
                if(free) {
                    occupied<<box;p.fillRect(box,base);
                    label(box,caption,Qt::AlignCenter);
                }
            }
        }
        p.setPen(ink);p.setBrush(base);p.drawEllipse(origin,4.,4.);
        p.setBrush(ink);p.drawPie(QRectF(origin.x()-4,origin.y()-4,8,8),0,90*16);
        p.drawPie(QRectF(origin.x()-4,origin.y()-4,8,8),180*16,90*16);
        const auto& g=a->gears[size_t(active)];
        const auto k="gear"+std::to_string(active+1)+".";
        const double free=g.length_m,travel=sample(k+"travel_m"),tilt=sample(k+"bogie_rad");
        const double slide=g.style==sys::Style::Trailing && std::abs(travel)<g.arm_m?sys::linkage(g,travel).travelX_m:0.;
        double extent=.1,radius=.1;
        for(auto& w:g.wheels) {
            extent=std::max(extent,std::abs(w.at.x_m)+w.radius_m);
            radius=std::max(radius,w.radius_m+std::abs(w.at.z_m));
        }
        if(g.style==sys::Style::Trailing)extent=std::max(extent,g.arm_m);
        if(g.style==sys::Style::Tripod)extent=std::max(extent,g.cant_m);
        const double scale=std::min((width()-split-2.*h)/(2*extent),(height()-4.6*h)/(free+radius));
        if(scale<=0)return;
        const QPointF top((width()+split)*.5,2.1*h);
        auto side=[&](double x,double z){return top+QPointF(x*scale,-z*scale);};
        const QPointF axle=side(slide,travel-free);
        auto bar=[&](QPointF from,QPointF to){
            p.setPen(QPen(gray,6,Qt::SolidLine,Qt::RoundCap));p.drawLine(from,to);
            p.setPen(QPen(accent,9,Qt::SolidLine,Qt::RoundCap));p.drawLine(from,from+(to-from)*.5);
        };
        if(g.style==sys::Style::Trailing) {
            auto pivot=side(g.arm_m,-free);
            p.setPen(QPen(gray,3));p.drawLine(top,pivot);p.drawLine(pivot,axle);
            bar(top,pivot+(axle-pivot)*(g.lug_m/g.arm_m));
        } else if(g.style==sys::Style::Tripod) {
            p.setPen(QPen(gray,2));p.drawLine(side(-g.cant_m,0),axle);p.drawLine(top,axle);
            bar(side(g.cant_m,0),axle);
        } else bar(top,axle);
        p.setBrush(soft);p.setPen(QPen(accent,1.5));p.drawEllipse(top,4.,4.);
        for(auto& w:g.wheels) {
            const double z=w.at.z_m*std::cos(tilt)-w.at.x_m*std::sin(tilt);
            const double x=w.at.x_m*std::cos(tilt)+w.at.z_m*std::sin(tilt);
            const auto hub=axle+QPointF(x*scale,-z*scale);
            p.setPen(QPen(gray,3));p.drawLine(hub,axle);
            p.setPen(QPen(gray,2));p.setBrush(rim);p.drawEllipse(hub,w.radius_m*scale,w.radius_m*scale);
            p.setPen(QPen(accent,1.5));p.setBrush(base);p.drawEllipse(hub,w.radius_m*scale*.45,w.radius_m*scale*.45);
        }
        const auto info=data?QString("支承 %1 kN　行程 %2 mm").arg(sample(k+"support_N")/1000,0,'f',1)
                    .arg(sample(k+"stroke_m")*1000,0,'f',1):
                    QString("%1　全伸 %2 mm").arg(styleTitle(g.style)).arg(g.length_m*1000,0,'g',7);
        label({double(split+4),height()-1.45*h,double(width()-split-8),1.35*h},info,Qt::AlignCenter);
    }
  public:
    std::function<void(int)> onSelect;
    explicit Projection(QWidget* parent=nullptr):QWidget(parent){setMinimumHeight(100);}
    void bind(const sys::Assembly& next,int which,const Air::Result* r=nullptr,int row=0) {
        a=&next;selected=which;data=r;frame=row;update();
    }
};
}  // namespace MxMotionExt::Trial::Fleet
