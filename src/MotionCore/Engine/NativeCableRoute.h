#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableRouteSpace.h"
#include "NativeCableRouteShape.h"
#include "NativeCableDefaults.h"
#include "motion/fea/CableRoute.h"
#include "NativeMotionCables.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace MotionOcc::CableRoute {
namespace Core = motion::fea::CableRoute;
using Core::Vec;
using Core::sub;
using Core::dot;
using Core::norm;
using Core::cross;
using Core::mix;
using Core::Points;
using Core::V3;
using Core::plus;
using Core::scale;
using Core::normalized;
using Core::gap;
using Core::pack;
using Core::finite;
using Core::Limits;
using Core::limitsValid;
inline Vec xyz(const QJsonValue& value) {
    const auto o=value.toObject();
    return {o.value("x").toDouble(),o.value("y").toDouble(),o.value("z").toDouble()};
}
inline QJsonObject position(const Vec& p,QJsonObject o={}) {
    o["x"]=p[0];o["y"]=p[1];o["z"]=p[2];return o;
}
struct Knot {
    Vec p{};
    QJsonObject record;
    bool attached() const {return record.value("clampMode").toString("Free")!="Free";}
};
using Knots=std::vector<Knot>;
inline Knot freePoint(const Vec& p) {
    return {p,{{"point",position(p)},{"clampMode","Free"},{"bodyId",-1}}};
}
inline Knots controls(const QJsonObject& row) {
    Knots out;
    out.push_back({xyz(row.value("localI")),{}});
    const auto mode=row.value("routeMode").toString("Straight");
    if (mode=="Waypoints") {
        for (const auto& v:row.value("waypoints").toArray()) {
            const auto wp=v.toObject();
            out.push_back({xyz(wp["point"]),wp});
        }
    } else if (mode=="Arch") {
        // 从原有拱形按弧长放置可移动的控制点。首次实际改动中间点时才转换路径类型。
        const auto arch=buildCableInitialPolyline(row,5);
        for (size_t i=1;i+1<arch.size();++i) out.push_back(freePoint(pack(arch[i])));
    }
    out.push_back({xyz(row.value("localJ")),{}});
    return out;
}
inline QJsonObject replaceControls(QJsonObject row,const Knots& k) {
    if (k.size()<2) return {};
    if (k.front().p!=xyz(row.value("localI")))
        row["localI"]=position(k.front().p,row.value("localI").toObject());
    if (k.back().p!=xyz(row.value("localJ")))
        row["localJ"]=position(k.back().p,row.value("localJ").toObject());
    QJsonArray items;
    for (size_t i=1;i+1<k.size();++i) {
        auto o=k[i].record;
        if (o.isEmpty()) o=freePoint(k[i].p).record;
        else if (k[i].p!=xyz(o.value("point"))) o["point"]=position(k[i].p,o.value("point").toObject());
        items.append(o);
    }
    row["routeMode"]=items.isEmpty()?"Straight":"Waypoints";
    row["waypoints"]=items;
    return row;
}
inline QJsonObject moved(QJsonObject row,Knots points,int index,const Vec& p) {
    if (index<0 || index>=int(points.size()) || !finite(p) || points[index].p==p) return row;
    if (index==0 || index+1==int(points.size())) {
        const QString key=index==0?"localI":"localJ";
        row[key]=position(p,row.value(key).toObject());
        return row;
    }
    points[index].p=p;
    return replaceControls(row,points);
}
inline double sectionRadius(const QJsonObject& row) {
    const auto props=computeCableSectionProps(row);
    if (props.sectionMode=="DirectRigidity") return .5*row.value("inspectionDiameter").toDouble();
    if (props.sectionMode=="Rectangular") return .5*std::hypot(props.widthYMm,props.thicknessZMm);
    return props.outerRadiusMm;
}

inline Core::Definition definition(const QJsonObject& row) {
    return {cablePathDefinition(row),std::clamp(row.value("elementCount").toInt(10),2,64),sectionRadius(row)};
}
inline QString checkMessage(Core::Check status) {
    switch (status) {
    case Core::Check::Ok:return {};
    case Core::Check::Nearest:return QStringLiteral("未能确定最近零件。");
    case Core::Check::WorkLimit:return QStringLiteral("路径曲率变化过大，未完成净距复核。");
    case Core::Check::NoDistance:return QStringLiteral("无法确定对零件的净距。");
    case Core::Check::InvalidShape:return QStringLiteral("安装路径无效，请调整端点和中间点。");
    case Core::Check::Nonfinite:return QStringLiteral("路径采样超出坐标范围。");
    case Core::Check::Obstacles:return QStringLiteral("请重新选取避让零件。");
    case Core::Check::Section:return QStringLiteral("请在截面与材料中指定成品外径。");
    case Core::Check::SelfGap:return QStringLiteral("未完成线缆自身净距检查。");
    }
    return QStringLiteral("未完成路径校核。");
}
struct Review : Core::Review {
    QString issue;
    Review()=default;
    explicit Review(const Core::Review& data):Core::Review(data),issue(checkMessage(data.status)) {}
    bool legalShape() const {return issue.isEmpty() && Core::Review::legalShape();}
    bool passes(const Limits& l) const {return issue.isEmpty() && Core::Review::passes(l);}
    QString reason(const Limits& l) const {
        if (!issue.isEmpty()) return issue;
        if (!outside) return QStringLiteral("路径位于避让零件内部。");
        if (selfHit) return QStringLiteral("线缆自身重叠，请调整路径。");
        if (!withinLength(l)) return QStringLiteral("安装线长超出上限 %1 mm。").arg(bend.lengthMm-l.maximumLengthMm,0,'g',5);
        if (lowerGapMm<l.gapMm) return QStringLiteral("对零件的净距不足。");
        if (bend.violates(l.minRadiusMm)) return QStringLiteral("最小弯曲半径低于下限。");
        return {};
    }
};
inline QString controlIssue(const Knots& k) {
    if (k.size()<2) return QStringLiteral("请指定首尾端点。");
    for (size_t i=0;i<k.size();++i) {
        if (!finite(k[i].p)) return QStringLiteral("请检查布线点坐标。");
        if (i && gap(k[i-1].p,k[i].p)<=1.e-6)
            return i+1==k.size()?QStringLiteral("末端与前一点重合。"):QStringLiteral("路径点 %1 与前一点重合。").arg(i);
    }
    return {};
}

inline Review inspect(const QJsonObject& row,const Space* space=nullptr,bool knownOutside=false) {
    Review r;
    if (row.isEmpty()) {r.issue=QStringLiteral("请先选择一根柔性线缆。");return r;}
    r.issue=controlIssue(controls(row));
    if (r.issue.isEmpty()) r.issue=cableAnalysisIssue(row);
    if (!r.issue.isEmpty()) return r;
    return Review(Core::inspect(definition(row),space,knownOutside));
}
} // namespace MotionOcc::CableRoute
