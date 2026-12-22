#pragma once
#include <QObject>
#include <QMatrix4x4>
#include <QVector3D>
#include <map>
namespace mxr { class CCSMRendWidget; }
namespace MotionOcc { struct NativeMotionDocument; }
namespace MxMotionExt {
// 每个视口各自持有最后一次实际绘制的运动体位姿。停止回放后按装配初始状态拾取。
class MotionDisplayedPose final : public QObject {
public:
    explicit MotionDisplayedPose(QObject* viewport) : QObject(viewport) {setObjectName("mxDisplayedMotionPoses");}
    static MotionDisplayedPose* find(QObject* viewport) {
        return dynamic_cast<MotionDisplayedPose*>(viewport->findChild<QObject*>("mxDisplayedMotionPoses",Qt::FindDirectChildrenOnly));
    }
    static std::map<int,QMatrix4x4>& beginFrame(QObject* viewport) {
        auto* pose=find(viewport);
        if(!pose)pose=new MotionDisplayedPose(viewport);
        pose->matrices.clear();
        return pose->matrices;
    }
    std::map<int,QMatrix4x4> matrices;
};
struct MotionPickRay {
    QVector3D origin,direction;
    double pixelMm=0.;
    QMatrix4x4 bodyPose;
};
int motionAnchorAt(mxr::CCSMRendWidget*,const QPoint&,const MotionOcc::NativeMotionDocument&,int dimension,int& index,MotionPickRay&);
int pickMotionAnchor(const MotionOcc::NativeMotionDocument&,int dimension,int& index,MotionPickRay&);
}
