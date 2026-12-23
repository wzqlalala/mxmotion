#pragma execution_character_set("utf-8")

#include "NativeMotionStatics.h"
#include "NativeMotionRuntime.h"

#include "motion/functions/Function_Const.h"
#include "motion/physics/ElectricDrive.h"
#include "motion/physics/ElectricMotor.h"
#include "motion/physics/HydraulicCircuit.h"
#include "motion/physics/HydraulicCylinder.h"
#include "motion/physics/HydraulicMotor.h"
#include "motion/physics/IntegratedActuators.h"
#include "motion/physics/LinkMotionImposed.h"
#include "motion/physics/LinkLock.h"
#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorRotation.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/timestepper/StaticAnalysis.h"

#include <Eigen/QR>
#include <Eigen/SparseQR>
#include <QDebug>
#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

namespace MotionOcc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kRadSToRpm = 60.0 / kTwoPi;
constexpr double kRpmToRadS = kTwoPi / 60.0;
constexpr double kLpmToMm3PerSec = 1.0e6 / 60.0;

[[noreturn]] void fail(const QString& text)
{
    throw std::runtime_error(text.toStdString());
}

double maximumVec(const Eigen::VectorXd& vector)
{
    return vector.size() ? vector.cwiseAbs().maxCoeff() : 0.0;
}

double smoothCapValue(double x, double limit)
{
    const double m = std::max(1e-9, std::abs(limit));
    const double delta = 0.05 * m;
    const double ax = std::abs(x);
    const double sgn = x >= 0.0 ? 1.0 : -1.0;
    if (ax <= m - delta)
        return x;
    if (ax >= m + delta)
        return sgn * m;
    const double u = (ax - (m - delta)) / (2.0 * delta);
    return sgn * (ax - delta * u * u);
}

double smoothPosRampValue(double x, double eps, double* drdx = nullptr)
{
    const double r = std::sqrt(x * x + eps * eps);
    if (drdx)
        *drdx = 0.5 * (1.0 + x / r);
    return 0.5 * (x + r);
}

struct FirstOrderSlotMap {
    std::vector<bool> isFirstOrder;
    std::vector<int> mechIndices;
    std::vector<int> mechLookup; // -1 if first-order, else 0..nMech-1
    std::vector<int> circuitSlotIndices;

    static FirstOrderSlotMap build(NativeMotionSystem& system)
    {
        FirstOrderSlotMap out;
        const int n = system.GetNcoords_v();
        out.isFirstOrder.assign(static_cast<std::size_t>(std::max(0, n)), false);
        out.mechLookup.assign(static_cast<std::size_t>(std::max(0, n)), -1);

        const auto markRange = [&](int off, int ndof, bool addToCircuitSolve = false) {
            if (off < 0 || ndof <= 0)
                return;
            for (int k = 0; k < ndof && (off + k) < n; ++k) {
                out.isFirstOrder[static_cast<std::size_t>(off + k)] = true;
                if (addToCircuitSolve)
                    out.circuitSlotIndices.push_back(off + k);
            }
        };

        for (const auto& kv : system.hydraulicCylinders) {
            if (kv.second && kv.second->cylinder && kv.second->cylinder->IsActive()) {
                const bool ext = kv.second->cylinder->GetSupplyMode() ==
                                 motion::MotionHydraulicCylinder::SupplyMode::ExternalCircuit;
                markRange(static_cast<int>(kv.second->cylinder->GetOffset_w()),
                          static_cast<int>(kv.second->cylinder->GetDOF_w()), ext);
            }
        }
        for (const auto& kv : system.hydraulicMotors) {
            if (kv.second && kv.second->motor && kv.second->motor->IsActive()) {
                const bool ext = kv.second->motor->GetSupplyMode() ==
                                 motion::MotionHydraulicMotor::SupplyMode::ExternalCircuit;
                markRange(static_cast<int>(kv.second->motor->GetOffset_w()),
                          static_cast<int>(kv.second->motor->GetDOF_w()), ext);
            }
        }
        if (system.hydraulicCircuit && system.hydraulicCircuit->circuit && system.hydraulicCircuit->circuit->IsActive()) {
            markRange(static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w()),
                      static_cast<int>(system.hydraulicCircuit->circuit->GetDOF_w()), true);
        }
        for (const auto& kv : system.electricMotors) {
            if (kv.second && kv.second->motor && kv.second->motor->IsActive()) {
                markRange(static_cast<int>(kv.second->motor->GetOffset_w()),
                          static_cast<int>(kv.second->motor->GetDOF_w()));
            }
        }
        for (const auto& kv : system.ehaActuators) {
            if (kv.second && kv.second->actuator && kv.second->actuator->IsActive()) {
                markRange(static_cast<int>(kv.second->actuator->GetOffset_w()),
                          static_cast<int>(kv.second->actuator->GetDOF_w()));
            }
        }
        for (const auto& kv : system.emaActuators) {
            if (kv.second && kv.second->actuator && kv.second->actuator->IsActive()) {
                markRange(static_cast<int>(kv.second->actuator->GetOffset_w()),
                          static_cast<int>(kv.second->actuator->GetDOF_w()));
            }
        }
        if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
            markRange(static_cast<int>(system.electricDrive->network->GetOffset_w()),
                      static_cast<int>(system.electricDrive->network->GetDOF_w()));
        }

        std::sort(out.circuitSlotIndices.begin(), out.circuitSlotIndices.end());
        out.circuitSlotIndices.erase(std::unique(out.circuitSlotIndices.begin(), out.circuitSlotIndices.end()),
                                     out.circuitSlotIndices.end());

        out.mechIndices.reserve(static_cast<std::size_t>(std::max(0, n)));
        for (int i = 0; i < n; ++i) {
            if (!out.isFirstOrder[static_cast<std::size_t>(i)]) {
                out.mechLookup[static_cast<std::size_t>(i)] = static_cast<int>(out.mechIndices.size());
                out.mechIndices.push_back(i);
            }
        }
        return out;
    }
};

std::pair<double, double> evaluatePidTarget(const NativePidRuntime& rt, double t)
{
    if (rt.trajectory.isEmpty())
        return {rt.definition.value("targetValue").toDouble(), 0.0};
    const auto& o = rt.trajectory;
    if (o.value("inputType").toString() == QLatin1String("CustomCurve")) {
        const auto points = o.value("curvePoints").toArray();
        if (points.isEmpty())
            return {0.0, 0.0};
        const auto pt = [](const QJsonValue& p) {
            const auto a = p.toArray();
            return std::pair<double, double>{a.size() > 0 ? a[0].toDouble() : 0.0,
                                             a.size() > 1 ? a[1].toDouble() : 0.0};
        };
        auto prev = pt(points[0]);
        if (t <= prev.first)
            return {prev.second, 0.0};
        for (int i = 1; i < points.size(); ++i) {
            const auto nxt = pt(points[i]);
            if (t < nxt.first && nxt.first > prev.first) {
                const double rate = (nxt.second - prev.second) / (nxt.first - prev.first);
                return {prev.second + (t - prev.first) * rate, rate};
            }
            prev = nxt;
        }
        return {prev.second, 0.0};
    }
    const double first = o.value("timeStart").toDouble(0.0);
    const double last = o.value("timeEnd").toDouble(1.0);
    const double x = std::clamp(t, std::min(first, last), std::max(first, last));
    double value = 0.0, rate = 0.0, power = 1.0;
    const auto coeffs = o.value("polyCoeffs").toArray();
    for (int i = 0; i < coeffs.size(); ++i) {
        const double c = coeffs[i].toDouble();
        value += c * power;
        if (i > 0)
            rate += i * c * std::pow(x, i - 1);
        power *= x;
    }
    if (t <= first || t >= last)
        rate = 0.0;
    return {value, rate};
}

double evaluatePidFeedback(const NativePidRuntime& rt, NativeMotionSystem& system)
{
    double value = 0.0;
    if (!rt.sensor.isEmpty()) {
        std::map<int, motion::state_kinematic> bodies;
        for (const auto& entry : system.nativeBodies) {
            if (!entry.second)
                continue;
            motion::state_kinematic s{};
            const auto setVec = [](motion::MotionVec3& dst, const motion::MotionVector<>& v) {
                dst = {v.x(), v.y(), v.z()};
            };
            setVec(s.pos, entry.second->GetPos());
            setVec(s.vel, entry.second->GetPos_dt());
            setVec(s.acc, entry.second->GetPos_dtdt());
            s.rpos = entry.second->GetRot();
            setVec(s.rvel, entry.second->GetWvel_par());
            setVec(s.racc, entry.second->GetWacc_par());
            bodies.emplace(entry.first, s);
        }
        const auto sample = evaluateNativeSensor(rt.sensor, bodies);
        const auto comp = rt.sensor.value("componentMode").toString("Magnitude");
        if (sample.size() == 1)
            value = sample.front();
        else if (sample.size() >= 3) {
            if (comp == QLatin1String("X"))
                value = sample[0];
            else if (comp == QLatin1String("Y"))
                value = sample[1];
            else if (comp == QLatin1String("Z"))
                value = sample[2];
            else
                value = std::hypot(sample[0], std::hypot(sample[1], sample[2]));
        }
        if (rt.sensor.value("sensorType").toString() == QLatin1String("Angle") && rt.sensor.value("variable")!="SwingAngle" && rt.hasAngle) {
            value += 360.0 * std::floor((rt.unwrappedAngle - value) / 360.0 + 0.5);
        }
    } else if (const auto rotMotor = std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(rt.motor)) {
        value = rt.definition.value("feedbackType").toString() == QLatin1String("Velocity")
                    ? rotMotor->GetMotorRot_dt()
                    : rotMotor->GetMotorRot();
        if (rt.effort)
            value *= (180.0 / kPi);
    } else if (const auto linMotor = std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(rt.motor)) {
        value = rt.definition.value("feedbackType").toString() == QLatin1String("Velocity")
                    ? linMotor->GetMotorPos_dt()
                    : linMotor->GetMotorPos();
    }
    return value * rt.definition.value("feedbackSign").toDouble(1.0);
}

