#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace MotionOcc {
// 不可由旧求解器忽略的定义必须提高最低版本。仅增加来源说明不改变工程版本。
constexpr int nativeMotionVersion=3;
inline bool needsMeasuredFunctions(const QString& formula)
{
    for (const auto* name:{"impact","bistop","if","step5","sign","mod"})
        if (formula.contains(name,Qt::CaseInsensitive)) return true;
    return false;
}
inline int requiredMotionVersion(const QJsonObject& data,const QJsonObject& migration={})
{
    for (const auto& value:migration.value("shapes").toArray()) {
        const auto item=value.toObject();
        if (item.value("kind")=="CYLINDER_SECTOR" || item.contains("initialTransform")) return 3;
    }
    auto has=[&](const char* key){return !data.value(key).toArray().isEmpty();};
    if (has("coordinateCouplings") || has("plantOutputs") || has("splineTables")) return 3;
    for (const auto& value:data.value("springs").toArray()) {
        const auto row=value.toObject();
        if (row.contains("axialState") || row.contains("tableFunction")) return 3;
    }
    for (const auto& value:data.value("scenarios").toArray()) {
        const auto row=value.toObject();
        if (row.contains("outputChanges") || row.contains("maxInternalStep")) return 3;
    }
    for (const auto& value:data.value("importedMnfBodies").toArray())
        if (value.toObject().contains("sourceModeIds")) return 3;
    for (const auto& value:data.value("markerLoads").toArray()) {
        const auto row=value.toObject();
        if (row.value("singleForce").toBool()) return 3;
        for (const auto& c:row.value("components").toArray()) {
            for (const auto& input:c.toObject().value("inputs").toArray())
                if (input.toObject().value("sourceType")=="markerLoads") return 3;
            if (c.toObject().contains("tableFunction") || c.toObject().value("inputs").toArray().size()>2 ||
                needsMeasuredFunctions(c.toObject().value("expression").toString())) return 3;
        }
    }
    if (has("distanceConstraints") || has("matrixFields") || has("markerLoads")) return 2;
    for (const auto& value:data.value("vectorForces").toArray()) {
        const auto row=value.toObject();
        if (row.value("loadType")=="Bushing" && (row.contains("markerIId") || row.contains("markerJId"))) return 2;
    }
    return 1;
}
inline void promoteMotionVersion(QJsonObject& root,const QJsonObject& data)
{
    const int required=requiredMotionVersion(data,root.value("modelMigration").toObject());
    if (root.value("formatVersion").toInt(1)<required) root.insert("formatVersion",required);
}
} // namespace MotionOcc
