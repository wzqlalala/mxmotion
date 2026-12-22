#pragma once

#include <QFontMetrics>
#include <QLineF>
#include <QRectF>
#include <QVector>
#include <algorithm>
#include <cmath>

// 标尺以实际测量 A 端为零点。视口坐标只用于排版，不由投影长度反算读数。
namespace MxRulerLayout {

inline QString caption(const QFontMetrics& fm,QString name,const QString& reading,int width) {
    if(reading.isEmpty())return fm.elidedText(name,Qt::ElideMiddle,width);
    if(fm.horizontalAdvance(reading)>width)return {};
    const auto tail=QStringLiteral("    ")+reading;
    name=fm.elidedText(name,Qt::ElideMiddle,std::max(0,width-fm.horizontalAdvance(tail)));
    return name.isEmpty()?reading:name+tail;
}

// 标注框沿法向的半宽随视角变化。先试标尺外侧，再翻转或移至线段另一端。
struct Placement {
    QRectF box;
    QPointF offset;
};
template<class Available>
Placement place(QPointF a,QPointF b,QSizeF size,const QRectF& safe,double scale,Available available) {
    const auto length=QLineF(a,b).length();
    if(length<=2*scale || !std::isfinite(length))return {};
    const auto tangent=(b-a)/length;
    QPointF n(tangent.y(),-tangent.x());
    if(std::abs(n.y())>.7071?n.y()>0:n.x()<0)n=-n;
    const auto radius=(std::abs(n.x())*size.width()+std::abs(n.y())*size.height())*.5;
    const auto mid=(a+b)*.5;
    for(double lift:{34.,0.})for(double sign:{1.,-1.}) {
        const auto normal=n*sign;
        const auto offset=normal*(lift*scale);
        if(!safe.contains(a+offset) || !safe.contains(b+offset))continue;
        for(double position:{0.,-.32,.32}) {
            const auto center=mid+offset+normal*(radius+10.*scale)+tangent*(position*length);
            QRectF candidate(QPointF(),size);
            candidate.moveCenter(center);
            if(safe.contains(candidate) && available(candidate))return {candidate,offset};
        }
    }
    return {};
}

struct Graduation {
    QLineF mark;
    QRectF box;
    QString number;
};

// 按显示单位选择 1、2、5 系列分度。逐一投影三维刻度点以支持透视相机。
template<class Project>
QVector<Graduation> graduations(QPointF a,QPointF b,QPointF offset,double value,
                                double scale,const QFontMetrics& fm,Project project) {
    QVector<Graduation> marks;
    const auto pixels=QLineF(a,b).length();
    const auto span=std::abs(value);
    if(pixels<54.*scale || !std::isfinite(pixels) || !std::isfinite(span) || !(span>0.))return marks;
    const double minStep=span*std::max(1./128.,9.*scale/pixels);
    if(!std::isfinite(minStep) || !(minStep>0.))return marks;
    const double decade=std::pow(10.,std::floor(std::log10(minStep)));
    const double part=minStep/decade;
    const double step=decade*(part<=1.+1.e-10?1.:part<=2.+1.e-10?2.:part<=5.+1.e-10?5.:10.);
    if(!(step>0.) || !std::isfinite(step))return marks;
    const auto tangent=(b-a)/pixels;
    const auto lift=std::hypot(offset.x(),offset.y());
    const auto normal=lift>0.?-offset/lift:QPointF(-tangent.y(),tangent.x());
    QRectF previous;
    for(int i=1;i<=128 && i*step<span;++i) {
        QPointF p;
        if(!project(i*step/span,p))continue;
        const auto fromA=QPointF::dotProduct(p-a,tangent);
        if(!std::isfinite(fromA) || fromA<11.*scale || pixels-fromA<11.*scale)continue;
        p+=offset;
        if(!marks.isEmpty() && QLineF(p,marks.last().mark.p1()).length()<4.*scale)continue;
        const bool major=i%5==0;
        Graduation tick{QLineF(p,p+normal*((major?8.:4.)*scale)),{},{}};
        if(major && lift>0. && pixels>=135.*scale) {
            const auto text=QString::number(std::copysign(i*step,value),'g',6);
            QRectF box(0.,0.,fm.horizontalAdvance(text)+4.*scale,fm.height());
            const auto half=(std::abs(normal.x())*box.width()+std::abs(normal.y())*box.height())*.5;
            const auto side=(std::abs(tangent.x())*box.width()+std::abs(tangent.y())*box.height())*.5;
            box.moveCenter(tick.mark.p2()+normal*(half+scale));
            if(2.*half+8.*scale<lift && std::min(fromA,pixels-fromA)>side+6.*scale &&
               !box.intersects(previous)) {
                tick.number=text;
                tick.box=box;
                previous=box.adjusted(-4.*scale,-4.*scale,4.*scale,4.*scale);
            }
        }
        marks.append(tick);
    }
    return marks;
}
}
