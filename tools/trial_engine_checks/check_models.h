#pragma once
// 每个独立回归程序使用一个入口，共用无界面模型准备和结果核对。
#include "NativeMotionGeometry.h"
#include "NativeFlexSettings.h"
#include "NativeFlexExchange.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurementReplay.h"
#include "NativeMeasurements.h"
#include "NativeDriveRestraints.h"
#include "NativeInitialPose.h"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QTextStream>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace MotionOcc;
using Doc = NativeMotionDocument;
using R = RigidResult;
using Term = ResultTermination;
QDir library;
QString err;
int failures = 0;
void require(bool ok, const QString &why) {
    if (!ok)
        throw std::runtime_error(why.toStdString());
}
void test(QString name, bool ok, QString detail = "") {
    if (!ok)
        ++failures;
    std::cout << (ok ? "OK " : "FAIL ") << name.toStdString() << " " << detail.toStdString() << std::endl;
}
Doc read(QString file) {
    Doc d;
    require(readNativeMotionDocument(library.filePath(file + ".motion.json"), d, err), file + " " + err);
    return d;
}
void put(Doc &d, QString kind, QJsonObject row) {
    auto data = d.root.value("motionData").toObject();
    auto arr = data.value(kind).toArray();
    bool found = false;
    for (int i = 0; i < arr.size(); ++i)
        if (arr.at(i).toObject()["id"] == row["id"]) {
            arr[i] = row;
            found = true;
        }
    if (!found)
        arr.append(row);
    data[kind] = arr;
    d.root["motionData"] = data;
}
Vector3d pt(QJsonValue value) {
    auto p = value.toObject();
    return {p["x"].toDouble(), p["y"].toDouble(), p["z"].toDouble()};
}
// 仅用于给定质量属性且网格内嵌的独立练习。真实 CAD 工程由 MotionLegacyTrial 走完整导入和准备流程。
NativeMotionInput prepare(Doc d) {
    NativeMotionInput in;
    require(validateNativeMotionDocument(d, err), err);
    require(prepareActiveConstraints(d, err), err);
    in.document = d;
    auto sc = d.collection("scenarios").first().toObject();
    in.scenario.name = sc["name"].toString();
    in.scenario.id = sc["id"].toInt();
    in.scenario.duration = sc["endTime"].toDouble();
    in.scenario.step = sc["stepSize"].toDouble();
    in.scenario.gravityMS2 = pt(sc["gravity"]);
    for (auto &g : in.scenario.gravityMS2)
        g *= .001;
    for (const auto &v : d.collection("bodies")) {
        const auto b = v.toObject();
        PreparedBody pb;
        pb.body.id = b["id"].toInt();
        pb.body.name = b["name"].toString();
        pb.body.fixed = b["isFixed"].toBool();
        pb.properties.massKg = pb.body.massKg = b["mass"].toDouble();
        pb.properties.centerMm = pt(b["centerOfMass"]);
        auto inertia = b["inertia"].toArray();
        for (int j = 0; j < 6; ++j)
            pb.properties.inertiaKgM2[j] = inertia.at(j).toDouble() * 1.e-6;
        in.bodies.push_back(pb);
    }
    auto g = std::make_shared<NativeMotionGeometry>();
    for (auto v : d.collection("autoFlexBodies")) {
        auto row = v.toObject();
        auto mat = row["material"].toObject(), mesh = row["mesh"].toObject();
        NativeFlexGeometry f;
        f.bodyId = row["targetBodyId"].toInt();
        f.id = row["id"].toInt();
        f.definition = row;
        f.youngModulus = mat["youngModulus"].toDouble() * 1000.;
        f.density = mat["density"].toDouble();
        f.poissonRatio = mat["poissonRatio"].toDouble();
        for (const auto &node : mesh["nodes"].toArray()) {
            auto p = pt(node);
            f.nodes.insert(f.nodes.end(), p.begin(), p.end());
        }
        for (const auto &tet : mesh["tetrahedra"].toArray())
            for (auto x : tet.toArray())
                f.tetrahedra.push_back(x.toInt());
        for (const auto &port : row["attachGroups"].toArray()) {
            f.attachGroups.emplace_back();
            for (auto x : port.toArray())
                f.attachGroups.back().push_back(x.toInt());
        }
        g->flexBodies.push_back(f);
    }
    in.geometry = g;
    return in;
}
R solve(Doc d, const SolverCallbacks &cb = {}) {
    R r;
    auto in = prepare(d);
    const auto state = solveNativeMotion(in, r, err, cb);
    require(state == SolveStatus::Completed && !r.frames.empty(), "未获得结果 " + err);
    for (const auto &c : r.channels)
        require(c.values.size() == r.frames.size() * c.components, "帧数不一致 " + c.sourceType + " " + c.variable);
    return r;
}
const std::vector<double> &channel(const R &r, QString key, int id, QString name) {
    for (auto &c : r.channels)
        if (c.sourceType == key && c.sourceId == id && c.variable == name)
            return c.values;
    throw std::runtime_error(("缺失 " + key + " " + QString::number(id) + " " + name).toStdString());
}
double last(const R &r, QString key, int id, QString name) {
    return channel(r, key, id, name).back();
}
bool nearValue(double a, double b) {
    return std::abs(a - b) < 1.e-7;
}