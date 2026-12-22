#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionDocument.h"
class QWidget;
class QVector3D;
class QPoint;
namespace mxr { class CCSMRendWidget; }
namespace MxFunctions { class mCalcLineEdit; }
namespace ModelData { class mModelData; }

namespace MxMotionExt {
ModelData::mModelData* activeMeasurementModel();
int placementPartAt(mxr::CCSMRendWidget*,const QPoint&);
int placementTopologyAt(mxr::CCSMRendWidget*,const QPoint&,int dimension,int& index);
int pickTrialTopology(const MotionOcc::NativeMotionDocument&,int dimension,int& index, QVector3D* intersection=nullptr);
MotionOcc::NativeMotionDocument measurementDocument();
void replaceMeasurementRow(MotionOcc::NativeMotionDocument& doc,const QString& collection,const QJsonObject& row);
bool checkModelFormula(const QString& expr,const QString& unit,bool spring,bool timeOnly,QString& error);
bool editModelFormula(QWidget* owner,QString& expression,const QString& unit,bool spring=false,
                      bool timeOnly=false,bool accepted=false,bool preview=false,
                      const MotionOcc::NativeMotionDocument* document=nullptr);
void setMotionQuantityUnit(MxFunctions::mCalcLineEdit* edit,const QString& unit);
}
