#pragma once
#include "MxMotionOptimizationResult.h"
#include "NativeMotionSolver.h"
#include <atomic>

namespace MxMotionExt::Trial {
using SpatialResult=MxMotionUi::OptimizationResult;
using SpatialMetrics=MxMotionUi::OptEvalMetrics;
QStringList spatialObjectives();
QString studyAssemblyHash(const MotionOcc::NativeMotionDocument& doc);
QString studyModelHash(const MotionOcc::NativeMotionDocument& doc);
bool studyMatches(const SpatialResult& result,const MotionOcc::NativeMotionDocument& doc,const QJsonObject& settings);
bool spatialSearch(const MotionOcc::NativeMotionInput& base,const QJsonObject& settings,
                   SpatialResult& out,QString& error,std::atomic_bool& stop,std::atomic_int& progress,bool baselineOnly=false);
bool spatialVerify(const MotionOcc::NativeMotionInput& base,const QJsonObject& settings,
                   const QVector<double>& values,SpatialMetrics& metric,QString& error,std::atomic_bool& stop);
bool applySpatialValues(MotionOcc::NativeMotionDocument& doc,const QJsonArray& variables,const QVector<double>& values,QString& error);
void setStudy(MotionOcc::NativeMotionDocument& doc,QJsonObject settings,const SpatialResult* result);
}
