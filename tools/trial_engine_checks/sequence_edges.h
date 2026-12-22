#pragma once
#include "check_models.h"

inline void checkSequenceEdges() {
    const auto fixture = read("sequence");
    const auto runSequence = [&](const QJsonArray &rows) {
        auto d = fixture;
        auto sc = d.entity("scenarios", 0);
        sc["actionSequence"] = rows;
        sc["stepSize"] = .017;
        put(d, "scenarios", sc);
        return solve(d);
    };
    const auto detail = [](const R &r) {
        return QString::fromUtf8(QJsonDocument(r.events).toJson(QJsonDocument::Compact));
    };
    const auto original = fixture.entity("scenarios", 0)["actionSequence"].toArray();
    auto pin = original.at(0).toObject();
    auto hinge = original.at(1).toObject();
    // 两个独立驱动。主铰等待到 0.2 s 时锁销仍为零，恰逢锁销预定启动。
    // 交换编号和行序，不应改变是否记录了一个已启动的锁销动作。
    pin["start"] = .2;
    hinge["timeout"] = .2;
    for (bool pinFirst : {true, false}) {
        pin["id"] = pinFirst ? 1 : 2;
        hinge["id"] = pinFirst ? 2 : 1;
        const auto r = runSequence(pinFirst ? QJsonArray{hinge, pin} : QJsonArray{pin, hinge});
        test(pinFirst ? "同刻等待超时优先，锁销编号在前" : "同刻等待超时优先，主铰编号在前",
             r.termination == Term::SequenceTimeout && nearValue(r.frames.back().seconds, .2) &&
             r.events.size() == 1 && r.events.first().toObject()["event"] == "超时" &&
             last(r, "actions", pin["id"].toInt(), "ActionState") == 0., detail(r));
    }
    // 双方都等待同一未到位的测量，同一接受帧上两个截止时刻都已到达。
    auto other = hinge;
    other["driveId"] = 0;
    other["id"] = 2;
    other["name"] = "等待退锁";
    const auto both = runSequence({other, hinge});
    test("同刻双超时均有事件", both.termination == Term::SequenceTimeout &&
         both.events.size() == 2 && both.events.first().toObject()["event"] == "超时" &&
         both.events.last().toObject()["event"] == "超时" &&
         last(both, "actions", 1, "ActionState") == 3. && last(both, "actions", 2, "ActionState") == 3.,
         detail(both));
    // 第二段起点校验失败时，保留指令 10 mm 与未执行的目标，不能把两列都写成 10。
    pin = original.at(0).toObject();
    for (bool relative : {true, false}) {
        QJsonObject next{{"id", 2}, {"name", "继续退锁"}, {"driveId", 0}, {"trigger", "After"},
                         {"afterId", 1}, {"expectedStart", 8.}, {"target", 20.},
                         {"relative", relative}, {"duration", .3}};
        const auto r = runSequence({next, pin});
        const auto e = r.events.isEmpty() ? QJsonObject{} : r.events.last().toObject();
        test(relative ? "起点冲突保留增量目标" : "起点冲突保留绝对目标",
             r.termination == Term::ConstraintConflict && e["event"] == "起点冲突" &&
             nearValue(e["command"].toDouble(), 10.) && nearValue(e["target"].toDouble(), relative ? 30. : 20.),
             detail(r));
    }
}
