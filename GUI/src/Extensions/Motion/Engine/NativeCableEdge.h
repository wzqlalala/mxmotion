#pragma once
#pragma execution_character_set("utf-8")
#include "NativeMotionCables.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <array>
#include <cmath>
#include <vector>

namespace MotionOcc::CableEdge {
using Point=std::array<double,3>;
using Path=std::vector<Point>;
constexpr int minSamples=3, defaultSamples=6, maxSamples=64;
constexpr double tolerance=1.e-6;

inline double gap(const Point& a,const Point& b) {
    return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
}
inline QString validate(const Path& points,int count) {
    if (count<minSamples || count>maxSamples || int(points.size())!=count)
        return QStringLiteral("未取得完整的边线，请重新选择。");
    for (std::size_t i=0;i<points.size();++i) {
        for (const double x:points[i]) if (!std::isfinite(x)) return QStringLiteral("边线坐标无效。");
        if (i && gap(points[i],points[i-1])<=tolerance)
            return QStringLiteral("相邻采样点重合，请减少点数或更换边线。");
    }
    if (gap(points.front(),points.back())<=tolerance)
        return QStringLiteral("首尾重合，请选择一条开口边。");
    return {};
}
inline bool same(const Path& a,const Path& b) {
    if (a.size()!=b.size()) return false;
    for (std::size_t i=0;i<a.size();++i)
        if (!(gap(a[i],b[i])<=tolerance)) return false;
    return true;
}
inline QJsonObject position(const Point& p,QJsonObject out={}) {
    out["x"]=p[0];out["y"]=p[1];out["z"]=p[2];
    return out;
}

// 反向只改变取点次序。端点的安装体、连接方式、截面方向和原长定义均保留。
inline QString route(const QJsonObject& row,const Path& points,bool reverse,QJsonObject& target) {
    const auto issue=validate(points,int(points.size()));
    if (!issue.isEmpty()) return issue;
    if (row.isEmpty()) return QStringLiteral("请重新打开当前线缆。");
    const auto at=[&](std::size_t n)->const Point& {return points[reverse?points.size()-1-n:n];};
    auto next=row;
    next["localI"]=position(at(0),row.value("localI").toObject());
    next["localJ"]=position(at(points.size()-1),row.value("localJ").toObject());
    QJsonArray stations;
    for (std::size_t j=1;j+1<points.size();++j)
        stations.append(QJsonObject{{"point",position(at(j))},{"bodyId",-1},{"clampMode","Free"}});
    next["waypoints"]=stations;
    next["routeMode"]="Waypoints";
    const auto error=MotionOcc::cableAnalysisIssue(next);
    if (error.isEmpty()) target=next;
    return error;
}
} // namespace MotionOcc::CableEdge
