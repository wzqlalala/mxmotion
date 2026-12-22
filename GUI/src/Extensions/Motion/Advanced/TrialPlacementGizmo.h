#pragma once
#include <QWidget>
#include <QMatrix4x4>
#include <QPointer>
#include <functional>
namespace mxr {class CCSMRendWidget;}
namespace MxMotionExt::Trial {

// 操纵器只产生沿指定参考轴的增量。约束、预览和提交沿用精确移动的同一条路径。
class PlacementGizmo final : public QWidget {
public:
    explicit PlacementGizmo(mxr::CCSMRendWidget* view);
    void updatePlacement(const QVector3D& pivot,const QMatrix4x4& axes,bool show,const QString& label={});
    std::function<void(int)> start;
    std::function<void(int,double)> change;
    std::function<void(int,double,double)> movePlane;
    std::function<void(QPoint)> attach;
    std::function<void(bool)> finish;
    bool dragging() const{return active>=0;}
    void cancelDrag(){endDrag(false);}
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
private:
    struct Geometry {
        QPointF pivot;
        QPointF direction[3];
        double scale=1.; // 毫米到正视像素
    };
    QPointer<mxr::CCSMRendWidget> view;
    QVector3D origin;
    QMatrix4x4 frame;
    QString readout;
    Geometry projected,base;
    int active=-1,hovered=-1;
    QPointF at;
    QPointF movingOrigin;
    double lastAngle=0,angle=0;
    bool project(Geometry&)const;
    int hit(QPointF pos);
    void drag(QPointF pos);
    void endDrag(bool accept);
    bool ringAngle(QPointF pos,int axis,const Geometry&,double& value,double& radius)const;
};
}
