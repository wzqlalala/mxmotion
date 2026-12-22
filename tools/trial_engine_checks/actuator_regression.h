#pragma once
#include "check_models.h"
#ifdef MX_CHECK_ACTUATOR_LINEARIZATION
// 额外链接 MotionLinearizationEngine.cpp.obj 后启用，普通时域回归无需该对象。
#include "MotionLinearizationEngine.h"
#endif

inline void checkActuatorRegression() {
    const auto base = read("actuator-feedback");
    for (bool hydraulic : {false, true}) {
        const QString kind = hydraulic ? "ehaActuators" : "emaActuators";
        auto row = base.entity("emaActuators", 1);
        row["initialStroke"] = 150.;
        if (hydraulic) {
            for (auto key : {"screwLead", "gearRatio", "inductanceMh", "mechanicalEfficiency"})
                row.remove(key);
            row["pistonDiameter"] = 70.;
            row["rodDiameter"] = 40.;
            row["pumpDisplacementCcRev"] = 4.5;
            row["rotorInertia"] = 800.;
        }
        for (const char *mode : {"PositionServo", hydraulic ? "SpeedCommand" : "VelocityServo", "VoltageCommand"}) {
            row["controlMode"] = mode;
            const QString unit = row["controlMode"] == "PositionServo" ? "mm" :
                                 row["controlMode"] == "VoltageCommand" ? "V" : hydraulic ? "rpm" : "mm/s";
            for (const QString input : {"缺省", "空白", "常数", "带单位", "采样表"}) {
                auto d = base;
                auto data = d.root["motionData"].toObject();
                // 原算例的 81 号传感器只适用于 EMA 位置指令。
                auto sensors = data["sensors"].toArray();
                for (int i = sensors.size() - 1; i >= 0; --i)
                    if (sensors.at(i).toObject()["id"] == 81) sensors.removeAt(i);
                data["sensors"] = sensors;
                data.remove("emaActuators");
                d.root["motionData"] = data;
                row.remove("commandExpression");
                row.remove("commandTableX");
                row.remove("commandTableY");
                double expected = row["controlMode"] == "PositionServo" ? 150. : 0.;
                if (input == "空白") row["commandExpression"] = "  ";
                if (input == "带单位") {
                    row["commandExpression"] = unit == "mm" ? QString("0.147[m]") : QString("4.25[%1]").arg(unit);
                    expected = unit == "mm" ? 147. : 4.25;
                }
                if (input == "常数" || input == "采样表") {
                    row["commandExpression"] = "7.25";
                    expected = 7.25;
                }
                if (input == "采样表") {
                    row["commandTableX"] = QJsonArray{0., 1.};
                    row["commandTableY"] = QJsonArray{3.5, 3.5};
                    expected = 3.5;
                }
                put(d, kind, row);
                const auto r = solve(d);
                const auto &values = channel(r, kind, 1, "ControlSignal");
                QString actualUnit;
                for (const auto &c : r.channels)
                    if (c.sourceType == kind && c.sourceId == 1 && c.variable == "ControlSignal")
                        actualUnit = c.unit;
                bool ok = r.complete() && !values.empty() && actualUnit == unit;
                for (double v : values) ok = ok && nearValue(v, expected);
                test(kind + " " + mode + " " + input, ok,
                     QString("期望=%1 %2 首帧=%3 %4").arg(expected).arg(unit)
                         .arg(values.empty() ? -1. : values.front()).arg(actualUnit));
#ifdef MX_CHECK_ACTUATOR_LINEARIZATION
                LinearizationConfig config;
                config.operatingPointMode = LinearizationOperatingPointMode::InitialAssembled;
                QVector<LinearizationChannelSpec> inputs, outputs;
                MotionLinearizationEngine::discoverChannels(d, inputs, outputs);
                const auto commandKey = kind + ":1:Command";
                for (const auto &spec : inputs)
                    if (spec.key == commandKey) config.selectedInputs.append(spec);
                for (const auto &spec : outputs)
                    if (spec.key == kind + ":1:Stroke") config.selectedOutputs.append(spec);
                LinearizedStateSpaceResult point;
                QString issue;
                const bool computed = config.selectedInputs.size() == 1 && config.selectedOutputs.size() == 1 &&
                    MotionLinearizationEngine::compute(prepare(d), config, point, issue);
                const bool one = computed && point.operatingInputValues.size() == 1;
                test("线性化 " + kind + " " + mode + " " + input,
                     one && point.inputKeys.value(0) == commandKey && point.inputUnits.value(0) == unit &&
                     !values.empty() && nearValue(point.operatingInputValues(0), expected) &&
                     nearValue(point.operatingInputValues(0), values.front()),
                     one ? QString("基准=%1 %2").arg(point.operatingInputValues(0)).arg(point.inputUnits.value(0)) : issue);
#endif
            }
        }
    }
}
