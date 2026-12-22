#pragma execution_character_set("utf-8")

#include "MotionLinearizationEngine.h"
#include "NativeMotionRuntime.h"
#include "NativeMotionStatics.h"

#include "motion/functions/Function_Const.h"
#include "motion/functions/Function_Expr.h"
#include "motion/functions/Function_Table.h"
#include "motion/modal/ModalAssembly.h"
#include "motion/modal/StateSpaceAnalysis.h"
#include "motion/physics/ElectricDrive.h"
#include "motion/physics/ElectricMotor.h"
#include "motion/physics/FlexBodyAuxRef.h"
#include "motion/physics/HydraulicCircuit.h"
#include "motion/physics/HydraulicCylinder.h"
#include "motion/physics/HydraulicMotor.h"
#include "motion/physics/IntegratedActuators.h"
#include "motion/physics/Link.h"
#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorRotation.h"

#include <Eigen/Eigenvalues>
#include <Eigen/LU>
#include <Eigen/QR>
#include <Eigen/SVD>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRpmToRadS = kTwoPi / 60.0;

[[noreturn]] void fail(const QString& text)
{
    throw std::runtime_error(text.toStdString());
}

motion::MotionVector<> jsonVec3(const QJsonValue& value, motion::MotionVector<> fallback = motion::VNULL)
{
    if (value.isUndefined() || value.isNull())
        return fallback;
    if (value.isArray()) {
        const auto a = value.toArray();
        if (a.size() >= 3)
            return motion::MotionVector<>(a[0].toDouble(), a[1].toDouble(), a[2].toDouble());
        return fallback;
    }
    const auto o = value.toObject();
    return motion::MotionVector<>(o.value("x").toDouble(fallback.x()),
                                  o.value("y").toDouble(fallback.y()),
                                  o.value("z").toDouble(fallback.z()));
}

class PerturbableFunction final : public motion::MotionFunction {
public:
    PerturbableFunction(std::shared_ptr<motion::MotionFunction> baseFn, double fallbackConst = 0.0)
        : m_base(std::move(baseFn))
        , m_const(fallbackConst)
    {}

    PerturbableFunction* Clone() const override { return new PerturbableFunction(*this); }
    FunctionType Get_Type() const override { return FUNCT_CUSTOM; }

    double Get_y(double time) const override
    {
        const double baseVal = m_base ? m_base->Get_y(time) : m_const;
        return baseVal + (m_delta ? *m_delta : 0.0);
    }

    double Get_y_dx(double time) const override
    {
        return m_base ? m_base->Get_y_dx(time) : 0.0;
    }

    std::shared_ptr<double> deltaHandle() const { return m_delta; }

private:
    std::shared_ptr<motion::MotionFunction> m_base;
    double m_const = 0.0;
    std::shared_ptr<double> m_delta = std::make_shared<double>(0.0);
};

std::shared_ptr<motion::MotionFunction> buildBaseFunction(const QJsonObject& row,
                                                          const char* exprKey,
                                                          const char* tableXKey,
                                                          const char* tableYKey,
                                                          const QString& fallbackExpr,
                                                          double& outConstVal)
{
    std::vector<double> tx, ty;
    if (tableXKey && tableYKey) {
        for (const auto& v : row.value(QLatin1String(tableXKey)).toArray())
            tx.push_back(v.toDouble());
        for (const auto& v : row.value(QLatin1String(tableYKey)).toArray())
            ty.push_back(v.toDouble());
    }
    if (!tx.empty() && tx.size() == ty.size()) {
        auto table = std::make_shared<motion::MotionFunction_Table>(tx, ty);
        if (table->IsValid()) {
            outConstVal = ty.front();
            return table;
        }
    }
    QString expr = exprKey ? row.value(QLatin1String(exprKey)).toString(fallbackExpr).trimmed() : fallbackExpr;
    if (expr.isEmpty())
        expr = fallbackExpr;
    bool isNum = false;
    const double numVal = expr.toDouble(&isNum);
    if (isNum && std::isfinite(numVal)) {
        outConstVal = numVal;
        return std::make_shared<motion::MotionFunction_Const>(numVal);
    }
    outConstVal = fallbackExpr.toDouble();
    auto fn = std::make_shared<motion::MotionFunction_Expr>(expr.toStdString());
    if (!fn->IsValid())
        return std::make_shared<motion::MotionFunction_Const>(outConstVal);
    return fn;
}

QString entityDisplayName(const NativeMotionDocument& doc, const QString& collection, int id, const QString& fallbackPrefix)
{
    const auto obj = doc.entity(collection, id);
    const QString raw = obj.value("name").toString().trimmed();
    if (!raw.isEmpty())
        return raw;
    return QStringLiteral("%1%2").arg(fallbackPrefix).arg(id);
}

QString sanitizeMatlabIdentifier(const QString& text, const QString& fallback)
{
    QString out;
    out.reserve(text.size() + 4);
    for (QChar ch : text) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
            (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
            ch == QLatin1Char('_')) {
            out.append(ch);
        } else if (!out.endsWith(QLatin1Char('_'))) {
            out.append(QLatin1Char('_'));
        }
    }
    while (out.startsWith(QLatin1Char('_')))
        out.remove(0, 1);
    while (out.endsWith(QLatin1Char('_')))
        out.chop(1);
    if (out.isEmpty() || (out[0] >= QLatin1Char('0') && out[0] <= QLatin1Char('9')))
        out = fallback + (out.isEmpty() ? QString() : (QLatin1String("_") + out));
    return out.left(60);
}

QString escapeMatlabSingleQuoted(const QString& text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
    return escaped;
}

QString escapeCsvCell(const QString& text)
{
    if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"')) || text.contains(QLatin1Char('\n'))) {
        QString escaped = text;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QStringLiteral("\"%1\"").arg(escaped);
    }
    return text;
}

QString inferSensorUnit(const QJsonObject& sensorDef, const NativeMotionDocument& doc)
{
    const QString st = sensorDef.value("sensorType").toString();
    if (st == QLatin1String("Angle"))
        return QStringLiteral("°");
    if (st == QLatin1String("Distance"))
        return QStringLiteral("mm");
    const QString var = sensorDef.value("variable").toString();
    if (st == QLatin1String("JointReaction"))
        return var.contains(QLatin1String("Torque")) ? QStringLiteral("N·mm") : QStringLiteral("N");
    if (st == QLatin1String("DriveActuation")) {
        const auto drv = doc.entity("drives", sensorDef.value("targetDriveId").toInt(-1));
        const bool rot = drv.value("motionType").toString() == QLatin1String("Rotation");
        if (var.contains(QLatin1String("Force")))
            return QStringLiteral("N");
        if (var.contains(QLatin1String("Torque")))
            return QStringLiteral("N·mm");
        return rot ? QStringLiteral("°") : QStringLiteral("mm");
    }
    if (var.startsWith(QLatin1String("AngularAcceleration")))
        return QStringLiteral("°/s²");
    if (var.startsWith(QLatin1String("AngularVelocity")))
        return QStringLiteral("°/s");
    if (var == QLatin1String("Rotation"))
        return QStringLiteral("°");
    if (var.contains(QLatin1String("Acceleration")))
        return QStringLiteral("mm/s²");
    if (var.contains(QLatin1String("Velocity")))
        return QStringLiteral("mm/s");
    return QStringLiteral("mm");
}

struct ActiveFirstOrderSlot {
    int velocityIndex = -1;
    QString name;
    QString unit;
    double perturbationScale = 1.0;
};

struct InputHook {
    LinearizationChannelSpec spec;
    std::shared_ptr<double> functionDelta;
    double nominalValue = 0.0;
    double unitScale = 1.0; // e.g. deg->rad for rotary position/speed motors if needed
    int controllerVectorIdx = -1;
    // Direct generalized force wrench (for vectorForces / scalarForces / scalarTorques)
    bool isDirectLoad = false;
    QJsonObject loadDef;
};

std::pair<double, double> evalPidTargetWithDelta(const NativePidRuntime& rt, double t, double deltaCmd)
{
    double baseVal = rt.definition.value("targetValue").toDouble();
    double baseRate = 0.0;
    if (!rt.trajectory.isEmpty()) {
        const auto& o = rt.trajectory;
        if (o.value("inputType").toString() == QLatin1String("CustomCurve")) {
            const auto pts = o.value("curvePoints").toArray();
            if (!pts.isEmpty()) {
                const auto readPt = [](const QJsonValue& p) {
                    const auto a = p.toArray();
                    return std::pair<double, double>{a.size() > 0 ? a[0].toDouble() : 0.0,
                                                     a.size() > 1 ? a[1].toDouble() : 0.0};
                };
                auto prev = readPt(pts[0]);
                baseVal = prev.second;
                if (t > prev.first) {
                    for (int i = 1; i < pts.size(); ++i) {
                        const auto nxt = readPt(pts[i]);
                        if (t < nxt.first && nxt.first > prev.first) {
                            baseRate = (nxt.second - prev.second) / (nxt.first - prev.first);
                            baseVal = prev.second + (t - prev.first) * baseRate;
                            break;
                        }
                        prev = nxt;
                        baseVal = prev.second;
                    }
                }
            }
        } else {
            const double first = o.value("timeStart").toDouble(0.0);
            const double last = o.value("timeEnd").toDouble(1.0);
            const double x = std::clamp(t, std::min(first, last), std::max(first, last));
            baseVal = 0.0;
            baseRate = 0.0;
            double power = 1.0;
            const auto coeffs = o.value("polyCoeffs").toArray();
            for (int i = 0; i < coeffs.size(); ++i) {
                const double c = coeffs[i].toDouble();
                baseVal += c * power;
                if (i > 0)
                    baseRate += i * c * std::pow(x, i - 1);
                power *= x;
            }
            if (t <= first || t >= last)
                baseRate = 0.0;
        }
    }
    return {baseVal + deltaCmd, baseRate};
}

void buildSensorStateSnapshots(NativeMotionSystem& system,
                               const NativeMotionDocument& doc,
                               std::map<int, motion::state_kinematic>& outBodies,
                               std::map<int, motion::joint_result>& outJoints,
                               std::map<int, motion::motion_result>& outDrives)
{
    outBodies.clear();
    outJoints.clear();
    outDrives.clear();

    const auto fillVec = [](motion::MotionVec3& dst, const motion::MotionVector<>& v) {
        dst = {v.x(), v.y(), v.z()};
    };

    for (const auto& kv : system.nativeBodies) {
        if (!kv.second)
            continue;
        motion::state_kinematic s{};
        fillVec(s.pos, kv.second->GetPos());
        fillVec(s.vel, kv.second->GetPos_dt());
        fillVec(s.acc, kv.second->GetPos_dtdt());
        s.rpos = kv.second->GetRot();
        fillVec(s.rvel, kv.second->GetWvel_par());
        fillVec(s.racc, kv.second->GetWacc_par());
        outBodies.emplace(kv.first, s);
    }

    const auto findMarker = [&](const std::string& mId) -> std::shared_ptr<motion::MotionMarker> {
        auto mk = system.SearchMarker(mId.c_str());
        if (!mk) {
            for (const auto& b : system.nativeBodies)
                for (const auto& cand : b.second->GetMarkerList())
                    if (cand->GetNameString() == mId)
                        return cand;
        }
        return mk;
    };

    for (const auto& kv : system.nativeJoints) {
        bool numOk = false;
        const int jid = QString::fromStdString(kv.first).toInt(&numOk);
        if (!numOk || !system.joints_map.count(kv.first))
            continue;
        const auto& jdef = system.joints_map.at(kv.first);
        const auto ma = findMarker(jdef->marker_I);
        const auto mb = findMarker(jdef->marker_J);
        if (!ma || !mb)
            continue;
        motion::joint_result jr{};
        jr.time = system.GetMotionTime();
        jr.marker_I = jdef->marker_I;
        jr.marker_J = jdef->marker_J;
        system.FillKinematicsFromMarker(ma.get(), jr.node_I);
        system.FillKinematicsFromMarker(mb.get(), jr.node_J);
        if (const auto link = std::dynamic_pointer_cast<motion::MotionLink>(kv.second)) {
            const auto rot = link->GetLinkAbsoluteCoords().rot;
            const auto rf = rot.Rotate(link->Get_react_force());
            const auto rt = rot.Rotate(link->Get_react_torque());
            jr.reaction_force = {rf.x(), rf.y(), rf.z()};
            jr.reaction_torque = {rt.x(), rt.y(), rt.z()};
        }
        outJoints.emplace(jid, jr);
    }

    for (const auto& kv : system.nativeMotors) {
        const int did = kv.first;
        const auto drvObj = doc.entity("drives", did);
        const bool angular = drvObj.value("motionType").toString() == QLatin1String("Rotation");
        const double scale = angular ? kRadToDeg : 1.0;
        motion::motion_result mr{};
        mr.time = system.GetMotionTime();
        if (const auto rotM = std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(kv.second)) {
            mr.imposed_value = rotM->GetMotorRot() * scale;
            mr.imposed_speed = rotM->GetMotorRot_dt() * scale;
            mr.imposed_acc = rotM->GetMotorRot_dtdt() * scale;
            const auto rot = rotM->GetLinkAbsoluteCoords().rot;
            const auto rf = rot.Rotate(rotM->Get_react_force());
            const auto rt = rot.Rotate(rotM->Get_react_torque());
            mr.reaction_force = {rf.x(), rf.y(), rf.z()};
            mr.reaction_torque = {rt.x(), rt.y(), rt.z()};
            mr.actuation_torque = {rt.x(), rt.y(), rt.z()};
        } else if (const auto linM = std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(kv.second)) {
            mr.imposed_value = linM->GetMotorPos();
            mr.imposed_speed = linM->GetMotorPos_dt();
            mr.imposed_acc = linM->GetMotorPos_dtdt();
            const auto rot = linM->GetLinkAbsoluteCoords().rot;
            const auto rf = rot.Rotate(linM->Get_react_force());
            const auto rt = rot.Rotate(linM->Get_react_torque());
            mr.reaction_force = {rf.x(), rf.y(), rf.z()};
            mr.reaction_torque = {rt.x(), rt.y(), rt.z()};
            mr.actuation_force = {rf.x(), rf.y(), rf.z()};
        }
        outDrives.emplace(did, mr);
    }
}

std::pair<double, double> evalEffortPidInstantaneous(const NativePidRuntime& rt,
                                                     NativeMotionSystem& system,
                                                     const NativeMotionDocument& doc,
                                                     const std::map<int, motion::state_kinematic>& bodyStates,
                                                     double integralVal,
                                                     double timeSec,
                                                     double deltaTarget)
{
    const auto target = evalPidTargetWithDelta(rt, timeSec, deltaTarget);
    double fb = 0.0;
    double fbRate = 0.0;
    const double sign = rt.definition.value("feedbackSign").toDouble(1.0);
    if (!rt.sensor.isEmpty()) {
        const auto sample = evaluateNativeSensor(rt.sensor, bodyStates);
        const auto comp = rt.sensor.value("componentMode").toString("Magnitude");
        if (sample.size() == 1)
            fb = sample.front();
        else if (sample.size() >= 3) {
            if (comp == QLatin1String("X"))
                fb = sample[0];
            else if (comp == QLatin1String("Y"))
                fb = sample[1];
            else if (comp == QLatin1String("Z"))
                fb = sample[2];
            else
                fb = std::hypot(sample[0], std::hypot(sample[1], sample[2]));
        }
        if (rt.sensor.value("sensorType").toString() == QLatin1String("Angle") && rt.sensor.value("variable")!="SwingAngle") {
            const int bodyA = rt.sensor.value("bodyAId").toInt(-1);
            const int bodyB = rt.sensor.value("bodyBId").toInt(-1);
            const auto axisDir = jsonVec3(rt.sensor.value("axisDirection"), motion::VECT_Z).GetNormalized();
            motion::MotionVector<> wA = motion::VNULL, wB = motion::VNULL;
            if (bodyStates.count(bodyA)) {
                const auto& r = bodyStates.at(bodyA).rvel;
                wA = motion::MotionVector<>(r.x, r.y, r.z);
            }
            if (bodyStates.count(bodyB)) {
                const auto& r = bodyStates.at(bodyB).rvel;
                wB = motion::MotionVector<>(r.x, r.y, r.z);
            }
            fbRate = axisDir.Dot(wA - wB) * kRadToDeg;
        }
    } else if (const auto rotM = std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(rt.motor)) {
        const bool isVel = rt.definition.value("feedbackType").toString() == QLatin1String("Velocity");
        fb = (isVel ? rotM->GetMotorRot_dt() : rotM->GetMotorRot()) * kRadToDeg;
        fbRate = isVel ? 0.0 : (rotM->GetMotorRot_dt() * kRadToDeg);
    } else if (const auto linM = std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(rt.motor)) {
        const bool isVel = rt.definition.value("feedbackType").toString() == QLatin1String("Velocity");
        fb = isVel ? linM->GetMotorPos_dt() : linM->GetMotorPos();
        fbRate = isVel ? 0.0 : linM->GetMotorPos_dt();
    }
    (void)doc;
    fb *= sign;
    fbRate *= sign;

    const double err = target.first - fb;
    const double kp = rt.definition.value("kp").toDouble(1.0);
    const double ki = rt.definition.value("ki").toDouble(0.0);
    const double kd = rt.definition.value("kd").toDouble(0.0);
    const double limit = rt.definition.value("outputLimit").toDouble(0.0);

    double raw = kp * err + ki * integralVal + kd * (target.second - fbRate);
    if (limit > 0.0)
        raw = std::clamp(raw, -limit, limit);
    const double requested = raw * sign;
    return {requested, err};
}

double findSolvedChannelScalar(const RigidResult& res,
                               const QString& sourceType,
                               int sourceId,
                               const QString& variable,
                               int frameIdx,
                               double fallback)
{
    for (const auto& ch : res.channels) {
        if (ch.sourceType == sourceType && ch.sourceId == sourceId && ch.variable == variable && ch.components >= 1) {
            const std::size_t idx = static_cast<std::size_t>(frameIdx) * static_cast<std::size_t>(ch.components);
            if (idx < ch.values.size() && std::isfinite(ch.values[idx]))
                return ch.values[idx];
        }
    }
    return fallback;
}