struct InverterRuntimeMeta {
    int id = -1;
    int supplyId = -1;
    QString controlMode;
    double nominalBusV = 270.0;
    double efficiency = 0.96;
    double maxCurrentA = 60.0;
    double kpPos = 8.0;
    double kpSpeed = 0.30;
    double kiSpeed = 2.5;
    double kpCurrent = 5.0;
    int intStateOffsetInNet = -1;
};

struct SupplyRuntimeMeta {
    int id = -1;
    double nominalV = 270.0;
    double resistanceOhm = 0.05;
    double maxCurrentA = 120.0;
    double chopperV = 0.0;
    double chopperROhm = 8.0;
    int stateOffsetInNet = -1;
};

struct ElectricMetaCache {
    std::map<int, SupplyRuntimeMeta> supplies;
    std::map<int, InverterRuntimeMeta> inverters;

    static ElectricMetaCache build(const NativeMotionSystem& system)
    {
        ElectricMetaCache cache;
        if (!system.sourceInput)
            return cache;
        int idx = 0;
        for (const auto& v : system.sourceInput->document.collection("powerSupplies")) {
            const auto row = v.toObject();
            if (!row.value("enabled").toBool(true))
                continue;
            SupplyRuntimeMeta s;
            s.id = row.value("id").toInt();
            s.nominalV = row.value("nominalVoltage").toDouble(270.0);
            s.resistanceOhm = std::max(1e-6, row.value("internalResistance").toDouble(0.05));
            s.maxCurrentA = std::max(1e-3, row.value("maxCurrent").toDouble(120.0));
            s.chopperV = row.value("chopperVoltage").toDouble(0.0);
            s.chopperROhm = std::max(1e-4, row.value("chopperResistance").toDouble(8.0));
            s.stateOffsetInNet = idx++;
            cache.supplies.emplace(s.id, s);
        }
        for (const auto& v : system.sourceInput->document.collection("inverters")) {
            const auto row = v.toObject();
            if (!row.value("enabled").toBool(true))
                continue;
            InverterRuntimeMeta inv;
            inv.id = row.value("id").toInt();
            inv.supplyId = row.value("supplyId").toInt(-1);
            inv.controlMode = row.value("controlMode").toString("SpeedClosedLoop");
            inv.nominalBusV = row.value("nominalBusVoltage").toDouble(270.0);
            inv.efficiency = std::clamp(row.value("efficiency").toDouble(0.96), 0.05, 1.0);
            inv.maxCurrentA = std::max(1e-3, row.value("maxCurrent").toDouble(60.0));
            inv.kpPos = std::max(0.0, row.value("kpPosition").toDouble(8.0));
            inv.kpSpeed = std::max(0.0, row.value("kpSpeed").toDouble(0.30));
            inv.kiSpeed = std::max(0.0, row.value("kiSpeed").toDouble(2.5));
            inv.kpCurrent = std::max(0.0, row.value("kpCurrent").toDouble(5.0));
            if ((inv.controlMode == QLatin1String("SpeedClosedLoop") ||
                 inv.controlMode == QLatin1String("PositionClosedLoop")) &&
                inv.kiSpeed > 0.0) {
                inv.intStateOffsetInNet = idx++;
            }
            cache.inverters.emplace(inv.id, inv);
        }
        return cache;
    }
};

