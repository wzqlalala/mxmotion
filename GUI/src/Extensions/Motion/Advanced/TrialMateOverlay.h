#pragma once
#include "TrialMateModel.h"
#include <QWidget>
#include <QPointer>
#include <QPolygonF>
namespace mxr {class CCSMRendWidget;}
namespace MxMotionExt::Trial {
// 只画已选几何本身的轮廓与方向，拾取仍由视口完成。
class MateOverlay final : public QWidget {
    struct Mark {
        MateAnchor feature;
        QMatrix4x4 pose;
        QVector<QVector<QVector3D>> paths;
    } marks[5];
    QPointer<mxr::CCSMRendWidget> view;
    QVector<QPointF> lastProjection;
    bool reversible=false;
    QPointF arrow[2];
    bool visibleTip[2]{};
    int highlighted[5]{};
    QString annotation;
    QRect box;
    void highlight(int side,int livePart,const MateAnchor&);
    void paintEvent(QPaintEvent*) override;
public:
    explicit MateOverlay(mxr::CCSMRendWidget*);
    void mark(int side,const MateAnchor&,const MxGeo::MxAssemblyDocument&,const QMatrix4x4&);
    void markPart(int side,int livePart,const MateAnchor&,const QMatrix4x4&);
    void allowReverse(bool yes);
    bool reverseAt(QPoint pos)const;
    void annotate(const QString&);
    QRect labelRect()const{return isVisible()?box:QRect();}
    void clear(int side);
};
}
