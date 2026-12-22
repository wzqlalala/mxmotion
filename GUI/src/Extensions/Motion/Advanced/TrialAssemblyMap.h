#pragma once
#include "TrialAssembly.h"

namespace ModelData {class mModelData;}
namespace MxMotionExt {
// 为尚未保存的工作台实体建立装配初始姿态，后续拖动和重开沿用同一份源几何。
bool prepareAssemblyGeometry(ModelData::mModelData*,QString& error);
bool prepareAddedAssemblyParts(ModelData::mModelData*,QString& error);
// 装配顺序包含实体和曲面叶件，工作台内编号随当前工程变化。映射与运动体后续改绑无关。
QMap<int,int> sourcePartMap(ModelData::mModelData*,const MotionOcc::NativeMotionDocument&);
bool sourceBindings(ModelData::mModelData*,MotionOcc::NativeMotionDocument&,
                    const MxGeo::MxAssemblyDocument&,QString&);
}
