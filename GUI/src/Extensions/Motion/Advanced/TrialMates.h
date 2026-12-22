#pragma once
#include "NativeMotionDocument.h"
#include <QMatrix4x4>
#include <QMap>

namespace MxGeo {
enum MateType {
    Coaxial=0, Coincident, Gap, Parallel, Normal, Angle, Fixed, Translation,
    Width=9, Symmetry, Tangent, PointOnLine, PointOnPlane, LineOnPlane, RigidGroup,
    DistanceRange, AngleRange, SlotMate, FrameAlign, EqualSpacing
};
using Poses = QMap<int,QMatrix4x4>;
QJsonArray pointArray(const QVector3D& v);
QVector3D readPoint(const QJsonValue& a,const QVector3D& fallback={});
QJsonArray matrixArray(const QMatrix4x4& m);
QMatrix4x4 readMatrix(const QJsonValue& v);
QMatrix4x4 sourcePose(const MotionOcc::NativeMotionDocument& doc,int node);
// 输出变换相对于交换文件中的初始模型，不累计上一次预览位姿。失败不改上一次结果。
QString assemblyFreedom(const MotionOcc::NativeMotionDocument& doc,int count,int node);
bool solveDrivenMates(const MotionOcc::NativeMotionDocument& doc,int count,const Poses& driven,
                      bool constrainedDrag,Poses& poses,QString& issue);
bool solveMates(const MotionOcc::NativeMotionDocument& doc,int count,Poses& poses,QString& issue);
// 新加的每个候选至少应约束一个尚可运动的方向。已有配合按原样参与，不自动删减。
bool checkMateIndependence(const MotionOcc::NativeMotionDocument& doc,int count,int firstId,QString& issue);
}
