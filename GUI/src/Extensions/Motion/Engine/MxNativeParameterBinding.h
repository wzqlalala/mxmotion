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
// 旧工程使用 集合:编号.字段，按首个字段分隔点转换成统一键。保留数组分量下标。
QString parameterBindingKey(QString key);
QString nativeControllerFeedbackUnit(const QJsonObject& row,const NativeMotionDocument& doc);
QString nativeControllerOutputUnit(const QJsonObject& row,const NativeMotionDocument& doc);
// 手工写回和求解副本共用一次事务。任一项出错时不修改原有数据。
bool applyParameterImports(NativeMotionDocument& doc,const QJsonArray& imports,QString& error,int* count=nullptr,QStringList* log=nullptr);
QString plantChannelUnit(const NativeMotionDocument& doc,const QString& binding);
bool convertPlantPort(const NativeMotionDocument& doc, QJsonObject& port,bool input,QString& error);
} // namespace MotionOcc
