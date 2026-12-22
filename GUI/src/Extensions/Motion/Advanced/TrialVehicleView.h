#pragma once
#include "NativeMotionDocument.h"
#include <QVector3D>
#include <QSet>
namespace mxr { class CCSMRendWidget; }
namespace MxMotionExt::Trial {
using ReadRoad=bool(*)(int,const QJsonObject*,int,int*,QVector<QVector3D>*,QString*);
void setRoadReader(ReadRoad reader);
bool vehicleVisible(const MotionOcc::NativeMotionDocument&,int id);
void setVehicleVisible(int modelId,int id,bool visible);
void refreshVehicleView(int modelId);
void selectVehicleObjects(int modelId,const QSet<int>& ids);
void syncWheelLocations(mxr::CCSMRendWidget*);
}