// Synchronize steady-state 1D mechatronic/hydraulic states and optional effort PID
// setpoints for a trial mechanical configuration X at timeSec with zero mechanical speed.
void syncQuasiStaticActuatorStates(NativeMotionSystem& system,
                                   const motion::MotionState& X,
                                   motion::MotionStateDelta& velocity,
                                   const FirstOrderSlotMap& slotMap,
                                   const ElectricMetaCache& elecMeta,
                                   double timeSec,
                                   bool allowEffortPid)
{
    for (int idx : slotMap.mechIndices) {
        if (idx >= 0 && idx < velocity.size())
            velocity[idx] = 0.0;
    }

    // Initial scatter so link geometry (strokes, angles) and time-dependent command
    // functions (including inverter last_cmd) are evaluated at (X, timeSec).
    system.StateScatter(X, velocity, timeSec, true);

    const bool hasAny1D = system.hasNativeHydraulics();
    const bool hasPid = allowEffortPid && !system.controllers.empty();
    if (!hasAny1D && !hasPid)
        return;

    std::shared_ptr<motion::MotionElectricDriveNetwork> net =
        (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive())
            ? system.electricDrive->network
            : nullptr;
    const int netOff = net ? static_cast<int>(net->GetOffset_w()) : -1;
    const int netDof = net ? static_cast<int>(net->GetDOF_w()) : 0;

    std::map<int, double> supplyLoadPowerMotoring; // id -> sum of DC electrical power draw
    std::map<int, double> supplyVoc;
    for (const auto& kv : elecMeta.supplies) {
        double vbusCur = kv.second.nominalV;
        if (net && kv.second.stateOffsetInNet >= 0 && (netOff + kv.second.stateOffsetInNet) < velocity.size()) {
            const double cand = velocity[netOff + kv.second.stateOffsetInNet];
            if (std::isfinite(cand) && cand > 1.0)
                vbusCur = cand;
        }
        supplyVoc[kv.first] = kv.second.nominalV;
        supplyLoadPowerMotoring[kv.first] = 0.0;
        if (net && kv.second.stateOffsetInNet >= 0 && (netOff + kv.second.stateOffsetInNet) < velocity.size())
            velocity[netOff + kv.second.stateOffsetInNet] = vbusCur;
    }

    const auto lookupBusVoltage = [&](int invId, double fallbackBusV) -> double {
        auto itInv = elecMeta.inverters.find(invId);
        if (itInv == elecMeta.inverters.end())
            return std::max(1.0, fallbackBusV);
        const int sid = itInv->second.supplyId;
        if (sid >= 0 && net) {
            auto itSup = elecMeta.supplies.find(sid);
            if (itSup != elecMeta.supplies.end() && itSup->second.stateOffsetInNet >= 0 &&
                (netOff + itSup->second.stateOffsetInNet) < velocity.size()) {
                return std::max(5.0, velocity[netOff + itSup->second.stateOffsetInNet]);
            }
        }
        return std::max(5.0, itInv->second.nominalBusV);
    };

    const auto accumulateInverterLoad = [&](int invId, double vout, double iphase) {
        auto itInv = elecMeta.inverters.find(invId);
        if (itInv == elecMeta.inverters.end() || itInv->second.supplyId < 0)
            return;
        const double pout = vout * iphase;
        const double scaleEff = pout >= 0.0 ? (1.0 / itInv->second.efficiency) : itInv->second.efficiency;
        supplyLoadPowerMotoring[itInv->second.supplyId] += pout * scaleEff;
    };

    // 1. EHA steady-state balance (pump-leakage-relief-servo equilibrium at s_dot = 0)
    for (auto& kv : system.ehaActuators) {
        if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
            continue;
        auto& eha = *kv.second->actuator;
        const auto& def = kv.second->definition;
        const int off = static_cast<int>(eha.GetOffset_w());
        const int ndof = static_cast<int>(eha.GetDOF_w());
        if (off < 0 || ndof < 4 || off + ndof > velocity.size())
            continue;

        const double strokeMm = eha.GetStrokeMm();
        const double dpMm3Rad = std::max(1e-6, eha.GetPumpDispMm3PerRad());
        const double leakMm3SPerMPa = std::max(1e-3, def.value("internalLeakage").toDouble(0.02) * kLpmToMm3PerSec);
        const double pumpEff = std::clamp(def.value("pumpEfficiency").toDouble(0.92), 0.1, 1.0);
        const double pumpVisc = 2.0;
        const double ra = std::max(1e-5, eha.GetResistanceOhm());
        const double kt = std::max(1e-5, eha.GetTorqueConstantNmPerA());
        const double ke = eha.GetBackEmfConstantVsPerRad();
        const double pBoost = std::max(0.2, eha.GetBoostPressureMPa());
        const double pMaxRel = std::max(1.0, eha.GetMaxReliefPressureMPa());

        const bool extInv = (eha.GetControlMode() == motion::MotionElectroHydraulicActuator::ControlMode::ExternalInverter);
        const int invId = extInv ? def.value("inverterId").toInt(-1) : -1;
        const InverterRuntimeMeta* invMeta = (invId >= 0 && elecMeta.inverters.count(invId))
                                                 ? &elecMeta.inverters.at(invId)
                                                 : nullptr;
        const double vBus = extInv ? lookupBusVoltage(invId, eha.GetBusVoltageV()) : std::max(5.0, eha.GetBusVoltageV());
        const double iMax = invMeta ? std::min(eha.GetMaxCurrentA(), invMeta->maxCurrentA) : eha.GetMaxCurrentA();

        double omegaP = 0.0;
        double vOut = 0.0;
        double iPhase = 0.0;
        double deltaP = 0.0;
        double vIntInternal = 0.0;
        double vIntNetwork = 0.0;

        // Helper: given desired pump speed omega_des [rad/s], compute feasible (omegaP, deltaP, iPhase, vOut)
        // respecting relief valve, motor current saturation, and DC bus voltage saturation.
        const auto solvePumpHydraulicsFromSpeed = [&](double omegaDesRadS) {
            // Relief-limited pressure difference from D_p * omega = g_leak * dP + q_rel(dP)
            double dpEst = (dpMm3Rad * omegaDesRadS) / leakMm3SPerMPa;
            const double gRel = 60.0 * kLpmToMm3PerSec;
            for (int it = 0; it < 6; ++it) {
                double dRelAb = 0.0, dRelBa = 0.0;
                const double qRelAb = gRel * smoothPosRampValue(dpEst - pMaxRel, 0.1, &dRelAb);
                const double qRelBa = gRel * smoothPosRampValue(-dpEst - pMaxRel, 0.1, &dRelBa);
                const double f = leakMm3SPerMPa * dpEst + qRelAb - qRelBa - dpMm3Rad * omegaDesRadS;
                const double df = leakMm3SPerMPa + gRel * (dRelAb + dRelBa);
                dpEst -= f / std::max(1e-6, df);
            }
            // Motor torque & current limit
            const double kHydTrq = dpMm3Rad / pumpEff;
            double reqTrqNmm = kHydTrq * dpEst + pumpVisc * omegaDesRadS;
            double reqCurrA = reqTrqNmm / (1000.0 * kt);
            iPhase = smoothCapValue(reqCurrA, iMax);
            double rawV = ra * iPhase + ke * omegaDesRadS;
            vOut = smoothCapValue(rawV, vBus);
            // Reconcile actual current/speed/deltaP if voltage or current saturated
            iPhase = smoothCapValue((vOut - ke * omegaDesRadS) / ra, iMax);
            const double availTrqNmm = 1000.0 * kt * iPhase - pumpVisc * omegaDesRadS;
            deltaP = std::clamp(availTrqNmm / std::max(1e-6, kHydTrq), -1.25 * pMaxRel, 1.25 * pMaxRel);
            omegaP = (leakMm3SPerMPa * deltaP) / dpMm3Rad;
        };

        if (extInv && invMeta && net) {
            const double cmd = net->GetInverterCommand(invId);
            if (invMeta->controlMode == QLatin1String("PositionClosedLoop")) {
                const double spdRefRpm = invMeta->kpPos * (cmd - strokeMm);
                solvePumpHydraulicsFromSpeed(spdRefRpm * kRpmToRadS);
                vIntNetwork = vOut - ke * omegaP;
            } else if (invMeta->controlMode == QLatin1String("SpeedClosedLoop")) {
                solvePumpHydraulicsFromSpeed(cmd * kRpmToRadS);
                vIntNetwork = vOut - ke * omegaP;
            } else if (invMeta->controlMode == QLatin1String("CurrentClosedLoop")) {
                iPhase = smoothCapValue(cmd, iMax);
                const double kHydTrq = dpMm3Rad / pumpEff;
                deltaP = std::clamp((1000.0 * kt * iPhase) / (kHydTrq + pumpVisc * leakMm3SPerMPa / dpMm3Rad),
                                    -pMaxRel, pMaxRel);
                omegaP = (leakMm3SPerMPa * deltaP) / dpMm3Rad;
                vOut = smoothCapValue(ra * iPhase + ke * omegaP, vBus);
            } else {
                vOut = smoothCapValue(std::clamp(cmd, -1.0, 1.0) * vBus, vBus);
                const double kHydTrq = dpMm3Rad / pumpEff;
                const double denom = ra * (kHydTrq * dpMm3Rad / leakMm3SPerMPa + pumpVisc) + 1000.0 * kt * ke;
                omegaP = (1000.0 * kt * vOut) / std::max(1e-6, denom);
                deltaP = std::clamp((dpMm3Rad * omegaP) / leakMm3SPerMPa, -pMaxRel, pMaxRel);
                iPhase = smoothCapValue((vOut - ke * omegaP) / ra, iMax);
            }
            if (invMeta->intStateOffsetInNet >= 0 && (netOff + invMeta->intStateOffsetInNet) < velocity.size())
                velocity[netOff + invMeta->intStateOffsetInNet] = vIntNetwork;
            accumulateInverterLoad(invId, vOut, iPhase);
        } else {
            const double cmd = eha.GetCommandValue(timeSec);
            const auto mode = eha.GetControlMode();
            const double kpPos = std::max(0.0, def.value("kpPosition").toDouble(60.0));
            if (mode == motion::MotionElectroHydraulicActuator::ControlMode::PositionServo) {
                solvePumpHydraulicsFromSpeed(kpPos * (cmd - strokeMm) * kRpmToRadS);
                vIntInternal = vOut - ke * omegaP;
            } else if (mode == motion::MotionElectroHydraulicActuator::ControlMode::SpeedCommand) {
                solvePumpHydraulicsFromSpeed(cmd * kRpmToRadS);
                vIntInternal = vOut - ke * omegaP;
            } else {
                vOut = smoothCapValue(cmd, vBus);
                const double kHydTrq = dpMm3Rad / pumpEff;
                const double denom = ra * (kHydTrq * dpMm3Rad / leakMm3SPerMPa + pumpVisc) + 1000.0 * kt * ke;
                omegaP = (1000.0 * kt * vOut) / std::max(1e-6, denom);
                deltaP = std::clamp((dpMm3Rad * omegaP) / leakMm3SPerMPa, -pMaxRel, pMaxRel);
                iPhase = smoothCapValue((vOut - ke * omegaP) / ra, iMax);
            }
        }

        const double aa = eha.GetAreaAMm2();
        const double ab = eha.GetAreaBMm2();
        // Set non-cavitating chamber pressures (pa, pb >= pBoost) with exact differential pa - pb == deltaP
        // so that both pump torque kHyd*(pa-pb) and cylinder force (pa*aa - pb*ab) are smooth and exact!
        double pa = pBoost + smoothPosRampValue(deltaP, 0.02);
        double pb = pa - deltaP;
        if (pb < pBoost) {
            pb = pBoost;
            pa = pb + deltaP;
        }
        // Ensure symmetric smooth mapping for both signs of deltaP:
        const double halfShift = smoothPosRampValue(-deltaP, 0.02);
        pb = pBoost + halfShift;
        pa = pb + deltaP;
        (void)aa;
        (void)ab;

        motion::MotionVectorDynamic<> st(4);
        st(0) = pa;
        st(1) = pb;
        st(2) = omegaP;
        st(3) = vIntInternal;
        eha.SetStates(st);
        for (int k = 0; k < 4; ++k)
            velocity[off + k] = st(k);
    }

    // 2. EMA steady-state balance
    for (auto& kv : system.emaActuators) {
        if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
            continue;
        auto& ema = *kv.second->actuator;
        const auto& def = kv.second->definition;
        const int off = static_cast<int>(ema.GetOffset_w());
        const int ndof = static_cast<int>(ema.GetDOF_w());
        if (off < 0 || ndof < 2 || off + ndof > velocity.size())
            continue;

        const double strokeMm = ema.GetStrokeMm();
        const double ra = std::max(1e-5, ema.GetResistanceOhm());
        const bool extInv = (ema.GetControlMode() == motion::MotionElectroMechanicalActuator::ControlMode::ExternalInverter);
        const int invId = extInv ? def.value("inverterId").toInt(-1) : -1;
        const InverterRuntimeMeta* invMeta = (invId >= 0 && elecMeta.inverters.count(invId))
                                                 ? &elecMeta.inverters.at(invId)
                                                 : nullptr;
        const double vBus = extInv ? lookupBusVoltage(invId, ema.GetBusVoltageV()) : std::max(5.0, ema.GetBusVoltageV());
        const double iMax = std::min({ema.GetMaxCurrentA(), invMeta ? invMeta->maxCurrentA : ema.GetMaxCurrentA(), vBus / ra});

        double ia = 0.0;
        double iIntInternal = 0.0;
        if (extInv && invMeta && net) {
            const double cmd = net->GetInverterCommand(invId);
            if (invMeta->controlMode == QLatin1String("PositionClosedLoop")) {
                const double stiffGain = std::max(invMeta->kpPos * std::max(0.5, invMeta->kpSpeed + 0.2 * invMeta->kiSpeed), 80.0);
                ia = smoothCapValue(stiffGain * (cmd - strokeMm), iMax);
                if (invMeta->intStateOffsetInNet >= 0 && (netOff + invMeta->intStateOffsetInNet) < velocity.size())
                    velocity[netOff + invMeta->intStateOffsetInNet] = ia;
            } else if (invMeta->controlMode == QLatin1String("CurrentClosedLoop")) {
                ia = smoothCapValue(cmd, iMax);
            } else if (invMeta->controlMode == QLatin1String("DutyCommand")) {
                const double vout = smoothCapValue(std::clamp(cmd, -1.0, 1.0) * vBus, vBus);
                ia = smoothCapValue(vout / ra, iMax);
            } else {
                ia = smoothCapValue(invMeta->kpSpeed * cmd, iMax);
                if (invMeta->intStateOffsetInNet >= 0 && (netOff + invMeta->intStateOffsetInNet) < velocity.size())
                    velocity[netOff + invMeta->intStateOffsetInNet] = ia;
            }
            accumulateInverterLoad(invId, ra * ia, ia);
        } else {
            const double cmd = ema.GetCommandValue(timeSec);
            const auto mode = ema.GetControlMode();
            const double kpPos = std::max(0.0, def.value("kpPosition").toDouble(12.0));
            const double kpVel = std::max(0.0, def.value("kpSpeed").toDouble(0.35));
            const double kiVel = std::max(0.0, def.value("kiSpeed").toDouble(2.0));
            if (mode == motion::MotionElectroMechanicalActuator::ControlMode::PositionServo) {
                const double stiffGain = (kiVel > 0.0) ? std::max(kpPos * (kpVel + 0.2 * kiVel), 80.0) : (kpPos * kpVel);
                ia = smoothCapValue(stiffGain * (cmd - strokeMm), iMax);
                iIntInternal = (kiVel > 0.0) ? ia : 0.0;
            } else if (mode == motion::MotionElectroMechanicalActuator::ControlMode::VoltageCommand) {
                ia = smoothCapValue(smoothCapValue(cmd, vBus) / ra, iMax);
            } else {
                ia = smoothCapValue(kpVel * cmd, iMax);
                iIntInternal = (kiVel > 0.0) ? ia : 0.0;
            }
        }
        motion::MotionVectorDynamic<> st(2);
        st(0) = ia;
        st(1) = iIntInternal;
        ema.SetStates(st);
        velocity[off] = st(0);
        velocity[off + 1] = st(1);
    }

    // 3. Rotary ElectricMotor steady-state balance
    for (auto& kv : system.electricMotors) {
        if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
            continue;
        auto& em = *kv.second->motor;
        const auto& def = kv.second->definition;
        const int off = static_cast<int>(em.GetOffset_w());
        const int ndof = static_cast<int>(em.GetDOF_w());
        if (off < 0 || ndof < 2 || off + ndof > velocity.size())
            continue;

        const double angleDeg = em.GetAngleDeg();
        const double ra = std::max(1e-5, em.GetResistanceOhm());
        const bool extInv = (em.GetControlMode() == motion::MotionElectricMotor::ControlMode::ExternalInverter);
        const int invId = extInv ? def.value("inverterId").toInt(-1) : -1;
        const InverterRuntimeMeta* invMeta = (invId >= 0 && elecMeta.inverters.count(invId))
                                                 ? &elecMeta.inverters.at(invId)
                                                 : nullptr;
        const double vBus = extInv ? lookupBusVoltage(invId, em.GetBusVoltageV()) : std::max(5.0, em.GetBusVoltageV());
        const double iMax = std::min({em.GetMaxCurrentA(), invMeta ? invMeta->maxCurrentA : em.GetMaxCurrentA(), vBus / ra});

        double ia = 0.0;
        double intInternal = 0.0;
        if (extInv && invMeta && net) {
            const double cmd = net->GetInverterCommand(invId);
            if (invMeta->controlMode == QLatin1String("PositionClosedLoop")) {
                const double stiffGain = std::max(invMeta->kpPos * std::max(0.5, invMeta->kpSpeed + 0.2 * invMeta->kiSpeed), 40.0);
                ia = smoothCapValue(stiffGain * (cmd - angleDeg), iMax);
                if (invMeta->intStateOffsetInNet >= 0 && (netOff + invMeta->intStateOffsetInNet) < velocity.size())
                    velocity[netOff + invMeta->intStateOffsetInNet] = ia;
            } else if (invMeta->controlMode == QLatin1String("CurrentClosedLoop")) {
                ia = smoothCapValue(cmd, iMax);
            } else if (invMeta->controlMode == QLatin1String("DutyCommand")) {
                ia = smoothCapValue(smoothCapValue(std::clamp(cmd, -1.0, 1.0) * vBus, vBus) / ra, iMax);
            } else {
                ia = smoothCapValue(invMeta->kpSpeed * cmd, iMax);
                if (invMeta->intStateOffsetInNet >= 0 && (netOff + invMeta->intStateOffsetInNet) < velocity.size())
                    velocity[netOff + invMeta->intStateOffsetInNet] = ia;
            }
            accumulateInverterLoad(invId, ra * ia, ia);
        } else {
            const double cmd = em.GetCommandValue(timeSec);
            const auto mode = em.GetControlMode();
            const double kpPos = em.GetKpPosRpmPerDeg();
            const double kpSpd = em.GetKpSpeedAPerRpm();
            const double kiSpd = em.GetKiSpeedAPerRpmS();
            if (mode == motion::MotionElectricMotor::ControlMode::PositionClosedLoop) {
                const double stiffGain = (kiSpd > 0.0) ? std::max(kpPos * (kpSpd + 0.2 * kiSpd), 40.0) : (kpPos * kpSpd);
                ia = smoothCapValue(stiffGain * (cmd - angleDeg), iMax);
                intInternal = (kiSpd > 0.0) ? ia : 0.0;
            } else if (mode == motion::MotionElectricMotor::ControlMode::CurrentClosedLoop) {
                ia = smoothCapValue(cmd, iMax);
            } else if (mode == motion::MotionElectricMotor::ControlMode::VoltageCommand) {
                ia = smoothCapValue(smoothCapValue(cmd, vBus) / ra, iMax);
            } else {
                ia = smoothCapValue(kpSpd * cmd, iMax);
                intInternal = (kiSpd > 0.0) ? ia : 0.0;
            }
        }
        motion::MotionVectorDynamic<> st(2);
        st(0) = ia;
        st(1) = intInternal;
        em.SetStates(st);
        velocity[off] = st(0);
        velocity[off + 1] = st(1);
    }

    // 4. PowerSupply DC bus steady voltage balance (I_src(V_oc - V_bus) - I_chop(V_bus) == I_dc)
    if (net && netOff >= 0 && netOff + netDof <= velocity.size()) {
        for (const auto& kv : elecMeta.supplies) {
            const auto& sup = kv.second;
            if (sup.stateOffsetInNet < 0 || (netOff + sup.stateOffsetInNet) >= velocity.size())
                continue;
            const double pLoad = supplyLoadPowerMotoring[sup.id];
            const double voc = supplyVoc[sup.id];
            double vbus = std::max(5.0, voc);
            for (int it = 0; it < 10; ++it) {
                double drPos = 0.0;
                const double iRect = smoothPosRampValue((voc - vbus) / sup.resistanceOhm, 0.02, &drPos);
                const double iSrc = smoothCapValue(iRect, sup.maxCurrentA);
                const double diSrc = (std::abs(iRect) < sup.maxCurrentA * 0.95 ? -drPos / sup.resistanceOhm : -1e-4);
                double iChop = 0.0, diChop = 0.0;
                if (sup.chopperV > 1.0) {
                    double drChop = 0.0;
                    const double dvOver = smoothPosRampValue(vbus - sup.chopperV, 0.2, &drChop);
                    iChop = dvOver / sup.chopperROhm;
                    diChop = drChop / sup.chopperROhm;
                }
                const double vSafe = std::max(5.0, vbus);
                const double iDc = pLoad / vSafe;
                const double diDc = (vbus > 5.0) ? (-pLoad / (vSafe * vSafe)) : 0.0;
                const double f = iSrc - iChop - iDc;
                const double df = diSrc - diChop - diDc;
                if (std::abs(f) < 1e-10)
                    break;
                vbus = std::max(5.0, vbus - f / std::min(-1e-6, df));
            }
            velocity[netOff + sup.stateOffsetInNet] = vbus;
        }
    }

    // 5. Standalone HydraulicCylinder & HydraulicMotor steady pressures
    for (auto& kv : system.hydraulicCylinders) {
        if (!kv.second || !kv.second->cylinder || !kv.second->cylinder->IsActive())
            continue;
        auto& cyl = *kv.second->cylinder;
        if (cyl.GetSupplyMode() == motion::MotionHydraulicCylinder::SupplyMode::ExternalCircuit)
            continue;
        const int off = static_cast<int>(cyl.GetOffset_w());
        if (off < 0 || off + 2 > velocity.size())
            continue;
        const double stroke = cyl.GetStrokeMm();
        const double s0 = cyl.GetInitialStrokeMm();
        const double pa0 = cyl.GetInitialPressureAMPa();
        const double pb0 = cyl.GetInitialPressureBMPa();
        const double beta = cyl.GetBulkModulusMPa();
        const double va = std::max(1.0, cyl.EvaluateVolumeAMm3(stroke));
        const double vb = std::max(1.0, cyl.EvaluateVolumeBMm3(stroke));
        const double aa = cyl.GetAreaAMm2();
        const double ab = cyl.GetAreaBMm2();
        const double cmd = cyl.GetCommandValue(timeSec);

        double pa = std::max(0.0, pa0 - beta * aa * (stroke - s0) / va);
        double pb = std::max(0.0, pb0 + beta * ab * (stroke - s0) / vb);

        if (cyl.GetSupplyMode() != motion::MotionHydraulicCylinder::SupplyMode::ClosedPort &&
            std::abs(cmd) > 1e-4) {
            const double gLeak = cyl.GetInternalLeakageLpmPerMPa() * kLpmToMm3PerSec;
            pa = 0.5 * (cyl.GetSupplyPressureMPa() + cyl.GetTankPressureMPa());
            pb = pa;
            for (int it = 0; it < 12; ++it) {
                double dqa = 0.0, dqb = 0.0;
                const auto flows = cyl.EvaluatePortFlowsMm3S(timeSec, pa, pb, &dqa, &dqb);
                const double qLeak = gLeak * (pa - pb);
                const double f0 = flows.first - qLeak;
                const double f1 = flows.second + qLeak;
                Eigen::Matrix2d J;
                J(0, 0) = dqa - gLeak - 1e-3;
                J(0, 1) = gLeak;
                J(1, 0) = gLeak;
                J(1, 1) = dqb - gLeak - 1e-3;
                const Eigen::Vector2d step = J.colPivHouseholderQr().solve(Eigen::Vector2d(-f0, -f1));
                pa = std::max(0.0, pa + step(0));
                pb = std::max(0.0, pb + step(1));
                if (step.lpNorm<Eigen::Infinity>() < 1e-8)
                    break;
            }
        }
        motion::MotionVectorDynamic<> st(2);
        st(0) = pa;
        st(1) = pb;
        cyl.SetStates(st);
        velocity[off] = pa;
        velocity[off + 1] = pb;
    }

    for (auto& kv : system.hydraulicMotors) {
        if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
            continue;
        auto& mot = *kv.second->motor;
        if (mot.GetSupplyMode() == motion::MotionHydraulicMotor::SupplyMode::ExternalCircuit)
            continue;
        const int off = static_cast<int>(mot.GetOffset_w());
        if (off < 0 || off + 2 > velocity.size())
            continue;
        const double angleRad = mot.GetAngleRad();
        const double dm = mot.GetDisplacementMm3PerRad();
        const double beta = mot.GetBulkModulusMPa();
        const double va = std::max(1.0, mot.GetVolumeAMm3());
        const double vb = std::max(1.0, mot.GetVolumeBMm3());
        const double cmd = mot.GetCommandValue(timeSec);

        double pa = std::max(0.0, mot.GetInitialPressureAMPa() - beta * dm * angleRad / va);
        double pb = std::max(0.0, mot.GetInitialPressureBMPa() + beta * dm * angleRad / vb);

        if (mot.GetSupplyMode() != motion::MotionHydraulicMotor::SupplyMode::ClosedPort &&
            std::abs(cmd) > 1e-4) {
            const double gLeak = mot.GetInternalLeakageLpmPerMPa() * kLpmToMm3PerSec;
            pa = 0.5 * (mot.GetSupplyPressureMPa() + mot.GetTankPressureMPa());
            pb = pa;
            for (int it = 0; it < 12; ++it) {
                double dqa = 0.0, dqb = 0.0;
                const auto flows = mot.EvaluatePortFlowsMm3S(timeSec, pa, pb, &dqa, &dqb);
                const double qLeak = gLeak * (pa - pb);
                const double f0 = flows.first - qLeak;
                const double f1 = flows.second + qLeak;
                Eigen::Matrix2d J;
                J(0, 0) = dqa - gLeak - 1e-3;
                J(0, 1) = gLeak;
                J(1, 0) = gLeak;
                J(1, 1) = dqb - gLeak - 1e-3;
                const Eigen::Vector2d step = J.colPivHouseholderQr().solve(Eigen::Vector2d(-f0, -f1));
                pa = std::max(0.0, pa + step(0));
                pb = std::max(0.0, pb + step(1));
                if (step.lpNorm<Eigen::Infinity>() < 1e-8)
                    break;
            }
        }
        motion::MotionVectorDynamic<> st(2);
        st(0) = pa;
        st(1) = pb;
        mot.SetStates(st);
        velocity[off] = pa;
        velocity[off + 1] = pb;
    }

    // 6. HydraulicCircuit network steady-state node pressure sub-solve (if present)
    if (!slotMap.circuitSlotIndices.empty()) {
        const int nc = static_cast<int>(slotMap.circuitSlotIndices.size());
        const int nAll = system.GetNcoords_v();
        motion::MotionVectorDynamic<> rBase(nAll), rPert(nAll);
        for (int it = 0; it < 10; ++it) {
            system.StateScatter(X, velocity, timeSec, false);
            rBase.setZero();
            system.LoadResidual_F(rBase, 1.0);
            Eigen::VectorXd rhs(nc);
            for (int k = 0; k < nc; ++k)
                rhs(k) = rBase[slotMap.circuitSlotIndices[static_cast<std::size_t>(k)]];
            if (!rhs.allFinite() || rhs.lpNorm<Eigen::Infinity>() < 1e-5)
                break;
            Eigen::MatrixXd J = Eigen::MatrixXd::Zero(nc, nc);
            const double h = 1e-5;
            for (int col = 0; col < nc; ++col) {
                const int vIdx = slotMap.circuitSlotIndices[static_cast<std::size_t>(col)];
                const double orig = velocity[vIdx];
                velocity[vIdx] = orig + h;
                system.StateScatter(X, velocity, timeSec, false);
                rPert.setZero();
                system.LoadResidual_F(rPert, 1.0);
                velocity[vIdx] = orig;
                for (int row = 0; row < nc; ++row) {
                    const int rIdx = slotMap.circuitSlotIndices[static_cast<std::size_t>(row)];
                    J(row, col) = (rPert[rIdx] - rhs(row)) / h;
                }
                J(col, col) -= 1e-6; // Regularize isolated trapped-volume subspaces
            }
            const Eigen::VectorXd dz = J.completeOrthogonalDecomposition().solve(-rhs);
            if (!dz.allFinite())
                break;
            for (int k = 0; k < nc; ++k) {
                const int vIdx = slotMap.circuitSlotIndices[static_cast<std::size_t>(k)];
                velocity[vIdx] += std::clamp(dz(k), -5.0, 5.0);
            }
            if (dz.lpNorm<Eigen::Infinity>() < 1e-6)
                break;
        }
    }

    // 7. Effort PID controller steady setpoint (for QuasiStatic closed-loop effort servos)
    if (hasPid) {
        for (auto& rt : system.controllers) {
            if (!rt.effort || !rt.setpoint)
                continue;
            const auto target = evaluatePidTarget(rt, timeSec);
            const double fb = evaluatePidFeedback(rt, system);
            const double err = target.first - fb;
            const double kp = rt.definition.value("kp").toDouble(1.0);
            const double ki = rt.definition.value("ki").toDouble(0.0);
            const double sign = rt.definition.value("feedbackSign").toDouble(1.0);
            const double limit = rt.definition.value("outputLimit").toDouble(0.0);
            const double effGain = (ki > 0.0) ? std::max(std::abs(kp), 20.0 * std::max(1.0, std::abs(ki))) : kp;
            double raw = effGain * err;
            double requested = (limit > 0.0 ? smoothCapValue(raw, limit) : raw) * sign;
            rt.setpoint->SetSetpointAndDerivatives(requested, 0.0, 0.0);
        }
    }

    system.StateScatter(X, velocity, timeSec, true);
}

