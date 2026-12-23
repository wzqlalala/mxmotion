#pragma once
#include "Engine/NativeMotionDocument.h"
#include <QTemporaryDir>
#include <QMap>

namespace ModelData {class mModelData;}
namespace MxMotionExt::Migration {
struct PreparedSolids {
    QTemporaryDir work;
    QMap<int,QString> paths;
};
bool prepareImportedSolids(const MotionOcc::NativeMotionDocument&,PreparedSolids&,QString&);
bool buildImportedSolids(ModelData::mModelData*,MotionOcc::NativeMotionDocument&,QString&,const PreparedSolids* prepared=nullptr);
bool restoreImportEdit(ModelData::mModelData*,const MotionOcc::NativeMotionDocument& current,
                       MotionOcc::NativeMotionDocument& target,bool redo,QString& error);
}
