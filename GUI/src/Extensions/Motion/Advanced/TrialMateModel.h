#pragma once
#include "TrialPlacementPlan.h"

namespace MxMotionExt::Trial {
// 点与方向均保存在 STEP 初始坐标中。基准的坐标始终在装配世界系。
enum class FeatureKind { Unknown, Axis, Plane, Center, Origin };
struct MateAnchor {
    int slot=0, dimension=2, index=0;
    QVector3D point, axis;
    FeatureKind kind=FeatureKind::Unknown;
    QString label;
    bool valid() const { return slot!=0 && kind!=FeatureKind::Unknown; }
};
constexpr int AutoMate=-1, PointMate=8;
bool mateGeometry(const MxGeo::MxAssemblyDocument&,MateAnchor&,QString& error);
bool mateAnchor(const PlacementSource&,const MotionOcc::NativeMotionDocument&,MateAnchor&,QString& error);
int inferMate(const MateAnchor& a,const MateAnchor& b);
QString mateTitle(int type);
bool fixedInstance(const QJsonArray& mates,int id);
// 临时吸附只保留位置，原配合必须仍然成立。
bool detachedPose(const PlacementSource&,const MotionOcc::NativeMotionDocument&,PlacementDraft&,QString&);
void setAssemblyFixed(int modelId,const QVector<int>& ids,bool fixed);
void startAssemblyTool(bool snap,bool freeze=false);
void startAdvancedMate();
void startMateRecognition(const QVector<int>& liveParts={});
bool matePreview(const PlacementSource&,const MotionOcc::NativeMotionDocument&,const QJsonArray&,
                 PlacementDraft&,QString&);
}
