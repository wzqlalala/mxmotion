#pragma once
#include "Engine/NativeMotionDocument.h"
#include "GeoKernel/MxAssemblyDocument.h"

namespace MxMotionCore {
// 记录拾取时使用的真实拓扑和局部几何。独立输入的坐标不参与后续装配联动。
QJsonObject motionCadReference(const MxGeo::MxAssemblyDocument& assembly,
                               const MotionOcc::NativeMotionDocument& model,
                               const MxGeo::SmartPickHit& hit, QVector3D worldPoint,
                               QVector3D worldAxis = {});
QStringList refreshMotionCadLinks(const MxGeo::MxAssemblyDocument& assembly,
                                  MotionOcc::NativeMotionDocument& model,
                                  bool verifyFeatures = true, const QMap<int,QVector3D>* centers = nullptr);
// Initial STEP import passes a null previous document. A saved assembly already includes the offsets.
bool hasJointPlacements(const MotionOcc::NativeMotionDocument& doc);
bool placeJointParts(MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument* previous,
                     const MotionOcc::NativeMotionDocument& next,QString& error,int* changed=nullptr);
QString motionAssemblySignature(const MxGeo::MxAssemblyDocument& assembly,
                                const MotionOcc::NativeMotionDocument& model, int scenario);
} // namespace MxMotionCore