void reconstructStateFromSolvedFrame(NativeMotionSystem& system,
                                     const NativeMotionInput& input,
                                     const RigidResult& solvedResult,
                                     int frameIdx,
                                     motion::MotionState& outX,
                                     motion::MotionStateDelta& outV,
                                     std::vector<double>& outPidIntegrals)
{
    const auto& frame = solvedResult.frames.at(static_cast<std::size_t>(frameIdx));
    const double t = frame.seconds;

    // 1. Rigid body poses and velocities
    for (const auto& bs : frame.bodies) {
        auto it = system.nativeBodies.find(bs.bodyId);
        if (it == system.nativeBodies.end() || !it->second)
            continue;
        auto& body = *it->second;
        body.SetPos(motion::MotionVector<>(bs.positionMm[0], bs.positionMm[1], bs.positionMm[2]));
        motion::MotionQuaternion<> q(bs.rotation[0], bs.rotation[1], bs.rotation[2], bs.rotation[3]);
        if (q.Length() > 1e-12)
            q.Normalize();
        else
            q = motion::QUNIT;
        body.SetRot(q);
        body.SetPos_dt(motion::MotionVector<>(bs.velocityMmS[0], bs.velocityMmS[1], bs.velocityMmS[2]));
        body.SetWvel_par(motion::MotionVector<>(bs.angularVelocityDegS[0] * kDegToRad,
                                                bs.angularVelocityDegS[1] * kDegToRad,
                                                bs.angularVelocityDegS[2] * kDegToRad));
    }

    outX.setZero(system.GetNcoords_x(), &system);
    outV.setZero(system.GetNcoords_v(), &system);
    double dummyT = t;
    system.StateGather(outX, outV, dummyT);

    // 2. Reconstruct 1D actuator/network states from recorded channels
    for (const auto& kv : system.ehaActuators) {
        if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
            continue;
        const int id = kv.first;
        auto& eha = *kv.second->actuator;
        const int off = static_cast<int>(eha.GetOffset_w());
        if (off < 0 || off + 4 > outV.size())
            continue;
        const double pa = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), id, QStringLiteral("PressureA"), frameIdx, eha.GetPressureAMPa());
        const double pb = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), id, QStringLiteral("PressureB"), frameIdx, eha.GetPressureBMPa());
        const double rpm = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), id, QStringLiteral("PumpSpeed"), frameIdx, 0.0);
        const double vTerm = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), id, QStringLiteral("Voltage"), frameIdx, 0.0);
        const double omegaP = rpm * kRpmToRadS;
        double vInt = 0.0;
        if (eha.GetControlMode() != motion::MotionElectroHydraulicActuator::ControlMode::ExternalInverter) {
            vInt = vTerm - eha.GetBackEmfConstantVsPerRad() * omegaP;
        }
        motion::MotionVectorDynamic<> st(4);
        st << pa, pb, omegaP, vInt;
        eha.SetStates(st);
        for (int k = 0; k < 4; ++k)
            outV[off + k] = st(k);
    }

    for (const auto& kv : system.emaActuators) {
        if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
            continue;
        const int id = kv.first;
        auto& ema = *kv.second->actuator;
        const int off = static_cast<int>(ema.GetOffset_w());
        if (off < 0 || off + 2 > outV.size())
            continue;
        const double ia = findSolvedChannelScalar(solvedResult, QStringLiteral("emaActuators"), id, QStringLiteral("Current"), frameIdx, ema.GetCurrentA());
        const double iInt = (ema.GetControlMode() == motion::MotionElectroMechanicalActuator::ControlMode::ExternalInverter) ? 0.0 : ia;
        motion::MotionVectorDynamic<> st(2);
        st << ia, iInt;
        ema.SetStates(st);
        outV[off] = ia;
        outV[off + 1] = iInt;
    }

    for (const auto& kv : system.electricMotors) {
        if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
            continue;
        const int id = kv.first;
        auto& em = *kv.second->motor;
        const int off = static_cast<int>(em.GetOffset_w());
        if (off < 0 || off + 2 > outV.size())
            continue;
        const double ia = findSolvedChannelScalar(solvedResult, QStringLiteral("electricMotors"), id, QStringLiteral("Current"), frameIdx, em.GetCurrentA());
        const double iInt = (em.GetControlMode() == motion::MotionElectricMotor::ControlMode::ExternalInverter) ? 0.0 : ia;
        motion::MotionVectorDynamic<> st(2);
        st << ia, iInt;
        em.SetStates(st);
        outV[off] = ia;
        outV[off + 1] = iInt;
    }

    for (const auto& kv : system.hydraulicCylinders) {
        if (!kv.second || !kv.second->cylinder || !kv.second->cylinder->IsActive())
            continue;
        const int id = kv.first;
        auto& cyl = *kv.second->cylinder;
        const int off = static_cast<int>(cyl.GetOffset_w());
        if (off < 0 || off + 2 > outV.size())
            continue;
        const double pa = findSolvedChannelScalar(solvedResult, QStringLiteral("hydraulicCylinders"), id, QStringLiteral("PressureA"), frameIdx, cyl.GetPressureAMPa());
        const double pb = findSolvedChannelScalar(solvedResult, QStringLiteral("hydraulicCylinders"), id, QStringLiteral("PressureB"), frameIdx, cyl.GetPressureBMPa());
        motion::MotionVectorDynamic<> st(2);
        st << pa, pb;
        cyl.SetStates(st);
        outV[off] = pa;
        outV[off + 1] = pb;
    }

    for (const auto& kv : system.hydraulicMotors) {
        if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
            continue;
        const int id = kv.first;
        auto& mot = *kv.second->motor;
        const int off = static_cast<int>(mot.GetOffset_w());
        if (off < 0 || off + 2 > outV.size())
            continue;
        const double pa = findSolvedChannelScalar(solvedResult, QStringLiteral("hydraulicMotors"), id, QStringLiteral("PressureA"), frameIdx, mot.GetPressureAMPa());
        const double pb = findSolvedChannelScalar(solvedResult, QStringLiteral("hydraulicMotors"), id, QStringLiteral("PressureB"), frameIdx, mot.GetPressureBMPa());
        motion::MotionVectorDynamic<> st(2);
        st << pa, pb;
        mot.SetStates(st);
        outV[off] = pa;
        outV[off + 1] = pb;
    }

    if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
        const int netOff = static_cast<int>(system.electricDrive->network->GetOffset_w());
        const int netDof = static_cast<int>(system.electricDrive->network->GetDOF_w());
        int localIdx = 0;
        for (const auto& sv : input.document.collection("powerSupplies")) {
            const auto sObj = sv.toObject();
            if (!sObj.value("enabled").toBool(true))
                continue;
            const int sid = sObj.value("id").toInt();
            if (netOff >= 0 && localIdx < netDof && (netOff + localIdx) < outV.size()) {
                outV[netOff + localIdx] = findSolvedChannelScalar(
                    solvedResult, QStringLiteral("powerSupplies"), sid, QStringLiteral("BusVoltage"), frameIdx, sObj.value("nominalVoltage").toDouble(270.0));
            }
            ++localIdx;
        }
        for (const auto& iv : input.document.collection("inverters")) {
            const auto iObj = iv.toObject();
            if (!iObj.value("enabled").toBool(true))
                continue;
            const QString mode = iObj.value("controlMode").toString("SpeedClosedLoop");
            const double ki = iObj.value("kiSpeed").toDouble(2.5);
            if ((mode == QLatin1String("SpeedClosedLoop") || mode == QLatin1String("PositionClosedLoop")) && ki > 0.0) {
                const int iid = iObj.value("id").toInt();
                if (netOff >= 0 && localIdx < netDof && (netOff + localIdx) < outV.size()) {
                    const double vout = findSolvedChannelScalar(solvedResult, QStringLiteral("inverters"), iid, QStringLiteral("OutputVoltage"), frameIdx, 0.0);
                    const double iph = findSolvedChannelScalar(solvedResult, QStringLiteral("inverters"), iid, QStringLiteral("PhaseCurrent"), frameIdx, 0.0);
                    // Determine whether this inverter drives EHA (voltage integral) or Motor/EMA (current integral)
                    bool drivesEha = false;
                    double backEmf = 0.0;
                    double spdErrRpm = 0.0;
                    for (const auto& ehaKv : system.ehaActuators) {
                        if (ehaKv.second && ehaKv.second->definition.value("inverterId").toInt(-1) == iid) {
                            drivesEha = true;
                            const double rpm = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), ehaKv.first, QStringLiteral("PumpSpeed"), frameIdx, 0.0);
                            const double stroke = findSolvedChannelScalar(solvedResult, QStringLiteral("ehaActuators"), ehaKv.first, QStringLiteral("Stroke"), frameIdx, 0.0);
                            const double cmd = findSolvedChannelScalar(solvedResult, QStringLiteral("inverters"), iid, QStringLiteral("ControlSignal"), frameIdx, stroke);
                            const double spdRef = (mode == QLatin1String("PositionClosedLoop"))
                                                      ? (iObj.value("kpPosition").toDouble(8.0) * (cmd - stroke))
                                                      : cmd;
                            spdErrRpm = spdRef - rpm;
                            backEmf = ehaKv.second->actuator->GetBackEmfConstantVsPerRad() * (rpm * kRpmToRadS);
                            break;
                        }
                    }
                    outV[netOff + localIdx] = drivesEha
                                                  ? (vout - backEmf - iObj.value("kpSpeed").toDouble(0.30) * spdErrRpm)
                                                  : iph;
                }
                ++localIdx;
            }
        }
    }

    outPidIntegrals.assign(system.controllers.size(), 0.0);
    for (std::size_t ci = 0; ci < system.controllers.size(); ++ci) {
        const auto& rt = system.controllers[ci];
        const double ki = rt.definition.value("ki").toDouble(0.0);
        if (std::abs(ki) > 1e-12) {
            const double out = findSolvedChannelScalar(solvedResult, QStringLiteral("controllers"), rt.id, QStringLiteral("PidOutput"), frameIdx, 0.0);
            const double err = findSolvedChannelScalar(solvedResult, QStringLiteral("controllers"), rt.id, QStringLiteral("PidError"), frameIdx, 0.0);
            const double kp = rt.definition.value("kp").toDouble(1.0);
            const double sign = rt.definition.value("feedbackSign").toDouble(1.0);
            outPidIntegrals[ci] = (out / (std::abs(sign) > 1e-9 ? sign : 1.0) - kp * err) / ki;
        }
    }

    system.StateScatter(outX, outV, t, true);
    try {
        system.projectAcceptedPositions(true);
    } catch (...) {
        system.StateScatter(outX, outV, t, true);
    }
    // Project mechanical velocities onto constraint tangent while preserving 1D slots
    motion::MotionState projX(system.GetNcoords_x(), &system);
    motion::MotionStateDelta projV(system.GetNcoords_v(), &system);
    double projT = t;
    const motion::MotionStateDelta savedV = outV;
    system.projectConstraintVelocity(projX, projV, projT);
    outX = projX;
    // Restore 1D state slots that projectConstraintVelocity may have zeroed or altered
    for (const auto& kv : system.ehaActuators)
        if (kv.second && kv.second->actuator && kv.second->actuator->IsActive())
            for (int k = 0; k < static_cast<int>(kv.second->actuator->GetDOF_w()); ++k)
                projV[static_cast<int>(kv.second->actuator->GetOffset_w()) + k] = savedV[static_cast<int>(kv.second->actuator->GetOffset_w()) + k];
    for (const auto& kv : system.emaActuators)
        if (kv.second && kv.second->actuator && kv.second->actuator->IsActive())
            for (int k = 0; k < static_cast<int>(kv.second->actuator->GetDOF_w()); ++k)
                projV[static_cast<int>(kv.second->actuator->GetOffset_w()) + k] = savedV[static_cast<int>(kv.second->actuator->GetOffset_w()) + k];
    for (const auto& kv : system.electricMotors)
        if (kv.second && kv.second->motor && kv.second->motor->IsActive())
            for (int k = 0; k < static_cast<int>(kv.second->motor->GetDOF_w()); ++k)
                projV[static_cast<int>(kv.second->motor->GetOffset_w()) + k] = savedV[static_cast<int>(kv.second->motor->GetOffset_w()) + k];
    for (const auto& kv : system.hydraulicCylinders)
        if (kv.second && kv.second->cylinder && kv.second->cylinder->IsActive())
            for (int k = 0; k < static_cast<int>(kv.second->cylinder->GetDOF_w()); ++k)
                projV[static_cast<int>(kv.second->cylinder->GetOffset_w()) + k] = savedV[static_cast<int>(kv.second->cylinder->GetOffset_w()) + k];
    for (const auto& kv : system.hydraulicMotors)
        if (kv.second && kv.second->motor && kv.second->motor->IsActive())
            for (int k = 0; k < static_cast<int>(kv.second->motor->GetDOF_w()); ++k)
                projV[static_cast<int>(kv.second->motor->GetOffset_w()) + k] = savedV[static_cast<int>(kv.second->motor->GetOffset_w()) + k];
    if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive())
        for (int k = 0; k < static_cast<int>(system.electricDrive->network->GetDOF_w()); ++k)
            projV[static_cast<int>(system.electricDrive->network->GetOffset_w()) + k] = savedV[static_cast<int>(system.electricDrive->network->GetOffset_w()) + k];
    if (system.hydraulicCircuit && system.hydraulicCircuit->circuit && system.hydraulicCircuit->circuit->IsActive())
        for (int k = 0; k < static_cast<int>(system.hydraulicCircuit->circuit->GetDOF_w()); ++k)
            projV[static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w()) + k] = savedV[static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w()) + k];

    outV = projV;
    system.StateScatter(outX, outV, t, true);
}

double evaluateSingleOutput(const LinearizationChannelSpec& spec,
                            NativeMotionSystem& system,
                            const NativeMotionDocument& doc,
                            const std::map<int, motion::state_kinematic>& bodyStates,
                            const std::map<int, motion::joint_result>& jointStates,
                            const std::map<int, motion::motion_result>& driveStates)
{
    const auto pickComp = [&](double x, double y, double z) -> double {
        if (spec.component == 0)
            return x;
        if (spec.component == 1)
            return y;
        if (spec.component == 2)
            return z;
        return std::hypot(x, std::hypot(y, z));
    };

    if (spec.sourceType == QLatin1String("sensors")) {
        const auto sObj = doc.entity("sensors", spec.sourceId);
        if (sObj.isEmpty())
            return 0.0;
        const auto vals = evaluateNativeSensor(sObj, bodyStates, jointStates, driveStates);
        if (vals.empty())
            return 0.0;
        if (vals.size() == 1)
            return vals[0];
        return pickComp(vals[0], vals.size() > 1 ? vals[1] : 0.0, vals.size() > 2 ? vals[2] : 0.0);
    }

    if (spec.sourceType == QLatin1String("bodies")) {
        auto it = bodyStates.find(spec.sourceId);
        if (it == bodyStates.end())
            return 0.0;
        const auto& s = it->second;
        if (spec.variable == QLatin1String("Position"))
            return pickComp(s.pos.x, s.pos.y, s.pos.z);
        if (spec.variable == QLatin1String("Velocity"))
            return pickComp(s.vel.x, s.vel.y, s.vel.z);
        if (spec.variable == QLatin1String("Acceleration"))
            return pickComp(s.acc.x, s.acc.y, s.acc.z);
        if (spec.variable == QLatin1String("AngularVelocity"))
            return pickComp(s.rvel.x * kRadToDeg, s.rvel.y * kRadToDeg, s.rvel.z * kRadToDeg);
        if (spec.variable == QLatin1String("AngularAcceleration"))
            return pickComp(s.racc.x * kRadToDeg, s.racc.y * kRadToDeg, s.racc.z * kRadToDeg);
        if (spec.variable == QLatin1String("Rotation")) {
            motion::MotionQuaternion<> qCopy = s.rpos;
            const auto euler = qCopy.Q_to_Euler123();
            return pickComp(euler.x() * kRadToDeg, euler.y() * kRadToDeg, euler.z() * kRadToDeg);
        }
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("joints")) {
        auto it = jointStates.find(spec.sourceId);
        if (it == jointStates.end())
            return 0.0;
        const auto& j = it->second;
        const QString jType = doc.entity("joints", spec.sourceId).value("jointType").toString();
        const bool rot = (jType == QLatin1String("Revolute") || jType == QLatin1String("Cylindrical") || jType == QLatin1String("Screw"));
        if (spec.variable == QLatin1String("Coordinate")) {
            if (rot) {
                const auto rel = j.node_J.rpos.GetConjugate() * j.node_I.rpos;
                return 2.0 * std::atan2(rel.e3(), rel.e0()) * kRadToDeg;
            }
            const motion::MotionVector<> pa(j.node_I.pos.x, j.node_I.pos.y, j.node_I.pos.z);
            const motion::MotionVector<> pb(j.node_J.pos.x, j.node_J.pos.y, j.node_J.pos.z);
            return j.node_J.rpos.RotateBack(pa - pb).z();
        }
        if (spec.variable == QLatin1String("Rate")) {
            if (rot) {
                const motion::MotionVector<> wa(j.node_I.rvel.x, j.node_I.rvel.y, j.node_I.rvel.z);
                const motion::MotionVector<> wb(j.node_J.rvel.x, j.node_J.rvel.y, j.node_J.rvel.z);
                return j.node_J.rpos.RotateBack(wa - wb).z() * kRadToDeg;
            }
            const motion::MotionVector<> va(j.node_I.vel.x, j.node_I.vel.y, j.node_I.vel.z);
            const motion::MotionVector<> vb(j.node_J.vel.x, j.node_J.vel.y, j.node_J.vel.z);
            return j.node_J.rpos.RotateBack(va - vb).z();
        }
        if (spec.variable == QLatin1String("ReactionForce"))
            return pickComp(j.reaction_force.x * 0.001, j.reaction_force.y * 0.001, j.reaction_force.z * 0.001);
        if (spec.variable == QLatin1String("ReactionTorque"))
            return pickComp(j.reaction_torque.x * 0.001, j.reaction_torque.y * 0.001, j.reaction_torque.z * 0.001);
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("ehaActuators")) {
        auto it = system.ehaActuators.find(spec.sourceId);
        if (it == system.ehaActuators.end() || !it->second || !it->second->actuator)
            return 0.0;
        const auto& a = *it->second->actuator;
        if (spec.variable == QLatin1String("Stroke")) return a.GetStrokeMm();
        if (spec.variable == QLatin1String("Velocity")) return a.GetVelocityMmS();
        if (spec.variable == QLatin1String("Force")) return a.GetTotalForceN();
        if (spec.variable == QLatin1String("PressureA")) return a.GetPressureAMPa();
        if (spec.variable == QLatin1String("PressureB")) return a.GetPressureBMPa();
        if (spec.variable == QLatin1String("PumpSpeed")) return a.GetPumpSpeedRpm();
        if (spec.variable == QLatin1String("Current")) return a.GetCurrentA();
        if (spec.variable == QLatin1String("Voltage")) return a.GetVoltageV();
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("emaActuators")) {
        auto it = system.emaActuators.find(spec.sourceId);
        if (it == system.emaActuators.end() || !it->second || !it->second->actuator)
            return 0.0;
        const auto& a = *it->second->actuator;
        if (spec.variable == QLatin1String("Stroke")) return a.GetStrokeMm();
        if (spec.variable == QLatin1String("Velocity")) return a.GetVelocityMmS();
        if (spec.variable == QLatin1String("Force")) return a.GetTotalForceN();
        if (spec.variable == QLatin1String("MotorSpeed")) return a.GetMotorSpeedRpm();
        if (spec.variable == QLatin1String("Current")) return a.GetCurrentA();
        if (spec.variable == QLatin1String("Voltage")) return a.GetVoltageV();
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("electricMotors")) {
        auto it = system.electricMotors.find(spec.sourceId);
        if (it == system.electricMotors.end() || !it->second || !it->second->motor)
            return 0.0;
        const auto& m = *it->second->motor;
        if (spec.variable == QLatin1String("Angle")) return m.GetAngleDeg();
        if (spec.variable == QLatin1String("Speed")) return m.GetJointSpeedRpm();
        if (spec.variable == QLatin1String("Torque")) return m.GetTotalTorqueNmm();
        if (spec.variable == QLatin1String("Current")) return m.GetCurrentA();
        if (spec.variable == QLatin1String("Voltage")) return m.GetTerminalVoltageV();
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("powerSupplies")) {
        if (!system.electricDrive || !system.electricDrive->network)
            return 0.0;
        const auto& net = *system.electricDrive->network;
        if (spec.variable == QLatin1String("BusVoltage")) return net.GetSupplyBusVoltageV(spec.sourceId);
        if (spec.variable == QLatin1String("SourceCurrent")) return net.GetSupplySourceCurrentA(spec.sourceId);
        if (spec.variable == QLatin1String("LoadCurrent")) return net.GetSupplyLoadCurrentA(spec.sourceId);
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("inverters")) {
        if (!system.electricDrive || !system.electricDrive->network)
            return 0.0;
        const auto& net = *system.electricDrive->network;
        if (spec.variable == QLatin1String("OutputVoltage")) return net.GetInverterOutputVoltageV(spec.sourceId);
        if (spec.variable == QLatin1String("PhaseCurrent")) return net.GetInverterPhaseCurrentA(spec.sourceId);
        if (spec.variable == QLatin1String("DcCurrent")) return net.GetInverterDcCurrentA(spec.sourceId);
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("hydraulicCylinders")) {
        auto it = system.hydraulicCylinders.find(spec.sourceId);
        if (it == system.hydraulicCylinders.end() || !it->second || !it->second->cylinder)
            return 0.0;
        const auto& c = *it->second->cylinder;
        if (spec.variable == QLatin1String("Stroke")) return c.GetStrokeMm();
        if (spec.variable == QLatin1String("Velocity")) return c.GetStrokeRateMmS();
        if (spec.variable == QLatin1String("Force")) return c.GetTotalForceN();
        if (spec.variable == QLatin1String("PressureA")) return c.GetPressureAMPa();
        if (spec.variable == QLatin1String("PressureB")) return c.GetPressureBMPa();
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("hydraulicMotors")) {
        auto it = system.hydraulicMotors.find(spec.sourceId);
        if (it == system.hydraulicMotors.end() || !it->second || !it->second->motor)
            return 0.0;
        const auto& m = *it->second->motor;
        if (spec.variable == QLatin1String("Angle")) return m.GetAngleDeg();
        if (spec.variable == QLatin1String("Speed")) return m.GetSpeedRpm();
        if (spec.variable == QLatin1String("Torque")) return m.GetTotalTorqueNmm();
        if (spec.variable == QLatin1String("PressureA")) return m.GetPressureAMPa();
        if (spec.variable == QLatin1String("PressureB")) return m.GetPressureBMPa();
        return 0.0;
    }

    if (spec.sourceType == QLatin1String("hydraulicNodes")) {
        if (!system.hydraulicCircuit || !system.hydraulicCircuit->circuit)
            return 0.0;
        return system.hydraulicCircuit->circuit->GetNodePressureMPa(spec.sourceId);
    }

    return 0.0;
}

} // namespace