class CheckedStaticAnalysis final : public motion::MotionStaticAnalysis {
public:
    CheckedStaticAnalysis(NativeMotionSystem& system,
                          const QJsonObject& scenario,
                          const SolverCallbacks& callbacks,
                          double evalTimeSec = 0.0,
                          bool allowEffortPid = false,
                          bool warmStartMultipliers = false,
                          const Eigen::VectorXd& initialMultipliers = {})
        : system(system)
        , scenario(scenario)
        , callbacks(callbacks)
        , evalTimeSec(evalTimeSec)
        , allowEffortPid(allowEffortPid)
        , warmStartMultipliers(warmStartMultipliers)
        , initialMultipliers(initialMultipliers)
    {}

    NativeStaticReport report;
    Eigen::VectorXd convergedMultipliers;

private:
    NativeMotionSystem& system;
    const QJsonObject& scenario;
    const SolverCallbacks& callbacks;
    double evalTimeSec = 0.0;
    bool allowEffortPid = false;
    bool warmStartMultipliers = false;
    Eigen::VectorXd initialMultipliers;

    void StaticAnalysis() override
    {
        const int n = system.GetNcoords_v();
        const int m = system.GetNconstr();
        const int maxIterations = scenario.value("staticMaxIterations").toInt(100);
        const double tolerance = scenario.value("staticTolerance").toDouble(1e-8);
        const double constraintTolerance = scenario.value("staticConstraintTolerance").toDouble(1e-7);
        const double damping = scenario.value("staticStepDamping").toDouble(1.0);
        const bool verbose = scenario.value("solverVerbose").toBool();

        const FirstOrderSlotMap slotMap = FirstOrderSlotMap::build(system);
        const ElectricMetaCache elecMeta = ElectricMetaCache::build(system);
        const int nMech = static_cast<int>(slotMap.mechIndices.size());

        motion::MotionStateDelta velocity, delta, zeroAcceleration;
        velocity.setZero(n, &system);
        delta.setZero(n, &system);
        zeroAcceleration.setZero(n, &system);
        X.setZero(system.GetNcoords_x(), &system);
        double gatheredTime = evalTimeSec;
        system.StateGather(X, velocity, gatheredTime);
        for (int idx : slotMap.mechIndices)
            velocity[idx] = 0.0;

        if (warmStartMultipliers && initialMultipliers.size() == m && initialMultipliers.allFinite()) {
            L = initialMultipliers;
        } else {
            L.setZero(m);
        }

        const auto scatter = [&](const motion::MotionState& state) {
            syncQuasiStaticActuatorStates(system, state, velocity, slotMap, elecMeta, evalTimeSec, allowEffortPid);
            system.StateScatterReactions(L);
            // SMC contact forces and their K/R blocks are contact-container
            // data. StateScatter alone does not rebuild contacts at a trial
            // geometry, so a Newton residual must explicitly refresh them.
            system.ComputeCollisions();
        };
        scatter(X);
        system.StateScatterAcceleration(zeroAcceleration);

        motion::MotionVectorDynamic<> force(n), reaction(n), constraints(m), nextL(m);
        Eigen::VectorXd mechForce(nMech), mechResidual(nMech);
        double referenceForce = 0.0;

        const auto extractMech = [&](const motion::MotionVectorDynamic<>& fullVec, Eigen::VectorXd& outMech) {
            outMech.resize(nMech);
            for (int k = 0; k < nMech; ++k)
                outMech[k] = fullVec[slotMap.mechIndices[static_cast<std::size_t>(k)]];
        };

        const auto evaluate = [&] {
            force.setZero();
            reaction.setZero();
            constraints.setZero();
            system.prepareStaticDescriptor();
            system.ConstraintsLoadJacobians();
            system.LoadResidual_F(force, 1.0);
            extractMech(force, mechForce);

            if (nMech <= 192 && m > 0 && (system.GetNcontacts() > 0 || !system.cables.pulleyCables.empty())) {
                system.prepareStaticDescriptor();
                motion::MotionSparseMatrix cq;
                system.GetConstraintJacobianMatrix(&cq);
                if (cq.rows() != m || cq.cols() != n)
                    fail(QStringLiteral("静力约束矩阵尺寸改变。"));
                Eigen::MatrixXd cqMech(m, nMech);
                const Eigen::MatrixXd cqDense(cq);
                for (int k = 0; k < nMech; ++k)
                    cqMech.col(k) = cqDense.col(slotMap.mechIndices[static_cast<std::size_t>(k)]);
                L = cqMech.transpose().completeOrthogonalDecomposition().solve(-mechForce);
                system.StateScatterReactions(L);
            }

            system.LoadResidual_CqL(reaction, L, 1.0);
            system.LoadConstraint_C(constraints, 1.0, false);

            Eigen::VectorXd mechReaction(nMech);
            extractMech(reaction, mechReaction);
            mechResidual = mechForce + mechReaction;

            if (!mechForce.allFinite() || !mechReaction.allFinite() || !constraints.allFinite())
                fail(QStringLiteral("静力迭代出现非有限力或约束残差。"));

            if (referenceForce == 0.0)
                referenceForce = std::max(1.0, maximumVec(mechForce));
            report.residual = maximumVec(mechResidual) / referenceForce;
            report.constraintResidual = constraints.size() ? constraints.cwiseAbs().maxCoeff() : 0.0;
        };

        for (int iteration = 0; iteration <= maxIterations; ++iteration) {
            if (callbacks.stopRequested && callbacks.stopRequested())
                throw NativeStaticCancelled{};
            scatter(X);
            system.prepareStaticDescriptor();
            evaluate();
            report.iterations = iteration;
            if (verbose)
                qInfo() << "static" << evalTimeSec << iteration << report.residual << report.constraintResidual;
            if (report.residual <= tolerance && report.constraintResidual <= constraintTolerance) {
                system.StateScatterReactions(L);
                system.StateScatterAcceleration(zeroAcceleration);
                convergedMultipliers = L;
                return;
            }
            if (iteration == maxIterations)
                break;

            delta.setZero(n, &system);
            nextL.setZero();

            if (nMech <= 192) {
                Eigen::MatrixXd matrix = Eigen::MatrixXd::Zero(nMech + m, nMech + m);
                motion::MotionVectorDynamic<> plus(n), minus(n);
                Eigen::VectorXd mechPlus(nMech), mechMinus(nMech);
                const bool hasFlex = !system.Get_flexlist().empty();
                // 滑轮组绕铰点改变位姿时，约束反力的作用线也会转动。
                // 当前乘子保持不变，对外力及约束反力一并求导，避免漏掉几何刚度。
                const bool pulleyLoads = !system.cables.pulleyCables.empty();
                const bool includeConstraintCurvature = (hasFlex || pulleyLoads) &&
                                                        L.size() == m && L.squaredNorm() > 0.0;

                for (int col = 0; col < nMech; ++col) {
                    if (callbacks.stopRequested && callbacks.stopRequested())
                        throw NativeStaticCancelled{};
                    const int vCol = slotMap.mechIndices[static_cast<std::size_t>(col)];
                    const double h = hasFlex ? 1e-7 : 1e-5;
                    motion::MotionStateDelta perturb;
                    perturb.setZero(n, &system);
                    perturb[vCol] = h;
                    const motion::MotionState xplus = X + perturb;
                    scatter(xplus);
                    plus.setZero();
                    system.LoadResidual_F(plus, 1.0);
                    if (includeConstraintCurvature) {
                        system.prepareStaticDescriptor();
                        system.ConstraintsLoadJacobians();
                        system.LoadResidual_CqL(plus, L, 1.0);
                    }
                    perturb[vCol] = -h;
                    const motion::MotionState xminus = X + perturb;
                    scatter(xminus);
                    minus.setZero();
                    system.LoadResidual_F(minus, 1.0);
                    if (includeConstraintCurvature) {
                        system.prepareStaticDescriptor();
                        system.ConstraintsLoadJacobians();
                        system.LoadResidual_CqL(minus, L, 1.0);
                    }
                    extractMech(plus, mechPlus);
                    extractMech(minus, mechMinus);
                    matrix.block(0, col, nMech, 1) = -(mechPlus - mechMinus) / (2.0 * h);
                }

                scatter(X);
                system.prepareStaticDescriptor();
                motion::MotionSparseMatrix cq;
                system.GetConstraintJacobianMatrix(&cq);
                if (cq.rows() != m || cq.cols() != n)
                    fail(QStringLiteral("静力约束矩阵尺寸与实际自由度不一致。"));
                const Eigen::MatrixXd cqDense(cq);
                Eigen::MatrixXd cqMech(m, nMech);
                for (int col = 0; col < nMech; ++col)
                    cqMech.col(col) = cqDense.col(slotMap.mechIndices[static_cast<std::size_t>(col)]);
                matrix.block(0, nMech, nMech, m) = -cqMech.transpose();
                matrix.block(nMech, 0, m, nMech) = cqMech;

                Eigen::VectorXd rhs(nMech + m);
                rhs.head(nMech) = mechForce;
                rhs.tail(m) = -constraints;

                Eigen::VectorXd rowScale = Eigen::VectorXd::Ones(nMech + m);
                Eigen::VectorXd columnScale = Eigen::VectorXd::Ones(nMech + m);
                if (hasFlex) {
                    for (int i = 0; i < nMech; ++i) {
                        const double s = 1.0 / std::sqrt(std::max(1.0, std::abs(matrix(i, i))));
                        rowScale[i] *= s;
                        columnScale[i] *= s;
                        matrix.row(i) *= s;
                        matrix.col(i) *= s;
                        rhs[i] *= s;
                    }
                    for (int pass = 0; pass < 6; ++pass) {
                        for (int row = 0; row < nMech + m; ++row) {
                            const double rmax = matrix.row(row).cwiseAbs().maxCoeff();
                            if (rmax > 1e-15) {
                                const double s = 1.0 / std::sqrt(rmax);
                                rowScale[row] *= s;
                                matrix.row(row) *= s;
                                rhs[row] *= s;
                            }
                        }
                        for (int column = 0; column < nMech + m; ++column) {
                            const double cmax = matrix.col(column).cwiseAbs().maxCoeff();
                            if (cmax > 1e-15) {
                                const double s = 1.0 / std::sqrt(cmax);
                                columnScale[column] *= s;
                                matrix.col(column) *= s;
                            }
                        }
                    }
                } else {
                    for (int row = 0; row < nMech + m; ++row) {
                        rowScale[row] = 1.0 / std::max(1.0, matrix.row(row).cwiseAbs().maxCoeff());
                        matrix.row(row) *= rowScale[row];
                        rhs[row] *= rowScale[row];
                    }
                    for (int column = 0; column < nMech + m; ++column) {
                        // 自由滑轮绕轴转动时，切线和约束在这一方向的导数均为零。
                        // 行归一化后，若整列已落入差分噪声范围，保持原尺度。
                        // 放大一个接近零的列会将轴向舍入误差误认为转动刚度。
                        const double colMax = matrix.col(column).cwiseAbs().maxCoeff();
                        const double roundoff = std::sqrt(std::numeric_limits<double>::epsilon());
                        if (column < nMech && !system.cables.pulleyCables.empty() && colMax <= roundoff)
                            continue;
                        columnScale[column] = 1.0 / std::max(1e-12, colMax);
                        matrix.col(column) *= columnScale[column];
                    }
                }

                const auto qr = matrix.completeOrthogonalDecomposition();
                const Eigen::VectorXd solution = qr.solve(rhs);
                const double linearError = (matrix * solution - rhs).cwiseAbs().maxCoeff();
                if (!solution.allFinite() || linearError > 1e-7 * std::max(1.0, rhs.cwiseAbs().maxCoeff()))
                    fail(QStringLiteral("静力平衡不存在或切线系统奇异：存在未平衡载荷的自由运动方向，请补充实际支承/弹性约束。"));
                const Eigen::VectorXd actual = solution.cwiseProduct(columnScale);
                for (int col = 0; col < nMech; ++col)
                    delta[slotMap.mechIndices[static_cast<std::size_t>(col)]] = actual[col];
                nextL = actual.tail(m);
            } else {
                motion::MotionSparseMatrix stiffness, cq;
                system.GetStiffnessMatrix(&stiffness);
                system.GetConstraintJacobianMatrix(&cq);
                if (stiffness.rows() != n || stiffness.cols() != n || cq.rows() != m || cq.cols() != n)
                    fail(QStringLiteral("静力有限元 K/Cq 矩阵尺寸与实际自由度不一致。"));
                std::vector<Eigen::Triplet<double>> coefficients;
                coefficients.reserve(stiffness.nonZeros() + 2 * cq.nonZeros());
                for (int row = 0; row < stiffness.outerSize(); ++row) {
                    for (motion::MotionSparseMatrix::InnerIterator it(stiffness, row); it; ++it) {
                        const int mr = slotMap.mechLookup[static_cast<std::size_t>(it.row())];
                        const int mc = slotMap.mechLookup[static_cast<std::size_t>(it.col())];
                        if (mr >= 0 && mc >= 0)
                            coefficients.emplace_back(mr, mc, it.value());
                    }
                }
                for (int row = 0; row < cq.outerSize(); ++row) {
                    for (motion::MotionSparseMatrix::InnerIterator it(cq, row); it; ++it) {
                        const int mc = slotMap.mechLookup[static_cast<std::size_t>(it.col())];
                        if (mc >= 0) {
                            coefficients.emplace_back(nMech + it.row(), mc, it.value());
                            coefficients.emplace_back(mc, nMech + it.row(), -it.value());
                        }
                    }
                }
                Eigen::SparseMatrix<double> matrix(nMech + m, nMech + m);
                matrix.setFromTriplets(coefficients.begin(), coefficients.end());
                Eigen::VectorXd rhs(nMech + m);
                Eigen::VectorXd rowScale = Eigen::VectorXd::Ones(nMech + m);
                Eigen::VectorXd columnScale = Eigen::VectorXd::Zero(nMech + m);
                rhs.head(nMech) = mechForce;
                rhs.tail(m) = -constraints;
                for (int column = 0; column < matrix.outerSize(); ++column)
                    for (Eigen::SparseMatrix<double>::InnerIterator it(matrix, column); it; ++it)
                        rowScale[it.row()] = std::max(rowScale[it.row()], std::abs(it.value()));
                rowScale = rowScale.cwiseInverse();
                rhs = rhs.cwiseProduct(rowScale);
                for (int column = 0; column < matrix.outerSize(); ++column) {
                    for (Eigen::SparseMatrix<double>::InnerIterator it(matrix, column); it; ++it) {
                        it.valueRef() *= rowScale[it.row()];
                        columnScale[it.col()] = std::max(columnScale[it.col()], std::abs(it.value()));
                    }
                }
                for (int column = 0; column < nMech + m; ++column)
                    columnScale[column] = 1.0 / std::max(1e-12, columnScale[column]);
                for (int column = 0; column < matrix.outerSize(); ++column)
                    for (Eigen::SparseMatrix<double>::InnerIterator it(matrix, column); it; ++it)
                        it.valueRef() *= columnScale[it.col()];
                matrix.makeCompressed();
                Eigen::SparseQR<Eigen::SparseMatrix<double>, Eigen::COLAMDOrdering<int>> solver;
                solver.compute(matrix);
                if (solver.info() != Eigen::Success)
                    fail(QStringLiteral("静力有限元稀疏切线分解失败，请检查支承/接口约束。"));
                const Eigen::VectorXd solution = solver.solve(rhs);
                if (solver.info() != Eigen::Success || !solution.allFinite() ||
                    (matrix * solution - rhs).cwiseAbs().maxCoeff() > 1e-7 * std::max(1.0, rhs.cwiseAbs().maxCoeff()))
                    fail(QStringLiteral("静力有限元切线不平衡：检查未约束刚体运动或缺少切线刚度的载荷。"));
                const Eigen::VectorXd actual = solution.cwiseProduct(columnScale);
                for (int col = 0; col < nMech; ++col)
                    delta[slotMap.mechIndices[static_cast<std::size_t>(col)]] = actual[col];
                nextL = actual.tail(m);
            }

            const double oldMerit = std::max(report.residual / tolerance, report.constraintResidual / constraintTolerance);
            const auto previousX = X;
            const auto previousL = L;
            bool accepted = false;
            for (int backtrack = 0; backtrack < 12; ++backtrack) {
                const double step = damping * std::pow(0.5, backtrack);
                motion::MotionStateDelta correction = delta * step;
                X = previousX + correction;
                L = previousL + (nextL - previousL) * step;
                scatter(X);
                evaluate();
                const double merit = std::max(report.residual / tolerance, report.constraintResidual / constraintTolerance);
                if (merit < oldMerit || merit <= 1.0) {
                    accepted = true;
                    break;
                }
            }
            if (!accepted) {
                fail(QStringLiteral("静力迭代没有降低实际平衡残差（t=%1 s，相对残差 %2，约束残差 %3）；没有输出伪收敛结果。")
                         .arg(evalTimeSec, 0, 'g', 8)
                         .arg(report.residual, 0, 'g', 10)
                         .arg(report.constraintResidual, 0, 'g', 10));
            }
            if (callbacks.progress && !warmStartMultipliers)
                callbacks.progress(0.1 * static_cast<double>(iteration + 1) / maxIterations);
        }
        fail(QStringLiteral("静力平衡在 t=%1 s 达到 %2 次迭代仍未收敛：相对力残差 %3（容差 %4），约束残差 %5（容差 %6）。")
                 .arg(evalTimeSec, 0, 'g', 8)
                 .arg(report.iterations)
                 .arg(report.residual, 0, 'g', 10)
                 .arg(tolerance, 0, 'g', 10)
                 .arg(report.constraintResidual, 0, 'g', 10)
                 .arg(constraintTolerance, 0, 'g', 10));
    }
};

