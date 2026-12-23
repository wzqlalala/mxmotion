#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace MxMotionExt {

// 只接受明确标为无转动惯量且六个惯量分量确实全零的运动体。常规运动体仍须满足正定检查。
bool hasAlgebraicInertia(const QJsonObject& body);

// 在当前装配位形中检查所有缺少惯量的速度方向是否已由有效双边约束唯一确定。
QString checkAlgebraicInertia(const QJsonArray& bodies,const QJsonArray& joints,const QJsonArray& drives,
                              int* count=nullptr);

} // namespace MxMotionExt
