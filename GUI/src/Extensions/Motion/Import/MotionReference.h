#pragma once
#include "Engine/NativeMotionDocument.h"
#include "Engine/RigidMotion.h"
#include <QVector>

namespace MxMotionExt::Migration {
struct Signal {
    int request=0;
    int slot=0;
    int kind=0;
    int sourceI=0,sourceJ=0;
    QString label;
    QString unit;
    QString end;
    QString frame="world";
    int axisMarkerId=-1;
    QString status;
    QVector<double> values;
    QVector<double> reference;
    QVector<double> original;
    int hinge=-1,component=-1;
    double factor=1.;
    bool moment=false;
    bool rawTableValue=false;
    double originalMax=0.,originalRms=0.,originalRelative=-1.;
    double maxDeviation=0;
    double worstTime=0;
    double absoluteRms=0;
    double referenceRms=0;
    double relativeRms=-1;
};
struct Comparison {
    QVector<double> seconds;
    QVector<Signal> signalsList;
    QStringList errors;
    QStringList differences;
    QString referencePath;
    QByteArray referenceDigest;
    QString releasePath;
    QJsonObject releaseReport;
    int localFrames=0;
    int localStride=1;
    bool complete=false;
    bool hasReference=false;
    int compared() const;
    bool saveCsv(const QString& path,QString& error) const;
    QJsonObject report() const;
};
// 只比较同一时刻、参考系、单位和作用端已确认的实测列。缺少任一条件均不能补零。
Comparison compareResults(const MotionOcc::NativeMotionDocument& input,const MotionOcc::RigidResult& result,
                          const QString& reference={},const QString& releaseLog={});
} // namespace MxMotionExt::Migration