void checkStationaryDrivesAtTime(const NativeMotionSystem& system, double timeSec, bool allowMovingPositionDrives)
{
    if (!system.sourceInput)
        return;
    for (const auto& entry : system.nativeMotors) {
        if (system.effortMotors.count(entry.first))
            continue;
        const auto definition = system.sourceInput->document.entity("drives", entry.first);
        const QString mode = definition.value("controlMode").toString();
        if (mode == QLatin1String("Velocity")) {
            bool hasPid = false;
            for (const auto& pid : system.controllers) {
                if (pid.driveId == entry.first) {
                    hasPid = true;
                    break;
                }
            }
            if (!hasPid) {
                const auto function = entry.second->GetMotorFunction();
                const double speed = function ? function->Get_y(timeSec) : 0.0;
                if (std::abs(speed) > 1e-8) {
                    fail(QStringLiteral("驱动 %1 在 t=%2 s 指定非零速度，不能作为静止平衡；请改用位置驱动、伺服闭环或动力学方案。")
                             .arg(entry.first)
                             .arg(timeSec, 0, 'g', 6));
                }
            }
        } else if (!allowMovingPositionDrives) {
            const auto function = entry.second->GetMotorFunction();
            const double speed = function ? function->Get_y_dx(timeSec) : 0.0;
            if (std::abs(speed) > 1e-8) {
                fail(QStringLiteral("驱动 %1 在 t=0 指定非零速度，不能作为静止平衡；请让初始速度为零或使用准静态/动力学方案。")
                         .arg(entry.first));
            }
        }
    }
    for (const auto& link : system.Get_linklist()) {
        const auto name = QString::fromStdString(link->GetNameString());
        if (!name.startsWith(QLatin1String("BD_")))
            continue;
        bool idValid = false;
        const int id = name.mid(3).toInt(&idValid);
        if (!idValid)
            continue;
        const auto row = system.sourceInput->document.entity("bodyDrives", id);
        if (row.isEmpty())
            continue;
        const auto mode = row.value("bodyDriveMode").toString();
        bool moving = false;
        if (const auto pose = std::dynamic_pointer_cast<motion::MotionLinkMotionImposed>(link)) {
            if (!allowMovingPositionDrives) {
                moving = pose->GetPositionFunction()->Get_p_ds(timeSec).Length() > 1e-8 ||
                         pose->GetRotationFunction()->Get_w_loc(timeSec).Length() > 1e-8;
            }
        } else if (const auto motor = std::dynamic_pointer_cast<motion::MotionLinkMotor>(link)) {
            const auto function = motor->GetMotorFunction();
            if (mode.endsWith(QLatin1String("Speed"))) {
                moving = std::abs(function->Get_y(timeSec)) > 1e-8;
            } else if (!allowMovingPositionDrives) {
                moving = std::abs(function->Get_y_dx(timeSec)) > 1e-8;
            }
        }
        if (moving) {
            fail(QStringLiteral("运动体驱动 %1 在 t=%2 s 指定非零速度，不能作为静止平衡。")
                     .arg(id)
                     .arg(timeSec, 0, 'g', 6));
        }
    }
}

