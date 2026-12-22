#pragma once
#include "NativeMotionDocument.h"

namespace MotionOcc {
struct ThreeDimParamTarget {
    QString bindingKey; // collection:id:field
    QString displayLabel;
    QString category;
    QString unit;
    double currentVal = 0.0;
};
struct ParameterPreview {
    bool valid = false;
    double value = 0.;
    QString summary;
    QString error;
};

QVector<ThreeDimParamTarget> collectThreeDimParameterTargets(const NativeMotionDocument& doc);
ParameterPreview previewBoundParameter(const ThreeDimParamTarget& target, QString raw, QString sourceUnit);
// Both explicit write-back and solve on a copy use this transaction. On failure doc is unchanged.
bool applyParameterImports(NativeMotionDocument& doc,const QJsonArray& imports,QString& error,int* count=nullptr);
QString plantChannelUnit(const NativeMotionDocument& doc,const QString& binding);
bool convertPlantPort(const NativeMotionDocument& doc, QJsonObject& port,bool input,QString& error);
} // namespace MotionOcc
