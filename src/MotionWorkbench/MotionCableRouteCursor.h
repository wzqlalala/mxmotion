#pragma once
#pragma execution_character_set("utf-8")

#include "MotionCableRouteDrag.h"
#include "NativeCableRoute.h"
#include <QApplication>

namespace MxMotionExt::CableRouting {
namespace Route=MotionOcc::CableRoute;
using Vec=CableRoutingView::Vec;

// 鼠标按下时固定拖动基准。随后只对原点加位移，避免偏心抓取跳动和浮点逐次累积。
class Cursor {
    QPointF press;
    Vec source{},normal{},origin{};
    bool axis=false,insert=false;
    Route::Knots points;

    bool project(const CableRoutingView& view,const QPointF& at,Vec& hit) const {
        Vec eye{},dir{};
        if (!view.ray(at,eye,dir) || !Route::finite(eye)) return false;
        dir=Route::normalized(dir);
        if (Route::norm(dir)<.5) return false;
        const double c=Route::dot(dir,normal);
        const auto offset=Route::sub(eye,source);
        if (axis) {
            if (1.-c*c<1.e-5) return false;
            const double t=(Route::dot(offset,normal)-c*Route::dot(offset,dir))/(1.-c*c);
            hit=Route::plus(source,Route::scale(normal,t));
        } else {
            if (std::abs(c)<.003) return false;
            hit=Route::plus(eye,Route::scale(dir,-Route::dot(offset,normal)/c));
        }
        return Route::finite(hit);
    }
    static double squared(const QPointF& p) {return QPointF::dotProduct(p,p);}
    // 沿线的先后关系优先于空间最近点，避免在回折处给另一段添加路径点。
    int after(double station,const Route::Points& line) const {
        if (points.size()<3) return 1;
        double length=0.;
        size_t seg=1;
        for (size_t i=1;i+1<points.size();++i) {
            double best=(std::numeric_limits<double>::max)(),s=length,base=length,advance=length;
            size_t next=seg;
            for (size_t k=seg;k<line.size();++k) {
                const auto d=Route::sub(line[k],line[k-1]);
                const double t=std::clamp(Route::dot(Route::sub(points[i].p,line[k-1]),d)/
                                          std::max(1.e-16,Route::dot(d,d)),0.,1.);
                const double distance=Route::gap(Route::mix(line[k-1],line[k],t),points[i].p);
                if (distance<best) {best=distance;s=base+t*Route::norm(d);next=k;advance=base;}
                base+=Route::norm(d);
            }
            if (station<s) return int(i);
            length=advance;seg=next;
        }
        return int(points.size()-1);
    }
public:
    QJsonObject before;
    int index=-1,previous=-1;
    bool changed=false,blocked=false;
    bool held() const {return index>=0;}
    bool newVia() const {return insert;}
    void end() {*this=Cursor{};}
    bool begin(const CableRoutingView& view,const QPointF& pos,const QJsonObject& row,
               const Route::Review& review,int selected,int direction,QString& issue,
               const Route::Points* displayed=nullptr) {
        end();
        if (!view.surface || !view.ray || !view.project) return false;
        points=Route::controls(row);
        const double radius=std::clamp(double(QApplication::startDragDistance())+1.,9.,14.);
        double best=radius*radius;
        for (size_t i=0;i<points.size();++i) {
            QPointF p;
            if (!view.project(points[i].p,p)) continue;
            const auto d=squared(p-pos);
            if (d<best || (d==best && int(i)==selected)) {best=d;index=int(i);}
        }
        if (index<0) {
            // 在受载外形上拾取，按同一单元及参数回到安装弦上的材料位置。
            const auto& installed=review.nodes;
            const auto& line=displayed && displayed->size()==installed.size()?*displayed:installed;
            // 以可见管径加拾取余量判定。放大视图后，点击粗线缆边缘也能抓住线段。
            const auto middle=line.empty()?Vec{}:line[line.size()/2];
            const double outer=MotionOcc::computeCableSectionProps(row).visualRadiusMm;
            double visible=0.;
            QPointF center;
            if (outer>0. && view.project(middle,center)) {
                for (int i=0;i<3;++i) {
                    auto edge=middle;edge[i]+=outer;
                    QPointF p;
                    if (view.project(edge,p)) visible=std::max(visible,std::sqrt(squared(p-center)));
                }
            }
            const double width=std::max(.75*radius,visible+radius*.45);
            best=width*width;
            double station=-1.,length=0.;
            for (size_t i=1;i<line.size();++i) {
                const double segment=Route::gap(installed[i-1],installed[i]);
                QPointF a,b;
                if (view.project(line[i-1],a) && view.project(line[i],b) && squared(b-a)>.01) {
                    const double t=std::clamp(QPointF::dotProduct(pos-a,b-a)/squared(b-a),0.,1.);
                    const auto d=squared(a+t*(b-a)-pos);
                    if (d<best) {
                        best=d;station=length+t*segment;source=Route::mix(installed[i-1],installed[i],t);
                    }
                }
                length+=segment;
            }
            if (station<0.) return false;
            index=after(station,installed);
            points.insert(points.begin()+index,Route::freePoint(source));
            insert=true;
        } else source=points[index].p;
        previous=selected;
        before=row;
        press=pos;
        if (points[index].attached()) {
            blocked=true;
            issue="夹持点已固定，请在布线路径中调整安装位置。";
            return true;
        }
        axis=direction>=4;
        if (direction==0) {
            Vec eye{},dir{};
            const auto center=QPointF(view.surface->width()*.5,view.surface->height()*.5);
            if (view.ray(center,eye,dir)) normal=Route::normalized(dir);
        } else if (direction<=6) {
            normal[axis ? direction-4:(direction+1)%3]=1.;
        }
        if (!project(view,press,origin)) {
            issue="当前方向与视线重合，请旋转视图或更换移动方向。";blocked=true;
        }
        return true;
    }
    bool move(const CableRoutingView& view,const QPointF& pos,QJsonObject& result) {
        if (!held() || blocked || (!changed && squared(pos-press)<9.)) return false;
        Vec hit{};
        if (!project(view,pos,hit)) return false;
        const auto next=Route::plus(source,Route::sub(hit,origin));
        if (!Route::finite(next)) return false;
        if (insert) {
            auto k=points;k[index].p=next;
            result=Route::replaceControls(before,k);
        } else result=Route::moved(before,points,index,next);
        changed=true;
        return true;
    }
};
} // namespace MxMotionExt::CableRouting
