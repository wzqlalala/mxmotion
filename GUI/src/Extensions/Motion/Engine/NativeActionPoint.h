#pragma once
#include <QJsonObject>
#include <QString>
#include <cmath>
// 仅用于普通单体矢量力。actionPoint 保留初始装配世界坐标，参考系只决定后续运动。
namespace MotionOcc::NativePointMode {
inline QString issue(const QJsonObject& row) {
    if(!row.contains("actionPointMode")) return {};
    const auto mode=row.value("actionPointMode");
    if(mode!="GlobalFixed" && mode!="BodyFixed") return QStringLiteral("作用点参考系无效。");
    if(row.value("loadType").toString("Force")!="Force" || row.contains("pressureFace") ||
        row.contains("pressureMPa") || row.contains("pressureAreaMm2") || row.contains("pressureExpression") ||
        row.contains("pressureReverse") || row.value("velocityCurve").toObject().value("enabled").toBool() ||
        row.value("velocityCurveLaw").toObject().value("enabled").toBool())
        return QStringLiteral("作用点参考系仅适用于普通矢量力。");
    if(mode=="BodyFixed") {
        const auto p=row.value("actionPoint").toObject();
        for(const auto k:{"x","y","z"}) if(!p.value(k).isDouble() || !std::isfinite(p.value(k).toDouble())) return QStringLiteral("请给出完整的初始作用点坐标。");
    }
    return {};
}
// 在解析器已创建姿态和作用点之后、装配初始位姿之前调用一次。
// SetFrame 会用当前世界点反算初始局部点。不得在每一步重新设置。
template<class Force>
inline QString bind(const QJsonObject& row, Force& f) {
    const auto problem=issue(row);
    if(!problem.isEmpty()) return problem;
    if(row.value("actionPointMode")!="BodyFixed") return {};
    if(f.GetMode()!=Force::FORCE || !f.GetBody()) return QStringLiteral("找不到矢量力的安装体。");
    f.SetFrame(Force::BODY);
    return {};
}
}
