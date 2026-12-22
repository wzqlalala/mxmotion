#pragma once
#include "MotionModelStore.h"
#include "NativeMotionSolver.h"
#include <QPointer>
class QWidget;
namespace MxMotionExt {
void commitTrialEdit(ModelData::mModelData*,const MotionOcc::NativeMotionDocument&,const QString& label);
bool canUndoTrialEdit(ModelData::mModelData*,bool redo=false);
bool undoTrialEdit(ModelData::mModelData*,bool redo=false);
void seekTrialFrame(int scenarioId,int frame,int contourCode=-1);
QByteArray trialSourceKey(const MotionOcc::NativeMotionDocument&,int scenarioId);
void showTrialHistory(QWidget*);
void showTrialExercises(QWidget*);
void showTrialMonitor(QWidget*,int scenarioId=-1);
bool exportTrialMonitor(const QString& path,QString* error);
QString trialFolder();
int runTrialChecks(QWidget*,const QString& out);
}