void recordQuasiStaticPidStep(NativeMotionSystem& system, double timeSec)
{
    for (auto& rt : system.controllers) {
        const auto target = evaluatePidTarget(rt, timeSec);
        const double fb = evaluatePidFeedback(rt, system);
        if (!rt.sensor.isEmpty() && rt.sensor.value("sensorType").toString() == QLatin1String("Angle") && rt.sensor.value("variable")!="SwingAngle") {
            rt.unwrappedAngle = fb / std::max(1e-9, rt.definition.value("feedbackSign").toDouble(1.0));
            rt.hasAngle = true;
        }
        const double err = target.first - fb;
        double applied = 0.0;
        if (rt.effort && rt.setpoint) {
            const double requested = rt.setpoint->Get_y(timeSec);
            applied = limitNativeEffort(*rt.effort, requested);
        }
        rt.lastFeedback = fb;
        rt.lastTime = timeSec;
        rt.hasSample = true;
        rt.history.push_back({timeSec, target.first, fb, err, applied});
    }
}

} // namespace

QString NativeStaticReport::description() const
{
    return QStringLiteral("静力平衡已通过实际残差检查：%1 次 Newton 迭代，相对力/力矩平衡残差 %2，约束残差 %3；以零机械速度求平衡，保留原网格参考构形及弹性预载。")
        .arg(iterations)
        .arg(residual, 0, 'g', 10)
        .arg(constraintResidual, 0, 'g', 10);
}

