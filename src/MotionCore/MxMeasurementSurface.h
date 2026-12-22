#pragma once
#include "MotionCore/Engine/NativeMotionDocument.h"
#include "MotionCore/Engine/RigidMotion.h"
#include <QJsonObject>
#include <map>

namespace MxGeo { class MxAssemblyDocument; struct SmartPickHit; }
namespace MxMotionCore {
// 面只在文档线程取样，保存实例与局部几何指纹，求解快照不持有活动 CAD 对象。
QJsonObject measurementFeatureReference(const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit,bool edge);
QJsonObject measurementSurfaceReference(const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit);
// 平面均布压力在随体面形心生成等效合力。每次装配变更及求解准备均复核拓扑。
bool applyPlanarPressure(const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& model,
                         QJsonObject& force,QString& error);
bool prepareMeasurementSurfaces(const MxGeo::MxAssemblyDocument& assembly,MotionOcc::NativeMotionDocument& doc,
                                const std::map<int,MotionOcc::Vector3d>& centers,QString& error);
}
