#pragma once

#include "NativeMotionRuntime.h"
#include "motion/physics/Measurement.h"

namespace MotionOcc {

QString measurementDiagnostic(const std::exception& error);
struct NativeMeasure : motion::measure::Definition {
    QString kind, variable, expression;
    bool reverseEffort=false;
};
using NativeMeasureReader=std::function<double(const NativeMeasure&,motion::measure::Component,double)>;
using NativeMeasureFormula=std::function<double(double)>;
NativeMeasureFormula physicalSensorProgram(const NativeMotionDocument&,const NativeMeasure&,NativeMeasureReader);
NativeMeasure outputMeasure(const NativeMotionDocument&,const QString& kind,int id,const QString& variable);
motion::measure::View recordedView(const NativeMotionSystem& system,double time,size_t index=SIZE_MAX);
void acceptMeasurementInputs(NativeMotionSystem& system,double time);

// 物理内核使用 mm、mN、rad，工程文件和结果使用 mm、N、°。
NativeMeasure nativeMeasure(const QJsonObject& row, const NativeMotionDocument* doc = nullptr);
QString nativeMeasureUnit(const NativeMeasure& spec);
double nativeMeasureScale(const NativeMeasure& spec);
std::vector<double> nativeSensorSample(const NativeMeasure& spec, const motion::measure::View& view);
motion::measure::Component nativeComponent(const NativeMeasure&, const QString&);
std::string nativeChannelName(int sensorId, int axis);
void registerNativeMeasurements(NativeMotionSystem& system, const NativeMotionDocument& doc);
std::function<double(double)> nativeFeedbackReader(NativeMotionSystem& system, const QJsonObject& row);
std::function<double(double)> liveFeedbackFormula(NativeMotionSystem& system,const QJsonObject& row);
} // namespace MotionOcc
