#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>
namespace MotionOcc {
// 旧工程只有 afterId。保留首项顺序，让编辑器、时间轴和求解使用同一组前置动作。
inline QVector<int> actionDependencies(const QJsonObject& row) {
    QVector<int> result;
    auto add=[&](int id){if(id>=0 && !result.contains(id))result.append(id);};
    add(row.value("afterId").toInt(-1));
    for(const auto& item:row.value("afterIds").toArray())add(item.toInt(-1));
    return result;
}
inline double actionReadyTime(const QJsonObject& row,double ready) {
    const double start=row.value("start").toDouble();
    return row.value("timeBase")=="Global"?qMax(ready,start):ready+start;
}
}
