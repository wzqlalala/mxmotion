#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionCables.h"
#include "NativeCableBend.h"
#include "NativeMotionDocument.h"

namespace MotionOcc {

// 模型树和属性编辑器检查的是安装姿态。运动中是否超限由已保存的结果帧单独判断。
inline bool cableInstallationOverLimit(const QJsonObject& row) {
    const double minRadius=row.value("minimumBendRadius").toDouble();
    return minRadius>0. && cableAnalysisIssue(row).isEmpty() && initialCableBend(row).violates(minRadius);
}

inline QString pulleyMountIssue(const QJsonObject& row,const QJsonArray& bodies) {
    QSet<int> available,movable;
    available.insert(-1);
    for (const auto& item:bodies) {
        const auto body=item.toObject();
        const int id=body.value("id").toInt(-1);
        if (id<0) continue;
        available.insert(id);
        if (!body.value("isFixed").toBool()) movable.insert(id);
    }
    const int i=row.value("bodyIId").toInt(-1), j=row.value("bodyJId").toInt(-1);
    if (!available.contains(i) || !available.contains(j))
        return QStringLiteral("请重新选择两端的安装体。");
    bool active=movable.contains(i) || movable.contains(j);
    int index=0;
    for (const auto& item:row.value("pulleys").toArray()) {
        ++index;
        const int id=item.toObject().value("bodyId").toInt(-1);
        if (!available.contains(id)) return QStringLiteral("请重新选择滑轮 %1 的安装体。").arg(index);
        active|=movable.contains(id);
    }
    return active?QString{}:QStringLiteral("请将至少一个端点或滑轮安装到活动运动体上。");
}

inline QString flexibleMountIssue(const QJsonObject& row,const NativeMotionDocument& doc) {
    auto missing=[&](int body) {return body!=-1 && doc.entity("bodies",body).isEmpty();};
    if (missing(row.value("bodyIId").toInt(-1)) || missing(row.value("bodyJId").toInt(-1)))
        return QStringLiteral("请重新选择两端的安装体。");
    if (row.value("routeMode")=="Waypoints") {
        const auto points=row.value("waypoints").toArray();
        if (points.isEmpty()) return QStringLiteral("请插入路径点。");
        for (int i=0;i<points.size();++i)
            if (missing(points.at(i).toObject().value("bodyId").toInt(-1)))
                return QStringLiteral("请重新选择路径点 %1 的安装体。").arg(i+1);
    }
    if (row.value("contactEnabled").toBool())
        for (const auto& v:row.value("contactBodyIds").toArray())
            if (missing(v.toInt(-1))) return QStringLiteral("请重新选择参与接触的运动体。");
    return {};
}

inline QString cableTreeHint(const QString& family,const QJsonObject& row,const NativeMotionDocument& doc) {
    const auto number=[](double v) {return QString::number(v,'g',6);};
    if (family=="pulleyCables") {
        auto issue=pulleyMountIssue(row,doc.collection("bodies"));
        if (issue.isEmpty()) issue=pulleyPathIssue(row);
        if (!issue.isEmpty()) return issue;
        std::vector<motion::MotionVector<>> line;
        double length=0.;
        buildPulleyPreviewPolyline(row,line,&length);
        return QStringLiteral("安装长度 %1 mm\n滑轮及导向孔 %2").arg(number(length)).arg(row.value("pulleys").toArray().size());
    }
    if (family!="flexibleCables") return {};
    auto issue=flexibleMountIssue(row,doc);
    if (issue.isEmpty()) issue=cableAnalysisIssue(row);
    if (!issue.isEmpty()) return issue;
    const auto bend=initialCableBend(row);
    const double limit=row.value("minimumBendRadius").toDouble();
    QString text=QStringLiteral("安装长度 %1 mm").arg(number(bend.lengthMm));
    if (bend.curved()) {
        text+=QStringLiteral("\n最小弯曲半径 %1 mm\n距首端 %2 mm")
            .arg(number(1./bend.maxCurvature),number(bend.stationMm));
    } else text+=QStringLiteral("\n安装路径为直线");
    if (limit>0.) text+=QStringLiteral("\n半径下限 %1 mm").arg(number(limit));
    if (bend.violates(limit)) text.prepend(QStringLiteral("安装弯曲半径超限\n"));
    return text;
}
} // namespace MotionOcc
