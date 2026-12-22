#pragma once
#include "Physics/TireDynamics.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace MxVehiclePlugin {
// 采用离横向零位最近的实测断面。读数定位到采样节点，避免把线段内插误报为实测值。
class RoadProfileChart final : public QWidget {
    QVector<QPointF> points;
    double lateral=0,lo=0,hi=0;
    int hover=-1;
    QRect drawing() const {return rect().adjusted(6,26,-6,-23);}
    static QString value(double v){return QString::number(std::abs(v)<1.e-10?0:v,'g',5);}
public:
    explicit RoadProfileChart(QWidget* parent):QWidget(parent) {
        setObjectName("mxRoadProfileChart");
        setMouseTracking(true);setFixedHeight(111);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    void setSurface(const RoadSurface& surface) {
        points.clear();hover=-1;
        const auto& samples=surface.nodes;
        const int nx=surface.columns;
        if(nx<2 || samples.size()<nx){hide();return;}
        int start=0;
        for(int j=nx;j<samples.size();j+=nx)
            if(std::abs(samples[j].lateral)<std::abs(samples[start].lateral))start=j;
        lateral=samples[start].lateral;lo=hi=samples[start].point[2];
        for(int i=0;i<nx;++i) {
            const auto& sample=samples[start+i];
            double z=sample.point[2];
            points.push_back({sample.station,z});lo=std::min(lo,z);hi=std::max(hi,z);
        }
        setToolTip(QString("横向 %1 mm 的纵向剖面。横轴为里程，纵轴为世界 Z，高度独立缩放。移动鼠标查看采样坐标。").arg(value(lateral)));
        show();update();
    }
protected:
    void leaveEvent(QEvent*) override{hover=-1;update();}
    void mouseMoveEvent(QMouseEvent* event) override{
        if(points.empty())return;
        const auto a=drawing();
        const double x=points.first().x()+(points.last().x()-points.first().x())*
            std::clamp((event->pos().x()-a.left())/double(std::max(1,a.width()-1)),0.,1.);
        auto p=std::lower_bound(points.cbegin(),points.cend(),x,[](const QPointF& pt,double s){return pt.x()<s;});
        hover=int(p-points.cbegin());
        if(hover>0 && (hover==points.size() || x-points[hover-1].x()<=points[hover].x()-x))--hover;
        update();
    }
    void paintEvent(QPaintEvent*) override {
        if(points.empty() || width()<70)return;
        const auto a=drawing();
        auto pt=[&](QPointF q) {
            return QPointF(a.left()+(a.width()-1)*(q.x()-points.first().x())/(points.last().x()-points.first().x()),
                           a.bottom()-4-(a.height()-9)*(hi-lo<1.e-10?.5:(q.y()-lo)/(hi-lo)));
        };
        QPainter p(this);
        QFont f=font();f.setPixelSize(12);p.setFont(f);
        p.fillRect(a,palette().base());p.setPen(QColor(205,214,224));p.drawRect(a);
        p.setPen(QColor(220,228,235));
        for(int i=1;i<=3;++i){
            auto x=a.left()+i*a.width()/4;
            p.drawLine(x,a.top()+1,x,a.bottom()-1);
        }
        if(lo<0 && hi>0)p.drawLine(pt({points.first().x(),0}),pt({points.last().x(),0}));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(9,104,164),1.6));
        QPolygonF line;for(auto q:points)line<<pt(q);
        p.drawPolyline(line);
        if(hover>=0 && hover<points.size()){
            auto c=line[hover];
            p.setPen(QPen(QColor(213,117,32),1));
            p.drawLine(QPointF(c.x(),a.top()),QPointF(c.x(),a.bottom()));
            p.setBrush(QColor(238,150,46));p.drawEllipse(c,3.,3.);
        }
        p.setPen(palette().color(QPalette::Text));
        auto header=hover>=0?QString("里程 %1    Z %2 mm").arg(value(points[hover].x()),value(points[hover].y())):
            QString("横向 %1    Z %2%3 mm").arg(value(lateral),value(lo),hi-lo<1.e-10?QString():QString(" ～ %1").arg(value(hi)));
        p.drawText(5,1,width()-10,22,Qt::AlignLeft|Qt::AlignVCenter,p.fontMetrics().elidedText(header,Qt::ElideRight,width()-10));
        auto caption=QString("里程 %1 ～ %2 mm").arg(value(points.first().x()),value(points.last().x()));
        p.drawText(5,height()-21,width()-10,21,Qt::AlignHCenter|Qt::AlignVCenter,caption);
    }
};
}
