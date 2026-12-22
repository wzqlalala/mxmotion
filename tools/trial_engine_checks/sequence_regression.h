#pragma once
#include "check_models.h"
#include "NativeActionSequence.h"

inline void checkSequenceRegression() {
#ifndef MX_SEQUENCE_BASELINE
    using O = QJsonObject;
    const O slow{{"id", 1}, {"trigger", "Time"}, {"duration", 5.}};
    const O fast{{"id", 2}, {"trigger", "Time"}, {"duration", 1.}};
    O join{{"id", 3}, {"trigger", "After"}, {"afterIds", QJsonArray{1, 2}}, {"join", "Any"},
           {"timeBase", "Local"}, {"start", .2}, {"duration", 1.}};
    const O tail{{"id", 4}, {"trigger", "After"}, {"afterId", 3}, {"duration", .3}};
    for (const auto &rows : {QJsonArray{slow, join, tail, fast}, QJsonArray{tail, join, fast, slow},
                             QJsonArray{slow, fast, join, tail}}) {
        const auto times = actionPreviewEndTimes(rows);
        test("任一前序及后继的预览与行序无关", nearValue(times.value(3), 2.2) && nearValue(times.value(4), 2.5));
    }
    join["timeBase"] = "Global";
    test("全局时刻早于任一前序", nearValue(actionPreviewEndTimes({slow, join, fast}).value(3), 2.));
    auto conditional = fast;
    conditional["trigger"] = "Formula";
    const auto unknown = actionPreviewEndTimes({slow, join, tail, conditional});
    test("任一前序的条件尚未确定", !unknown.contains(3) && !unknown.contains(4));
    join["join"] = "All";
    test("全局时刻早于全部前序", nearValue(actionPreviewEndTimes({slow, join, fast}).value(3), 6.));
    join["afterIds"] = QJsonArray{1, 4};
    test("循环前序不生成预览", actionPreviewEndTimes({slow, join, tail}).size() == 1);
    const auto load = read("measurement-load");
    for (const QString &key : QStringList{"ForceI", "ForceJ", "TorqueI", "TorqueJ", "SignedForce"}) {
        const O sensor{{"sensorType", "Output"}, {"sourceType", "scalarForces"}, {"sourceId", 4},
                       {"variable", key}, {"componentMode", "Magnitude"}};
        test("时序测量分量 " + key, actionMeasureHasComponents(load, sensor) == (key != "SignedForce"));
    }
#endif
    // 锁销在 0.5 s 到达 10 mm。后继反序放置，绝不应把上一段的目标当成待执行目标。
    for (bool local : {false, true}) for (bool relative : {false, true}) {
        auto d = read("sequence");
        auto sc = d.entity("scenarios", 0);
        const auto pin = sc["actionSequence"].toArray().first().toObject();
        QJsonObject next{{"id", 2}, {"name", "继续退锁"}, {"driveId", 0}, {"afterId", 1},
                         {"timeBase", local ? "Local" : "Global"}, {"start", .2}, {"duration", .3},
                         {"target", 20.}, {"relative", relative}, {"trigger", "Formula"},
                         {"condition", "tau"}, {"conditionUnit", "s"}, {"threshold", .5}, {"timeout", .15}};
        sc["stepSize"] = .017;
        sc["actionSequence"] = QJsonArray{next, pin};
        put(d, "scenarios", sc);
        const auto r = solve(d);
        const auto event = r.events.isEmpty() ? QJsonObject{} : r.events.last().toObject();
        const double ready = local ? .7 : .5;
        const bool ok = r.termination == Term::SequenceTimeout && event["event"] == "超时" &&
            event["actionId"] == 2 && event["sourceType"] == "drives" && event["sourceId"] == 0 &&
            event["reason"].toString().contains("继续退锁") && nearValue(event["command"].toDouble(), 10.) &&
            nearValue(event["target"].toDouble(), relative ? 30. : 20.) &&
            nearValue(event["readyTime"].toDouble(), ready) && nearValue(event["time"].toDouble(), ready + .15) &&
            nearValue(event["localTime"].toDouble(), .15) && nearValue(event["measured"].toDouble(), .15);
        test(QString("时序等待超时 %1 %2").arg(next["timeBase"].toString(), relative ? "相对" : "绝对"),
             ok, QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact)));
    }
}
