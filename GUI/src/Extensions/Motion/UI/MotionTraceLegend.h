#pragma once

#include <QCheckBox>
#include <QIcon>
#include <QMap>
#include <QPainter>
#include <QPixmap>
#include <QVector3D>

namespace MotionTraceLegend {
// Use the saved IDs, not iteration order, to match the check box and the 3D path.
template<class Ids>
QMap<int,QColor> colors(const Ids& ids) {
    QMap<int,QColor> map;
    for(int id:ids) if(id>=0)map.insert(id,QColor());
    static const QRgb series[]={0xe97208,0x009980,0x1569ce,0xb13fa5,0xb17d00,0xd9444e,0x5b50c5};
    int i=0;
    for(auto it=map.begin();it!=map.end();++it,++i)
        it.value()=i<7?QColor::fromRgb(series[i]):QColor::fromHsv((i*137)%360,210,185);
    return map;
}
inline QVector3D rgb(const QColor& tint) {
    return QVector3D(float(tint.redF()),float(tint.greenF()),float(tint.blueF()));
}
template<class Boxes>
void update(const Boxes& boxes,const QMap<int,QColor>& palette) {
    for(auto* box:boxes) {
        const auto color=palette.value(box->property("mxMarkerId").toInt());
        if(!color.isValid() || !box->isChecked()) {
            if(!box->icon().isNull())box->setIcon(QIcon());
            continue;
        }
        const int size=qBound(12,box->fontMetrics().height(),24);
        const qreal scale=box->devicePixelRatioF();
        QPixmap sample(qRound(size*scale),qRound(size*scale));
        sample.setDevicePixelRatio(scale);
        sample.fill(Qt::transparent);
        QPainter pen(&sample);
        pen.setRenderHint(QPainter::Antialiasing);
        pen.setPen(QPen(color,qMax(2.,size/6.),Qt::SolidLine,Qt::RoundCap));
        pen.drawLine(QPointF(2,size*.5),QPointF(size-2,size*.5));
        pen.setBrush(color);
        pen.setPen(Qt::NoPen);
        pen.drawEllipse(QPointF(size*.5,size*.5),size*.23,size*.23);
        pen.end();
        box->setIconSize({size,size});
        box->setIcon(QIcon(sample));
    }
}
}
