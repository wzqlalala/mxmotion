#pragma once
#include "NativeMotionDocument.h"

// 动作编号只在方案内有效，不能与顶层驱动等集合的编号混用。
namespace MotionOcc {
inline QJsonObject resultAction(const QJsonObject& scenario, int id)
{
    if (id < 0) return {};
    QJsonObject found;
    for (const auto& row : scenario.value(QStringLiteral("actionSequence")).toArray()) {
        const auto action = row.toObject();
        if (action.value(QStringLiteral("id")).toInt(-1) != id) continue;
        if (!found.isEmpty()) return {};
        found = action;
    }
    return found;
}

inline QJsonObject resultEntity(const NativeMotionDocument& doc,int scenarioId,
                                const QString& source,int sourceId)
{
    return source == QStringLiteral("actions")
        ? resultAction(doc.entity(QStringLiteral("scenarios"),scenarioId),sourceId)
        : doc.entity(source,sourceId);
}


// 早期工程把动作和驱动归为一类。仅迁移唯一的动作状态通道，绝不改写驱动的物理量。
inline void syncActionCurveReferences(QJsonObject& scenario, const QJsonObject& previous = {})
{
    auto repair = [&](QJsonObject& request) {
        const auto kind=request.value("sourceType").toString();
        if (request.value("variable")!="ActionState" ||
            (kind!="actions" && kind!="drives" && kind!="Drive")) return true;
        const int id=request.value("sourceId").toInt(-1);
        const auto action=resultAction(scenario,id);
        if (action.isEmpty()) return resultAction(previous,id).isEmpty();
        request["sourceType"]="actions";
        if (request.contains("nativeSource")) request["nativeSource"]="actions";
        const auto name=action.value("name").toString().trimmed();
        if (!name.isEmpty()) request["sourceName"]=name;
        return true;
    };
    if (scenario.value("curveRequests").isArray()) {
        QJsonArray updated;
        for(const auto& value : scenario.value("curveRequests").toArray()) {
            if (!value.isObject()) {updated.append(value);continue;}
            auto request=value.toObject();
            if (repair(request)) updated.append(request);
            else if (scenario.contains("xAxisCurveRequestId") &&
                     scenario.value("xAxisCurveRequestId")==request.value("requestId"))
                scenario.remove("xAxisCurveRequestId");
        }
        scenario["curveRequests"]=updated;
    }
    if (scenario.value("currentCurveRequest").isObject()) {
        auto active=scenario.value("currentCurveRequest").toObject();
        if (repair(active)) scenario["currentCurveRequest"]=active;
        else scenario.remove("currentCurveRequest");
    }
}
inline void migrateActionCurveReferences(NativeMotionDocument& doc)
{
    auto data=doc.root.value("motionData").toObject();
    auto scenarios=data.value("scenarios").toArray();
    bool changed=false;
    for (int i=0;i<scenarios.size();++i) {
        auto scene=scenarios.at(i).toObject();
        if (!scene.value("actionSequence").isArray()) continue;
        syncActionCurveReferences(scene);
        if (scene!=scenarios.at(i).toObject()) {scenarios[i]=scene;changed=true;}
    }
    if (changed) {data["scenarios"]=scenarios;doc.root["motionData"]=data;}
}

inline QString resultRowKey(int scenarioId,const QString& source,int id,
                            const QString& variable,int component)
{
    const auto key = QStringLiteral("%1/%2/%3/%4").arg(source).arg(id).arg(variable).arg(component);
    return source == QStringLiteral("actions")
        ? QStringLiteral("scenarios/%1/").arg(scenarioId) + key : key;
}
}