QString NativeQuasiStaticReport::description() const
{
    return QStringLiteral("准静态序列分析完成：共 %1 个平衡步（累计 %2 次 Newton 迭代，单步峰值 %3 次），全程最大相对力残差 %4，最大约束残差 %5。")
        .arg(stepCount)
        .arg(totalIterations)
        .arg(maxStepIterations)
        .arg(maxForceResidual, 0, 'g', 8)
        .arg(maxConstraintResidual, 0, 'g', 8);
}

NativeStaticReport equilibrateNativeMotionAtTime(NativeMotionSystem& system,
                                                 const QJsonObject& scenario,
                                                 double timeSec,
                                                 const SolverCallbacks& callbacks,
                                                 bool allowMovingPositionDrives)
{
    checkStationaryDrivesAtTime(system, timeSec, allowMovingPositionDrives);
    for (const auto& link : system.Get_linklist()) {
        if (const auto spring = std::dynamic_pointer_cast<motion::MotionLinkTSDA>(link))
            spring->IsStiff(true);
        else if (const auto rotSpring = std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link))
            rotSpring->IsStiff(true);
        else if (const auto lock = std::dynamic_pointer_cast<motion::MotionLinkLock>(link))
            lock->SetStiffLimits(true);
    }
    const auto savedSolver = system.GetSolver();
    struct RestoreSolver {
        NativeMotionSystem& system;
        std::shared_ptr<motion::MotionSolver> solver;
        bool stiffContact;
        ~RestoreSolver()
        {
            system.SetSolver(solver);
            system.SetStiffContact(stiffContact);
        }
    } restore{system, savedSolver, system.GetStiffContact()};

    system.SetSolverType(motion::MotionSolver::Type::SPARSE_QR);
    system.SetStiffContact(true);
    CheckedStaticAnalysis analysis(system, scenario, callbacks, timeSec, allowMovingPositionDrives);
    system.DoStaticAnalysis(analysis);
    return analysis.report;
}

