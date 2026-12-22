#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCablePartSnapshot.h"
#include <QJsonObject>
#include <QPointF>
#include <QPointer>
#include <QVector>
#include <QVector3D>
#include <QWidget>
#include <array>
#include <functional>
#include <memory>

namespace MotionOcc { struct NativeCablePolylineSample; }

namespace MxMotionExt {
// 坐标统一为安装姿态全局 mm。投影和拾取均使用视口局部逻辑像素。
struct CableRoutingView {
    using Vec=std::array<double,3>;
    using Marks=QVector<QVector3D>;
    enum class Layer { Cable, BendWarning, ToleranceEnvelope };
    using Shape=std::shared_ptr<const MotionOcc::NativeCablePolylineSample>;
    using Parts=std::vector<MotionOcc::CablePartSnapshot>;
    QPointer<QWidget> surface;
    std::function<bool(const Vec&,QPointF&)> project;
    std::function<bool(const QPointF&,Vec&,Vec&)> ray;
    std::function<Parts(const std::vector<int>&,QString&)> parts;
    std::function<QJsonArray()> scenarios;
    std::function<void(const QJsonObject&,const Marks&,int,const Marks&,const Shape&,Layer)> draw;
};
} // namespace MxMotionExt
