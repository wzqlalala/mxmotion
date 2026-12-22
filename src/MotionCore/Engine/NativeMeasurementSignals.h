#pragma once
#include "NativeMotionDocument.h"

namespace MotionOcc {
// 可在已提交时间步读取的变量。工程只保存源集合、编号和变量键，名称可改。
struct NativeSignal {
    QString kind;
    int id=-1;
    QString token, name, title, variable, unit, group;
    bool vectorValue=false;
};
QVector<NativeSignal> nativeSignalVariables(const NativeMotionDocument& model);
QString feedbackIssue(const NativeMotionDocument& model,const QJsonObject& row);
QString controlFunctionIssue(const NativeMotionDocument& model,const QJsonObject& row);
QString signalIssue(const NativeMotionDocument& model,const QJsonObject& row);
} // namespace MotionOcc