NativeStaticReport equilibrateNativeMotion(NativeMotionSystem& system,
                                           const QJsonObject& scenario,
                                           const SolverCallbacks& callbacks)
{
    return equilibrateNativeMotionAtTime(system, scenario, 0.0, callbacks, false);
}

NativeQuasiStaticReport solveQuasiStaticNativeMotion(NativeMotionSystem& system,
                                                     const QJsonObject& scenario,
                                                     double durationSec,
                                                     double stepSizeSec,
                                                     const SolverCallbacks& callbacks,
                                                     const std::function<void(double, int)>& onStepAccepted)
{
    if (!std::isfinite(durationSec) || durationSec <= 0.0)
        fail(QStringLiteral("准静态分析总时间必须为正有限数。"));
    if (!std::isfinite(stepSizeSec) || stepSizeSec <= 0.0)
        fail(QStringLiteral("准静态分析步长必须为正有限数。"));

    for (const auto& link : system.Get_linklist()) {
        if (const auto spring = std::dynamic_pointer_cast<motion::MotionLinkTSDA>(link))
            spring->IsStiff(true);
        else if (const auto rotSpring = std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link))
            rotSpring->IsStiff(true);
        else if (const auto lock = std::dynamic_pointer_cast<motion::MotionLinkLock>(link))
            lock->SetStiffLimits(true);
    }

    // 准静态各步以平衡反力和零加速度记录。禁止记录器重新求动力学初加速度，
    // 否则非零斜率的位置指令会与平衡态的零速度发生冲突。
    system.markAccelerationReadyForRecord();

    for (auto& rt : system.controllers) {
        rt.history.clear();
        rt.hasSample = false;
        rt.hasAngle = false;
        rt.integral = 0.0;
    }

    const auto savedSolver = system.GetSolver();
    struct RestoreSolver {
        NativeMotionSystem& system;
        std::shared_ptr<motion::MotionSolver> solver;
        bool stiffContact;
        ~RestoreSolver()
        {
            system.SetSolver(solver);
            system.SetStiffContact(stiffContact);
        }
    } restore{system, savedSolver, system.GetStiffContact()};

    system.SetSolverType(motion::MotionSolver::Type::SPARSE_QR);
    system.SetStiffContact(true);

    const double rawSteps = durationSec / stepSizeSec;
    const int numSteps = std::max(
        1, static_cast<int>(std::ceil(rawSteps - 32.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, rawSteps))));

    NativeQuasiStaticReport qsReport;
    Eigen::VectorXd prevMultipliers;
    bool hasWarmMultipliers = false;
    double lastTime = -1.0;

    motion::MotionStateDelta zeroAcc;
    zeroAcc.setZero(system.GetNcoords_v(), &system);

    for (int stepIdx = 0; stepIdx <= numSteps; ++stepIdx) {
        if (callbacks.stopRequested && callbacks.stopRequested())
            throw NativeStaticCancelled{};

        double t = (stepIdx == numSteps) ? durationSec : std::min(durationSec, stepIdx * stepSizeSec);
        if (stepIdx > 0 && t <= lastTime)
            continue;

        checkStationaryDrivesAtTime(system, t, true);

        // Advance system time to t while preserving previous step's pose & 1D state warm start
        {
            motion::MotionState curX(system.GetNcoords_x(), &system);
            motion::MotionStateDelta curV(system.GetNcoords_v(), &system);
            curX.setZero(system.GetNcoords_x(), &system);
            curV.setZero(system.GetNcoords_v(), &system);
            double prevT = 0.0;
            system.StateGather(curX, curV, prevT);
            system.StateScatter(curX, curV, t, true);
            if (stepIdx > 0 && system.projectPositions) {
                try {
                    system.projectAcceptedPositions(true);
                } catch (...) {
                    system.StateScatter(curX, curV, t, true);
                }
            }
        }

        CheckedStaticAnalysis stepAnalysis(system, scenario, callbacks, t, true, hasWarmMultipliers, prevMultipliers);
        system.DoStaticAnalysis(stepAnalysis);

        prevMultipliers = stepAnalysis.convergedMultipliers;
        hasWarmMultipliers = (prevMultipliers.size() == system.GetNconstr());

        // Re-scatter final converged state & zero acceleration at exact time t before recording
        {
            motion::MotionState convX(system.GetNcoords_x(), &system);
            motion::MotionStateDelta convV(system.GetNcoords_v(), &system);
            convX.setZero(system.GetNcoords_x(), &system);
            convV.setZero(system.GetNcoords_v(), &system);
            double dummyT = t;
            system.StateGather(convX, convV, dummyT);
            system.StateScatter(convX, convV, t, true);
            system.StateScatterReactions(prevMultipliers);
            system.StateScatterAcceleration(zeroAcc);
            system.markAccelerationReadyForRecord();
        }

        recordQuasiStaticPidStep(system, t);

        ++qsReport.stepCount;
        qsReport.totalIterations += stepAnalysis.report.iterations;
        qsReport.maxStepIterations = std::max(qsReport.maxStepIterations, stepAnalysis.report.iterations);
        qsReport.maxForceResidual = std::max(qsReport.maxForceResidual, stepAnalysis.report.residual);
        qsReport.maxConstraintResidual = std::max(qsReport.maxConstraintResidual, stepAnalysis.report.constraintResidual);
        lastTime = t;

        if (onStepAccepted)
            onStepAccepted(t, stepIdx);
        if (callbacks.progress)
            callbacks.progress(std::clamp(static_cast<double>(stepIdx + 1) / static_cast<double>(numSteps + 1), 0.0, 1.0));
    }

    return qsReport;
}

} // namespace MotionOcc
