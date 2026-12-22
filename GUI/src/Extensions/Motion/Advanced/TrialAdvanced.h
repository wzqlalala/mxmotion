#pragma once
#include "NativeMotionSolver.h"
class QWidget;
namespace ModelData {class mModelData;}
namespace MxMotionExt {
void initAdvanced();
bool hasVehicleCommands();
void openAdvanced(const QString& command,QWidget* parent);
bool prepareAdvanced(ModelData::mModelData* model,MotionOcc::NativeMotionInput& input,QString& error);
QJsonObject advancedFeatureRef(ModelData::mModelData* model,int partId,int index,bool edge,QString& error);
void applyAdvancedAssembly(ModelData::mModelData* model,const MotionOcc::NativeMotionDocument& doc,
                           const MotionOcc::NativeMotionDocument& previous={});
}