void MotionLinearizationEngine::discoverChannels(const NativeMotionDocument& document,
                                                 QVector<LinearizationChannelSpec>& outInputs,
                                                 QVector<LinearizationChannelSpec>& outOutputs)
{
    outInputs.clear();
    outOutputs.clear();

    std::set<int> pidControlledDrives;
    for (const auto& v : document.collection("controllers")) {
        const auto o = v.toObject();
        if (o.value("enabled").toBool(true))
            pidControlledDrives.insert(o.value("targetDriveId").toInt(-1));
    }

    // ---------------- Candidate Inputs (u) ----------------
    for (const auto& v : document.collection("inverters")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        const QString mode = o.value("controlMode").toString("SpeedClosedLoop");
        QString unit;
        if (mode == QLatin1String("PositionClosedLoop")) {
            unit = QStringLiteral("mm");
            for (const auto& mv : document.collection("electricMotors")) {
                const auto mo = mv.toObject();
                if (mo.value("enabled").toBool(true) &&
                    mo.value("controlMode").toString() == QLatin1String("ExternalInverter") &&
                    mo.value("inverterId").toInt(-1) == id) {
                    unit = QStringLiteral("°");
                    break;
                }
            }
        } else if (mode == QLatin1String("SpeedClosedLoop")) {
            unit = QStringLiteral("rpm");
        } else if (mode == QLatin1String("CurrentClosedLoop")) {
            unit = QStringLiteral("A");
        }
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("inverters");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = unit;
        spec.key = QStringLiteral("inverters:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 指令").arg(entityDisplayName(document, QStringLiteral("inverters"), id, QStringLiteral("逆变器")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("ehaActuators")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        if (o.value("controlMode").toString("PositionServo") == QLatin1String("ExternalInverter"))
            continue;
        const int id = o.value("id").toInt();
        const QString mode = o.value("controlMode").toString("PositionServo");
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("ehaActuators");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = (mode == QLatin1String("PositionServo")) ? QStringLiteral("mm")
                    : (mode == QLatin1String("SpeedCommand")) ? QStringLiteral("rpm")
                                                              : QStringLiteral("V");
        spec.key = QStringLiteral("ehaActuators:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 指令").arg(entityDisplayName(document, QStringLiteral("ehaActuators"), id, QStringLiteral("EHA")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("emaActuators")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        if (o.value("controlMode").toString("PositionServo") == QLatin1String("ExternalInverter"))
            continue;
        const int id = o.value("id").toInt();
        const QString mode = o.value("controlMode").toString("PositionServo");
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("emaActuators");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = (mode == QLatin1String("PositionServo")) ? QStringLiteral("mm")
                    : (mode == QLatin1String("VelocityServo")) ? QStringLiteral("mm/s")
                                                               : QStringLiteral("V");
        spec.key = QStringLiteral("emaActuators:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 指令").arg(entityDisplayName(document, QStringLiteral("emaActuators"), id, QStringLiteral("EMA")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("electricMotors")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        if (o.value("controlMode").toString("SpeedClosedLoop") == QLatin1String("ExternalInverter"))
            continue;
        const int id = o.value("id").toInt();
        const QString mode = o.value("controlMode").toString("SpeedClosedLoop");
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("electricMotors");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = (mode == QLatin1String("PositionClosedLoop")) ? QStringLiteral("°")
                    : (mode == QLatin1String("SpeedClosedLoop")) ? QStringLiteral("rpm")
                    : (mode == QLatin1String("CurrentClosedLoop")) ? QStringLiteral("A")
                                                                   : QStringLiteral("V");
        spec.key = QStringLiteral("electricMotors:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 指令").arg(entityDisplayName(document, QStringLiteral("electricMotors"), id, QStringLiteral("伺服电机")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("controllers")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("controllers");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Target");
        spec.key = QStringLiteral("controllers:%1:Target").arg(id);
        spec.label = QStringLiteral("%1 · 目标值").arg(entityDisplayName(document, QStringLiteral("controllers"), id, QStringLiteral("PID")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("drives")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        if (pidControlledDrives.count(id))
            continue;
        const QString cm = o.value("controlMode").toString("Position");
        if (cm != QLatin1String("Force") && cm != QLatin1String("Torque"))
            continue;
        const bool rot = o.value("motionType").toString() == QLatin1String("Rotation");
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("drives");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Effort");
        spec.unit = rot ? QStringLiteral("N·mm") : QStringLiteral("N");
        spec.key = QStringLiteral("drives:%1:Effort").arg(id);
        spec.label = QStringLiteral("%1 · 驱动载荷").arg(entityDisplayName(document, QStringLiteral("drives"), id, QStringLiteral("驱动")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("hydraulicCylinders")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const QString sm = o.value("supplyMode").toString("DirectionalValve");
        if (sm == QLatin1String("ExternalCircuit") || sm == QLatin1String("ClosedPort"))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("hydraulicCylinders");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = (sm == QLatin1String("FlowCommand")) ? QStringLiteral("L/min") : QString();
        spec.key = QStringLiteral("hydraulicCylinders:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 阀/流量指令").arg(entityDisplayName(document, QStringLiteral("hydraulicCylinders"), id, QStringLiteral("液压缸")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("hydraulicMotors")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const QString sm = o.value("supplyMode").toString("DirectionalValve");
        if (sm == QLatin1String("ExternalCircuit") || sm == QLatin1String("ClosedPort"))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("hydraulicMotors");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Command");
        spec.unit = (sm == QLatin1String("FlowCommand")) ? QStringLiteral("L/min") : QString();
        spec.key = QStringLiteral("hydraulicMotors:%1:Command").arg(id);
        spec.label = QStringLiteral("%1 · 阀/流量指令").arg(entityDisplayName(document, QStringLiteral("hydraulicMotors"), id, QStringLiteral("液压马达")));
        spec.defaultSelected = true;
        outInputs.push_back(spec);
    }

    const bool hasServoInputs = !outInputs.isEmpty();

    for (const auto& v : document.collection("vectorForces")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const QString lt = o.value("loadType").toString("Force");
        if (lt != QLatin1String("Force") && lt != QLatin1String("Torque"))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("vectorForces");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Magnitude");
        spec.unit = (lt == QLatin1String("Torque")) ? QStringLiteral("N·mm") : QStringLiteral("N");
        spec.key = QStringLiteral("vectorForces:%1:Magnitude").arg(id);
        spec.label = QStringLiteral("%1 · 载荷摄动").arg(entityDisplayName(document, QStringLiteral("vectorForces"), id, QStringLiteral("外载")));
        spec.defaultSelected = !hasServoInputs;
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("scalarForces")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("scalarForces");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Magnitude");
        spec.unit = QStringLiteral("N");
        spec.key = QStringLiteral("scalarForces:%1:Magnitude").arg(id);
        spec.label = QStringLiteral("%1 · 力幅值").arg(entityDisplayName(document, QStringLiteral("scalarForces"), id, QStringLiteral("标量力")));
        spec.defaultSelected = !hasServoInputs && outInputs.isEmpty();
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("scalarTorques")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("scalarTorques");
        spec.sourceId = id;
        spec.variable = QStringLiteral("Magnitude");
        spec.unit = QStringLiteral("N·mm");
        spec.key = QStringLiteral("scalarTorques:%1:Magnitude").arg(id);
        spec.label = QStringLiteral("%1 · 力矩幅值").arg(entityDisplayName(document, QStringLiteral("scalarTorques"), id, QStringLiteral("标量力矩")));
        spec.defaultSelected = !hasServoInputs && outInputs.isEmpty();
        outInputs.push_back(spec);
    }

    for (const auto& v : document.collection("powerSupplies")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::ControlInput;
        spec.sourceType = QStringLiteral("powerSupplies");
        spec.sourceId = id;
        spec.variable = QStringLiteral("SourceVoltage");
        spec.unit = QStringLiteral("V");
        spec.key = QStringLiteral("powerSupplies:%1:SourceVoltage").arg(id);
        spec.label = QStringLiteral("%1 · 电源电压").arg(entityDisplayName(document, QStringLiteral("powerSupplies"), id, QStringLiteral("直流电源")));
        spec.defaultSelected = false;
        outInputs.push_back(spec);
    }

    // ---------------- Candidate Outputs (y) ----------------
    for (const auto& v : document.collection("sensors")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::OutputChannel;
        spec.sourceType = QStringLiteral("sensors");
        spec.sourceId = id;
        spec.variable = QStringLiteral("SensorValue");
        spec.component = 3;
        spec.unit = inferSensorUnit(o, document);
        spec.key = QStringLiteral("sensors:%1:SensorValue").arg(id);
        spec.label = QStringLiteral("%1").arg(entityDisplayName(document, QStringLiteral("sensors"), id, QStringLiteral("传感器")));
        spec.defaultSelected = true;
        outOutputs.push_back(spec);
    }

    const bool hasSensors = !outOutputs.isEmpty();

    for (const auto& v : document.collection("ehaActuators")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        const QString nm = entityDisplayName(document, QStringLiteral("ehaActuators"), id, QStringLiteral("EHA"));
        struct EhaVar { const char* var; const char* title; const char* unit; bool defSel; };
        const EhaVar vars[] = {
            {"Stroke", "行程", "mm", true},
            {"Force", "输出推力", "N", true},
            {"PressureA", "A腔压力", "MPa", false},
            {"PressureB", "B腔压力", "MPa", false},
            {"PumpSpeed", "泵转速", "rpm", false},
            {"Current", "相电流", "A", false},
        };
        for (const auto& ev : vars) {
            LinearizationChannelSpec spec;
            spec.role = LinearizationChannelRole::OutputChannel;
            spec.sourceType = QStringLiteral("ehaActuators");
            spec.sourceId = id;
            spec.variable = QString::fromLatin1(ev.var);
            spec.unit = QString::fromUtf8(ev.unit);
            spec.key = QStringLiteral("ehaActuators:%1:%2").arg(id).arg(spec.variable);
            spec.label = QStringLiteral("%1 · %2").arg(nm, QString::fromUtf8(ev.title));
            spec.defaultSelected = ev.defSel;
            outOutputs.push_back(spec);
        }
    }

    for (const auto& v : document.collection("emaActuators")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        const QString nm = entityDisplayName(document, QStringLiteral("emaActuators"), id, QStringLiteral("EMA"));
        for (const auto& pair : std::vector<std::tuple<QString, QString, QString, bool>>{
                 {QStringLiteral("Stroke"), QStringLiteral("行程"), QStringLiteral("mm"), true},
                 {QStringLiteral("Force"), QStringLiteral("输出推力"), QStringLiteral("N"), true},
                 {QStringLiteral("Current"), QStringLiteral("电流"), QStringLiteral("A"), false}}) {
            LinearizationChannelSpec spec;
            spec.role = LinearizationChannelRole::OutputChannel;
            spec.sourceType = QStringLiteral("emaActuators");
            spec.sourceId = id;
            spec.variable = std::get<0>(pair);
            spec.unit = std::get<2>(pair);
            spec.key = QStringLiteral("emaActuators:%1:%2").arg(id).arg(spec.variable);
            spec.label = QStringLiteral("%1 · %2").arg(nm, std::get<1>(pair));
            spec.defaultSelected = std::get<3>(pair);
            outOutputs.push_back(spec);
        }
    }

    for (const auto& v : document.collection("powerSupplies")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const int id = o.value("id").toInt();
        LinearizationChannelSpec spec;
        spec.role = LinearizationChannelRole::OutputChannel;
        spec.sourceType = QStringLiteral("powerSupplies");
        spec.sourceId = id;
        spec.variable = QStringLiteral("BusVoltage");
        spec.unit = QStringLiteral("V");
        spec.key = QStringLiteral("powerSupplies:%1:BusVoltage").arg(id);
        spec.label = QStringLiteral("%1 · 母线电压").arg(entityDisplayName(document, QStringLiteral("powerSupplies"), id, QStringLiteral("直流电源")));
        spec.defaultSelected = true;
        outOutputs.push_back(spec);
    }

    for (const auto& v : document.collection("joints")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        const QString jt = o.value("jointType").toString();
        if (jt != QLatin1String("Revolute") && jt != QLatin1String("Translational") &&
            jt != QLatin1String("Cylindrical") && jt != QLatin1String("Screw"))
            continue;
        const int id = o.value("id").toInt();
        const bool rot = (jt != QLatin1String("Translational"));
        const QString nm = entityDisplayName(document, QStringLiteral("joints"), id, QStringLiteral("运动副"));

        LinearizationChannelSpec coordSpec;
        coordSpec.role = LinearizationChannelRole::OutputChannel;
        coordSpec.sourceType = QStringLiteral("joints");
        coordSpec.sourceId = id;
        coordSpec.variable = QStringLiteral("Coordinate");
        coordSpec.unit = rot ? QStringLiteral("°") : QStringLiteral("mm");
        coordSpec.key = QStringLiteral("joints:%1:Coordinate").arg(id);
        coordSpec.label = QStringLiteral("%1 · %2").arg(nm, rot ? QStringLiteral("转角") : QStringLiteral("位移"));
        coordSpec.defaultSelected = !hasSensors;
        outOutputs.push_back(coordSpec);

        LinearizationChannelSpec rateSpec = coordSpec;
        rateSpec.variable = QStringLiteral("Rate");
        rateSpec.unit = rot ? QStringLiteral("°/s") : QStringLiteral("mm/s");
        rateSpec.key = QStringLiteral("joints:%1:Rate").arg(id);
        rateSpec.label = QStringLiteral("%1 · %2").arg(nm, rot ? QStringLiteral("角速度") : QStringLiteral("线速度"));
        rateSpec.defaultSelected = false;
        outOutputs.push_back(rateSpec);
    }

    if (outOutputs.isEmpty()) {
        for (const auto& v : document.collection("bodies")) {
            const auto o = v.toObject();
            if (o.value("isFixed").toBool(false))
                continue;
            const int id = o.value("id").toInt();
            const QString nm = entityDisplayName(document, QStringLiteral("bodies"), id, QStringLiteral("运动体"));
            LinearizationChannelSpec posZ;
            posZ.role = LinearizationChannelRole::OutputChannel;
            posZ.sourceType = QStringLiteral("bodies");
            posZ.sourceId = id;
            posZ.variable = QStringLiteral("Position");
            posZ.component = 2;
            posZ.unit = QStringLiteral("mm");
            posZ.key = QStringLiteral("bodies:%1:Position:2").arg(id);
            posZ.label = QStringLiteral("%1 · Z向位置").arg(nm);
            posZ.defaultSelected = true;
            outOutputs.push_back(posZ);
            break;
        }
    }
}

bool MotionLinearizationEngine::compute(const NativeMotionInput& input,
                                        const LinearizationConfig& config,
                                        LinearizedStateSpaceResult& outResult,
                                        QString& error,
                                        const RigidResult* solvedResult,
                                        const SolverCallbacks& callbacks)
{
    outResult = LinearizedStateSpaceResult{};
    outResult.operatingPointMode = config.operatingPointMode;

    try {
        PreparedNativeRuntime runtime;
        if (!instantiateNativeMotionRuntime(input, runtime, error, callbacks) || !runtime.system || !runtime.effectiveInput) {
            if (error.isEmpty())
                error = QStringLiteral("初始化线性化运行时失败。");
            return false;
        }

        NativeMotionSystem& system = *runtime.system;
        const NativeMotionInput& effInput = *runtime.effectiveInput;
        const NativeMotionDocument& doc = effInput.document;
        const QJsonObject scenarioObj = doc.entity("scenarios", effInput.scenario.id);

        // Install perturbable command wrappers on 1D electric network & actuators BEFORE equilibration
        // so that variable offsets remain invariant throughout equilibration and perturbation.
        std::map<int, std::shared_ptr<double>> supplyDeltaMap;
        std::map<int, std::shared_ptr<double>> inverterDeltaMap;
        std::map<int, double> supplyNominalAtT0;
        std::map<int, double> inverterNominalAtT0;

        if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
            auto oldNet = system.electricDrive->network;
            auto newNet = std::make_shared<motion::MotionElectricDriveNetwork>();
            newNet->SetNameString("ELECTRIC_DRIVE_NETWORK");

            for (const auto& sv : doc.collection("powerSupplies")) {
                const auto row = sv.toObject();
                if (!row.value("enabled").toBool(true))
                    continue;
                const int sid = row.value("id").toInt();
                const double nomV = row.value("nominalVoltage").toDouble(270.0);
                double constV = nomV;
                auto baseFn = buildBaseFunction(row, "voltageExpression", "voltageTableX", "voltageTableY",
                                                QString::number(nomV, 'g', 12), constV);
                auto pertFn = std::make_shared<PerturbableFunction>(baseFn, constV);
                supplyDeltaMap[sid] = pertFn->deltaHandle();
                supplyNominalAtT0[sid] = pertFn->Get_y(config.operatingTimeSec);
                newNet->AddPowerSupply(sid, nomV, pertFn,
                                       row.value("internalResistance").toDouble(0.05),
                                       row.value("capacitanceMf").toDouble(4.7) * 1.0e-3,
                                       row.value("maxCurrent").toDouble(120.0),
                                       row.value("chopperVoltage").toDouble(0.0),
                                       row.value("chopperResistance").toDouble(8.0));
            }

            for (const auto& iv : doc.collection("inverters")) {
                const auto row = iv.toObject();
                if (!row.value("enabled").toBool(true))
                    continue;
                const int iid = row.value("id").toInt();
                const int sid = row.value("supplyId").toInt(-1);
                const QString cmStr = row.value("controlMode").toString("SpeedClosedLoop");
                auto imode = motion::MotionElectricDriveNetwork::InverterMode::SpeedClosedLoop;
                if (cmStr == QLatin1String("DutyCommand"))
                    imode = motion::MotionElectricDriveNetwork::InverterMode::DutyCommand;
                else if (cmStr == QLatin1String("CurrentClosedLoop"))
                    imode = motion::MotionElectricDriveNetwork::InverterMode::CurrentClosedLoop;
                else if (cmStr == QLatin1String("PositionClosedLoop"))
                    imode = motion::MotionElectricDriveNetwork::InverterMode::PositionClosedLoop;

                double constCmd = 0.0;
                auto baseFn = buildBaseFunction(row, "commandExpression", "commandTableX", "commandTableY",
                                                QStringLiteral("0"), constCmd);
                auto pertFn = std::make_shared<PerturbableFunction>(baseFn, constCmd);
                inverterDeltaMap[iid] = pertFn->deltaHandle();
                inverterNominalAtT0[iid] = pertFn->Get_y(config.operatingTimeSec);

                newNet->AddInverter(iid, sid,
                                    row.value("nominalBusVoltage").toDouble(270.0),
                                    imode,
                                    row.value("efficiency").toDouble(0.96),
                                    row.value("maxCurrent").toDouble(60.0),
                                    row.value("kpPosition").toDouble(8.0),
                                    row.value("kpSpeed").toDouble(0.30),
                                    row.value("kiSpeed").toDouble(2.5),
                                    row.value("kpCurrent").toDouble(5.0),
                                    constCmd, pertFn);
            }

            for (const auto& kv : system.electricMotors)
                if (kv.second && kv.second->motor &&
                    kv.second->definition.value("controlMode").toString() == QLatin1String("ExternalInverter"))
                    newNet->BindElectricMotor(kv.second->definition.value("inverterId").toInt(-1), kv.second->motor);
            for (const auto& kv : system.ehaActuators)
                if (kv.second && kv.second->actuator &&
                    kv.second->definition.value("controlMode").toString() == QLatin1String("ExternalInverter"))
                    newNet->BindEha(kv.second->definition.value("inverterId").toInt(-1), kv.second->actuator);
            for (const auto& kv : system.emaActuators)
                if (kv.second && kv.second->actuator &&
                    kv.second->definition.value("controlMode").toString() == QLatin1String("ExternalInverter"))
                    newNet->BindEma(kv.second->definition.value("inverterId").toInt(-1), kv.second->actuator);

            newNet->Finalize();
            system.RemoveOtherPhysicsItem(oldNet);
            system.AddOtherPhysicsItem(newNet);
            system.electricDrive->network = newNet;
            system.Setup();
            system.Update(0.0, true);
            system.prepareStaticDescriptor();
        }

        std::map<int, std::shared_ptr<double>> ehaDeltaMap, emaDeltaMap, emDeltaMap, hcylDeltaMap, hmotDeltaMap, effortDeltaMap;

        for (auto& kv : system.ehaActuators) {
            if (!kv.second || !kv.second->actuator) continue;
            double c0 = 0.0;
            auto baseFn = buildBaseFunction(kv.second->definition, "commandExpression", "commandTableX", "commandTableY",
                                            QString::number(kv.second->definition.value("initialStroke").toDouble(0.0), 'g', 12), c0);
            auto pertFn = std::make_shared<PerturbableFunction>(baseFn, c0);
            ehaDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->actuator->SetCommandFunction(pertFn);
        }
        for (auto& kv : system.emaActuators) {
            if (!kv.second || !kv.second->actuator) continue;
            double c0 = 0.0;
            auto baseFn = buildBaseFunction(kv.second->definition, "commandExpression", "commandTableX", "commandTableY",
                                            QString::number(kv.second->definition.value("initialStroke").toDouble(0.0), 'g', 12), c0);
            auto pertFn = std::make_shared<PerturbableFunction>(baseFn, c0);
            emaDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->actuator->SetCommandFunction(pertFn);
        }
        for (auto& kv : system.electricMotors) {
            if (!kv.second || !kv.second->motor) continue;
            auto pertFn = std::make_shared<PerturbableFunction>(kv.second->motor->GetCommandFunction(),
                                                                kv.second->motor->GetCommandValue(0.0));
            emDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->motor->SetCommandFunction(pertFn);
        }
        for (auto& kv : system.hydraulicCylinders) {
            if (!kv.second || !kv.second->cylinder) continue;
            auto pertFn = std::make_shared<PerturbableFunction>(kv.second->cylinder->GetCommandFunction(),
                                                                kv.second->cylinder->GetCommandValue(0.0));
            hcylDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->cylinder->SetCommandFunction(pertFn);
        }
        for (auto& kv : system.hydraulicMotors) {
            if (!kv.second || !kv.second->motor) continue;
            auto pertFn = std::make_shared<PerturbableFunction>(kv.second->motor->GetCommandFunction(),
                                                                kv.second->motor->GetCommandValue(0.0));
            hmotDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->motor->SetCommandFunction(pertFn);
        }
        for (auto& kv : system.effortMotors) {
            if (!kv.second) continue;
            auto pertFn = std::make_shared<PerturbableFunction>(kv.second->command, 0.0);
            effortDeltaMap[kv.first] = pertFn->deltaHandle();
            kv.second->command = pertFn;
        }

        // Ensure equilibrated rank-revealing QR solver is installed for acceleration KKT solves
        auto eqQr = makeNativeEquilibratedQr(&system);
        system.SetSolver(eqQr);

        // ---------------- 1. Establish Operating Point ----------------
        double t0 = std::max(0.0, config.operatingTimeSec);
        motion::MotionState X0(system.GetNcoords_x(), &system);
        motion::MotionStateDelta V0(system.GetNcoords_v(), &system);
        X0.setZero(system.GetNcoords_x(), &system);
        V0.setZero(system.GetNcoords_v(), &system);
        std::vector<double> pidIntegrals0(system.controllers.size(), 0.0);

        if (config.operatingPointMode == LinearizationOperatingPointMode::StaticEquilibrium) {
            QJsonObject eqScenario = scenarioObj;
            if (!eqScenario.contains("staticMaxIterations"))
                eqScenario.insert("staticMaxIterations", 120);
            const auto eqReport = equilibrateNativeMotionAtTime(system, eqScenario, t0, callbacks, true);
            outResult.equilibriumForceResidual = eqReport.residual;
            outResult.equilibriumConstraintResidual = eqReport.constraintResidual;
            outResult.diagnostics.append(QStringLiteral("工作点静力平衡收敛：t=%1 s，迭代 %2 次，相对力残差 %3，约束残差 %4。")
                                             .arg(t0, 0, 'g', 6)
                                             .arg(eqReport.iterations)
                                             .arg(eqReport.residual, 0, 'g', 6)
                                             .arg(eqReport.constraintResidual, 0, 'g', 6));
            double gatheredT = t0;
            system.StateGather(X0, V0, gatheredT);
            for (std::size_t ci = 0; ci < system.controllers.size(); ++ci) {
                const auto& rt = system.controllers[ci];
                const double ki = rt.definition.value("ki").toDouble(0.0);
                if (rt.effort && rt.setpoint && std::abs(ki) > 1e-12) {
                    const double sign = rt.definition.value("feedbackSign").toDouble(1.0);
                    pidIntegrals0[ci] = (rt.setpoint->Get_y(t0) / (std::abs(sign) > 1e-9 ? sign : 1.0)) / ki;
                }
            }
        } else if (config.operatingPointMode == LinearizationOperatingPointMode::SolvedFrame) {
            if (!solvedResult || solvedResult->frames.empty())
                fail(QStringLiteral("所选工作点为已求解时刻帧，但当前方案尚无已求解结果帧。请先运行求解或切换为静力平衡工作点。"));
            int chosenIdx = config.solvedFrameIndex;
            if (chosenIdx < 0 || chosenIdx >= static_cast<int>(solvedResult->frames.size())) {
                chosenIdx = 0;
                double bestDiff = std::abs(solvedResult->frames[0].seconds - config.operatingTimeSec);
                for (int i = 1; i < static_cast<int>(solvedResult->frames.size()); ++i) {
                    const double d = std::abs(solvedResult->frames[static_cast<std::size_t>(i)].seconds - config.operatingTimeSec);
                    if (d < bestDiff) {
                        bestDiff = d;
                        chosenIdx = i;
                    }
                }
            }
            outResult.solvedFrameIndex = chosenIdx;
            t0 = solvedResult->frames[static_cast<std::size_t>(chosenIdx)].seconds;
            reconstructStateFromSolvedFrame(system, effInput, *solvedResult, chosenIdx, X0, V0, pidIntegrals0);
            outResult.diagnostics.append(QStringLiteral("已从求解结果帧 #%1 · t=%2 s 重构瞬时位姿、速度与机电液内部状态。")
                                             .arg(chosenIdx)
                                             .arg(t0, 0, 'g', 6));
        } else {
            t0 = 0.0;
            double gatheredT = 0.0;
            system.StateGather(X0, V0, gatheredT);
            system.StateScatter(X0, V0, 0.0, true);
            outResult.diagnostics.append(QStringLiteral("采用初始装配构型 t=0 s 直接执行切空间线性化。"));
        }

        outResult.operatingTimeSec = t0;

        // ---------------- 2. Partition Mechanical & Active 1D States ----------------
        const int nv = system.GetNcoords_v();
        const int m = system.GetNconstr();
        outResult.totalVelocityDofs = nv;
        outResult.constraintEquations = m;

        std::vector<bool> isAnyFirstOrder(static_cast<std::size_t>(nv), false);
        std::vector<ActiveFirstOrderSlot> activeFirstOrder;

        const auto markAllSlots = [&](int off, int ndof) {
            for (int k = 0; off >= 0 && k < ndof && (off + k) < nv; ++k)
                isAnyFirstOrder[static_cast<std::size_t>(off + k)] = true;
        };

        for (const auto& kv : system.hydraulicCylinders) {
            if (!kv.second || !kv.second->cylinder || !kv.second->cylinder->IsActive())
                continue;
            const int off = static_cast<int>(kv.second->cylinder->GetOffset_w());
            const int ndof = static_cast<int>(kv.second->cylinder->GetDOF_w());
            markAllSlots(off, ndof);
            const QString nm = entityDisplayName(doc, QStringLiteral("hydraulicCylinders"), kv.first, QStringLiteral("液压缸"));
            if (off >= 0 && off + 2 <= nv) {
                activeFirstOrder.push_back({off, QStringLiteral("%1_A腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
                activeFirstOrder.push_back({off + 1, QStringLiteral("%1_B腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
            }
        }

        for (const auto& kv : system.hydraulicMotors) {
            if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
                continue;
            const int off = static_cast<int>(kv.second->motor->GetOffset_w());
            const int ndof = static_cast<int>(kv.second->motor->GetDOF_w());
            markAllSlots(off, ndof);
            const QString nm = entityDisplayName(doc, QStringLiteral("hydraulicMotors"), kv.first, QStringLiteral("液压马达"));
            if (off >= 0 && off + 2 <= nv) {
                activeFirstOrder.push_back({off, QStringLiteral("%1_A腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
                activeFirstOrder.push_back({off + 1, QStringLiteral("%1_B腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
            }
        }

        if (system.hydraulicCircuit && system.hydraulicCircuit->circuit && system.hydraulicCircuit->circuit->IsActive()) {
            const int off = static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w());
            const int ndof = static_cast<int>(system.hydraulicCircuit->circuit->GetDOF_w());
            markAllSlots(off, ndof);
            for (int k = 0; k < ndof && (off + k) < nv; ++k) {
                activeFirstOrder.push_back({off + k, QStringLiteral("液压网络状态_%1").arg(k + 1), QStringLiteral("MPa"), 1.0e-4});
            }
        }

        for (const auto& kv : system.ehaActuators) {
            if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
                continue;
            auto& eha = *kv.second->actuator;
            const int off = static_cast<int>(eha.GetOffset_w());
            const int ndof = static_cast<int>(eha.GetDOF_w());
            markAllSlots(off, ndof);
            const QString nm = entityDisplayName(doc, QStringLiteral("ehaActuators"), kv.first, QStringLiteral("EHA"));
            if (off >= 0 && off + 4 <= nv) {
                activeFirstOrder.push_back({off, QStringLiteral("%1_A腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
                activeFirstOrder.push_back({off + 1, QStringLiteral("%1_B腔压力").arg(nm), QStringLiteral("MPa"), 1.0e-4});
                activeFirstOrder.push_back({off + 2, QStringLiteral("%1_泵角速度").arg(nm), QStringLiteral("rad/s"), 1.0e-3});
                const auto mode = eha.GetControlMode();
                const double ki = kv.second->definition.value("kiSpeed").toDouble(3.0);
                if ((mode == motion::MotionElectroHydraulicActuator::ControlMode::PositionServo ||
                     mode == motion::MotionElectroHydraulicActuator::ControlMode::SpeedCommand) &&
                    ki > 0.0) {
                    activeFirstOrder.push_back({off + 3, QStringLiteral("%1_速度环积分").arg(nm), QStringLiteral("V"), 1.0e-4});
                } else {
                    V0[off + 3] = 0.0; // Hold decoupled dummy slot strictly at zero
                }
            }
        }

        for (const auto& kv : system.emaActuators) {
            if (!kv.second || !kv.second->actuator || !kv.second->actuator->IsActive())
                continue;
            auto& ema = *kv.second->actuator;
            const int off = static_cast<int>(ema.GetOffset_w());
            const int ndof = static_cast<int>(ema.GetDOF_w());
            markAllSlots(off, ndof);
            const QString nm = entityDisplayName(doc, QStringLiteral("emaActuators"), kv.first, QStringLiteral("EMA"));
            if (off >= 0 && off + 2 <= nv) {
                activeFirstOrder.push_back({off, QStringLiteral("%1_电枢电流").arg(nm), QStringLiteral("A"), 1.0e-4});
                const auto mode = ema.GetControlMode();
                const double ki = kv.second->definition.value("kiSpeed").toDouble(2.0);
                if ((mode == motion::MotionElectroMechanicalActuator::ControlMode::PositionServo ||
                     mode == motion::MotionElectroMechanicalActuator::ControlMode::VelocityServo) &&
                    ki > 0.0) {
                    activeFirstOrder.push_back({off + 1, QStringLiteral("%1_速度环积分").arg(nm), QStringLiteral("A"), 1.0e-4});
                } else {
                    V0[off + 1] = 0.0;
                }
            }
        }

        for (const auto& kv : system.electricMotors) {
            if (!kv.second || !kv.second->motor || !kv.second->motor->IsActive())
                continue;
            auto& em = *kv.second->motor;
            const int off = static_cast<int>(em.GetOffset_w());
            const int ndof = static_cast<int>(em.GetDOF_w());
            markAllSlots(off, ndof);
            const QString nm = entityDisplayName(doc, QStringLiteral("electricMotors"), kv.first, QStringLiteral("电机"));
            if (off >= 0 && off + 2 <= nv) {
                activeFirstOrder.push_back({off, QStringLiteral("%1_电枢电流").arg(nm), QStringLiteral("A"), 1.0e-4});
                const auto mode = em.GetControlMode();
                if ((mode == motion::MotionElectricMotor::ControlMode::PositionClosedLoop ||
                     mode == motion::MotionElectricMotor::ControlMode::SpeedClosedLoop) &&
                    em.GetKiSpeedAPerRpmS() > 0.0) {
                    activeFirstOrder.push_back({off + 1, QStringLiteral("%1_速度环积分").arg(nm), QStringLiteral("A"), 1.0e-4});
                } else {
                    V0[off + 1] = 0.0;
                }
            }
        }

        if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
            const int netOff = static_cast<int>(system.electricDrive->network->GetOffset_w());
            const int netDof = static_cast<int>(system.electricDrive->network->GetDOF_w());
            markAllSlots(netOff, netDof);
            int localIdx = 0;
            for (const auto& sv : doc.collection("powerSupplies")) {
                const auto row = sv.toObject();
                if (!row.value("enabled").toBool(true))
                    continue;
                const int sid = row.value("id").toInt();
                const QString nm = entityDisplayName(doc, QStringLiteral("powerSupplies"), sid, QStringLiteral("电源"));
                if (netOff >= 0 && localIdx < netDof && (netOff + localIdx) < nv)
                    activeFirstOrder.push_back({netOff + localIdx, QStringLiteral("%1_母线电压").arg(nm), QStringLiteral("V"), 1.0e-3});
                ++localIdx;
            }
            for (const auto& iv : doc.collection("inverters")) {
                const auto row = iv.toObject();
                if (!row.value("enabled").toBool(true))
                    continue;
                const QString cmStr = row.value("controlMode").toString("SpeedClosedLoop");
                const double ki = row.value("kiSpeed").toDouble(2.5);
                if ((cmStr == QLatin1String("SpeedClosedLoop") || cmStr == QLatin1String("PositionClosedLoop")) && ki > 0.0) {
                    const int iid = row.value("id").toInt();
                    const QString nm = entityDisplayName(doc, QStringLiteral("inverters"), iid, QStringLiteral("逆变器"));
                    if (netOff >= 0 && localIdx < netDof && (netOff + localIdx) < nv)
                        activeFirstOrder.push_back({netOff + localIdx, QStringLiteral("%1_速度环积分").arg(nm), QStringLiteral("V"), 1.0e-4});
                    ++localIdx;
                }
            }
        }

        std::vector<int> mechIndices;
        mechIndices.reserve(static_cast<std::size_t>(nv));
        for (int i = 0; i < nv; ++i) {
            if (!isAnyFirstOrder[static_cast<std::size_t>(i)])
                mechIndices.push_back(i);
        }
        const int nMech = static_cast<int>(mechIndices.size());
        outResult.mechanicalVelocityDofs = nMech;

        // Label every mechanical velocity slot for dominant-coordinate naming
        QVector<QString> mechSlotPosNames(nMech), mechSlotVelNames(nMech);
        QVector<QString> mechSlotPosUnits(nMech), mechSlotVelUnits(nMech);
        for (int k = 0; k < nMech; ++k) {
            mechSlotPosNames[k] = QStringLiteral("广义坐标 q%1").arg(k + 1);
            mechSlotVelNames[k] = QStringLiteral("广义速度 v%1").arg(k + 1);
            mechSlotPosUnits[k] = QStringLiteral("mm");
            mechSlotVelUnits[k] = QStringLiteral("mm/s");
        }
        std::map<int, int> mechReverse;
        for (int k = 0; k < nMech; ++k)
            mechReverse[mechIndices[static_cast<std::size_t>(k)]] = k;

        for (const auto& kv : system.nativeBodies) {
            if (!kv.second || !kv.second->Variables().IsActive())
                continue;
            const int off = static_cast<int>(kv.second->GetOffset_w());
            const QString bName = entityDisplayName(doc, QStringLiteral("bodies"), kv.first, QStringLiteral("运动体"));
            const char* posLabels[6] = {"平动X", "平动Y", "平动Z", "绕X转角", "绕Y转角", "绕Z转角"};
            const char* velLabels[6] = {"速度Vx", "速度Vy", "速度Vz", "角速度ωx", "角速度ωy", "角速度ωz"};
            for (int d = 0; d < 6; ++d) {
                auto it = mechReverse.find(off + d);
                if (it != mechReverse.end()) {
                    const int mk = it->second;
                    mechSlotPosNames[mk] = QStringLiteral("%1_%2").arg(bName, QString::fromUtf8(posLabels[d]));
                    mechSlotVelNames[mk] = QStringLiteral("%1_%2").arg(bName, QString::fromUtf8(velLabels[d]));
                    mechSlotPosUnits[mk] = (d < 3) ? QStringLiteral("mm") : QStringLiteral("rad");
                    mechSlotVelUnits[mk] = (d < 3) ? QStringLiteral("mm/s") : QStringLiteral("rad/s");
                }
            }
        }

        // ---------------- 3. Constraint Jacobian C_q & Independent Nullspace Basis N ----------------
        system.StateScatter(X0, V0, t0, true);
        system.prepareStaticDescriptor();
        system.ConstraintsLoadJacobians();

        Eigen::MatrixXd CqMech = Eigen::MatrixXd::Zero(m, nMech);
        if (m > 0 && nMech > 0) {
            motion::MotionSparseMatrix cqSparse;
            system.GetConstraintJacobianMatrix(&cqSparse);
            const Eigen::MatrixXd cqFull(cqSparse);
            if (cqFull.rows() == m && cqFull.cols() == nv) {
                for (int col = 0; col < nMech; ++col)
                    CqMech.col(col) = cqFull.col(mechIndices[static_cast<std::size_t>(col)]);
            }
        }

        Eigen::MatrixXd N;
        Eigen::MatrixXd CqPseudoInv = Eigen::MatrixXd::Zero(nMech, m);
        int rank = 0;
        if (m == 0 || nMech == 0) {
            N = Eigen::MatrixXd::Identity(nMech, nMech);
            rank = 0;
        } else {
            Eigen::JacobiSVD<Eigen::MatrixXd> svd(CqMech, Eigen::ComputeFullU | Eigen::ComputeFullV);
            const auto& sv = svd.singularValues();
            const double svMax = sv.size() > 0 ? sv(0) : 0.0;
            const double tol = std::max(config.jacobianSvdTolerance, config.jacobianSvdTolerance * svMax);
            for (int i = 0; i < sv.size(); ++i) {
                if (sv(i) > tol)
                    ++rank;
            }
            const int nInd = std::max(0, nMech - rank);
            N = svd.matrixV().rightCols(nInd);
            if (rank > 0) {
                const Eigen::MatrixXd Ur = svd.matrixU().leftCols(rank);
                const Eigen::MatrixXd Vr = svd.matrixV().leftCols(rank);
                const Eigen::VectorXd invSv = sv.head(rank).cwiseInverse();
                CqPseudoInv = Vr * invSv.asDiagonal() * Ur.transpose();
            }
        }

        const int nInd = static_cast<int>(N.cols());
        const int n1D = static_cast<int>(activeFirstOrder.size());

        std::vector<int> activeEffortPidIndices;
        for (int ci = 0; ci < static_cast<int>(system.controllers.size()); ++ci) {
            const auto& rt = system.controllers[static_cast<std::size_t>(ci)];
            if (rt.effort && std::abs(rt.definition.value("ki").toDouble(0.0)) > 1e-12)
                activeEffortPidIndices.push_back(ci);
        }
        const int nPid = static_cast<int>(activeEffortPidIndices.size());

        outResult.constraintRank = rank;
        outResult.independentMechanicalDofs = nInd;
        outResult.firstOrderStateCount = n1D;
        outResult.pidIntegralStateCount = nPid;
        outResult.constraintNullspaceBasis = N;

        const int nx = 2 * nInd + n1D + nPid;
        if (nx <= 0)
            fail(QStringLiteral("当前机构在工作点处无独立状态自由度：机械独立自由度为 0，一阶机电液状态为 0，无法构造状态空间矩阵 A。"));

        // Build state names, units, and operating values
        outResult.stateNames.reserve(nx);
        outResult.stateUnits.reserve(nx);
        outResult.operatingStateValues = Eigen::VectorXd::Zero(nx);

        Eigen::VectorXd vMech0(nMech);
        for (int k = 0; k < nMech; ++k)
            vMech0(k) = V0[mechIndices[static_cast<std::size_t>(k)]];
        const Eigen::VectorXd etaDot0 = (nInd > 0) ? Eigen::VectorXd(N.transpose() * vMech0) : Eigen::VectorXd();

        for (int j = 0; j < nInd; ++j) {
            int domIdx = 0;
            N.col(j).cwiseAbs().maxCoeff(&domIdx);
            // Flip column sign if dominant entry is negative so positive generalized coordinate aligns with physical axis
            if (N(domIdx, j) < 0.0)
                N.col(j) = -N.col(j);
            outResult.stateNames.append(QStringLiteral("δq%1 · %2").arg(j + 1).arg(mechSlotPosNames[domIdx]));
            outResult.stateUnits.append(mechSlotPosUnits[domIdx]);
            outResult.operatingStateValues(j) = 0.0;
        }
        outResult.constraintNullspaceBasis = N;

        for (int j = 0; j < nInd; ++j) {
            int domIdx = 0;
            N.col(j).cwiseAbs().maxCoeff(&domIdx);
            outResult.stateNames.append(QStringLiteral("δv%1 · %2").arg(j + 1).arg(mechSlotVelNames[domIdx]));
            outResult.stateUnits.append(mechSlotVelUnits[domIdx]);
            outResult.operatingStateValues(nInd + j) = etaDot0(j);
        }
        for (int k = 0; k < n1D; ++k) {
            const auto& fo = activeFirstOrder[static_cast<std::size_t>(k)];
            outResult.stateNames.append(fo.name);
            outResult.stateUnits.append(fo.unit);
            outResult.operatingStateValues(2 * nInd + k) = V0[fo.velocityIndex];
        }
        for (int k = 0; k < nPid; ++k) {
            const int ci = activeEffortPidIndices[static_cast<std::size_t>(k)];
            const auto& rt = system.controllers[static_cast<std::size_t>(ci)];
            const QString nm = entityDisplayName(doc, QStringLiteral("controllers"), rt.id, QStringLiteral("PID"));
            outResult.stateNames.append(QStringLiteral("%1_积分状态").arg(nm));
            outResult.stateUnits.append(rt.feedbackUnit + QStringLiteral("·s"));
            outResult.operatingStateValues(2 * nInd + n1D + k) = pidIntegrals0[static_cast<std::size_t>(ci)];
        }

        // ---------------- 4. Resolve Selected Inputs (u) & Outputs (y) ----------------
        QVector<LinearizationChannelSpec> autoInputs, autoOutputs;
        discoverChannels(doc, autoInputs, autoOutputs);

        QVector<LinearizationChannelSpec> chosenInputs = config.selectedInputs;
        if (chosenInputs.isEmpty()) {
            for (const auto& s : autoInputs)
                if (s.defaultSelected)
                    chosenInputs.push_back(s);
        }
        QVector<LinearizationChannelSpec> chosenOutputs = config.selectedOutputs;
        if (chosenOutputs.isEmpty()) {
            for (const auto& s : autoOutputs)
                if (s.defaultSelected)
                    chosenOutputs.push_back(s);
        }

        std::vector<InputHook> inputHooks;
        inputHooks.reserve(static_cast<std::size_t>(chosenInputs.size()));
        for (const auto& spec : chosenInputs) {
            InputHook hook;
            hook.spec = spec;
            if (spec.sourceType == QLatin1String("inverters") && inverterDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = inverterDeltaMap.at(spec.sourceId);
                hook.nominalValue = inverterNominalAtT0[spec.sourceId];
            } else if (spec.sourceType == QLatin1String("powerSupplies") && supplyDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = supplyDeltaMap.at(spec.sourceId);
                hook.nominalValue = supplyNominalAtT0[spec.sourceId];
            } else if (spec.sourceType == QLatin1String("ehaActuators") && ehaDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = ehaDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.ehaActuators.at(spec.sourceId)->actuator->GetCommandValue(t0);
            } else if (spec.sourceType == QLatin1String("emaActuators") && emaDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = emaDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.emaActuators.at(spec.sourceId)->actuator->GetCommandValue(t0);
            } else if (spec.sourceType == QLatin1String("electricMotors") && emDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = emDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.electricMotors.at(spec.sourceId)->motor->GetCommandValue(t0);
            } else if (spec.sourceType == QLatin1String("hydraulicCylinders") && hcylDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = hcylDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.hydraulicCylinders.at(spec.sourceId)->cylinder->GetCommandValue(t0);
            } else if (spec.sourceType == QLatin1String("hydraulicMotors") && hmotDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = hmotDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.hydraulicMotors.at(spec.sourceId)->motor->GetCommandValue(t0);
            } else if (spec.sourceType == QLatin1String("drives") && effortDeltaMap.count(spec.sourceId)) {
                hook.functionDelta = effortDeltaMap.at(spec.sourceId);
                hook.nominalValue = system.effortMotors.at(spec.sourceId)->command->Get_y(t0);
            } else if (spec.sourceType == QLatin1String("controllers")) {
                for (int ci = 0; ci < static_cast<int>(system.controllers.size()); ++ci) {
                    if (system.controllers[static_cast<std::size_t>(ci)].id == spec.sourceId) {
                        hook.controllerVectorIdx = ci;
                        hook.nominalValue = evalPidTargetWithDelta(system.controllers[static_cast<std::size_t>(ci)], t0, 0.0).first;
                        break;
                    }
                }
            } else if (spec.sourceType == QLatin1String("vectorForces") ||
                       spec.sourceType == QLatin1String("scalarForces") ||
                       spec.sourceType == QLatin1String("scalarTorques")) {
                hook.isDirectLoad = true;
                hook.loadDef = doc.entity(spec.sourceType, spec.sourceId);
                hook.nominalValue = hook.loadDef.value("magnitude").toDouble(0.0);
            } else {
                continue;
            }
            inputHooks.push_back(hook);
            outResult.inputKeys.append(spec.key);
            outResult.inputNames.append(spec.label);
            outResult.inputUnits.append(spec.unit);
        }

        const int nu = static_cast<int>(inputHooks.size());
        outResult.operatingInputValues = Eigen::VectorXd::Zero(nu);
        for (int j = 0; j < nu; ++j)
            outResult.operatingInputValues(j) = inputHooks[static_cast<std::size_t>(j)].nominalValue;

        const int ny = chosenOutputs.size();
        for (const auto& outSpec : chosenOutputs) {
            outResult.outputKeys.append(outSpec.key);
            outResult.outputNames.append(outSpec.label);
            outResult.outputUnits.append(outSpec.unit);
        }

        // ---------------- 5. State & Input Perturbation Evaluator ----------------
        const auto resetInputDeltas = [&]() {
            for (auto& h : inputHooks) {
                if (h.functionDelta)
                    *h.functionDelta = 0.0;
            }
        };

        const auto evaluateStateAndOutputs = [&](const Eigen::VectorXd& dx,
                                                 const Eigen::VectorXd& du,
                                                 Eigen::VectorXd& outXdot,
                                                 Eigen::VectorXd& outY) {
            resetInputDeltas();
            std::map<int, double> pidTargetDeltas;
            motion::MotionVectorDynamic<> extraGenForce = motion::MotionVectorDynamic<>::Zero(nv);

            for (int j = 0; j < nu; ++j) {
                const double dj = du(j);
                if (std::abs(dj) == 0.0)
                    continue;
                const auto& h = inputHooks[static_cast<std::size_t>(j)];
                if (h.functionDelta) {
                    *h.functionDelta = dj * h.unitScale;
                } else if (h.controllerVectorIdx >= 0) {
                    pidTargetDeltas[h.controllerVectorIdx] += dj;
                }
            }

            // Build perturbed configuration X_pert on the constraint manifold
            motion::MotionState Xpert = X0;
            if (nInd > 0) {
                const Eigen::VectorXd dEta = dx.head(nInd);
                if (dEta.squaredNorm() > 0.0) {
                    Eigen::VectorXd dqMech = N * dEta;
                    motion::MotionStateDelta deltaFull;
                    deltaFull.setZero(nv, &system);
                    for (int k = 0; k < nMech; ++k)
                        deltaFull[mechIndices[static_cast<std::size_t>(k)]] = dqMech(k);
                    Xpert = X0 + deltaFull;

                    // 2-step manifold projection along range(Cq^T) so C(Xpert, t0) == 0 to O(||dx||^3)
                    if (m > 0 && rank > 0) {
                        motion::MotionVectorDynamic<> cViol(m);
                        for (int p = 0; p < 2; ++p) {
                            system.StateScatter(Xpert, V0, t0, true);
                            cViol.setZero();
                            system.LoadConstraint_C(cViol, 1.0, false);
                            if (cViol.cwiseAbs().maxCoeff() <= 1e-13)
                                break;
                            const Eigen::VectorXd corrMech = -CqPseudoInv * Eigen::VectorXd(cViol);
                            motion::MotionStateDelta corrFull;
                            corrFull.setZero(nv, &system);
                            for (int k = 0; k < nMech; ++k)
                                corrFull[mechIndices[static_cast<std::size_t>(k)]] = corrMech(k);
                            Xpert = Xpert + corrFull;
                        }
                    }
                }
            }

            // Build perturbed velocity + 1D state vector V_pert
            motion::MotionStateDelta Vpert = V0;
            if (nInd > 0) {
                const Eigen::VectorXd dEtaDot = dx.segment(nInd, nInd);
                if (dEtaDot.squaredNorm() > 0.0) {
                    const Eigen::VectorXd dvMech = N * dEtaDot;
                    for (int k = 0; k < nMech; ++k)
                        Vpert[mechIndices[static_cast<std::size_t>(k)]] += dvMech(k);
                }
            }
            for (int k = 0; k < n1D; ++k) {
                const int vIdx = activeFirstOrder[static_cast<std::size_t>(k)].velocityIndex;
                Vpert[vIdx] = V0[vIdx] + dx(2 * nInd + k);
            }

            system.StateScatter(Xpert, Vpert, t0, true);
            if (system.GetCollisionSystem())
                system.ComputeCollisions();

            // Helper to resolve initial body-reference point/direction into instantaneous world coordinates
            const auto bodyPointToWorld = [&](int bid, const motion::MotionVector<>& ptRef) -> motion::MotionVector<> {
                if (system.nativeBodies.count(bid) && system.nativeBodies.at(bid))
                    return system.nativeBodies.at(bid)->GetFrame_REF_to_abs().TransformPointLocalToParent(ptRef);
                return ptRef;
            };
            const auto bodyDirToWorld = [&](int bid, const motion::MotionVector<>& dirRef) -> motion::MotionVector<> {
                if (system.nativeBodies.count(bid) && system.nativeBodies.at(bid))
                    return system.nativeBodies.at(bid)->GetFrame_REF_to_abs().TransformDirectionLocalToParent(dirRef);
                return dirRef;
            };
            const auto resolveEndpointWorld = [&](const QJsonObject& def,
                                                  const char* markerKey,
                                                  const char* bodyKey,
                                                  const char* localKey,
                                                  int& outBodyId) -> motion::MotionVector<> {
                const int mid = def.value(QLatin1String(markerKey)).toInt(-1);
                if (mid >= 0) {
                    const QJsonObject mObj = doc.entity(QStringLiteral("markers"), mid);
                    if (!mObj.isEmpty()) {
                        outBodyId = mObj.value(QStringLiteral("bodyId")).toInt(-1);
                        return bodyPointToWorld(outBodyId, jsonVec3(mObj.value(QStringLiteral("localPosition"))));
                    }
                }
                outBodyId = def.value(QLatin1String(bodyKey)).toInt(-1);
                return bodyPointToWorld(outBodyId, jsonVec3(def.value(QLatin1String(localKey))));
            };

            // Direct external load perturbations (evaluated in current perturbed body poses)
            for (int j = 0; j < nu; ++j) {
                const double dj = du(j);
                if (std::abs(dj) == 0.0)
                    continue;
                const auto& h = inputHooks[static_cast<std::size_t>(j)];
                if (!h.isDirectLoad)
                    continue;
                if (h.spec.sourceType == QLatin1String("vectorForces")) {
                    const int bid = h.loadDef.value("bodyId").toInt(-1);
                    if (system.nativeBodies.count(bid) && system.nativeBodies.at(bid)->Variables().IsActive()) {
                        auto& b = *system.nativeBodies.at(bid);
                        const int off = static_cast<int>(b.GetOffset_w());
                        auto dir = jsonVec3(h.loadDef.value("direction"), motion::VECT_Z);
                        const bool followBody = h.loadDef.contains("directionMode")
                            ? h.loadDef.value("directionMode").toString() == QLatin1String("BodyFixed")
                            : h.loadDef.value("directionFollowBody").toBool(false)
                                || (h.loadDef.value("frameMode").toInt(0) == 1)
                                || (h.loadDef.value("frameMode").toString() == QLatin1String("Body"));
                        if (followBody)
                            dir = bodyDirToWorld(bid, dir);
                        if (dir.Length() > 1e-12)
                            dir.Normalize();
                        const QString lt = h.loadDef.value("loadType").toString("Force");
                        if (lt == QLatin1String("Force")) {
                            const auto fWorld = dir * (dj * 1000.0);
                            const auto ptRef = jsonVec3(h.loadDef.value("actionPoint"), b.GetPos());
                            const auto ptWorld = h.loadDef.value("actionPointMode").toString()==QLatin1String("BodyFixed")
                                ? bodyPointToWorld(bid, ptRef) : ptRef;
                            const auto mLoc = b.TransformDirectionParentToLocal(motion::Vcross(ptWorld - b.GetCoord().pos, fWorld));
                            extraGenForce.segment<3>(off) += fWorld.eigen();
                            extraGenForce.segment<3>(off + 3) += mLoc.eigen();
                        } else {
                            const auto tLoc = b.TransformDirectionParentToLocal(dir * (dj * 1000.0));
                            extraGenForce.segment<3>(off + 3) += tLoc.eigen();
                        }
                    }
                } else if (h.spec.sourceType == QLatin1String("scalarForces") ||
                           h.spec.sourceType == QLatin1String("scalarTorques")) {
                    int bI = -1, bJ = -1;
                    const motion::MotionVector<> pI = resolveEndpointWorld(h.loadDef, "markerIId", "bodyIId", "localI", bI);
                    const motion::MotionVector<> pJ = resolveEndpointWorld(h.loadDef, "markerJId", "bodyJId", "localJ", bJ);
                    const bool actionOnly = h.loadDef.value("actionOnly").toBool(false);
                    const bool isTorque = (h.spec.sourceType == QLatin1String("scalarTorques"));
                    motion::MotionVector<> dir;
                    if (isTorque) {
                        const int axMode = h.loadDef.value("axisMode").toInt(1);
                        dir = (axMode == 0 && (pI - pJ).Length() > 1e-12)
                                  ? (pI - pJ)
                                  : jsonVec3(h.loadDef.value("fixedAxis"), motion::VECT_Z);
                        if (axMode == 2)
                            dir = bodyDirToWorld(bI, dir);
                    } else {
                        const int dirMode = h.loadDef.value("directionMode").toInt(0);
                        dir = (dirMode == 0 && (pI - pJ).Length() > 1e-12)
                                  ? (pI - pJ)
                                  : jsonVec3(h.loadDef.value("fixedDirection"), (pI - pJ));
                        if (dirMode == 2)
                            dir = bodyDirToWorld(bI, dir);
                    }
                    if (dir.Length() > 1e-12)
                        dir.Normalize();
                    const auto applyOn = [&](int bid, const motion::MotionVector<>& ptWorld, double sgn) {
                        if (!system.nativeBodies.count(bid) || !system.nativeBodies.at(bid)->Variables().IsActive())
                            return;
                        auto& b = *system.nativeBodies.at(bid);
                        const int off = static_cast<int>(b.GetOffset_w());
                        if (isTorque) {
                            extraGenForce.segment<3>(off + 3) += b.TransformDirectionParentToLocal(dir * (sgn * dj * 1000.0)).eigen();
                        } else {
                            const auto fw = dir * (sgn * dj * 1000.0);
                            const auto mLoc = b.TransformDirectionParentToLocal(motion::Vcross(ptWorld - b.GetCoord().pos, fw));
                            extraGenForce.segment<3>(off) += fw.eigen();
                            extraGenForce.segment<3>(off + 3) += mLoc.eigen();
                        }
                    };
                    applyOn(bI, pI, +1.0);
                    if (!actionOnly)
                        applyOn(bJ, pJ, -1.0);
                }
            }

            // Evaluate continuous-time Effort PID controllers & their error derivatives
            Eigen::VectorXd pidErrors = Eigen::VectorXd::Zero(nPid);
            if (!system.controllers.empty()) {
                std::map<int, motion::state_kinematic> preBodies;
                std::map<int, motion::joint_result> dummyJ;
                std::map<int, motion::motion_result> dummyD;
                buildSensorStateSnapshots(system, doc, preBodies, dummyJ, dummyD);

                std::map<int, int> activePidSlotLookup;
                for (int k = 0; k < nPid; ++k)
                    activePidSlotLookup[activeEffortPidIndices[static_cast<std::size_t>(k)]] = k;

                for (int ci = 0; ci < static_cast<int>(system.controllers.size()); ++ci) {
                    auto& rt = system.controllers[static_cast<std::size_t>(ci)];
                    if (!rt.effort || !rt.setpoint)
                        continue;
                    double intVal = pidIntegrals0[static_cast<std::size_t>(ci)];
                    if (activePidSlotLookup.count(ci))
                        intVal += dx(2 * nInd + n1D + activePidSlotLookup[ci]);
                    const double dTgt = pidTargetDeltas.count(ci) ? pidTargetDeltas[ci] : 0.0;
                    const auto [reqEffort, errVal] =
                        evalEffortPidInstantaneous(rt, system, doc, preBodies, intVal, t0, dTgt);
                    rt.setpoint->SetSetpointAndDerivatives(reqEffort, 0.0, 0.0);
                    if (activePidSlotLookup.count(ci))
                        pidErrors(activePidSlotLookup[ci]) = errVal;
                }
            }

            // Solve constrained accelerations & Lagrange multipliers:
            // [ M   Cq^T ] [ acc ] = [ R + extraGenForce ]
            // [ Cq   0   ] [ -L  ]   [       bias        ]
            motion::MotionStateDelta acc(nv, &system);
            motion::MotionVectorDynamic<> reactions(m);
            acc.setZero(nv, &system);
            reactions.setZero();

            motion::MotionVectorDynamic<> R = motion::MotionVectorDynamic<>::Zero(nv);
            motion::MotionVectorDynamic<> bias;
            system.prepareStaticDescriptor();
            system.ConstraintsLoadJacobians();
            system.LoadResidual_F(R, 1.0);
            R += extraGenForce;
            system.LoadConstraintAccelerationBias(bias, Xpert, Vpert, t0);

            const bool solvedOk = system.StateSolveCorrection(
                acc, reactions, R, bias, 1.0, 0.0, 0.0, Xpert, Vpert, t0, false, false, true);
            if (!solvedOk || !acc.allFinite())
                fail(QStringLiteral("工作点切空间线性化在求解广义加速度/约束反力时遇到奇异质量-约束矩阵。"));

            system.StateScatter(Xpert, Vpert, t0, true);
            system.StateScatterAcceleration(acc);
            system.StateScatterReactions(reactions);

            outXdot = Eigen::VectorXd::Zero(nx);
            if (nInd > 0) {
                Eigen::VectorXd vMechPert(nMech), aMechPert(nMech);
                for (int k = 0; k < nMech; ++k) {
                    const int idx = mechIndices[static_cast<std::size_t>(k)];
                    vMechPert(k) = Vpert[idx];
                    aMechPert(k) = acc[idx];
                }
                outXdot.head(nInd) = N.transpose() * (vMechPert - vMech0);
                outXdot.segment(nInd, nInd) = N.transpose() * aMechPert;
            }
            for (int k = 0; k < n1D; ++k) {
                const int vIdx = activeFirstOrder[static_cast<std::size_t>(k)].velocityIndex;
                outXdot(2 * nInd + k) = acc[vIdx];
            }
            for (int k = 0; k < nPid; ++k) {
                outXdot(2 * nInd + n1D + k) = pidErrors(k);
            }

            outY = Eigen::VectorXd::Zero(ny);
            if (ny > 0) {
                std::map<int, motion::state_kinematic> bSnap;
                std::map<int, motion::joint_result> jSnap;
                std::map<int, motion::motion_result> dSnap;
                buildSensorStateSnapshots(system, doc, bSnap, jSnap, dSnap);
                for (int r = 0; r < ny; ++r) {
                    outY(r) = evaluateSingleOutput(chosenOutputs[r], system, doc, bSnap, jSnap, dSnap);
                }
            }
        };

        // Reference evaluation at (dx = 0, du = 0)
        Eigen::VectorXd xdot0, y0;
        evaluateStateAndOutputs(Eigen::VectorXd::Zero(nx), Eigen::VectorXd::Zero(nu), xdot0, y0);
        outResult.operatingOutputValues = y0;

        // ---------------- 6. Central-Difference Extraction of (A, B, C, D) ----------------
        outResult.A = Eigen::MatrixXd::Zero(nx, nx);
        outResult.B = Eigen::MatrixXd::Zero(nx, nu);
        outResult.C = Eigen::MatrixXd::Zero(ny, nx);
        outResult.D = Eigen::MatrixXd::Zero(ny, nu);

        const int totalCols = nx + nu;
        Eigen::VectorXd dxVec = Eigen::VectorXd::Zero(nx);
        Eigen::VectorXd duVec = Eigen::VectorXd::Zero(nu);
        Eigen::VectorXd xdotPlus, xdotMinus, yPlus, yMinus;

        for (int col = 0; col < nx; ++col) {
            if (callbacks.stopRequested && callbacks.stopRequested()) {
                error.clear();
                return false;
            }
            double h = config.firstOrderPerturbation;
            if (col < nInd) {
                h = config.positionPerturbation;
            } else if (col < 2 * nInd) {
                h = config.velocityPerturbation;
            } else if (col < 2 * nInd + n1D) {
                const auto& fo = activeFirstOrder[static_cast<std::size_t>(col - 2 * nInd)];
                h = std::max(config.firstOrderPerturbation,
                             fo.perturbationScale * std::max(1.0, std::abs(outResult.operatingStateValues(col))));
            } else {
                h = std::max(config.firstOrderPerturbation,
                             1.0e-5 * std::max(1.0, std::abs(outResult.operatingStateValues(col))));
            }

            dxVec.setZero();
            dxVec(col) = +h;
            evaluateStateAndOutputs(dxVec, duVec, xdotPlus, yPlus);

            dxVec(col) = -h;
            evaluateStateAndOutputs(dxVec, duVec, xdotMinus, yMinus);

            outResult.A.col(col) = (xdotPlus - xdotMinus) / (2.0 * h);
            if (ny > 0)
                outResult.C.col(col) = (yPlus - yMinus) / (2.0 * h);

            if (callbacks.progress)
                callbacks.progress(0.85 * static_cast<double>(col + 1) / std::max(1, totalCols));
        }

        // Enforce exact kinematic upper-left blocks of A: d(delta_eta)/d(delta_eta) = 0, d(delta_eta)/d(delta_eta_dot) = I
        // when at zero nominal velocity, eliminating sub-1e-14 finite-difference roundoff in kinematic integrator rows.
        if (nInd > 0 && etaDot0.lpNorm<Eigen::Infinity>() <= 1e-9) {
            outResult.A.topLeftCorner(nInd, nInd).setZero();
            outResult.A.block(0, nInd, nInd, nInd).setIdentity();
            if (n1D + nPid > 0)
                outResult.A.block(0, 2 * nInd, nInd, n1D + nPid).setZero();
        }

        dxVec.setZero();
        for (int col = 0; col < nu; ++col) {
            if (callbacks.stopRequested && callbacks.stopRequested()) {
                error.clear();
                return false;
            }
            const double nom = std::abs(outResult.operatingInputValues(col));
            const double h = std::max(config.inputPerturbation, 1.0e-5 * std::max(1.0, nom));

            duVec.setZero();
            duVec(col) = +h;
            evaluateStateAndOutputs(dxVec, duVec, xdotPlus, yPlus);

            duVec(col) = -h;
            evaluateStateAndOutputs(dxVec, duVec, xdotMinus, yMinus);

            outResult.B.col(col) = (xdotPlus - xdotMinus) / (2.0 * h);
            if (ny > 0)
                outResult.D.col(col) = (yPlus - yMinus) / (2.0 * h);

            if (callbacks.progress)
                callbacks.progress(0.85 * static_cast<double>(nx + col + 1) / std::max(1, totalCols));
        }
        resetInputDeltas();

        // ---------------- 7. Complex Eigenvalue & Modal Participation Analysis (motionengine/modal) ----------------
        motion::modal::StateSpaceEigenResult eigRes;
        if (!motion::modal::AnalyzeStateSpaceModes(
                outResult.A, eigRes, config.collapseConjugatePairs, config.stabilityRealTolerance))
            fail(QStringLiteral("状态矩阵 A 复特征值分解未收敛。"));

        outResult.rawEigenvalues = std::move(eigRes.rawEigenvalues);
        QVector<SystemEigenMode> rawModes;
        rawModes.reserve(static_cast<int>(eigRes.modes.size()));
        for (const auto& em : eigRes.modes) {
            SystemEigenMode mode;
            mode.modeIndex = em.modeIndex;
            mode.isComplexPair = em.isComplexPair;
            mode.realPart = em.realPart;
            mode.imagPart = em.imagPart;
            mode.dampedFreqHz = em.dampedFreqHz;
            mode.undampedFreqHz = em.undampedFreqHz;
            mode.dampingRatioPct = em.dampingRatioPct;
            mode.timeConstantSec = em.timeConstantSec;
            mode.dominantStateIndex = em.dominantStateIndex;
            mode.dominantStateName = (em.dominantStateIndex >= 0 && em.dominantStateIndex < outResult.stateNames.size())
                                         ? outResult.stateNames[em.dominantStateIndex]
                                         : QStringLiteral("x%1").arg(em.dominantStateIndex + 1);
            mode.participationPct = em.participationPct;
            if (em.stability == motion::modal::ModeStability::Stable)
                mode.stabilityStatus = QStringLiteral("稳定");
            else if (em.stability == motion::modal::ModeStability::Unstable)
                mode.stabilityStatus = QStringLiteral("发散");
            else
                mode.stabilityStatus = QStringLiteral("临界");
            rawModes.push_back(std::move(mode));
        }

        // ---------------- 7b. Modal Energy Distribution Across Rigid/Flex/Spring/Bushing Components ----------------
        {
            system.StateScatter(X0, V0, t0, true);
            system.prepareStaticDescriptor();
            system.ConstraintsLoadJacobians();

            motion::MotionSparseMatrix mSparse, kSparse, rSparse;
            system.GetMassMatrix(&mSparse);
            system.GetStiffnessMatrix(&kSparse);
            system.GetDampingMatrix(&rSparse);
            const Eigen::MatrixXd Mfull(mSparse);
            const Eigen::MatrixXd Kfull(kSparse);
            const Eigen::MatrixXd Rfull(rSparse);
            const bool hasM = (Mfull.rows() == nv && Mfull.cols() == nv);
            const bool hasK = (Kfull.rows() == nv && Kfull.cols() == nv);
            const bool hasR = (Rfull.rows() == nv && Rfull.cols() == nv);

            Eigen::MatrixXd Mred = Eigen::MatrixXd::Zero(nInd, nInd);
            Eigen::MatrixXd Keff = Eigen::MatrixXd::Zero(nInd, nInd);
            Eigen::MatrixXd Reff = Eigen::MatrixXd::Zero(nInd, nInd);
            if (hasM && nInd > 0) {
                Eigen::MatrixXd Mmech = Eigen::MatrixXd::Zero(nMech, nMech);
                for (int r = 0; r < nMech; ++r) {
                    const int ir = mechIndices[static_cast<std::size_t>(r)];
                    for (int c = 0; c < nMech; ++c)
                        Mmech(r, c) = Mfull(ir, mechIndices[static_cast<std::size_t>(c)]);
                }
                Mred = N.transpose() * Mmech * N;
                const Eigen::MatrixXd Avq = outResult.A.block(nInd, 0, nInd, nInd);
                const Eigen::MatrixXd Avv = outResult.A.block(nInd, nInd, nInd, nInd);
                const Eigen::MatrixXd rawK = -Mred * Avq;
                const Eigen::MatrixXd rawR = -Mred * Avv;
                Keff = 0.5 * (rawK + rawK.transpose());
                Reff = 0.5 * (rawR + rawR.transpose());
            }

            const auto findMarkerAny = [&](const std::string& mId) -> std::shared_ptr<motion::MotionMarker> {
                auto mk = system.SearchMarker(mId.c_str());
                if (mk)
                    return mk;
                for (const auto& b : system.nativeBodies) {
                    if (!b.second)
                        continue;
                    for (const auto& cand : b.second->GetMarkerList())
                        if (cand && cand->GetNameString() == mId)
                            return cand;
                }
                if (runtime.flex) {
                    for (const auto& fr : *runtime.flex) {
                        if (!fr.importedBody)
                            continue;
                        for (const auto& cand : fr.importedBody->GetMarkerList())
                            if (cand && cand->GetNameString() == mId)
                                return cand;
                    }
                }
                return nullptr;
            };

            const auto evalMarkerVariation = [&](const motion::MotionMarker* mk,
                                                 const Eigen::VectorXcd& vecFull,
                                                 Eigen::Vector3cd& outTrans,
                                                 Eigen::Vector3cd& outRotWorld) {
                outTrans.setZero();
                outRotWorld.setZero();
                if (!mk)
                    return;
                auto* b = const_cast<motion::MotionMarker*>(mk)->GetBody();
                if (!b || !b->Variables().IsActive())
                    return;
                const int off = static_cast<int>(b->GetOffset_w());
                if (off >= 0 && off + 6 <= vecFull.size()) {
                    const Eigen::Matrix3d Rb = b->GetA();
                    const Eigen::Vector3cd dPos = vecFull.segment<3>(off);
                    const Eigen::Vector3cd dRotLoc = vecFull.segment<3>(off + 3);
                    const Eigen::Vector3cd dRotW = Rb * dRotLoc;
                    const Eigen::Vector3d arm = (mk->GetAbsCoord().pos - b->GetCoord().pos).eigen();
                    outRotWorld = dRotW;
                    outTrans = dPos + Eigen::Vector3cd(
                        dRotW.y() * arm.z() - dRotW.z() * arm.y(),
                        dRotW.z() * arm.x() - dRotW.x() * arm.z(),
                        dRotW.x() * arm.y() - dRotW.y() * arm.x());
                }
                if (const auto* fb = dynamic_cast<const motion::MotionFlexBodyAuxRef*>(b)) {
                    const int nMod = const_cast<motion::MotionFlexBodyAuxRef*>(fb)->GetDOF_w() - 6;
                    Eigen::MatrixXd Jpos, Jrot;
                    if (nMod > 0 && off + 6 + nMod <= vecFull.size() && fb->GetModalMarkerJacobian(mk, Jpos, Jrot)) {
                        const Eigen::VectorXcd qMod = vecFull.segment(off + 6, nMod);
                        if (Jpos.rows() == 3 && Jpos.cols() == nMod)
                            outTrans += Jpos.cast<std::complex<double>>() * qMod;
                        if (Jrot.rows() == 3 && Jrot.cols() == nMod)
                            outRotWorld += Jrot.cast<std::complex<double>>() * qMod;
                    }
                }
            };

            const auto quadHermitian = [](const Eigen::MatrixXd& blk, const Eigen::VectorXcd& v) -> double {
                if (blk.rows() == 0 || blk.rows() != blk.cols() || blk.rows() != v.size())
                    return 0.0;
                const std::complex<double> val = v.adjoint() * (blk.cast<std::complex<double>>() * v);
                return std::max(0.0, 0.5 * val.real());
            };

            struct RawEnergyRow {
                QString name;
                QString category;
                double ke = 0.0;
                double se = 0.0;
                double de = 0.0;
            };

            const int nRawEig = static_cast<int>(outResult.rawEigenvalues.size());
            for (auto& mode : rawModes) {
                int bestCol = -1;
                double bestDist = std::numeric_limits<double>::infinity();
                for (int c = 0; c < nRawEig && c < eigRes.rightEigenvectors.cols(); ++c) {
                    const auto& ev = outResult.rawEigenvalues[static_cast<std::size_t>(c)];
                    const double dist = std::abs(ev.real() - mode.realPart)
                                      + std::abs(std::abs(ev.imag()) - mode.imagPart);
                    if (dist < bestDist) {
                        bestDist = dist;
                        bestCol = c;
                    }
                }
                if (bestCol < 0 || eigRes.rightEigenvectors.rows() != nx)
                    continue;

                const Eigen::VectorXcd psi = eigRes.rightEigenvectors.col(bestCol);
                Eigen::VectorXcd eta = (nInd > 0) ? Eigen::VectorXcd(psi.head(nInd)) : Eigen::VectorXcd();
                Eigen::VectorXcd etaDot = (nInd > 0) ? Eigen::VectorXcd(psi.segment(nInd, nInd)) : Eigen::VectorXcd();
                const std::complex<double> lambdaEv = outResult.rawEigenvalues[static_cast<std::size_t>(bestCol)];
                if (nInd > 0 && etaDot.norm() <= 1e-14 * std::max(1.0, eta.norm()) && std::abs(lambdaEv) > 1e-9)
                    etaDot = lambdaEv * eta;

                Eigen::VectorXcd qFull = Eigen::VectorXcd::Zero(nv);
                Eigen::VectorXcd vFull = Eigen::VectorXcd::Zero(nv);
                if (nInd > 0) {
                    const Eigen::VectorXcd qMech = N.cast<std::complex<double>>() * eta;
                    const Eigen::VectorXcd vMech = N.cast<std::complex<double>>() * etaDot;
                    for (int k = 0; k < nMech; ++k) {
                        const int idx = mechIndices[static_cast<std::size_t>(k)];
                        qFull(idx) = qMech(k);
                        vFull(idx) = vMech(k);
                    }
                }

                std::vector<RawEnergyRow> rows;
                std::vector<bool> dofClaimed(static_cast<std::size_t>(nv), false);
                std::set<int> flexOwnedBodies;

                // 1. Flexible bodies (Independent MNF/AutoFlex & SharedBody AutoFlex)
                if (runtime.flex) {
                    for (const auto& fr : *runtime.flex) {
                        QString flexName;
                        const auto afObj = doc.entity(QStringLiteral("autoFlexBodies"), fr.id);
                        if (!afObj.isEmpty() && afObj.value("bodyId").toInt(-1) == fr.bodyId)
                            flexName = afObj.value("name").toString().trimmed();
                        if (flexName.isEmpty()) {
                            const auto mnfObj = doc.entity(QStringLiteral("importedMnfBodies"), fr.id);
                            if (!mnfObj.isEmpty())
                                flexName = mnfObj.value("name").toString().trimmed();
                        }
                        if (flexName.isEmpty())
                            flexName = entityDisplayName(doc, QStringLiteral("bodies"), fr.bodyId, QStringLiteral("柔性体"));

                        if (fr.importedBody && fr.importedBody->IsActive()) {
                            flexOwnedBodies.insert(fr.bodyId);
                            const int off = static_cast<int>(fr.importedBody->GetOffset_w());
                            const int ndof = static_cast<int>(fr.importedBody->GetDOF_w());
                            if (off >= 0 && ndof > 0 && off + ndof <= nv) {
                                for (int d = 0; d < ndof; ++d)
                                    dofClaimed[static_cast<std::size_t>(off + d)] = true;
                                RawEnergyRow r;
                                r.name = flexName;
                                r.category = QStringLiteral("柔性体");
                                if (hasM)
                                    r.ke = quadHermitian(Mfull.block(off, off, ndof, ndof), vFull.segment(off, ndof));
                                if (hasK)
                                    r.se = quadHermitian(Kfull.block(off, off, ndof, ndof), qFull.segment(off, ndof));
                                if (hasR)
                                    r.de = quadHermitian(Rfull.block(off, off, ndof, ndof), vFull.segment(off, ndof));
                                rows.push_back(std::move(r));
                            }
                        } else if (fr.result.assembly && fr.result.assembly->IsActive()) {
                            const int off = static_cast<int>(fr.result.assembly->GetOffset_w());
                            const int ndof = static_cast<int>(fr.result.assembly->GetDOF_w());
                            if (off >= 0 && ndof > 0 && off + ndof <= nv) {
                                for (int d = 0; d < ndof; ++d)
                                    dofClaimed[static_cast<std::size_t>(off + d)] = true;
                                RawEnergyRow r;
                                r.name = flexName;
                                r.category = QStringLiteral("柔性体");
                                if (hasM)
                                    r.ke = quadHermitian(Mfull.block(off, off, ndof, ndof), vFull.segment(off, ndof));
                                if (hasK)
                                    r.se = quadHermitian(Kfull.block(off, off, ndof, ndof), qFull.segment(off, ndof));
                                if (hasR)
                                    r.de = quadHermitian(Rfull.block(off, off, ndof, ndof), vFull.segment(off, ndof));
                                rows.push_back(std::move(r));
                            }
                        }
                    }
                }

                // 2. Rigid bodies
                for (const auto& kv : system.nativeBodies) {
                    if (!kv.second || !kv.second->Variables().IsActive() || flexOwnedBodies.count(kv.first))
                        continue;
                    const int off = static_cast<int>(kv.second->GetOffset_w());
                    if (off < 0 || off + 6 > nv || dofClaimed[static_cast<std::size_t>(off)])
                        continue;
                    for (int d = 0; d < 6; ++d)
                        dofClaimed[static_cast<std::size_t>(off + d)] = true;
                    RawEnergyRow r;
                    r.name = entityDisplayName(doc, QStringLiteral("bodies"), kv.first, QStringLiteral("运动体"));
                    r.category = QStringLiteral("刚体");
                    if (hasM)
                        r.ke = quadHermitian(Mfull.block(off, off, 6, 6), vFull.segment<6>(off));
                    rows.push_back(std::move(r));
                }

                // 3. Springs / dampers
                for (const auto& sv : doc.collection("springs")) {
                    const auto o = sv.toObject();
                    if (!o.value("enabled").toBool(true))
                        continue;
                    const int sid = o.value("id").toInt(-1);
                    const std::string skey = std::to_string(sid);
                    auto sit = system.springs_map.find(skey);
                    if (sit == system.springs_map.end())
                        continue;
                    const auto& sp = sit->second;
                    const auto ma = findMarkerAny(sp.marker_I);
                    const auto mb = findMarkerAny(sp.marker_J);
                    if (!ma || !mb)
                        continue;

                    Eigen::Vector3cd dqI, dthI, dqJ, dthJ;
                    Eigen::Vector3cd dvI, dwI, dvJ, dwJ;
                    evalMarkerVariation(ma.get(), qFull, dqI, dthI);
                    evalMarkerVariation(mb.get(), qFull, dqJ, dthJ);
                    evalMarkerVariation(ma.get(), vFull, dvI, dwI);
                    evalMarkerVariation(mb.get(), vFull, dvJ, dwJ);

                    RawEnergyRow r;
                    r.name = entityDisplayName(doc, QStringLiteral("springs"), sid, QStringLiteral("弹簧"));
                    r.category = QStringLiteral("弹簧阻尼");
                    if (sp.dof_type == "TORSION") {
                        const Eigen::Vector3d ax = ma->GetAbsCoord().rot.GetZaxis().eigen().normalized();
                        const std::complex<double> dTheta = ax.cast<std::complex<double>>().dot(dthI - dthJ);
                        const std::complex<double> dOmega = ax.cast<std::complex<double>>().dot(dwI - dwJ);
                        r.se = 0.5 * std::max(0.0, sp.k) * std::norm(dTheta);
                        r.de = 0.5 * std::max(0.0, sp.c_linear) * std::norm(dOmega);
                    } else {
                        Eigen::Vector3d dir = (ma->GetAbsCoord().pos - mb->GetAbsCoord().pos).eigen();
                        if (dir.norm() > 1e-9)
                            dir.normalize();
                        else
                            dir = ma->GetAbsCoord().rot.GetZaxis().eigen().normalized();
                        const std::complex<double> dL = dir.cast<std::complex<double>>().dot(dqI - dqJ);
                        const std::complex<double> dLdot = dir.cast<std::complex<double>>().dot(dvI - dvJ);
                        r.se = 0.5 * std::max(0.0, sp.k) * std::norm(dL);
                        r.de = 0.5 * std::max(0.0, sp.c_linear) * std::norm(dLdot);
                    }
                    rows.push_back(std::move(r));
                }

                // 4. 6-DOF Bushings (stored in vectorForces with loadType == "Bushing")
                for (const auto& fv : doc.collection("vectorForces")) {
                    const auto o = fv.toObject();
                    if (!o.value("enabled").toBool(true) || o.value("loadType").toString() != QLatin1String("Bushing"))
                        continue;
                    const int bid = o.value("id").toInt(-1);
                    const std::string bkey = std::to_string(bid);
                    auto bit = system.bushings_map.find(bkey);
                    if (bit == system.bushings_map.end())
                        continue;
                    const auto& bu = bit->second;
                    const auto ma = findMarkerAny(bu.marker_I);
                    const auto mb = findMarkerAny(bu.marker_J);
                    if (!ma || !mb)
                        continue;

                    Eigen::Vector3cd dqI, dthI, dqJ, dthJ;
                    Eigen::Vector3cd dvI, dwI, dvJ, dwJ;
                    evalMarkerVariation(ma.get(), qFull, dqI, dthI);
                    evalMarkerVariation(mb.get(), qFull, dqJ, dthJ);
                    evalMarkerVariation(ma.get(), vFull, dvI, dwI);
                    evalMarkerVariation(mb.get(), vFull, dvJ, dwJ);

                    const Eigen::Matrix3d Rj = motion::MotionMatrix33<>(mb->GetAbsCoord().rot);
                    const Eigen::Vector3cd duLoc = Rj.transpose().cast<std::complex<double>>() * (dqI - dqJ);
                    const Eigen::Vector3cd dthLoc = Rj.transpose().cast<std::complex<double>>() * (dthI - dthJ);
                    const Eigen::Vector3cd dvLoc = Rj.transpose().cast<std::complex<double>>() * (dvI - dvJ);
                    const Eigen::Vector3cd dwLoc = Rj.transpose().cast<std::complex<double>>() * (dwI - dwJ);

                    RawEnergyRow r;
                    r.name = entityDisplayName(doc, QStringLiteral("vectorForces"), bid, QStringLiteral("衬套"));
                    r.category = QStringLiteral("衬套");
                    for (int d = 0; d < 3; ++d) {
                        r.se += 0.5 * std::max(0.0, bu.K[d]) * std::norm(duLoc(d))
                              + 0.5 * std::max(0.0, bu.K[3 + d]) * std::norm(dthLoc(d));
                        r.de += 0.5 * std::max(0.0, bu.C[d]) * std::norm(dvLoc(d))
                              + 0.5 * std::max(0.0, bu.C[3 + d]) * std::norm(dwLoc(d));
                    }
                    rows.push_back(std::move(r));
                }

                // 5. Effective field / servo / hydraulic / gravitational restoring & dissipative remainder
                double sumKE = 0.0, sumSE = 0.0, sumDE = 0.0;
                for (const auto& r : rows) {
                    sumKE += r.ke;
                    sumSE += r.se;
                    sumDE += r.de;
                }
                if (nInd > 0) {
                    const double uEff = quadHermitian(Keff, eta);
                    const double dEff = quadHermitian(Reff, etaDot);
                    const double remSE = (uEff > sumSE * 1.001 + 1e-14) ? (uEff - sumSE) : 0.0;
                    const double remDE = (dEff > sumDE * 1.001 + 1e-14) ? (dEff - sumDE) : 0.0;
                    if (remSE > 0.0 || remDE > 0.0) {
                        RawEnergyRow r;
                        r.name = QStringLiteral("重力/伺服/液电耦合场");
                        r.category = QStringLiteral("等效耦合场");
                        r.se = remSE;
                        r.de = remDE;
                        sumSE += remSE;
                        sumDE += remDE;
                        rows.push_back(std::move(r));
                    }
                }

                // 6. Pure 1D electrical/hydraulic/PID modes (no mechanical motion)
                if (sumKE <= 1e-18 && sumSE <= 1e-18 && sumDE <= 1e-18 && (n1D + nPid) > 0 &&
                    eigRes.participationMatrix.rows() == nx && bestCol < eigRes.participationMatrix.cols()) {
                    for (int sIdx = 2 * nInd; sIdx < nx; ++sIdx) {
                        const double pVal = std::max(0.0, eigRes.participationMatrix(sIdx, bestCol));
                        if (pVal <= 1e-6)
                            continue;
                        RawEnergyRow r;
                        r.name = (sIdx < outResult.stateNames.size()) ? outResult.stateNames[sIdx] : QStringLiteral("一阶状态%1").arg(sIdx + 1);
                        r.category = QStringLiteral("机电液一阶");
                        r.de = pVal;
                        sumDE += pVal;
                        rows.push_back(std::move(r));
                    }
                }

                QVector<ModalEnergyComponent> breakdown;
                breakdown.reserve(static_cast<int>(rows.size()));
                for (const auto& r : rows) {
                    ModalEnergyComponent comp;
                    comp.componentName = r.name;
                    comp.category = r.category;
                    comp.kineticEnergyPct = (sumKE > 1e-18) ? (100.0 * r.ke / sumKE) : 0.0;
                    comp.strainEnergyPct = (sumSE > 1e-18) ? (100.0 * r.se / sumSE) : 0.0;
                    comp.dampingEnergyPct = (sumDE > 1e-18) ? (100.0 * r.de / sumDE) : 0.0;
                    if (comp.kineticEnergyPct >= 0.01 || comp.strainEnergyPct >= 0.01 || comp.dampingEnergyPct >= 0.01)
                        breakdown.push_back(std::move(comp));
                }

                std::sort(breakdown.begin(), breakdown.end(), [](const ModalEnergyComponent& a, const ModalEnergyComponent& b) {
                    const double sa = a.kineticEnergyPct + a.strainEnergyPct + 0.5 * a.dampingEnergyPct;
                    const double sb = b.kineticEnergyPct + b.strainEnergyPct + 0.5 * b.dampingEnergyPct;
                    return sa > sb;
                });

                for (const auto& comp : breakdown) {
                    if (comp.kineticEnergyPct > mode.dominantKineticPct) {
                        mode.dominantKineticPct = comp.kineticEnergyPct;
                        mode.dominantKineticComponent = comp.componentName;
                    }
                    if (comp.strainEnergyPct > mode.dominantStrainPct) {
                        mode.dominantStrainPct = comp.strainEnergyPct;
                        mode.dominantStrainComponent = comp.componentName;
                    }
                }
                mode.energyBreakdown = std::move(breakdown);
            }
        }

        outResult.modes = std::move(rawModes);
        outResult.valid = true;
        outResult.diagnostics.append(
            QStringLiteral("状态空间提取完成：状态阶数 nx=%1，含独立机械模态 2×%2、一阶机电液 %3、PID积分 %4；输入 nu=%5，输出 ny=%6，提取系统特征模态 %7 阶。")
                .arg(nx)
                .arg(nInd)
                .arg(n1D)
                .arg(nPid)
                .arg(nu)
                .arg(ny)
                .arg(outResult.modes.size()));

        if (callbacks.progress)
            callbacks.progress(1.0);
        error.clear();
        return true;
    } catch (const NativeStaticCancelled&) {
        error.clear();
        return false;
    } catch (const std::exception& ex) {
        error = QString::fromUtf8(ex.what());
    } catch (...) {
        error = QStringLiteral("线性化与复模态计算发生未知异常。");
    }
    return false;
}

QJsonObject LinearizedStateSpaceResult::toJsonObject() const
{
    const auto matToJson = [](const Eigen::MatrixXd& mat) {
        QJsonArray rows;
        for (int r = 0; r < mat.rows(); ++r) {
            QJsonArray row;
            for (int c = 0; c < mat.cols(); ++c)
                row.append(mat(r, c));
            rows.append(row);
        }
        return rows;
    };

    QJsonObject op;
    op.insert(QStringLiteral("mode"),
              operatingPointMode == LinearizationOperatingPointMode::StaticEquilibrium
                  ? QStringLiteral("StaticEquilibrium")
                  : (operatingPointMode == LinearizationOperatingPointMode::SolvedFrame
                         ? QStringLiteral("SolvedFrame")
                         : QStringLiteral("InitialAssembled")));
    op.insert(QStringLiteral("timeSec"), operatingTimeSec);
    op.insert(QStringLiteral("solvedFrameIndex"), solvedFrameIndex);
    op.insert(QStringLiteral("equilibriumForceResidual"), equilibriumForceResidual);
    op.insert(QStringLiteral("equilibriumConstraintResidual"), equilibriumConstraintResidual);

    QJsonObject dims;
    dims.insert(QStringLiteral("nx"), static_cast<int>(A.rows()));
    dims.insert(QStringLiteral("nu"), static_cast<int>(B.cols()));
    dims.insert(QStringLiteral("ny"), static_cast<int>(C.rows()));
    dims.insert(QStringLiteral("totalVelocityDofs"), totalVelocityDofs);
    dims.insert(QStringLiteral("mechanicalVelocityDofs"), mechanicalVelocityDofs);
    dims.insert(QStringLiteral("constraintEquations"), constraintEquations);
    dims.insert(QStringLiteral("constraintRank"), constraintRank);
    dims.insert(QStringLiteral("independentMechanicalDofs"), independentMechanicalDofs);
    dims.insert(QStringLiteral("firstOrderStateCount"), firstOrderStateCount);
    dims.insert(QStringLiteral("pidIntegralStateCount"), pidIntegralStateCount);

    QJsonArray statesArr, inputsArr, outputsArr, modesArr, rawEigArr, diagArr;
    for (int i = 0; i < stateNames.size(); ++i) {
        QJsonObject s;
        s.insert(QStringLiteral("index"), i + 1);
        s.insert(QStringLiteral("name"), stateNames[i]);
        s.insert(QStringLiteral("unit"), i < stateUnits.size() ? stateUnits[i] : QString());
        s.insert(QStringLiteral("operatingValue"), i < operatingStateValues.size() ? operatingStateValues(i) : 0.0);
        statesArr.append(s);
    }
    for (int i = 0; i < inputNames.size(); ++i) {
        QJsonObject u;
        u.insert(QStringLiteral("index"), i + 1);
        u.insert(QStringLiteral("name"), inputNames[i]);
        u.insert(QStringLiteral("unit"), i < inputUnits.size() ? inputUnits[i] : QString());
        u.insert(QStringLiteral("operatingValue"), i < operatingInputValues.size() ? operatingInputValues(i) : 0.0);
        inputsArr.append(u);
    }
    for (int i = 0; i < outputNames.size(); ++i) {
        QJsonObject y;
        y.insert(QStringLiteral("index"), i + 1);
        y.insert(QStringLiteral("name"), outputNames[i]);
        y.insert(QStringLiteral("unit"), i < outputUnits.size() ? outputUnits[i] : QString());
        y.insert(QStringLiteral("operatingValue"), i < operatingOutputValues.size() ? operatingOutputValues(i) : 0.0);
        outputsArr.append(y);
    }
    for (const auto& ev : rawEigenvalues) {
        QJsonObject e;
        e.insert(QStringLiteral("real"), ev.real());
        e.insert(QStringLiteral("imag"), ev.imag());
        rawEigArr.append(e);
    }
    for (const auto& m : modes) {
        QJsonObject mo;
        mo.insert(QStringLiteral("modeIndex"), m.modeIndex);
        mo.insert(QStringLiteral("isComplexPair"), m.isComplexPair);
        mo.insert(QStringLiteral("realPart"), m.realPart);
        mo.insert(QStringLiteral("imagPart"), m.imagPart);
        mo.insert(QStringLiteral("dampedFreqHz"), m.dampedFreqHz);
        mo.insert(QStringLiteral("undampedFreqHz"), m.undampedFreqHz);
        mo.insert(QStringLiteral("dampingRatioPct"), m.dampingRatioPct);
        mo.insert(QStringLiteral("timeConstantSec"), m.timeConstantSec);
        mo.insert(QStringLiteral("dominantStateIndex"), m.dominantStateIndex + 1);
        mo.insert(QStringLiteral("dominantStateName"), m.dominantStateName);
        mo.insert(QStringLiteral("participationPct"), m.participationPct);
        mo.insert(QStringLiteral("stabilityStatus"), m.stabilityStatus);
        mo.insert(QStringLiteral("dominantKineticComponent"), m.dominantKineticComponent);
        mo.insert(QStringLiteral("dominantKineticPct"), m.dominantKineticPct);
        mo.insert(QStringLiteral("dominantStrainComponent"), m.dominantStrainComponent);
        mo.insert(QStringLiteral("dominantStrainPct"), m.dominantStrainPct);
        QJsonArray ebArr;
        for (const auto& eb : m.energyBreakdown) {
            QJsonObject eo;
            eo.insert(QStringLiteral("componentName"), eb.componentName);
            eo.insert(QStringLiteral("category"), eb.category);
            eo.insert(QStringLiteral("kineticEnergyPct"), eb.kineticEnergyPct);
            eo.insert(QStringLiteral("strainEnergyPct"), eb.strainEnergyPct);
            eo.insert(QStringLiteral("dampingEnergyPct"), eb.dampingEnergyPct);
            ebArr.append(eo);
        }
        mo.insert(QStringLiteral("energyBreakdown"), ebArr);
        modesArr.append(mo);
    }
    for (const auto& d : diagnostics)
        diagArr.append(d);

    QJsonObject mats;
    mats.insert(QStringLiteral("A"), matToJson(A));
    mats.insert(QStringLiteral("B"), matToJson(B));
    mats.insert(QStringLiteral("C"), matToJson(C));
    mats.insert(QStringLiteral("D"), matToJson(D));

    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("MxMotionLinearStateSpace"));
    root.insert(QStringLiteral("formatVersion"), 1);
    root.insert(QStringLiteral("operatingPoint"), op);
    root.insert(QStringLiteral("dimensions"), dims);
    root.insert(QStringLiteral("states"), statesArr);
    root.insert(QStringLiteral("inputs"), inputsArr);
    root.insert(QStringLiteral("outputs"), outputsArr);
    root.insert(QStringLiteral("matrices"), mats);
    root.insert(QStringLiteral("rawEigenvalues"), rawEigArr);
    root.insert(QStringLiteral("modes"), modesArr);
    root.insert(QStringLiteral("diagnostics"), diagArr);
    return root;
}

bool LinearizedStateSpaceResult::exportToJson(const QString& filePath, QString& error) const
{
    if (!valid) {
        error = QStringLiteral("尚无有效的线性化结果可供导出。");
        return false;
    }
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("无法写入 JSON 文件：%1").arg(filePath);
        return false;
    }
    const QJsonDocument doc(toJsonObject());
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    error.clear();
    return true;
}

bool LinearizedStateSpaceResult::exportToCsv(const QString& filePath, QString& error) const
{
    if (!valid) {
        error = QStringLiteral("尚无有效的线性化结果可供导出。");
        return false;
    }
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("无法写入 CSV 文件：%1").arg(filePath);
        return false;
    }
    // UTF-8 BOM for spreadsheet compatibility
    file.write("\xEF\xBB\xBF", 3);
    QTextStream out(&file);
    out.setCodec("UTF-8");

    out << QStringLiteral("# MxMotion 状态空间线性化与复模态分析报告\n");
    out << QStringLiteral("工作点时间 s,") << QString::number(operatingTimeSec, 'g', 12)
        << QStringLiteral(",状态维数 nx,") << A.rows()
        << QStringLiteral(",输入维数 nu,") << B.cols()
        << QStringLiteral(",输出维数 ny,") << C.rows() << QStringLiteral("\n\n");

    out << QStringLiteral("系统复模态特征表\n");
    out << QStringLiteral("阶次,模态类型,特征值实部 1/s,特征值虚部 rad/s,有阻尼频率 Hz,无阻尼频率 Hz,阻尼比 %,时间常数 s,主导状态,参与因子 %,主导动能构件,动能占比 %,主导应变能构件,应变能占比 %,稳定性\n");
    for (const auto& m : modes) {
        out << m.modeIndex << QStringLiteral(",")
            << (m.isComplexPair ? QStringLiteral("振荡共轭对") : QStringLiteral("实根模态")) << QStringLiteral(",")
            << QString::number(m.realPart, 'g', 12) << QStringLiteral(",")
            << QString::number(m.imagPart, 'g', 12) << QStringLiteral(",")
            << QString::number(m.dampedFreqHz, 'g', 12) << QStringLiteral(",")
            << QString::number(m.undampedFreqHz, 'g', 12) << QStringLiteral(",")
            << QString::number(m.dampingRatioPct, 'g', 12) << QStringLiteral(",")
            << QString::number(m.timeConstantSec, 'g', 12) << QStringLiteral(",")
            << escapeCsvCell(m.dominantStateName) << QStringLiteral(",")
            << QString::number(m.participationPct, 'g', 8) << QStringLiteral(",")
            << escapeCsvCell(m.dominantKineticComponent) << QStringLiteral(",")
            << QString::number(m.dominantKineticPct, 'g', 6) << QStringLiteral(",")
            << escapeCsvCell(m.dominantStrainComponent) << QStringLiteral(",")
            << QString::number(m.dominantStrainPct, 'g', 6) << QStringLiteral(",")
            << m.stabilityStatus << QStringLiteral("\n");
    }
    out << QStringLiteral("\n");

    out << QStringLiteral("系统模态能量分布表\n");
    out << QStringLiteral("模态阶次,无阻尼频率 Hz,构件或元件名称,类别,动能占比 %,应变能占比 %,耗散能占比 %\n");
    for (const auto& m : modes) {
        for (const auto& eb : m.energyBreakdown) {
            out << m.modeIndex << QStringLiteral(",")
                << QString::number(m.undampedFreqHz, 'g', 10) << QStringLiteral(",")
                << escapeCsvCell(eb.componentName) << QStringLiteral(",")
                << escapeCsvCell(eb.category) << QStringLiteral(",")
                << QString::number(eb.kineticEnergyPct, 'f', 3) << QStringLiteral(",")
                << QString::number(eb.strainEnergyPct, 'f', 3) << QStringLiteral(",")
                << QString::number(eb.dampingEnergyPct, 'f', 3) << QStringLiteral("\n");
        }
    }
    out << QStringLiteral("\n");

    const auto writeMatrixSection = [&](const QString& title,
                                        const Eigen::MatrixXd& mat,
                                        const QStringList& rowLabels,
                                        const QStringList& colLabels) {
        out << title << QStringLiteral(" · ") << mat.rows() << QStringLiteral("x") << mat.cols() << QStringLiteral("\n");
        if (mat.rows() == 0 || mat.cols() == 0) {
            out << QStringLiteral("空矩阵\n\n");
            return;
        }
        out << QStringLiteral("行\\列");
        for (int c = 0; c < mat.cols(); ++c) {
            const QString cl = (c < colLabels.size()) ? colLabels[c] : QStringLiteral("c%1").arg(c + 1);
            out << QStringLiteral(",") << escapeCsvCell(cl);
        }
        out << QStringLiteral("\n");
        for (int r = 0; r < mat.rows(); ++r) {
            const QString rl = (r < rowLabels.size()) ? rowLabels[r] : QStringLiteral("r%1").arg(r + 1);
            out << escapeCsvCell(rl);
            for (int c = 0; c < mat.cols(); ++c)
                out << QStringLiteral(",") << QString::number(mat(r, c), 'g', 15);
            out << QStringLiteral("\n");
        }
        out << QStringLiteral("\n");
    };

    writeMatrixSection(QStringLiteral("状态矩阵 A"), A, stateNames, stateNames);
    writeMatrixSection(QStringLiteral("输入矩阵 B"), B, stateNames, inputNames);
    writeMatrixSection(QStringLiteral("输出矩阵 C"), C, outputNames, stateNames);
    writeMatrixSection(QStringLiteral("直通矩阵 D"), D, outputNames, inputNames);

    file.close();
    error.clear();
    return true;
}

bool LinearizedStateSpaceResult::exportToMatlabScript(const QString& filePath, QString& error) const
{
    if (!valid) {
        error = QStringLiteral("尚无有效的线性化结果可供导出。");
        return false;
    }
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("无法写入 MATLAB 脚本文件：%1").arg(filePath);
        return false;
    }
    QTextStream out(&file);
    out.setCodec("UTF-8");

    out << QStringLiteral("%% MxMotion 连续时间状态空间模型与复模态脚本\n");
    out << QStringLiteral("% 工作点时刻 t0 = ") << QString::number(operatingTimeSec, 'g', 12) << QStringLiteral(" s\n");
    out << QStringLiteral("% 状态方程: dx/dt = A * x + B * u\n");
    out << QStringLiteral("% 输出方程: y     = C * x + D * u\n\n");

    out << QStringLiteral("t0 = ") << QString::number(operatingTimeSec, 'g', 15) << QStringLiteral(";\n\n");

    const auto writeCellStrings = [&](const char* varName, const QStringList& list, const char* fallbackPrefix) {
        out << QLatin1String(varName) << QStringLiteral(" = {");
        for (int i = 0; i < list.size(); ++i) {
            if (i > 0)
                out << QStringLiteral(", ");
            const QString item = list[i].isEmpty()
                                     ? sanitizeMatlabIdentifier(QString(), QString::fromLatin1(fallbackPrefix) + QString::number(i + 1))
                                     : escapeMatlabSingleQuoted(list[i]);
            out << QStringLiteral("'") << item << QStringLiteral("'");
        }
        out << QStringLiteral("};\n");
    };

    writeCellStrings("state_names", stateNames, "x");
    writeCellStrings("state_units", stateUnits, "");
    writeCellStrings("input_names", inputNames, "u");
    writeCellStrings("input_units", inputUnits, "");
    writeCellStrings("output_names", outputNames, "y");
    writeCellStrings("output_units", outputUnits, "");
    out << "\n";

    const auto writeMatlabMatrix = [&](const char* name, const Eigen::MatrixXd& mat) {
        if (mat.rows() == 0 || mat.cols() == 0) {
            out << name << " = zeros(" << mat.rows() << ", " << mat.cols() << ");\n\n";
            return;
        }
        out << name << " = [\n";
        for (int r = 0; r < mat.rows(); ++r) {
            out << "  ";
            for (int c = 0; c < mat.cols(); ++c) {
                if (c > 0)
                    out << ", ";
                out << QString::number(mat(r, c), 'g', 16);
            }
            out << (r + 1 < mat.rows() ? ";\n" : "\n");
        }
        out << "];\n\n";
    };

    writeMatlabMatrix("A", A);
    writeMatlabMatrix("B", B);
    writeMatlabMatrix("C", C);
    writeMatlabMatrix("D", D);

    out << "if exist('ss', 'file') == 2\n";
    out << "    sys = ss(A, B, C, D);\n";
    if (!stateNames.isEmpty())
        out << "    sys.StateName = state_names;\n";
    if (!inputNames.isEmpty())
        out << "    sys.InputName = input_names;\n";
    if (!outputNames.isEmpty())
        out << "    sys.OutputName = output_names;\n";
    out << "end\n";
    out << "eigenvalues = eig(A);\n";

    file.close();
    error.clear();
    return true;
}

const FrequencyChannelMetrics* FrequencyResponseResult::findMetrics(int inputIdx, int outputIdx) const
{
    for (const auto& m : channelMetrics) {
        if (m.inputIndex == inputIdx && m.outputIndex == outputIdx)
            return &m;
    }
    return nullptr;
}

bool FrequencyResponseResult::exportToCsv(const QString& filePath, QString& error) const
{
    if (!valid || frequenciesHz.empty() || H.size() != frequenciesHz.size()) {
        error = QStringLiteral("尚无有效的频域强迫振动响应结果可供导出。");
        return false;
    }
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("无法写入频响 CSV 文件：%1").arg(filePath);
        return false;
    }
    file.write("\xEF\xBB\xBF", 3);
    QTextStream out(&file);
    out.setCodec("UTF-8");

    const int ny = static_cast<int>(H.front().rows());
    const int nu = static_cast<int>(H.front().cols());

    out << QStringLiteral("# MxMotion 多工作状态频域强迫振动频响 FRF 分析报告\n");
    out << QStringLiteral("工作点工况,") << escapeCsvCell(operatingLabel)
        << QStringLiteral(",工作点时间 s,") << QString::number(operatingTimeSec, 'g', 12)
        << QStringLiteral(",简谐激励幅值 U0,") << QString::number(excitationAmplitude, 'g', 12)
        << QStringLiteral(",频点数,") << frequenciesHz.size() << QStringLiteral("\n\n");

    out << QStringLiteral("通道峰值与隔振特征指标\n");
    out << QStringLiteral("激励输入通道,响应输出通道,准静态增益 dB,共振峰频率 Hz,峰值传递率 线性,峰值增益 dB,峰值强迫响应幅值,频带RMS增益,0dB隔振起始频率 Hz\n");
    for (const auto& m : channelMetrics) {
        const QString uName = (m.inputIndex >= 0 && m.inputIndex < inputNames.size()) ? inputNames[m.inputIndex] : QStringLiteral("u%1").arg(m.inputIndex + 1);
        const QString yName = (m.outputIndex >= 0 && m.outputIndex < outputNames.size()) ? outputNames[m.outputIndex] : QStringLiteral("y%1").arg(m.outputIndex + 1);
        out << escapeCsvCell(uName) << QStringLiteral(",")
            << escapeCsvCell(yName) << QStringLiteral(",")
            << QString::number(m.dcGainDb, 'f', 3) << QStringLiteral(",")
            << QString::number(m.peakFreqHz, 'g', 8) << QStringLiteral(",")
            << QString::number(m.peakGainLinear, 'g', 8) << QStringLiteral(",")
            << QString::number(m.peakGainDb, 'f', 3) << QStringLiteral(",")
            << QString::number(m.peakForcedAmplitude, 'g', 8) << QStringLiteral(",")
            << QString::number(m.rmsGainLinear, 'g', 8) << QStringLiteral(",")
            << (m.isolationStartFreqHz > 0.0 ? QString::number(m.isolationStartFreqHz, 'g', 8) : QStringLiteral("无")) << QStringLiteral("\n");
    }
    out << QStringLiteral("\n");

    out << QStringLiteral("频域传递函数与强迫稳态响应曲线\n");
    out << QStringLiteral("频率 Hz");
    for (int u = 0; u < nu; ++u) {
        const QString uName = (u < inputNames.size()) ? inputNames[u] : QStringLiteral("u%1").arg(u + 1);
        for (int y = 0; y < ny; ++y) {
            const QString yName = (y < outputNames.size()) ? outputNames[y] : QStringLiteral("y%1").arg(y + 1);
            const QString pairTag = QStringLiteral("%1 -> %2").arg(uName, yName);
            out << QStringLiteral(",") << escapeCsvCell(pairTag + QStringLiteral(" 线性幅值"))
                << QStringLiteral(",") << escapeCsvCell(pairTag + QStringLiteral(" 增益 dB"))
                << QStringLiteral(",") << escapeCsvCell(pairTag + QStringLiteral(" 相位 °"))
                << QStringLiteral(",") << escapeCsvCell(pairTag + QStringLiteral(" 强迫幅值"));
        }
    }
    out << QStringLiteral("\n");

    const double u0 = std::abs(excitationAmplitude);
    for (std::size_t k = 0; k < frequenciesHz.size(); ++k) {
        out << QString::number(frequenciesHz[k], 'g', 12);
        const auto& Hk = H[k];
        for (int u = 0; u < nu; ++u) {
            for (int y = 0; y < ny; ++y) {
                const std::complex<double> h = Hk(y, u);
                const double mag = std::abs(h);
                const double db = 20.0 * std::log10(std::max(1.0e-12, mag));
                const double phDeg = std::atan2(h.imag(), h.real()) * kRadToDeg;
                out << QStringLiteral(",") << QString::number(mag, 'g', 12)
                    << QStringLiteral(",") << QString::number(db, 'f', 4)
                    << QStringLiteral(",") << QString::number(phDeg, 'f', 3)
                    << QStringLiteral(",") << QString::number(mag * u0, 'g', 12);
            }
        }
        out << QStringLiteral("\n");
    }

    file.close();
    error.clear();
    return true;
}

bool MotionLinearizationEngine::computeFrequencyResponse(const LinearizedStateSpaceResult& stateSpace,
                                                         const FrequencyResponseConfig& config,
                                                         FrequencyResponseResult& outFrf,
                                                         QString& error)
{
    outFrf = FrequencyResponseResult{};
    if (!stateSpace.valid || stateSpace.A.rows() <= 0) {
        error = QStringLiteral("线性化状态空间模型无效，无法计算频域强迫振动频响。");
        return false;
    }
    const int nu = static_cast<int>(stateSpace.B.cols());
    const int ny = static_cast<int>(stateSpace.C.rows());
    if (nu <= 0 || ny <= 0) {
        error = QStringLiteral("频域强迫振动分析至少需要 1 个激励输入通道 u 与 1 个响应输出通道 y，当前 nu=%1, ny=%2。")
                    .arg(nu)
                    .arg(ny);
        return false;
    }

    const double fMin = std::max(1.0e-4, config.freqMinHz);
    const double fMax = std::max(fMin * 1.001, config.freqMaxHz);
    const int nBasePts = std::max(16, config.numPoints);

    std::vector<motion::modal::StateSpaceEigenMode> modalModes;
    if (config.adaptiveResonanceGrid) {
        modalModes.reserve(static_cast<std::size_t>(stateSpace.modes.size()));
        for (const auto& m : stateSpace.modes) {
            motion::modal::StateSpaceEigenMode em;
            em.modeIndex = m.modeIndex;
            em.isComplexPair = m.isComplexPair;
            em.realPart = m.realPart;
            em.imagPart = m.imagPart;
            em.dampedFreqHz = m.dampedFreqHz;
            em.undampedFreqHz = m.undampedFreqHz;
            em.dampingRatioPct = m.dampingRatioPct;
            em.timeConstantSec = m.timeConstantSec;
            modalModes.push_back(em);
        }
    }

    outFrf.frequenciesHz = motion::modal::BuildAdaptiveFrequencyGrid(
        fMin, fMax, nBasePts, config.logScale, modalModes);
    if (outFrf.frequenciesHz.empty()) {
        error = QStringLiteral("生成扫频网格失败。");
        return false;
    }

    if (!motion::modal::EvaluateStateSpaceFRF(
            stateSpace.A, stateSpace.B, stateSpace.C, stateSpace.D, outFrf.frequenciesHz, outFrf.H)) {
        error = QStringLiteral("状态空间频响传递函数矩阵求解失败。");
        return false;
    }

    outFrf.operatingPointMode = stateSpace.operatingPointMode;
    outFrf.operatingTimeSec = stateSpace.operatingTimeSec;
    outFrf.excitationAmplitude = std::abs(config.excitationAmplitude) > 1e-15 ? std::abs(config.excitationAmplitude) : 1.0;
    if (stateSpace.operatingPointMode == LinearizationOperatingPointMode::StaticEquilibrium) {
        outFrf.operatingLabel = QStringLiteral("静力平衡 · t=%1 s").arg(stateSpace.operatingTimeSec, 0, 'g', 5);
    } else if (stateSpace.operatingPointMode == LinearizationOperatingPointMode::SolvedFrame) {
        outFrf.operatingLabel = QStringLiteral("求解帧 #%1 · t=%2 s")
                                    .arg(stateSpace.solvedFrameIndex)
                                    .arg(stateSpace.operatingTimeSec, 0, 'g', 5);
    } else {
        outFrf.operatingLabel = QStringLiteral("初始装配 · t=%1 s").arg(stateSpace.operatingTimeSec, 0, 'g', 5);
    }

    outFrf.inputKeys = stateSpace.inputKeys;
    outFrf.inputNames = stateSpace.inputNames;
    outFrf.inputUnits = stateSpace.inputUnits;
    outFrf.outputKeys = stateSpace.outputKeys;
    outFrf.outputNames = stateSpace.outputNames;
    outFrf.outputUnits = stateSpace.outputUnits;

    const std::size_t nFreq = outFrf.frequenciesHz.size();
    outFrf.channelMetrics.reserve(nu * ny);
    for (int u = 0; u < nu; ++u) {
        for (int y = 0; y < ny; ++y) {
            FrequencyChannelMetrics cm;
            cm.inputIndex = u;
            cm.outputIndex = y;

            const double mag0 = std::abs(outFrf.H.front()(y, u));
            cm.dcGainLinear = mag0;
            cm.dcGainDb = 20.0 * std::log10(std::max(1.0e-12, mag0));

            std::size_t peakIdx = 0;
            double maxMag = -1.0;
            double intSq = 0.0;
            for (std::size_t k = 0; k < nFreq; ++k) {
                const std::complex<double> h = outFrf.H[k](y, u);
                const double mag = std::abs(h);
                if (mag > maxMag) {
                    maxMag = mag;
                    peakIdx = k;
                    cm.peakPhaseDeg = std::atan2(h.imag(), h.real()) * kRadToDeg;
                }
                if (k > 0) {
                    const double magPrev = std::abs(outFrf.H[k - 1](y, u));
                    const double df = outFrf.frequenciesHz[k] - outFrf.frequenciesHz[k - 1];
                    intSq += 0.5 * (magPrev * magPrev + mag * mag) * std::max(0.0, df);
                }
            }

            cm.peakGainLinear = std::max(0.0, maxMag);
            cm.peakGainDb = 20.0 * std::log10(std::max(1.0e-12, cm.peakGainLinear));
            cm.peakFreqHz = outFrf.frequenciesHz[peakIdx];
            cm.peakForcedAmplitude = cm.peakGainLinear * outFrf.excitationAmplitude;
            const double spanHz = std::max(1.0e-9, outFrf.frequenciesHz.back() - outFrf.frequenciesHz.front());
            cm.rmsGainLinear = (nFreq >= 2) ? std::sqrt(intSq / spanHz) : cm.peakGainLinear;

            // Detect 0 dB (|H| <= 1.0) vibration isolation crossover frequency above resonance peak
            cm.isolationStartFreqHz = -1.0;
            if (cm.peakGainLinear <= 1.0) {
                cm.isolationStartFreqHz = outFrf.frequenciesHz.front();
            } else if (std::abs(outFrf.H.back()(y, u)) <= 1.0) {
                std::size_t isoIdx = nFreq - 1;
                while (isoIdx > peakIdx && std::abs(outFrf.H[isoIdx - 1](y, u)) <= 1.0)
                    --isoIdx;
                if (isoIdx > 0) {
                    const double mPrev = std::abs(outFrf.H[isoIdx - 1](y, u));
                    const double mCur = std::abs(outFrf.H[isoIdx](y, u));
                    const double fPrev = outFrf.frequenciesHz[isoIdx - 1];
                    const double fCur = outFrf.frequenciesHz[isoIdx];
                    const double alpha = (mPrev > mCur + 1e-12) ? ((mPrev - 1.0) / (mPrev - mCur)) : 1.0;
                    cm.isolationStartFreqHz = fPrev + std::clamp(alpha, 0.0, 1.0) * (fCur - fPrev);
                } else {
                    cm.isolationStartFreqHz = outFrf.frequenciesHz[isoIdx];
                }
            }

            outFrf.channelMetrics.push_back(cm);
        }
    }

    outFrf.valid = true;
    error.clear();
    return true;
}

} // namespace MotionOcc
