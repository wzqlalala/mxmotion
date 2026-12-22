#pragma once
#pragma execution_character_set("utf-8")

#include <QJsonObject>
#include <QJsonArray>

namespace MotionOcc {

// 自动接触跳过夹具。显式指定时，允许同一零件既安装夹具，又支承其他自由节点。
inline bool cableUsesContactBody(const QJsonObject& row, int bodyId)
{
    if (bodyId < 0 || !row.value("enabled").toBool(true) ||
        !row.value("contactEnabled").toBool(false)) return false;
    const auto selected = row.value("contactBodyIds").toArray();
    if (!selected.isEmpty()) return selected.contains(QJsonValue(bodyId));

    if ((row.value("bodyIId").toInt(-1) == bodyId && row.value("endConditionI").toString() != QLatin1String("Free")) ||
        (row.value("bodyJId").toInt(-1) == bodyId && row.value("endConditionJ").toString() != QLatin1String("Free")))
        return false;
    if (row.value("routeMode").toString() == QLatin1String("Waypoints")) {
        for (const auto& v : row.value("waypoints").toArray()) {
            const auto wp = v.toObject();
            if (wp.value("bodyId").toInt(-1) == bodyId &&
                wp.value("clampMode").toString("Free") != QLatin1String("Free")) return false;
        }
    }
    return true;
}

} // namespace MotionOcc
