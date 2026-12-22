#pragma execution_character_set("utf-8")

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")

#include "MotionSimulinkCosimEngine.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "NativeMotionRuntime.h"
#include "MxNativeParameterBinding.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurements.h"
#include "NativeActuatorAxis.h"
#include "MotionPortMapping.h"
#include <QSet>
#include <QSaveFile>
#include "mMotionElectroExport.h"

#include "motion/physics/ElectricDrive.h"
#include "motion/physics/ElectricMotor.h"
#include "motion/physics/HydraulicCircuit.h"
#include "motion/physics/HydraulicCylinder.h"
#include "motion/physics/HydraulicMotor.h"
#include "motion/physics/IntegratedActuators.h"
#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorLinearForce.h"
#include "motion/physics/LinkMotorRotation.h"
#include "motion/physics/LinkMotorRotationTorque.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>

namespace MxMotionExt
{
    namespace
    {
        constexpr double kCosimWireMagic = 20260808.0;
        constexpr double kRadToDeg = 57.2957795130823208768;
        constexpr double kDegToRad = 0.01745329251994329577;

        struct WsaScope
        {
            bool ok = false;
            WsaScope()
            {
                WSADATA wsa{};
                ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
            }
            ~WsaScope()
            {
                if (ok)
                    WSACleanup();
            }
        };

        struct ScopedSocket
        {
            SOCKET s = INVALID_SOCKET;
            ScopedSocket() = default;
            explicit ScopedSocket(SOCKET sock) : s(sock) {}
            ~ScopedSocket() { reset(); }
            ScopedSocket(const ScopedSocket&) = delete;
            ScopedSocket& operator=(const ScopedSocket&) = delete;
            void reset(SOCKET next = INVALID_SOCKET)
            {
                if (s != INVALID_SOCKET)
                {
                    closesocket(s);
                    s = INVALID_SOCKET;
                }
                s = next;
            }
        };

        void enableTcpLowLatency(SOCKET s)
        {
            if (s == INVALID_SOCKET)
                return;
            BOOL nodelay = TRUE;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
            int bufSz = 65536;
            setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&bufSz), sizeof(bufSz));
            setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&bufSz), sizeof(bufSz));
        }

        bool sendAllBytes(SOCKET s, const char* data, int totalBytes, QString& outError)
        {
            int sent = 0;
            while (sent < totalBytes)
            {
                const int n = ::send(s, data + sent, totalBytes - sent, 0);
                if (n <= 0)
                {
                    outError = QStringLiteral("TCP 发送协同数据包失败 (WSAError=%1)。").arg(WSAGetLastError());
                    return false;
                }
                sent += n;
            }
            return true;
        }

        bool sendDoubles(SOCKET s, const std::vector<double>& vals, QString& outError)
        {
            if (vals.empty())
                return true;
            return sendAllBytes(s,
                                reinterpret_cast<const char*>(vals.data()),
                                static_cast<int>(vals.size() * sizeof(double)),
                                outError);
        }

        enum class RecvResult { Ok, Cancelled, Timeout, ClosedOrError };

        RecvResult recvAllBytesCancellable(SOCKET s,
                                           char* buf,
                                           int totalBytes,
                                           double timeoutSec,
                                           const std::function<bool()>& stopRequested,
                                           QString& outError)
        {
            QElapsedTimer timer;
            timer.start();
            const qint64 maxMs = static_cast<qint64>(std::max(1.0, timeoutSec) * 1000.0);
            int got = 0;
            while (got < totalBytes)
            {
                if (stopRequested && stopRequested())
                    return RecvResult::Cancelled;
                if (timer.elapsed() > maxMs)
                {
                    outError = QStringLiteral("等待外部控制端步进数据超时 (> %1 s)。").arg(timeoutSec, 0, 'f', 1);
                    return RecvResult::Timeout;
                }

                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(s, &rfds);
                timeval tv{};
                tv.tv_sec = 0;
                tv.tv_usec = 50000; // 50 ms 轮询片，确保随时响应用户取消
                const int sel = ::select(0, &rfds, nullptr, nullptr, &tv);
                if (sel < 0)
                {
                    outError = QStringLiteral("TCP select 异常 (WSAError=%1)。").arg(WSAGetLastError());
                    return RecvResult::ClosedOrError;
                }
                if (sel == 0)
                    continue;

                const int n = ::recv(s, buf + got, totalBytes - got, 0);
                if (n == 0)
                {
                    outError = QStringLiteral("外部控制端已关闭 TCP 连接。");
                    return RecvResult::ClosedOrError;
                }
                if (n < 0)
                {
                    const int werr = WSAGetLastError();
                    if (werr == WSAEINTR || werr == WSAEWOULDBLOCK)
                        continue;
                    outError = QStringLiteral("TCP 接收协同数据异常 (WSAError=%1)。").arg(werr);
                    return RecvResult::ClosedOrError;
                }
                got += n;
            }
            return RecvResult::Ok;
        }

        RecvResult recvDoublesCancellable(SOCKET s,
                                          std::vector<double>& outVals,
                                          int count,
                                          double timeoutSec,
                                          const std::function<bool()>& stopRequested,
                                          QString& outError)
        {
            outVals.assign(static_cast<std::size_t>(std::max(0, count)), 0.0);
            if (count <= 0)
                return RecvResult::Ok;
            return recvAllBytesCancellable(s,
                                           reinterpret_cast<char*>(outVals.data()),
                                           static_cast<int>(count * sizeof(double)),
                                           timeoutSec,
                                           stopRequested,
                                           outError);
        }

        class ScaledSetpointFunction final : public motion::MotionFunction
        {
        public:
            ScaledSetpointFunction(std::shared_ptr<motion::MotionFunction_Setpoint> sp, double factor)
                : m_sp(std::move(sp)), m_factor(factor)
            {}
            ScaledSetpointFunction* Clone() const override { return new ScaledSetpointFunction(*this); }
            FunctionType Get_Type() const override { return FUNCT_CUSTOM; }
            double Get_y(double x) const override { return m_sp ? (m_sp->Get_y(x) * m_factor) : 0.0; }
        private:
            std::shared_ptr<motion::MotionFunction_Setpoint> m_sp;
            double m_factor = 1.0;
        };

        motion::MotionFrame<> makeLinearMotorFrame(const motion::MotionFrame<>& frame)
        {
            const motion::MotionMatrix33<> rotation(frame.GetRot());
            motion::MotionMatrix33<> axes;
            axes.Set_A_axis(rotation.Get_A_Zaxis(), rotation.Get_A_Xaxis(), rotation.Get_A_Yaxis());
            return motion::MotionFrame<>(frame.GetPos(), axes.Get_A_quaternion());
        }



        QString escapeMatlabSingleQuoted(const QString& s)
        {
            QString out = s;
            out.replace(QLatin1Char('\''), QStringLiteral("''"));
            return out;
        }

        QString asciiSafeDescription(const QString& raw, const QString& fallback)
        {
            QString out;
            out.reserve(raw.size());
            for (QChar ch : raw)
            {
                if (ch.unicode() >= 32 && ch.unicode() < 127 && ch != QLatin1Char('\'') && ch != QLatin1Char('\\'))
                    out.append(ch);
                else if (ch.isSpace())
                    out.append(QLatin1Char(' '));
            }
            out = out.simplified();
            return out.isEmpty() ? fallback : out;
        }

        std::map<int, motion::state_kinematic> collectLiveBodyStates(MotionOcc::NativeMotionSystem& system)
        {
            std::map<int, motion::state_kinematic> out;
            for (const auto& kv : system.nativeBodies)
            {
                if (!kv.second)
                    continue;
                const auto& body = *kv.second;
                motion::state_kinematic s{};
                const auto setV = [](motion::MotionVec3& dst, const motion::MotionVector<>& v) {
                    dst = {v.x(), v.y(), v.z()};
                };
                setV(s.pos, body.GetPos());
                setV(s.vel, body.GetPos_dt());
                setV(s.acc, body.GetPos_dtdt());
                s.rpos = body.GetRot();
                setV(s.rvel, body.GetWvel_par());
                setV(s.racc, body.GetWacc_par());
                out.emplace(kv.first, s);
            }
            return out;
        }

        MotionOcc::RigidFrame captureLiveRigidFrame(MotionOcc::NativeMotionSystem& system, double simTime)
        {
            MotionOcc::RigidFrame frame;
            frame.seconds = simTime;
            frame.bodies.reserve(system.nativeBodies.size());
            for (const auto& kv : system.nativeBodies)
            {
                if (!kv.second)
                    continue;
                const auto& b = *kv.second;
                const auto p = b.GetPos();
                const auto v = b.GetPos_dt();
                const auto w = b.GetWvel_par();
                const auto q = b.GetRot();
                MotionOcc::BodyState bs;
                bs.bodyId = kv.first;
                bs.positionMm = {p.x(), p.y(), p.z()};
                bs.rotation = {q.e0(), q.e1(), q.e2(), q.e3()};
                bs.velocityMmS = {v.x(), v.y(), v.z()};
                bs.angularVelocityDegS = {w.x() * kRadToDeg, w.y() * kRadToDeg, w.z() * kRadToDeg};
                frame.bodies.push_back(bs);
            }
            return frame;
        }

        double evaluateSingleOutputBinding(const QString& bindingKey,
                                           MotionOcc::NativeMotionSystem& system,
                                           const MotionOcc::NativeMotionInput& input,
                                           const std::map<int, motion::state_kinematic>& bodyStates,
                                           std::map<int, double>& ioUnwrappedJointAngles)
        {
            auto unavailable=[&]()->double{
                throw std::runtime_error(QString("联算端口 %1 在 %2 s 没有可用的物理量。")
                    .arg(bindingKey).arg(system.GetMotionTime(),0,'g',12).toUtf8().constData());
            };
            const QStringList parts = bindingKey.trimmed().split(QLatin1Char(':'), QString::SkipEmptyParts);
            if (parts.size() < 3)
                return unavailable();
            const QString col = parts[0];
            const int id = parts[1].toInt();
            const QString field = parts[2];

            if (col == QLatin1String("sensors"))
            {
                const QJsonObject sen = input.document.entity(QStringLiteral("sensors"), id);
                if (sen.isEmpty())
                    return unavailable();
                const QString stype = sen.value(QStringLiteral("sensorType")).toString();
                if(stype=="Output"){
                    auto src=sen["sourceType"].toString();
                    const auto v=sen["variable"].toString();
                    if(src=="hydraulicCylinders" || src=="ehaActuators" || src=="emaActuators"){
                        const QMap<QString,QString> names{{"Stroke","StrokeMm"},{"Velocity","VelocityMmS"},{"Force","ForceN"},
                            {"PressureA","PressureAMPa"},{"PressureB","PressureBMPa"},{"Current","CurrentA"}};
                        return evaluateSingleOutputBinding(src+":"+QString::number(sen["sourceId"].toInt(-1))+":"+names.value(v,v),
                            system,input,bodyStates,ioUnwrappedJointAngles);
                    }
                }
                if (stype == QLatin1String("JointReaction"))
                {
                    const int jid = sen.value(QStringLiteral("targetJointId")).toInt(-1);
                    const auto jit = system.nativeJoints.find(std::to_string(jid));
                    if (jit == system.nativeJoints.end() || !jit->second)
                        return unavailable();
                    const bool isTorque = sen.value(QStringLiteral("variable")).toString().contains(QStringLiteral("Torque"));
                    const auto vec = isTorque ? jit->second->Get_react_torque() : jit->second->Get_react_force();
                    const QString comp = sen.value(QStringLiteral("componentMode")).toString(QStringLiteral("Magnitude"));
                    if (comp == QLatin1String("X")) return vec.x() * 0.001;
                    if (comp == QLatin1String("Y")) return vec.y() * 0.001;
                    if (comp == QLatin1String("Z")) return vec.z() * 0.001;
                    return vec.Length() * 0.001;
                }
                if (stype == QLatin1String("DriveActuation"))
                {
                    const int did = sen.value(QStringLiteral("targetDriveId")).toInt(-1);
                    const auto mit = system.nativeMotors.find(did);
                    if (mit == system.nativeMotors.end() || !mit->second)
                        return unavailable();
                    if (const auto rot = std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(mit->second))
                        return rot->GetMotorTorque() * 0.001;
                    if (const auto lin = std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(mit->second))
                        return lin->GetMotorForce() * 0.001;
                    return unavailable();
                }

                const auto spec=MotionOcc::nativeMeasure(sen,&input.document);
                const auto t=system.GetMotionTime();
                if(!spec.expression.isEmpty())return MotionOcc::nativeFeedbackReader(system,sen)(t);
                const auto sample=MotionOcc::nativeSensorSample(spec,
                    motion::measure::availability(spec.quantity)==motion::measure::Availability::Recorded?
                    MotionOcc::recordedView(system,t):motion::measure::live(system.nativeBodies));
                if (sample.empty())
                    return unavailable();
                if (sample.size() == 1)
                    return sample[0];
                if (field == QLatin1String("X")) return sample[0];
                if (field == QLatin1String("Y")) return sample[1];
                if (field == QLatin1String("Z")) return sample[2];
                const QString comp = sen.value(QStringLiteral("componentMode")).toString(QStringLiteral("Magnitude"));
                if (comp == QLatin1String("X")) return sample[0];
                if (comp == QLatin1String("Y")) return sample[1];
                if (comp == QLatin1String("Z")) return sample[2];
                return std::hypot(sample[0], std::hypot(sample[1], sample[2]));
            }

            if (col == QLatin1String("bodies"))
            {
                const auto bit = bodyStates.find(id);
                if (bit == bodyStates.end())
                    return unavailable();
                const auto& st = bit->second;
                if(field=="VelocityMag")return std::hypot(st.vel.x,st.vel.y,st.vel.z);
                if (field == QLatin1String("PosX")) return st.pos.x;
                if (field == QLatin1String("PosY")) return st.pos.y;
                if (field == QLatin1String("PosZ")) return st.pos.z;
                if (field == QLatin1String("VelX")) return st.vel.x;
                if (field == QLatin1String("VelY")) return st.vel.y;
                if (field == QLatin1String("VelZ")) return st.vel.z;
                if (field == QLatin1String("OmegaX")) return st.rvel.x * kRadToDeg;
                if (field == QLatin1String("OmegaY")) return st.rvel.y * kRadToDeg;
                if (field == QLatin1String("OmegaZ")) return st.rvel.z * kRadToDeg;
                return unavailable();
            }

            if (col == QLatin1String("joints"))
            {
                const std::string jkey = std::to_string(id);
                const auto jit = system.nativeJoints.find(jkey);
                if (jit != system.nativeJoints.end() && jit->second)
                {
                    if (field == QLatin1String("ReactionForce"))
                        return jit->second->Get_react_force().Length() * 0.001;
                    if (field == QLatin1String("ReactionTorque"))
                        return jit->second->Get_react_torque().Length() * 0.001;
                }
                const auto jdefIt = system.joints_map.find(jkey);
                if (jdefIt != system.joints_map.end() && jdefIt->second)
                {
                    const auto mI = system.SearchMarker(jdefIt->second->marker_I.c_str());
                    const auto mJ = system.SearchMarker(jdefIt->second->marker_J.c_str());
                    if (mI && mJ)
                    {
                        const QJsonObject jrow = input.document.entity(QStringLiteral("joints"), id);
                        const QString jtype = jrow.value(QStringLiteral("jointType")).toString();
                        const bool rotational = (jtype == QLatin1String("Revolute") || jtype == QLatin1String("Cylindrical"));
                        const auto cI = mI->GetAbsCoord();
                        const auto cJ = mJ->GetAbsCoord();
                        if (rotational)
                        {
                            if (field == QLatin1String("Position"))
                            {
                                const auto rel = cJ.rot.GetConjugate() * cI.rot;
                                double angle = 2.0 * std::atan2(rel.e3(), rel.e0()) * kRadToDeg;
                                auto prev = ioUnwrappedJointAngles.find(id);
                                if (prev != ioUnwrappedJointAngles.end())
                                    angle += 360.0 * std::floor((prev->second - angle) / 360.0 + 0.5);
                                ioUnwrappedJointAngles[id] = angle;
                                return angle;
                            }
                            if (field == QLatin1String("Velocity"))
                            {
                                const auto wI = mI->GetBody() ? mI->GetBody()->GetWvel_par() : motion::VNULL;
                                const auto wJ = mJ->GetBody() ? mJ->GetBody()->GetWvel_par() : motion::VNULL;
                                return cJ.rot.RotateBack(wI - wJ).z() * kRadToDeg;
                            }
                        }
                        else
                        {
                            if (field == QLatin1String("Position"))
                                return cJ.rot.RotateBack(cI.pos - cJ.pos).z();
                            if (field == QLatin1String("Velocity"))
                                return cJ.rot.RotateBack(mI->GetAbsCoord_dt().pos - mJ->GetAbsCoord_dt().pos).z();
                        }
                    }
                }
                return unavailable();
            }

            if (col == QLatin1String("electricMotors"))
            {
                const auto it = system.electricMotors.find(id);
                if (it == system.electricMotors.end() || !it->second || !it->second->motor)
                    return unavailable();
                const auto& m = *it->second->motor;
                if (field == QLatin1String("SpeedRpm")) return m.GetJointSpeedRpm();
                if (field == QLatin1String("AngleDeg")) return m.GetAngleDeg();
                if (field == QLatin1String("CurrentA")) return m.GetCurrentA();
                if (field == QLatin1String("TorqueNmm")) return m.GetTotalTorqueNmm();
                if (field == QLatin1String("VoltageV")) return m.GetTerminalVoltageV();
                return unavailable();
            }

            if (col == QLatin1String("inverters"))
            {
                if (!system.electricDrive || !system.electricDrive->network)
                    return unavailable();
                const auto& net = *system.electricDrive->network;
                if (!net.HasInverter(id))
                    return unavailable();
                if (field == QLatin1String("PhaseCurrentA")) return net.GetInverterPhaseCurrentA(id);
                if (field == QLatin1String("OutputVoltageV")) return net.GetInverterOutputVoltageV(id);
                if (field == QLatin1String("BusVoltageV")) return net.GetInverterBusVoltageV(id);
                return unavailable();
            }

            if (col == QLatin1String("hydraulicCylinders"))
            {
                const auto it = system.hydraulicCylinders.find(id);
                if (it == system.hydraulicCylinders.end() || !it->second || !it->second->cylinder)
                    return unavailable();
                const auto& c = *it->second->cylinder;
                const auto row=input.document.entity(col,id);
                const auto sign=MotionOcc::actuatorExtensionSign(row);
                const auto travel=c.GetStrokeMm()-row["initialStroke"].toDouble();
                if(field=="StrokeChange")return travel;
                if(field=="AxisDisplacement")return sign*travel;
                if(field=="AxisVelocity")return sign*c.GetStrokeRateMmS();
                if(field=="AxisForce")return sign*c.GetTotalForceN();
                if (field == QLatin1String("StrokeMm")) return c.GetStrokeMm();
                if (field == QLatin1String("VelocityMmS")) return c.GetStrokeRateMmS();
                if (field == QLatin1String("ForceN")) return c.GetTotalForceN();
                if (field == QLatin1String("PressureAMPa")) return c.GetPressureAMPa();
                if (field == QLatin1String("PressureBMPa")) return c.GetPressureBMPa();
                return unavailable();
            }

            if (col == QLatin1String("ehaActuators"))
            {
                const auto it = system.ehaActuators.find(id);
                if (it == system.ehaActuators.end() || !it->second || !it->second->actuator)
                    return unavailable();
                const auto& a = *it->second->actuator;
                const auto row=input.document.entity(col,id);
                const auto sign=MotionOcc::actuatorExtensionSign(row);
                const auto travel=a.GetStrokeMm()-row["initialStroke"].toDouble();
                if(field=="StrokeChange")return travel;
                if(field=="AxisDisplacement")return sign*travel;
                if(field=="AxisVelocity")return sign*a.GetVelocityMmS();
                if(field=="AxisForce")return sign*a.GetTotalForceN();
                if (field == QLatin1String("StrokeMm")) return a.GetStrokeMm();
                if (field == QLatin1String("VelocityMmS")) return a.GetVelocityMmS();
                if (field == QLatin1String("ForceN")) return a.GetTotalForceN();
                if (field == QLatin1String("CurrentA")) return a.GetCurrentA();
                return unavailable();
            }

            if (col == QLatin1String("emaActuators"))
            {
                const auto it = system.emaActuators.find(id);
                if (it == system.emaActuators.end() || !it->second || !it->second->actuator)
                    return unavailable();
                const auto& a = *it->second->actuator;
                const auto row=input.document.entity(col,id);
                const auto sign=MotionOcc::actuatorExtensionSign(row);
                const auto travel=a.GetStrokeMm()-row["initialStroke"].toDouble();
                if(field=="StrokeChange")return travel;
                if(field=="AxisDisplacement")return sign*travel;
                if(field=="AxisVelocity")return sign*a.GetVelocityMmS();
                if(field=="AxisForce")return sign*a.GetTotalForceN();
                if (field == QLatin1String("StrokeMm")) return a.GetStrokeMm();
                if (field == QLatin1String("VelocityMmS")) return a.GetVelocityMmS();
                if (field == QLatin1String("ForceN")) return a.GetTotalForceN();
                if (field == QLatin1String("CurrentA")) return a.GetCurrentA();
                return unavailable();
            }

            return unavailable();
        }
    } // namespace

    QString MotionSimulinkCosimEngine::sanitizeMatlabIdentifier(const QString& raw, const QString& fallbackPrefix)
    {
        QString cleaned;
        cleaned.reserve(raw.size() + 8);
        for (QChar ch : raw.trimmed())
        {
            if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
                || (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'))
                || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
                || ch == QLatin1Char('_'))
            {
                cleaned.append(ch);
            }
            else if (ch.isSpace() || ch == QLatin1Char('-') || ch == QLatin1Char(':') || ch == QLatin1Char('.'))
            {
                if (!cleaned.endsWith(QLatin1Char('_')))
                    cleaned.append(QLatin1Char('_'));
            }
        }
        while (cleaned.startsWith(QLatin1Char('_')))
            cleaned.remove(0, 1);
        while (cleaned.endsWith(QLatin1Char('_')))
            cleaned.chop(1);

        if (cleaned.isEmpty())
            cleaned = fallbackPrefix;
        if (!(cleaned[0].isLetter() && cleaned[0].unicode() < 128))
            cleaned = fallbackPrefix + QStringLiteral("_") + cleaned;
        if (cleaned.size() > 48)
            cleaned.truncate(48);
        return cleaned;
    }

    QVector<CosimChannelCandidate> MotionSimulinkCosimEngine::discoverInputCandidates(const MotionOcc::NativeMotionDocument& doc)
    {
        QVector<CosimChannelCandidate> list;

        // 候选名称、单位及初值与实际映射共用同一绑定。外接作动器只在逆变器侧接收指令。
        auto addCommands=[&](const QString& group,const QString& title,const QString& prefix) {
            for(const auto& value:doc.collection(group)) {
                const auto row=value.toObject();
                const int id=row["id"].toInt(-1);
                if(id<0 || !row["enabled"].toBool(true)) continue;
                const auto key=QString("%1:%2:Command").arg(group).arg(id);
                const auto unit=MotionOcc::plantChannelUnit(doc,key);
                if(unit.isEmpty() || unit=="未确定") continue;
                const auto name=row["name"].toString(title+QString::number(id));
                const auto label=QString("[%1 %2] %3").arg(title).arg(id).arg(name);
                QString command="控制指令";
                if(group=="hydraulicCylinders" || group=="hydraulicMotors")
                    command=unit=="L/min" ? "流量指令" : "阀控开度 [-1,1]";
                const double initial=unit=="mm" ? MotionOcc::nativeServoUnits(group,row,doc).initialStrokeMm : 0.;
                list.push_back({key,prefix.arg(id),label+" - "+command+" ("+unit+")",unit,initial});
            }
        };
        addCommands("inverters","伺服驱动器","u_inv%1_cmd");
        addCommands("electricMotors","伺服电机","u_motor%1_cmd");
        addCommands("drives","运动副驱动","u_drv%1_cmd");
        addCommands("ehaActuators","电液 EHA","u_eha%1_cmd");
        addCommands("emaActuators","机电 EMA","u_ema%1_cmd");
        addCommands("hydraulicCylinders","液压缸","u_cyl%1_valve");
        addCommands("hydraulicMotors","液压马达","u_hmot%1_valve");
        for (const auto& v : doc.collection(QStringLiteral("hydraulicComponents")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString ctype = o.value(QStringLiteral("componentType")).toString();
            if (id < 0 || (ctype != QLatin1String("ServoValve") && ctype != QLatin1String("DirectionalValve")
                           && ctype != QLatin1String("ThrottleValve") && ctype != QLatin1String("Pump")
                           && ctype != QLatin1String("FlowSource")))
                continue;
            const QString nm = o.value(QStringLiteral("name")).toString(ctype + QStringLiteral("_%1").arg(id));
            const QString unit = (ctype == QLatin1String("Pump")) ? QStringLiteral("rpm")
                               : (ctype == QLatin1String("FlowSource")) ? QStringLiteral("L/min")
                               : QStringLiteral("-");
            list.push_back({
                QStringLiteral("hydraulicComponents:%1:Command").arg(id),
                QStringLiteral("u_hyd%1_cmd").arg(id),
                QStringLiteral("[液压元件 %1] %2 - 控制输入 (%3)").arg(id).arg(nm, unit),
                unit,
                0.0
            });
        }

        // 5) 任意旋转副 / 移动副直接外加控制力矩 / 控制推力（支持无预置驱动的纯机构模型直接受 Simulink 控制）
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString jtype = o.value(QStringLiteral("jointType")).toString();
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(id));
            if (jtype == QLatin1String("Revolute") || jtype == QLatin1String("Cylindrical"))
            {
                list.push_back({
                    QStringLiteral("joints:%1:ControlTorque").arg(id),
                    QStringLiteral("u_j%1_torque").arg(id),
                    QStringLiteral("[关节直接力矩 %1] %2 (N·mm)").arg(id).arg(nm),
                    QStringLiteral("N·mm"),
                    0.0
                });
            }
            if (jtype == QLatin1String("Translational") || jtype == QLatin1String("Cylindrical"))
            {
                list.push_back({
                    QStringLiteral("joints:%1:ControlForce").arg(id),
                    QStringLiteral("u_j%1_force").arg(id),
                    QStringLiteral("[关节直接推力 %1] %2 (N)").arg(id).arg(nm),
                    QStringLiteral("N"),
                    0.0
                });
            }
        }

        for(auto& candidate:list){
            auto unit=MotionOcc::plantChannelUnit(doc,candidate.bindingKey);
            if(!unit.isEmpty())candidate.unit=unit;
        }
        return list;
    }

    QVector<CosimChannelCandidate> MotionSimulinkCosimEngine::discoverOutputCandidates(const MotionOcc::NativeMotionDocument& doc)
    {
        QVector<CosimChannelCandidate> list;

        // 1) 显式定义的传感器（优先排最前）
        for (const auto& v : doc.collection(QStringLiteral("sensors")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("传感器_%1").arg(id));
            const auto unit=MotionOcc::plantChannelUnit(doc,QStringLiteral("sensors:%1:Value").arg(id));
            if(unit.isEmpty() || unit=="未确定") continue;

            list.push_back({
                QStringLiteral("sensors:%1:Value").arg(id),
                QStringLiteral("y_sen%1").arg(id),
                QStringLiteral("[传感器 %1] %2 (%3)").arg(id).arg(nm, unit),
                unit,
                0.0
            });
        }

        // 2) 伺服电机关键电-机状态量
        for (const auto& v : doc.collection(QStringLiteral("electricMotors")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("伺服电机_%1").arg(id));
            list.push_back({QStringLiteral("electricMotors:%1:SpeedRpm").arg(id), QStringLiteral("y_em%1_rpm").arg(id),
                            QStringLiteral("[伺服电机 %1] %2 - 转速 (rpm)").arg(id).arg(nm), QStringLiteral("rpm"), 0.0});
            list.push_back({QStringLiteral("electricMotors:%1:CurrentA").arg(id), QStringLiteral("y_em%1_cur").arg(id),
                            QStringLiteral("[伺服电机 %1] %2 - 相电流 (A)").arg(id).arg(nm), QStringLiteral("A"), 0.0});
            list.push_back({QStringLiteral("electricMotors:%1:TorqueNmm").arg(id), QStringLiteral("y_em%1_trq").arg(id),
                            QStringLiteral("[伺服电机 %1] %2 - 电磁转矩 (N·mm)").arg(id).arg(nm), QStringLiteral("N·mm"), 0.0});
            list.push_back({QStringLiteral("electricMotors:%1:AngleDeg").arg(id), QStringLiteral("y_em%1_ang").arg(id),
                            QStringLiteral("[伺服电机 %1] %2 - 转角 (°)").arg(id).arg(nm), QStringLiteral("°"), 0.0});
        }

        // 3) 液压缸 / EHA / EMA 状态量
        for (const auto& v : doc.collection(QStringLiteral("hydraulicCylinders")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("液压缸_%1").arg(id));
            list.push_back({QStringLiteral("hydraulicCylinders:%1:StrokeMm").arg(id), QStringLiteral("y_cyl%1_pos").arg(id),
                            QStringLiteral("[液压缸 %1] %2 - 行程 (mm)").arg(id).arg(nm), QStringLiteral("mm"), 0.0});
            list.push_back({QStringLiteral("hydraulicCylinders:%1:ForceN").arg(id), QStringLiteral("y_cyl%1_force").arg(id),
                            QStringLiteral("[液压缸 %1] %2 - 输出力 (N)").arg(id).arg(nm), QStringLiteral("N"), 0.0});
        }
        for (const auto& v : doc.collection(QStringLiteral("ehaActuators")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("EHA_%1").arg(id));
            list.push_back({QStringLiteral("ehaActuators:%1:StrokeMm").arg(id), QStringLiteral("y_eha%1_pos").arg(id),
                            QStringLiteral("[电液 EHA %1] %2 - 行程 (mm)").arg(id).arg(nm), QStringLiteral("mm"), 0.0});
            list.push_back({QStringLiteral("ehaActuators:%1:ForceN").arg(id), QStringLiteral("y_eha%1_force").arg(id),
                            QStringLiteral("[电液 EHA %1] %2 - 输出力 (N)").arg(id).arg(nm), QStringLiteral("N"), 0.0});
        }
        for (const auto& v : doc.collection(QStringLiteral("emaActuators")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("EMA_%1").arg(id));
            list.push_back({QStringLiteral("emaActuators:%1:StrokeMm").arg(id), QStringLiteral("y_ema%1_pos").arg(id),
                            QStringLiteral("[机电 EMA %1] %2 - 行程 (mm)").arg(id).arg(nm), QStringLiteral("mm"), 0.0});
            list.push_back({QStringLiteral("emaActuators:%1:ForceN").arg(id), QStringLiteral("y_ema%1_force").arg(id),
                            QStringLiteral("[机电 EMA %1] %2 - 输出力 (N)").arg(id).arg(nm), QStringLiteral("N"), 0.0});
        }

        // 4) 运动副广义坐标、速率与约束反力
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool(true)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString jtype = o.value(QStringLiteral("jointType")).toString();
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(id));
            const bool rot = (jtype == QLatin1String("Revolute") || jtype == QLatin1String("Cylindrical"));
            if (jtype == QLatin1String("Revolute") || jtype == QLatin1String("Translational") || jtype == QLatin1String("Cylindrical"))
            {
                list.push_back({QStringLiteral("joints:%1:Position").arg(id), QStringLiteral("y_j%1_pos").arg(id),
                                QStringLiteral("[运动副 %1] %2 - 位置 (%3)").arg(id).arg(nm, rot ? QStringLiteral("°") : QStringLiteral("mm")),
                                rot ? QStringLiteral("°") : QStringLiteral("mm"), 0.0});
                list.push_back({QStringLiteral("joints:%1:Velocity").arg(id), QStringLiteral("y_j%1_vel").arg(id),
                                QStringLiteral("[运动副 %1] %2 - 速率 (%3)").arg(id).arg(nm, rot ? QStringLiteral("°/s") : QStringLiteral("mm/s")),
                                rot ? QStringLiteral("°/s") : QStringLiteral("mm/s"), 0.0});
            }
            list.push_back({QStringLiteral("joints:%1:ReactionForce").arg(id), QStringLiteral("y_j%1_rf").arg(id),
                            QStringLiteral("[运动副 %1] %2 - 支反力模长 (N)").arg(id).arg(nm), QStringLiteral("N"), 0.0});
        }

        // 5) 活动运动体质心位移与速度
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("isFixed")).toBool(false)) continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(id));
            list.push_back({QStringLiteral("bodies:%1:PosX").arg(id), QStringLiteral("y_b%1_x").arg(id),
                            QStringLiteral("[运动体 %1] %2 - 质心 X (mm)").arg(id).arg(nm), QStringLiteral("mm"), 0.0});
            list.push_back({QStringLiteral("bodies:%1:PosZ").arg(id), QStringLiteral("y_b%1_z").arg(id),
                            QStringLiteral("[运动体 %1] %2 - 质心 Z (mm)").arg(id).arg(nm), QStringLiteral("mm"), 0.0});
            list.push_back({QStringLiteral("bodies:%1:VelX").arg(id), QStringLiteral("y_b%1_vx").arg(id),
                            QStringLiteral("[运动体 %1] %2 - 速度 Vx (mm/s)").arg(id).arg(nm), QStringLiteral("mm/s"), 0.0});
        }

        for(QString group:{"hydraulicCylinders","ehaActuators","emaActuators"}){
            for(auto raw:doc.collection(group)){
                const auto actuator=raw.toObject();
                if(!actuator["enabled"].toBool(true))continue;
                const auto id=actuator["id"].toInt(-1);
                auto append=[&](QString v,QString title){
                    const auto key=group+":"+QString::number(id)+":"+v;
                    list.push_back({key,"y_"+group+QString::number(id)+"_"+v,
                        actuator["name"].toString()+" · "+title,MotionOcc::plantChannelUnit(doc,key),0.});
                };
                append("StrokeChange","相对初始伸出量");
                if(actuator["mountMode"]=="Joint"){
                    append("AxisDisplacement","沿副轴位移");append("AxisVelocity","沿副轴速度");append("AxisForce","沿副轴推力");
                }
            }
        }
        for(auto& candidate:list){
            auto unit=MotionOcc::plantChannelUnit(doc,candidate.bindingKey);
            if(!unit.isEmpty())candidate.unit=unit;
        }
        return list;
    }

    void MotionSimulinkCosimEngine::autoPopulateDefaultPorts(const MotionOcc::NativeMotionDocument& doc, CosimSessionConfig& ioCfg)
    {
        ioCfg.inputs.clear();
        ioCfg.outputs.clear();

        // 同步激活方案默认步长
        const QJsonArray scens = doc.collection(QStringLiteral("scenarios"));
        if (!scens.isEmpty())
        {
            QJsonObject sc = scens.first().toObject();
            for (const auto& sv : scens)
            {
                if (sv.toObject().value(QStringLiteral("id")).toInt(-1) == ioCfg.scenarioId)
                {
                    sc = sv.toObject();
                    break;
                }
            }
            if (ioCfg.scenarioId <= 0)
                ioCfg.scenarioId = sc.value(QStringLiteral("id")).toInt(1);
            const double step = sc.value(QStringLiteral("stepSize")).toDouble(0.01);
            if (step > 0.0 && std::isfinite(step))
                ioCfg.commStepSec = step;
        }

        const auto inCands = discoverInputCandidates(doc);
        // 优先选取主驱动源（逆变器 > 独立电机 > 驱动 > 液压 > 首个关节力矩），避免把所有被动副全塞进默认输入
        for (const auto& c : inCands)
        {
            if (c.bindingKey.startsWith(QLatin1String("joints:")) && !ioCfg.inputs.isEmpty())
                continue;
            // 若逆变器已加入，跳过绑定到外部逆变器的同源电机，防止重复接管
            if (c.bindingKey.startsWith(QLatin1String("electricMotors:")))
            {
                const int mid = c.bindingKey.section(QLatin1Char(':'), 1, 1).toInt();
                const QJsonObject mrow = doc.entity(QStringLiteral("electricMotors"), mid);
                if (mrow.value(QStringLiteral("controlMode")).toString() == QLatin1String("ExternalInverter"))
                    continue;
            }
            CosimPortSpec p;
            p.portName = sanitizeMatlabIdentifier(QStringLiteral("u%1_%2").arg(ioCfg.inputs.size() + 1).arg(c.suggestedPortName.mid(2)), QStringLiteral("u"));
            p.bindingKey = c.bindingKey;
            p.scale = 1.0;
            p.offset = 0.0;
            p.unit = c.unit;
            p.initialValue = c.defaultInitialValue;
            p.description = c.displayLabel;
            ioCfg.inputs.push_back(p);
            if (ioCfg.inputs.size() >= 4)
                break;
        }
        if (ioCfg.inputs.isEmpty() && !inCands.isEmpty())
        {
            const auto& c = inCands.front();
            ioCfg.inputs.push_back({c.suggestedPortName, c.bindingKey, 1.0, 0.0, c.unit, c.defaultInitialValue, c.displayLabel});
        }

        const auto outCands = discoverOutputCandidates(doc);
        for (const auto& c : outCands)
        {
            const bool isPrimary = c.bindingKey.startsWith(QLatin1String("sensors:"))
                                || c.bindingKey.endsWith(QLatin1String(":SpeedRpm"))
                                || c.bindingKey.endsWith(QLatin1String(":CurrentA"))
                                || c.bindingKey.endsWith(QLatin1String(":StrokeMm"));
            if (!isPrimary && ioCfg.outputs.size() >= 3)
                continue;
            CosimPortSpec p;
            p.portName = sanitizeMatlabIdentifier(QStringLiteral("y%1_%2").arg(ioCfg.outputs.size() + 1).arg(c.suggestedPortName.mid(2)), QStringLiteral("y"));
            p.bindingKey = c.bindingKey;
            p.scale = 1.0;
            p.offset = 0.0;
            p.unit = c.unit;
            p.description = c.displayLabel;
            ioCfg.outputs.push_back(p);
            if (ioCfg.outputs.size() >= 6)
                break;
        }
        if (ioCfg.outputs.isEmpty())
        {
            for (int i = 0; i < std::min(3, outCands.size()); ++i)
            {
                const auto& c = outCands[i];
                ioCfg.outputs.push_back({c.suggestedPortName, c.bindingKey, 1.0, 0.0, c.unit, 0.0, c.displayLabel});
            }
        }
    }

    CosimSessionConfig MotionSimulinkCosimEngine::loadConfigFromRecord(ModelData::mModelData* model,
                                                                       MotionModelRecord& rec,
                                                                       int electroExportId,
                                                                       bool autoDiscoverIfEmpty)
    {
        if (model)
            syncRecordToDocument(model, rec);

        CosimSessionConfig cfg;
        const QJsonObject row = rec.extDoc.entity(QStringLiteral("electroExports"), electroExportId);
        const auto* typed = rec.electroExports.getData(electroExportId);

        if (typed && !typed->getName().trimmed().isEmpty())
            cfg.name = typed->getName().trimmed();
        else if (!row.value(QStringLiteral("name")).toString().trimmed().isEmpty())
            cfg.name = row.value(QStringLiteral("name")).toString().trimmed();

        const QJsonObject cs = row.value(QStringLiteral("cosimSettings")).toObject();
        cfg.host = cs.value(QStringLiteral("host")).toString(QStringLiteral("127.0.0.1"));
        cfg.tcpPort = cs.value(QStringLiteral("tcpPort")).toInt(50009);
        cfg.commStepSec = cs.value(QStringLiteral("commStepSec")).toDouble(0.01);
        cfg.scenarioId = cs.value(QStringLiteral("scenarioId")).toInt(-1);
        cfg.timeoutSec = cs.value(QStringLiteral("timeoutSec")).toDouble(90.0);
        cfg.autoLaunchFromSimulink = cs.value(QStringLiteral("autoLaunchFromSimulink")).toBool(true);

        auto parsePorts = [](const QJsonArray& arr) {
            QVector<CosimPortSpec> out;
            for (const auto& v : arr)
            {
                const QJsonObject o = v.toObject();
                CosimPortSpec p;
                p.portName = o.value(QStringLiteral("portName")).toString().trimmed();
                p.bindingKey = o.value(QStringLiteral("bindingKey")).toString().trimmed();
                if (p.portName.isEmpty() && p.bindingKey.isEmpty())
                    continue;
                if (p.portName.isEmpty())
                    p.portName = sanitizeMatlabIdentifier(p.bindingKey, QStringLiteral("port"));
                p.scale = o.value(QStringLiteral("scale")).toDouble(1.0);
                p.offset = o.value(QStringLiteral("offset")).toDouble(0.0);
                p.unit = o.value(QStringLiteral("unit")).toString();
                p.initialValue = o.value(QStringLiteral("initialValue")).toDouble(0.0);
                p.description = o.value(QStringLiteral("description")).toString();
                out.push_back(p);
            }
            return out;
        };

        cfg.inputs = parsePorts(cs.value(QStringLiteral("inputs")).toArray());
        cfg.outputs = parsePorts(cs.value(QStringLiteral("outputs")).toArray());

        if (autoDiscoverIfEmpty && cfg.inputs.isEmpty() && cfg.outputs.isEmpty())
            autoPopulateDefaultPorts(rec.extDoc, cfg);

        return cfg;
    }

    void MotionSimulinkCosimEngine::saveConfigToRecord(ModelData::mModelData* model,
                                                       MotionModelRecord& rec,
                                                       int electroExportId,
                                                       const CosimSessionConfig& cfg)
    {
        if (auto* typed = rec.electroExports.getData(electroExportId))
        {
            if (!cfg.name.trimmed().isEmpty())
                typed->setName(cfg.name.trimmed());
            QVector<MechMotionData::mMotionElectroExport::PortConfig> inTyped, outTyped;
            for (int i = 0; i < cfg.inputs.size(); ++i)
            {
                const auto& p = cfg.inputs[i];
                inTyped.push_back({p.portName, i + 1, p.scale, p.offset, p.unit});
            }
            for (int i = 0; i < cfg.outputs.size(); ++i)
            {
                const auto& p = cfg.outputs[i];
                outTyped.push_back({p.portName, i + 1, p.scale, p.offset, p.unit});
            }
            typed->setInputPorts(inTyped);
            typed->setOutputPorts(outTyped);
        }

        auto serializePorts = [](const QVector<CosimPortSpec>& ports) {
            QJsonArray arr;
            for (const auto& p : ports)
            {
                QJsonObject o;
                o.insert(QStringLiteral("portName"), p.portName);
                o.insert(QStringLiteral("bindingKey"), p.bindingKey);
                o.insert(QStringLiteral("scale"), p.scale);
                o.insert(QStringLiteral("offset"), p.offset);
                o.insert(QStringLiteral("unit"), p.unit);
                o.insert(QStringLiteral("initialValue"), p.initialValue);
                o.insert(QStringLiteral("description"), p.description);
                arr.append(o);
            }
            return arr;
        };

        QJsonObject cs;
        cs.insert(QStringLiteral("host"), cfg.host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : cfg.host.trimmed());
        cs.insert(QStringLiteral("tcpPort"), cfg.tcpPort);
        cs.insert(QStringLiteral("commStepSec"), cfg.commStepSec);
        cs.insert(QStringLiteral("scenarioId"), cfg.scenarioId);
        cs.insert(QStringLiteral("timeoutSec"), cfg.timeoutSec);
        cs.insert(QStringLiteral("autoLaunchFromSimulink"), cfg.autoLaunchFromSimulink);
        cs.insert(QStringLiteral("inputs"), serializePorts(cfg.inputs));
        cs.insert(QStringLiteral("outputs"), serializePorts(cfg.outputs));

        QJsonObject extFields;
        extFields.insert(QStringLiteral("name"), cfg.name);
        extFields.insert(QStringLiteral("cosimSettings"), cs);

        if (model)
        {
            setRecordExtensionFields(model, rec, QStringLiteral("electroExports"), electroExportId, extFields);
        }
        else
        {
            QJsonObject data = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            QJsonArray rows = data.value(QStringLiteral("electroExports")).toArray();
            bool found = false;
            for (int i = 0; i < rows.size(); ++i)
            {
                QJsonObject row = rows[i].toObject();
                if (row.value(QStringLiteral("id")).toInt(-1) == electroExportId)
                {
                    row.insert(QStringLiteral("name"), cfg.name);
                    row.insert(QStringLiteral("cosimSettings"), cs);
                    rows[i] = row;
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                QJsonObject row;
                row.insert(QStringLiteral("id"), electroExportId);
                row.insert(QStringLiteral("name"), cfg.name);
                row.insert(QStringLiteral("cosimSettings"), cs);
                rows.append(row);
            }
            data.insert(QStringLiteral("electroExports"), rows);
            rec.extDoc.root.insert(QStringLiteral("motionData"), data);
        }
    }

    bool buildPortMapping(const MotionOcc::NativeMotionDocument& doc,const CosimSessionConfig& source,
                          CosimSessionConfig& converted,QJsonArray& rows,QString& error){
        error.clear();
        auto config=source;
        QJsonArray table;
        for(bool input:{true,false}){
            auto candidates=input?MotionSimulinkCosimEngine::discoverInputCandidates(doc):MotionSimulinkCosimEngine::discoverOutputCandidates(doc);
            QSet<QString> known,names,targets;
            for(const auto& c:candidates)known.insert(c.bindingKey);
            auto& ports=input?config.inputs:config.outputs;
            for(auto& p:ports) {
                const auto binding=p.bindingKey.trimmed();
                const auto name=p.portName.trimmed();
                if(name.isEmpty() || names.contains(name)){error=QString("端口名称为空或重复。%1").arg(name);return false;}
                names.insert(name);
                QString target=binding;
                // 外部驱动电机的旧端口也是逆变器设定点，禁止两个输入覆盖同一个控制量。
                if(input && binding.startsWith("electricMotors:") && binding.endsWith(":Command")) {
                    const auto motor=doc.entity("electricMotors",binding.section(':',1,1).toInt());
                    if(motor["controlMode"]=="ExternalInverter")
                        target=QString("inverters:%1:Command").arg(motor["inverterId"].toInt(-1));
                }
                if(input && targets.contains(target)){error=QString("输入端口 %1 的目标已由其他端口控制。").arg(name);return false;}
                targets.insert(target);
                if((input && !known.contains(binding)) || (!input && !known.contains(binding) &&
                   (binding.endsWith(":Command") || binding.contains(":Control") || binding.startsWith("controlInputs:")))){
                    error=QString("端口 %1 的目标不支持当前读写方向。").arg(name);return false;
                }
                if(!std::isfinite(p.initialValue)){error=QString("端口 %1 初始值无效。").arg(name);return false;}
                QJsonObject row{{"name",name},{"binding",binding},{"unit",p.unit},{"scale",p.scale},{"offset",p.offset},
                    {"index",int(&p-ports.data())+1},{"initialValue",p.initialValue}};
                if(!MotionOcc::convertPlantPort(doc,row,input,error))return false;
                p.bindingKey=binding;p.unit=row["unit"].toString();p.scale=row["effectiveScale"].toDouble();
                if(input && !std::isfinite(p.scale*p.initialValue+p.offset)){
                    error=QString("输入端口 %1 初值换算后越界。").arg(name);return false;
                }
                table.append(row);
            }
        }
        rows=table;converted=config;return true;
    }

    bool MotionSimulinkCosimEngine::exportSimulinkPackage(const MotionOcc::NativeMotionDocument& doc,
                                                          const CosimSessionConfig& cfg,
                                                          const QString& targetDir,
                                                          const QString& mxMotionExePath,
                                                          SimulinkPackageExportResult& outResult,
                                                          QString& outError)
    {
        outError.clear();
        outResult = {};

        if (cfg.inputs.isEmpty())
        {
            outError = QStringLiteral("联合仿真至少需要配置 1 个输入端口 (Plant Input u)。");
            return false;
        }
        if (cfg.outputs.isEmpty())
        {
            outError = QStringLiteral("联合仿真至少需要配置 1 个输出端口 (Plant Output y)。");
            return false;
        }

        QJsonArray mapping;CosimSessionConfig runConfig;
        if(!buildPortMapping(doc,cfg,runConfig,mapping,outError))return false;
        const QString absDir = QDir(targetDir.trimmed()).absolutePath();
        if (absDir.isEmpty() || !QDir().mkpath(absDir))
        {
            outError = QStringLiteral("无法创建联合仿真导出目录：%1").arg(targetDir);
            return false;
        }

        const QString prefix = sanitizeMatlabIdentifier(cfg.name, QStringLiteral("mxmotion_plant")).toLower();
        outResult.exportDir = absDir;
        outResult.filePrefix = prefix;
        outResult.plantJsonPath = QDir(absDir).filePath(prefix + QStringLiteral("_plant.motion.json"));
        outResult.configMPath = QDir(absDir).filePath(prefix + QStringLiteral("_cosim_config.m"));
        outResult.sfuncMPath = QDir(absDir).filePath(QStringLiteral("mxmotion_cosim_sfunc.m"));
        outResult.builderMPath = QDir(absDir).filePath(QStringLiteral("create_") + prefix + QStringLiteral("_simulink_model.m"));
        outResult.quickTestMPath = QDir(absDir).filePath(QStringLiteral("run_") + prefix + QStringLiteral("_cosim_test.m"));

        // 1) 拷贝关联几何 STEP/MNF/FMU 资产并写出自包含 _plant.motion.json
        MotionOcc::NativeMotionDocument exportDoc = doc;
        auto stageAsset = [&](const QString& relOrAbs) -> QString {
            const QString trimmed = relOrAbs.trimmed();
            if (trimmed.isEmpty())
                return trimmed;
            const QString src = doc.assetPath(trimmed);
            const QFileInfo fi(QFileInfo::exists(src) ? src : trimmed);
            if (!fi.exists() || !fi.isFile())
                return trimmed;
            const QString dst = QDir(absDir).filePath(fi.fileName());
            if (QFileInfo(dst).absoluteFilePath().compare(fi.absoluteFilePath(), Qt::CaseInsensitive) != 0)
            {
                if (QFile::exists(dst))
                    QFile::remove(dst);
                QFile::copy(fi.absoluteFilePath(), dst);
            }
            return fi.fileName();
        };

        const QString rootGeo = exportDoc.root.value(QStringLiteral("geometryFile")).toString();
        if (!rootGeo.isEmpty())
            exportDoc.root.insert(QStringLiteral("geometryFile"), stageAsset(rootGeo));
        if (exportDoc.root.contains(QStringLiteral("geometryExchange")))
        {
            QJsonObject gex = exportDoc.root.value(QStringLiteral("geometryExchange")).toObject();
            const QString stepF = gex.value(QStringLiteral("stepFile")).toString();
            if (!stepF.isEmpty())
            {
                gex.insert(QStringLiteral("stepFile"), stageAsset(stepF));
                exportDoc.root.insert(QStringLiteral("geometryExchange"), gex);
            }
        }
        {
            QJsonObject mdata = exportDoc.root.value(QStringLiteral("motionData")).toObject();
            auto stageCollectionField = [&](const QString& col, const QString& field) {
                if (!mdata.contains(col)) return;
                QJsonArray arr = mdata.value(col).toArray();
                for (int i = 0; i < arr.size(); ++i)
                {
                    QJsonObject row = arr[i].toObject();
                    const QString f = row.value(field).toString();
                    if (!f.isEmpty())
                    {
                        row.insert(field, stageAsset(f));
                        arr[i] = row;
                    }
                }
                mdata.insert(col, arr);
            };
            stageCollectionField(QStringLiteral("importedMnfBodies"), QStringLiteral("mnfFile"));
            stageCollectionField(QStringLiteral("electroImports"), QStringLiteral("modelFile"));
            exportDoc.root.insert(QStringLiteral("motionData"), mdata);
        }

        // 将当前联合仿真配置一并固化到 _plant.motion.json 的 electroExports[1]
        {
            MotionModelRecord tempRec;
            tempRec.extDoc = exportDoc;
            saveConfigToRecord(nullptr, tempRec, 1, cfg);
            exportDoc = tempRec.extDoc;
        }
        if (!MotionOcc::writeNativeMotionDocument(outResult.plantJsonPath, exportDoc, outError, false))
            return false;

        // 解析关联方案总时长与步长
        double stopTime = 1.0;
        double solverStep = std::max(1e-5, cfg.commStepSec);
        int resolvedScenId = cfg.scenarioId;
        {
            const QJsonArray scens = exportDoc.collection(QStringLiteral("scenarios"));
            if (!scens.isEmpty())
            {
                QJsonObject chosen = scens.first().toObject();
                for (const auto& sv : scens)
                {
                    if (sv.toObject().value(QStringLiteral("id")).toInt(-1) == cfg.scenarioId)
                    {
                        chosen = sv.toObject();
                        break;
                    }
                }
                resolvedScenId = chosen.value(QStringLiteral("id")).toInt(1);
                stopTime = std::max(1e-4, chosen.value(QStringLiteral("endTime")).toDouble(1.0));
                solverStep = std::max(1e-6, chosen.value(QStringLiteral("stepSize")).toDouble(cfg.commStepSec));
            }
        }
        const double commStep = std::max(solverStep, cfg.commStepSec > 0.0 ? cfg.commStepSec : solverStep);
        const int exportPort = (cfg.tcpPort > 0) ? cfg.tcpPort : 50009;
        const QString cleanExe = QDir::fromNativeSeparators(mxMotionExePath.trimmed());
        const QString cleanJson = QDir::fromNativeSeparators(outResult.plantJsonPath);
        const QString cleanRes = QDir::fromNativeSeparators(QDir(absDir).filePath(prefix + QStringLiteral("_cosim_result.mxmres")));
        const QString cfgFuncName = prefix + QStringLiteral("_cosim_config");

        auto writeUtf8File = [&](const QString& path, const QString& text) -> bool {
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                outError = QStringLiteral("无法写入文件：%1").arg(path);
                return false;
            }
            const QByteArray bytes = text.toUtf8();
            if (f.write(bytes) != bytes.size() || !f.commit())
            {
                outError = QStringLiteral("保存文件失败：%1").arg(path);
                return false;
            }
            return true;
        };

        // 2) 生成 <prefix>_cosim_config.m（纯 ASCII 可执行代码，彻底兼容 R2010a~R2025b GBK/UTF-8 编码）
        {
            QString m;
            m += QStringLiteral("function cfg = %1()\n").arg(cfgFuncName);
            m += QStringLiteral("%% MxSim.Motion - MATLAB/Simulink Co-Simulation Plant Configuration\n");
            m += QStringLiteral("%% Compatible with MATLAB R2010a - R2025b+ (Zero MEX compilation required)\n\n");
            m += QStringLiteral("here = fileparts(mfilename('fullpath'));\n");
            m += QStringLiteral("cfg = struct();\n");
            m += QStringLiteral("cfg.plant_name = '%1';\n").arg(escapeMatlabSingleQuoted(prefix));
            m += QStringLiteral("cfg.host = '%1';\n").arg(escapeMatlabSingleQuoted(cfg.host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : cfg.host.trimmed()));
            m += QStringLiteral("cfg.port = %1;\n").arg(exportPort);
            m += QStringLiteral("cfg.comm_step = %.9g;\n").asprintf("%.9g", commStep).replace(QStringLiteral("%.9g"), QString::number(commStep, 'g', 12));
            // 重新用清晰的 QString::number 格式化，避免 asprintf 混用
            m.clear();
            m += QStringLiteral("function cfg = %1()\n").arg(cfgFuncName);
            m += QStringLiteral("%% MxSim.Motion - MATLAB/Simulink Co-Simulation Plant Configuration\n");
            m += QStringLiteral("%% Compatible with MATLAB R2010a - R2025b+ (Zero MEX compilation required)\n\n");
            m += QStringLiteral("here = fileparts(mfilename('fullpath'));\n");
            m += QStringLiteral("cfg = struct();\n");
            m += QStringLiteral("cfg.plant_name = '%1';\n").arg(escapeMatlabSingleQuoted(prefix));
            m += QStringLiteral("cfg.host = '%1';\n").arg(escapeMatlabSingleQuoted(cfg.host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : cfg.host.trimmed()));
            m += QStringLiteral("cfg.port = %1;\n").arg(exportPort);
            m += QStringLiteral("cfg.scenario_id = %1;\n").arg(resolvedScenId);
            m += QStringLiteral("cfg.comm_step = %1;\n").arg(QString::number(commStep, 'g', 12));
            m += QStringLiteral("cfg.stop_time = %1;\n").arg(QString::number(stopTime, 'g', 12));
            m += QStringLiteral("cfg.timeout_sec = %1;\n").arg(QString::number(std::max(10.0, cfg.timeoutSec), 'g', 8));
            m += QStringLiteral("cfg.auto_launch = %1;\n").arg(cfg.autoLaunchFromSimulink ? QStringLiteral("true") : QStringLiteral("false"));
            m += QStringLiteral("cfg.mxmotion_exe = '%1';\n").arg(escapeMatlabSingleQuoted(cleanExe));
            m += QStringLiteral("cfg.plant_json = fullfile(here, '%1');\n").arg(escapeMatlabSingleQuoted(QFileInfo(cleanJson).fileName()));
            m += QStringLiteral("cfg.result_file = fullfile(here, '%1');\n\n").arg(escapeMatlabSingleQuoted(QFileInfo(cleanRes).fileName()));

            m += QStringLiteral("%% Plant Inputs u (Simulink -> MxSim.Motion)\n");
            for (int i = 0; i < cfg.inputs.size(); ++i)
            {
                const auto& p = cfg.inputs[i];
                const QString pName = sanitizeMatlabIdentifier(p.portName, QStringLiteral("u%1").arg(i + 1));
                const QString pUnit = asciiSafeDescription(p.unit, QStringLiteral("-"));
                m += QStringLiteral("cfg.inputs(%1).name = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(pName));
                m += QStringLiteral("cfg.inputs(%1).binding = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(p.bindingKey));
                m += QStringLiteral("cfg.inputs(%1).unit = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(pUnit));
                m += QStringLiteral("cfg.inputs(%1).scale = %2;\n").arg(i + 1).arg(QString::number(p.scale, 'g', 12));
                m += QStringLiteral("cfg.inputs(%1).offset = %2;\n").arg(i + 1).arg(QString::number(p.offset, 'g', 12));
                m += QStringLiteral("cfg.inputs(%1).init = %2;\n").arg(i + 1).arg(QString::number(p.initialValue, 'g', 12));
            }
            m += QStringLiteral("\n%% Plant Outputs y (MxSim.Motion -> Simulink)\n");
            for (int i = 0; i < cfg.outputs.size(); ++i)
            {
                const auto& p = cfg.outputs[i];
                const QString pName = sanitizeMatlabIdentifier(p.portName, QStringLiteral("y%1").arg(i + 1));
                const QString pUnit = asciiSafeDescription(p.unit, QStringLiteral("-"));
                m += QStringLiteral("cfg.outputs(%1).name = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(pName));
                m += QStringLiteral("cfg.outputs(%1).binding = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(p.bindingKey));
                m += QStringLiteral("cfg.outputs(%1).unit = '%2';\n").arg(i + 1).arg(escapeMatlabSingleQuoted(pUnit));
                m += QStringLiteral("cfg.outputs(%1).scale = %2;\n").arg(i + 1).arg(QString::number(p.scale, 'g', 12));
                m += QStringLiteral("cfg.outputs(%1).offset = %2;\n").arg(i + 1).arg(QString::number(p.offset, 'g', 12));
            }
            m += QStringLiteral("end\n");
            if (!writeUtf8File(outResult.configMPath, m))
                return false;
        }

        // 3) 生成通用跨版本 Level-2 MATLAB S-Function mxmotion_cosim_sfunc.m
        //    - DirectFeedthrough = false（彻底消除闭环控制代数环）
        //    - tcpclient (R2015a+) 与 java.net.Socket (R2008a+) 双通道免工具箱自动兜底
        //    - 本地未开启三维界面监听时自动后台拉起 MxMotion.exe --motion-cosim-serve
        {
            const QString sfunc = QStringLiteral(
"function mxmotion_cosim_sfunc(block)\n"
"% MxSim.Motion Universal TCP Co-Simulation Level-2 MATLAB S-Function\n"
"% Supports MATLAB R2010a - R2025b+ without MEX compilation or paid toolboxes.\n"
"setup(block);\n"
"end\n\n"
"function setup(block)\n"
"block.NumDialogPrms = 1;\n"
"cfg = eval_cosim_cfg(block.DialogPrm(1).Data);\n"
"n_in = numel(cfg.inputs);\n"
"n_out = numel(cfg.outputs);\n\n"
"block.NumInputPorts = n_in;\n"
"block.NumOutputPorts = n_out;\n"
"block.SetPreCompInpPortInfoToDynamic;\n"
"block.SetPreCompOutPortInfoToDynamic;\n\n"
"for i = 1:n_in\n"
"    block.InputPort(i).Dimensions = 1;\n"
"    block.InputPort(i).DatatypeID = 0;\n"
"    block.InputPort(i).Complexity = 'Real';\n"
"    block.InputPort(i).DirectFeedthrough = false;\n"
"end\n"
"for j = 1:n_out\n"
"    block.OutputPort(j).Dimensions = 1;\n"
"    block.OutputPort(j).DatatypeID = 0;\n"
"    block.OutputPort(j).Complexity = 'Real';\n"
"end\n\n"
"block.SampleTimes = [cfg.comm_step, 0];\n"
"block.SimStateCompliance = 'DisallowSimState';\n"
"block.RegBlockMethod('PostPropagationSetup', @DoPostPropSetup);\n"
"block.RegBlockMethod('Start', @Start);\n"
"block.RegBlockMethod('Outputs', @Outputs);\n"
"block.RegBlockMethod('Update', @Update);\n"
"block.RegBlockMethod('Terminate', @Terminate);\n"
"end\n\n"
"function DoPostPropSetup(block)\n"
"cfg = eval_cosim_cfg(block.DialogPrm(1).Data);\n"
"block.NumDworks = 2;\n"
"block.Dwork(1).Name = 'y_cache';\n"
"block.Dwork(1).Dimensions = max(1, numel(cfg.outputs));\n"
"block.Dwork(1).DatatypeID = 0;\n"
"block.Dwork(1).Complexity = 'Real';\n"
"block.Dwork(2).Name = 'conn_slot';\n"
"block.Dwork(2).Dimensions = 2;\n"
"block.Dwork(2).DatatypeID = 0;\n"
"block.Dwork(2).Complexity = 'Real';\n"
"end\n\n"
"function Start(block)\n"
"cfg = eval_cosim_cfg(block.DialogPrm(1).Data);\n"
"conn = open_or_autolaunch_mxmotion(cfg);\n"
"hdr = tcp_read_doubles(conn, 4);\n"
"if abs(hdr(1) - 20260808.0) > 0.5\n"
"    tcp_close_conn(conn);\n"
"    error('MxSim.Motion handshake magic mismatch.');\n"
"end\n"
"srv_in = round(hdr(2));\n"
"srv_out = round(hdr(3));\n"
"if srv_in ~= numel(cfg.inputs) || srv_out ~= numel(cfg.outputs)\n"
"    tcp_close_conn(conn);\n"
"    error('MxSim.Motion port count mismatch: Simulink(%d in,%d out) vs Server(%d in,%d out).', ...\n"
"          numel(cfg.inputs), numel(cfg.outputs), srv_in, srv_out);\n"
"end\n"
"pkt0 = tcp_read_doubles(conn, 2 + srv_out);\n"
"block.Dwork(1).Data = double(pkt0(3:end));\n"
"slot_id = cosim_conn_store('put', conn);\n"
"done_flag = double(pkt0(1) <= 0.0);\n"
"block.Dwork(2).Data = [double(slot_id); done_flag];\n"
"end\n\n"
"function Outputs(block)\n"
"y = block.Dwork(1).Data;\n"
"for j = 1:block.NumOutputPorts\n"
"    block.OutputPort(j).Data = y(j);\n"
"end\n"
"end\n\n"
"function Update(block)\n"
"state = block.Dwork(2).Data;\n"
"slot_id = round(state(1));\n"
"if slot_id <= 0 || state(2) > 0.5\n"
"    return;\n"
"end\n"
"conn = cosim_conn_store('get', slot_id);\n"
"if isempty(conn)\n"
"    return;\n"
"end\n"
"n_in = block.NumInputPorts;\n"
"n_out = block.NumOutputPorts;\n"
"u = zeros(1, n_in);\n"
"for i = 1:n_in\n"
"    u(i) = double(block.InputPort(i).Data);\n"
"end\n"
"t_now = double(block.CurrentTime);\n"
"tcp_write_doubles(conn, [1.0, t_now, u]);\n"
"pkt = tcp_read_doubles(conn, 2 + n_out);\n"
"if pkt(1) < -0.5\n"
"    cosim_conn_store('close', slot_id);\n"
"    block.Dwork(2).Data = [0; 1];\n"
"    error('MxSim.Motion 3D solver reported a runtime step failure at t = %g s.', t_now);\n"
"end\n"
"block.Dwork(1).Data = double(pkt(3:end));\n"
"if pkt(1) <= 0.5\n"
"    block.Dwork(2).Data = [double(slot_id); 1.0];\n"
"end\n"
"end\n\n"
"function Terminate(block)\n"
"state = block.Dwork(2).Data;\n"
"slot_id = round(state(1));\n"
"if slot_id > 0\n"
"    conn = cosim_conn_store('get', slot_id);\n"
"    if ~isempty(conn) && state(2) < 0.5\n"
"        try\n"
"            u_zero = zeros(1, block.NumInputPorts);\n"
"            tcp_write_doubles(conn, [0.0, double(block.CurrentTime), u_zero]);\n"
"        catch\n"
"        end\n"
"    end\n"
"    cosim_conn_store('close', slot_id);\n"
"    block.Dwork(2).Data = [0; 1];\n"
"end\n"
"end\n\n"
"function cfg = eval_cosim_cfg(prm)\n"
"if isstruct(prm)\n"
"    cfg = prm;\n"
"elseif ischar(prm) || (exist('isstring', 'builtin') && isstring(prm))\n"
"    cfg = feval(char(prm));\n"
"else\n"
"    error('Dialog parameter 1 must be config function name or config struct.');\n"
"end\n"
"end\n\n"
"function conn = open_or_autolaunch_mxmotion(cfg)\n"
"conn = try_connect_once(cfg.host, cfg.port, cfg.timeout_sec);\n"
"if ~isempty(conn)\n"
"    return;\n"
"end\n"
"if ~cfg.auto_launch\n"
"    error('Cannot connect to MxSim.Motion at %s:%d. Start Co-Sim Listening in MxMotion first.', cfg.host, cfg.port);\n"
"end\n"
"if exist(cfg.mxmotion_exe, 'file') ~= 2\n"
"    error('MxMotion executable not found: %s', cfg.mxmotion_exe);\n"
"end\n"
"cmd = sprintf('start \"\" /B \"%s\" --motion-cosim-serve \"%s\" --port %d --scenario %d --comm-step %.9g --result \"%s\"', ...\n"
"              cfg.mxmotion_exe, cfg.plant_json, cfg.port, cfg.scenario_id, cfg.comm_step, cfg.result_file);\n"
"system(cmd);\n"
"t0 = tic;\n"
"while toc(t0) < max(15.0, cfg.timeout_sec)\n"
"    pause(0.15);\n"
"    conn = try_connect_once(cfg.host, cfg.port, cfg.timeout_sec);\n"
"    if ~isempty(conn)\n"
"        return;\n"
"    end\n"
"end\n"
"error('Timed out waiting for auto-launched MxSim.Motion Co-Sim server on %s:%d.', cfg.host, cfg.port);\n"
"end\n\n"
"function conn = try_connect_once(host, port, timeout_sec)\n"
"conn = [];\n"
"try\n"
"    sock = java.net.Socket();\n"
"    sock.connect(java.net.InetSocketAddress(host, int32(port)), int32(400));\n"
"    sock.setTcpNoDelay(true);\n"
"    sock.setSoTimeout(int32(max(5, round(timeout_sec)) * 1000));\n"
"    conn = struct('mode', 'java', ...\n"
"                  'sock', sock, ...\n"
"                  'dis', java.io.DataInputStream(java.io.BufferedInputStream(sock.getInputStream(), int32(16384))), ...\n"
"                  'dos', java.io.DataOutputStream(java.io.BufferedOutputStream(sock.getOutputStream(), int32(16384))));\n"
"    return;\n"
"catch\n"
"end\n"
"if exist('tcpclient', 'file') == 2 || exist('tcpclient', 'builtin') == 5\n"
"    try\n"
"        tc = tcpclient(host, port, 'Timeout', max(5, timeout_sec));\n"
"        conn = struct('mode', 'tcpclient', 'sock', tc);\n"
"    catch\n"
"        conn = [];\n"
"    end\n"
"end\n"
"end\n\n"
"function vals = tcp_read_doubles(conn, count)\n"
"if strcmp(conn.mode, 'tcpclient')\n"
"    vals = double(read(conn.sock, count, 'double'));\n"
"    vals = vals(:);\n"
"else\n"
"    raw = zeros(count, 1, 'int64');\n"
"    for k = 1:count\n"
"        raw(k) = swapbytes(int64(conn.dis.readLong()));\n"
"    end\n"
"    vals = typecast(raw, 'double');\n"
"end\n"
"end\n\n"
"function tcp_write_doubles(conn, vec)\n"
"vec = double(vec(:)');\n"
"if strcmp(conn.mode, 'tcpclient')\n"
"    write(conn.sock, vec, 'double');\n"
"else\n"
"    words = swapbytes(typecast(vec, 'int64'));\n"
"    for k = 1:numel(words)\n"
"        conn.dos.writeLong(words(k));\n"
"    end\n"
"    conn.dos.flush();\n"
"end\n"
"end\n\n"
"function tcp_close_conn(conn)\n"
"if isempty(conn)\n"
"    return;\n"
"end\n"
"try\n"
"    if strcmp(conn.mode, 'java')\n"
"        conn.sock.close();\n"
"    else\n"
"        clear conn;\n"
"    end\n"
"catch\n"
"end\n"
"end\n\n"
"function out = cosim_conn_store(op, arg)\n"
"persistent slots;\n"
"if isempty(slots)\n"
"    slots = {};\n"
"end\n"
"out = [];\n"
"if strcmp(op, 'put')\n"
"    slots{end + 1} = arg;\n"
"    out = numel(slots);\n"
"elseif strcmp(op, 'get')\n"
"    if arg >= 1 && arg <= numel(slots)\n"
"        out = slots{arg};\n"
"    end\n"
"elseif strcmp(op, 'close')\n"
"    if arg >= 1 && arg <= numel(slots) && ~isempty(slots{arg})\n"
"        tcp_close_conn(slots{arg});\n"
"        slots{arg} = [];\n"
"    end\n"
"end\n"
"end\n");
            if (!writeUtf8File(outResult.sfuncMPath, sfunc))
                return false;
        }

        // 4) 生成一键自动搭建 Simulink 子系统与闭环测试模型脚本 create_<prefix>_simulink_model.m
        {
            QString b;
            const QString builderFunc = QStringLiteral("create_") + prefix + QStringLiteral("_simulink_model");
            const QString slxBase = prefix + QStringLiteral("_cosim");
            b += QStringLiteral("function mdl_path = %1()\n").arg(builderFunc);
            b += QStringLiteral("%% Auto-generates a ready-to-run Simulink Co-Simulation model (.slx/.mdl)\n");
            b += QStringLiteral("%% with named Plant Inports/Outports for MxSim.Motion.\n\n");
            b += QStringLiteral("here = fileparts(mfilename('fullpath'));\n");
            b += QStringLiteral("addpath(here);\n");
            b += QStringLiteral("cfg = %1();\n").arg(cfgFuncName);
            b += QStringLiteral("mdl = '%1';\n").arg(escapeMatlabSingleQuoted(slxBase));
            b += QStringLiteral("if bdIsLoaded(mdl), close_system(mdl, 0); end\n");
            b += QStringLiteral("new_system(mdl);\n");
            b += QStringLiteral("open_system(mdl);\n");
            b += QStringLiteral("set_param(mdl, 'SolverType', 'Fixed-step', 'Solver', 'FixedStepDiscrete', ...\n");
            b += QStringLiteral("          'FixedStep', num2str(cfg.comm_step, '%.9g'), ...\n");
            b += QStringLiteral("          'StopTime', num2str(cfg.stop_time, '%.9g'));\n\n");

            b += QStringLiteral("sub = [mdl '/MxSim_Motion_3D_Plant'];\n");
            b += QStringLiteral("add_block('built-in/SubSystem', sub, 'Position', [260, 80, 500, 80 + 45*max(numel(cfg.inputs), numel(cfg.outputs))]);\n");
            b += QStringLiteral("sf = [sub '/CosimCore'];\n");
            b += QStringLiteral("add_block('simulink/User-Defined Functions/Level-2 MATLAB S-Function', sf, ...\n");
            b += QStringLiteral("          'FunctionName', 'mxmotion_cosim_sfunc', ...\n");
            b += QStringLiteral("          'Parameters', '''%1''', ...\n").arg(escapeMatlabSingleQuoted(cfgFuncName));
            b += QStringLiteral("          'Position', [180, 40, 340, 40 + 40*max(numel(cfg.inputs), numel(cfg.outputs))]);\n\n");

            b += QStringLiteral("for i = 1:numel(cfg.inputs)\n");
            b += QStringLiteral("    in_sub = sprintf('%s/%s', sub, cfg.inputs(i).name);\n");
            b += QStringLiteral("    add_block('built-in/Inport', in_sub, 'Position', [40, 30 + 45*i, 70, 46 + 45*i]);\n");
            b += QStringLiteral("    add_line(sub, sprintf('%s/1', cfg.inputs(i).name), sprintf('CosimCore/%d', i), 'autorouting', 'on');\n");
            b += QStringLiteral("    src_blk = sprintf('%s/Cmd_%s', mdl, cfg.inputs(i).name);\n");
            b += QStringLiteral("    add_block('simulink/Sources/Constant', src_blk, ...\n");
            b += QStringLiteral("              'Value', num2str(cfg.inputs(i).init, '%.9g'), ...\n");
            b += QStringLiteral("              'Position', [70, 60 + 50*i, 140, 86 + 50*i]);\n");
            b += QStringLiteral("    add_line(mdl, sprintf('Cmd_%s/1', cfg.inputs(i).name), sprintf('MxSim_Motion_3D_Plant/%d', i), 'autorouting', 'on');\n");
            b += QStringLiteral("end\n\n");

            b += QStringLiteral("for j = 1:numel(cfg.outputs)\n");
            b += QStringLiteral("    out_sub = sprintf('%s/%s', sub, cfg.outputs(j).name);\n");
            b += QStringLiteral("    add_block('built-in/Outport', out_sub, 'Position', [420, 30 + 45*j, 450, 46 + 45*j]);\n");
            b += QStringLiteral("    add_line(sub, sprintf('CosimCore/%d', j), sprintf('%s/1', cfg.outputs(j).name), 'autorouting', 'on');\n");
            b += QStringLiteral("    scp_blk = sprintf('%s/Scope_%s', mdl, cfg.outputs(j).name);\n");
            b += QStringLiteral("    add_block('simulink/Sinks/Scope', scp_blk, 'Position', [620, 60 + 50*j, 660, 90 + 50*j]);\n");
            b += QStringLiteral("    add_line(mdl, sprintf('MxSim_Motion_3D_Plant/%d', j), sprintf('Scope_%s/1', cfg.outputs(j).name), 'autorouting', 'on');\n");
            b += QStringLiteral("end\n\n");

            b += QStringLiteral("ext = '.slx';\n");
            b += QStringLiteral("if exist('save_system', 'file')\n");
            b += QStringLiteral("    try\n");
            b += QStringLiteral("        mdl_path = fullfile(here, [mdl ext]);\n");
            b += QStringLiteral("        save_system(mdl, mdl_path);\n");
            b += QStringLiteral("    catch\n");
            b += QStringLiteral("        mdl_path = fullfile(here, [mdl '.mdl']);\n");
            b += QStringLiteral("        save_system(mdl, mdl_path);\n");
            b += QStringLiteral("    end\n");
            b += QStringLiteral("end\n");
            b += QStringLiteral("fprintf('[MxSim.Motion] Simulink Co-Sim model generated: %%s\\n', mdl_path);\n");
            b += QStringLiteral("end\n");
            if (!writeUtf8File(outResult.builderMPath, b))
                return false;
        }

        // 5) 生成纯 MATLAB 命令行一键闭环联调与绘图脚本 run_<prefix>_cosim_test.m（不打开 Simulink 框图也能直接跑完 TCP 联合仿真并画曲线）
        {
            QString t;
            const QString testFunc = QStringLiteral("run_") + prefix + QStringLiteral("_cosim_test");
            t += QStringLiteral("function hist = %1()\n").arg(testFunc);
            t += QStringLiteral("%% Pure MATLAB Command-Line Closed-Loop TCP Co-Simulation Runner & Plotter\n");
            t += QStringLiteral("here = fileparts(mfilename('fullpath'));\n");
            t += QStringLiteral("addpath(here);\n");
            t += QStringLiteral("cfg = %1();\n").arg(cfgFuncName);
            t += QStringLiteral("sock = java.net.Socket();\n");
            t += QStringLiteral("connected = false;\n");
            t += QStringLiteral("try\n");
            t += QStringLiteral("    sock.connect(java.net.InetSocketAddress(cfg.host, int32(cfg.port)), int32(400));\n");
            t += QStringLiteral("    connected = true;\n");
            t += QStringLiteral("catch\n");
            t += QStringLiteral("end\n");
            t += QStringLiteral("if ~connected && cfg.auto_launch\n");
            t += QStringLiteral("    sock.close();\n");
            t += QStringLiteral("    cmd = sprintf('start \"\" /B \"%s\" --motion-cosim-serve \"%s\" --port %d --scenario %d --comm-step %.9g --result \"%s\"', ...\n");
            t += QStringLiteral("                  cfg.mxmotion_exe, cfg.plant_json, cfg.port, cfg.scenario_id, cfg.comm_step, cfg.result_file);\n");
            t += QStringLiteral("    system(cmd);\n");
            t += QStringLiteral("    t0 = tic;\n");
            t += QStringLiteral("    while toc(t0) < 20.0\n");
            t += QStringLiteral("        pause(0.15);\n");
            t += QStringLiteral("        try\n");
            t += QStringLiteral("            sock = java.net.Socket();\n");
            t += QStringLiteral("            sock.connect(java.net.InetSocketAddress(cfg.host, int32(cfg.port)), int32(400));\n");
            t += QStringLiteral("            connected = true;\n");
            t += QStringLiteral("            break;\n");
            t += QStringLiteral("        catch\n");
            t += QStringLiteral("        end\n");
            t += QStringLiteral("    end\n");
            t += QStringLiteral("end\n");
            t += QStringLiteral("if ~connected, error('Failed to connect to MxSim.Motion Co-Sim server.'); end\n");
            t += QStringLiteral("sock.setTcpNoDelay(true);\n");
            t += QStringLiteral("dis = java.io.DataInputStream(java.io.BufferedInputStream(sock.getInputStream()));\n");
            t += QStringLiteral("dos = java.io.DataOutputStream(java.io.BufferedOutputStream(sock.getOutputStream()));\n");
            t += QStringLiteral("rd = @(n) arrayfun(@(~) typecast(swapbytes(int64(dis.readLong())), 'double'), (1:n)');\n");
            t += QStringLiteral("hdr = rd(4);\n");
            t += QStringLiteral("n_in = round(hdr(2)); n_out = round(hdr(3));\n");
            t += QStringLiteral("pkt = rd(2 + n_out);\n");
            t += QStringLiteral("T = []; Y = []; U = [];\n");
            t += QStringLiteral("while true\n");
            t += QStringLiteral("    flag = pkt(1); t_sim = pkt(2); y_now = pkt(3:end)';\n");
            t += QStringLiteral("    T(end+1,1) = t_sim; Y(end+1,:) = y_now;\n");
            t += QStringLiteral("    if flag <= 0.5, break; end\n");
            t += QStringLiteral("    u_now = arrayfun(@(p) p.init, cfg.inputs);\n");
            t += QStringLiteral("    U(end+1,:) = u_now;\n");
            t += QStringLiteral("    words = swapbytes(typecast(double([1.0, t_sim, u_now]), 'int64'));\n");
            t += QStringLiteral("    for k = 1:numel(words), dos.writeLong(words(k)); end\n");
            t += QStringLiteral("    dos.flush();\n");
            t += QStringLiteral("    pkt = rd(2 + n_out);\n");
            t += QStringLiteral("end\n");
            t += QStringLiteral("sock.close();\n");
            t += QStringLiteral("hist = struct('time', T, 'outputs', Y, 'inputs', U);\n");
            t += QStringLiteral("figure('Name', 'MxSim.Motion - MATLAB Co-Simulation Results', 'Color', 'w');\n");
            t += QStringLiteral("plot(T, Y, 'LineWidth', 1.5); grid on; xlabel('Time (s)'); ylabel('Plant Outputs');\n");
            t += QStringLiteral("legend({cfg.outputs.name}, 'Interpreter', 'none');\n");
            t += QStringLiteral("end\n");
            if (!writeUtf8File(outResult.quickTestMPath, t))
                return false;
        }

        QSaveFile portFile(QDir(absDir).filePath("port-mapping.json"));
        const auto portData=QJsonDocument(QJsonObject{{"formula","target = source * effectiveScale + offset"},
            {"ports",mapping},{"communicationStep",cfg.commStepSec}}).toJson(QJsonDocument::Indented);
        if(!portFile.open(QIODevice::WriteOnly) || portFile.write(portData)!=portData.size() || !portFile.commit()){
            outError=portFile.errorString();return false;
        }
        return true;
    }

    MotionOcc::SolveStatus MotionSimulinkCosimEngine::runTcpCosimServerSession(
        const MotionOcc::NativeMotionInput& baseInput,
        const CosimSessionConfig& requestedConfig,
        MotionOcc::RigidResult& outResult,
        QString& outError,
        const CosimRuntimeCallbacks& callbacks)
    {
        outError.clear();
        CosimSessionConfig cfg;QJsonArray mapping;
        if(!buildPortMapping(baseInput.document,requestedConfig,cfg,mapping,outError))return MotionOcc::SolveStatus::Failed;
        if (cfg.inputs.isEmpty())
        {
            outError = QStringLiteral("联合仿真至少需要配置 1 个输入端口 (Plant Input u)。");
            return MotionOcc::SolveStatus::Failed;
        }
        if (cfg.outputs.isEmpty())
        {
            outError = QStringLiteral("联合仿真至少需要配置 1 个输出端口 (Plant Output y)。");
            return MotionOcc::SolveStatus::Failed;
        }

        WsaScope wsa;
        if (!wsa.ok)
        {
            outError = QStringLiteral("初始化 Windows WinSock2 网络栈失败。");
            return MotionOcc::SolveStatus::Failed;
        }

        // 1) 建立监听 Socket（在进入耗时的柔体缩减前先绑定端口并通知监听就绪，避免客户端连接竞态）
        ScopedSocket listenSock(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        if (listenSock.s == INVALID_SOCKET)
        {
            outError = QStringLiteral("创建联合仿真监听 Socket 失败 (WSAError=%1)。").arg(WSAGetLastError());
            return MotionOcc::SolveStatus::Failed;
        }
        {
            BOOL reuse = TRUE;
            setsockopt(listenSock.s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        }

        sockaddr_in bindAddr{};
        bindAddr.sin_family = AF_INET;
        const QString bindHost = cfg.host.trimmed();
        if (bindHost.isEmpty() || bindHost == QLatin1String("0.0.0.0") || bindHost == QLatin1String("*"))
        {
            bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        }
        else if (bindHost.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0)
        {
            bindAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        }
        else
        {
            const QByteArray hostAscii = bindHost.toLatin1();
            if (::inet_pton(AF_INET, hostAscii.constData(), &bindAddr.sin_addr) != 1)
                bindAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        }
        bindAddr.sin_port = htons(static_cast<u_short>(std::clamp(cfg.tcpPort, 0, 65535)));

        if (::bind(listenSock.s, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR)
        {
            outError = QStringLiteral("联合仿真 TCP 端口 %1 绑定失败 (WSAError=%2)，请检查端口是否被占用。")
                           .arg(cfg.tcpPort).arg(WSAGetLastError());
            return MotionOcc::SolveStatus::Failed;
        }
        if (::listen(listenSock.s, 2) == SOCKET_ERROR)
        {
            outError = QStringLiteral("启动联合仿真 TCP 监听失败 (WSAError=%1)。").arg(WSAGetLastError());
            return MotionOcc::SolveStatus::Failed;
        }

        int actualPort = cfg.tcpPort;
        {
            sockaddr_in actualAddr{};
            int addrLen = sizeof(actualAddr);
            if (::getsockname(listenSock.s, reinterpret_cast<sockaddr*>(&actualAddr), &addrLen) == 0)
                actualPort = static_cast<int>(ntohs(actualAddr.sin_port));
        }
        if (callbacks.onListening)
            callbacks.onListening(actualPort);

        // 2) 对齐求解步长与通信步长：若通信步长 < 求解步长则加密求解步长；否则确保每步精确落在通信点上
        MotionOcc::NativeMotionInput effectiveInput = baseInput;
        const double reqCommStep = (cfg.commStepSec > 1e-7 && std::isfinite(cfg.commStepSec))
            ? cfg.commStepSec
            : std::max(1e-4, effectiveInput.scenario.step);
        if (effectiveInput.scenario.step > reqCommStep + 1e-12)
        {
            effectiveInput.scenario.step = reqCommStep;
            QJsonObject mdata = effectiveInput.document.root.value(QStringLiteral("motionData")).toObject();
            QJsonArray scs = mdata.value(QStringLiteral("scenarios")).toArray();
            for (int i = 0; i < scs.size(); ++i)
            {
                QJsonObject so = scs[i].toObject();
                if (so.value(QStringLiteral("id")).toInt(-1) == effectiveInput.scenario.id)
                {
                    so.insert(QStringLiteral("stepSize"), reqCommStep);
                    scs[i] = so;
                    break;
                }
            }
            mdata.insert(QStringLiteral("scenarios"), scs);
            effectiveInput.document.root.insert(QStringLiteral("motionData"), mdata);
        }

        // 3) 构造运行期步进握手与数据交换状态机
        struct BoundInputSetter
        {
            CosimPortSpec spec;
            std::shared_ptr<motion::MotionFunction_Setpoint> setpoint;
            double unitFactor = 1.0; // 例如运动副旋转位置/速度驱动：° -> rad
            double currentSimValue = 0.0;
        };

        struct SessionRuntimeState
        {
            ScopedSocket clientSock;
            std::vector<BoundInputSetter> boundInputs;
            std::vector<double> lastUWire;
            std::vector<double> lastYWire;
            std::vector<std::vector<double>> inputHistoryPerFrame;
            std::vector<std::vector<double>> outputHistoryPerFrame;
            std::map<int, double> unwrappedJointAngles;
            double nextCommTime = 0.0;
            double commStep = 0.01;
            double endTime = 1.0;
            int commStepsExchanged = 0;
            bool clientRequestedEarlyStop = false;
            bool userCancelled = false;
        };
        auto rt = std::make_shared<SessionRuntimeState>();
        rt->commStep = reqCommStep;
        rt->endTime = std::max(1e-6, effectiveInput.scenario.duration);
        rt->boundInputs.resize(static_cast<std::size_t>(cfg.inputs.size()));
        rt->lastUWire.assign(static_cast<std::size_t>(cfg.inputs.size()), 0.0);
        rt->lastYWire.assign(static_cast<std::size_t>(cfg.outputs.size()), 0.0);
        rt->inputHistoryPerFrame.resize(static_cast<std::size_t>(cfg.inputs.size()));
        rt->outputHistoryPerFrame.resize(static_cast<std::size_t>(cfg.outputs.size()));

        auto hooks = std::make_shared<MotionOcc::NativeCosimRuntimeHooks>();

        hooks->preBuildActuators = [rt, &cfg](MotionOcc::NativeMotionSystem& system, const MotionOcc::NativeMotionInput& in) {
            for (int i = 0; i < cfg.inputs.size(); ++i)
            {
                auto& bi = rt->boundInputs[static_cast<std::size_t>(i)];
                bi.spec = cfg.inputs[i];
                bi.setpoint = std::make_shared<motion::MotionFunction_Setpoint>();
                bi.currentSimValue = bi.spec.initialValue;
                const double initMotionVal = bi.spec.initialValue * bi.spec.scale + bi.spec.offset;
                bi.setpoint->SetSetpointAndDerivatives(initMotionVal, 0.0, 0.0);

                const QString key = bi.spec.bindingKey.trimmed();
                system.cosimSetpoints[key] = bi.setpoint;

                // 若绑定的是设为 ExternalInverter 模式的伺服电机，自动将控制设定点同步挂接到其供电逆变器
                if (key.startsWith(QLatin1String("electricMotors:")))
                {
                    const int mid = key.section(QLatin1Char(':'), 1, 1).toInt();
                    const QJsonObject mrow = in.document.entity(QStringLiteral("electricMotors"), mid);
                    if (mrow.value(QStringLiteral("controlMode")).toString() == QLatin1String("ExternalInverter"))
                    {
                        const int invId = mrow.value(QStringLiteral("inverterId")).toInt(-1);
                        if (invId >= 0)
                            system.cosimSetpoints[QStringLiteral("inverters:%1:Command").arg(invId)] = bi.setpoint;
                    }
                }
            }
        };

        auto applyInputVectorToSetpoints = [rt](const std::vector<double>& uWire, double simTime) {
            for (std::size_t i = 0; i < rt->boundInputs.size() && i < uWire.size(); ++i)
            {
                auto& bi = rt->boundInputs[i];
                const double uSim=uWire[i];
                bi.currentSimValue = uSim;
                rt->lastUWire[i] = uSim;
                const double uMotion = (uSim * bi.spec.scale + bi.spec.offset) * bi.unitFactor;
                if(!std::isfinite(uMotion))throw std::runtime_error(("联算输入无效。"+bi.spec.portName).toUtf8().constData());
                if (bi.setpoint)
                    bi.setpoint->SetSetpointAndDerivatives(uMotion, 0.0, 0.0);
                (void)simTime;
            }
        };

        auto sampleOutputVectorWire = [rt, &cfg](MotionOcc::NativeMotionSystem& system,
                                                 const MotionOcc::NativeMotionInput& in) {
            const auto bStates = collectLiveBodyStates(system);
            std::vector<double> yWire(static_cast<std::size_t>(cfg.outputs.size()), 0.0);
            for (int j = 0; j < cfg.outputs.size(); ++j)
            {
                const auto& ospec = cfg.outputs[j];
                const double rawY = evaluateSingleOutputBinding(ospec.bindingKey, system, in, bStates, rt->unwrappedJointAngles);
                const double scaledY=rawY*ospec.scale+ospec.offset;
                if(!std::isfinite(scaledY))throw std::runtime_error(("联算输出无效。"+ospec.portName).toUtf8().constData());
                yWire[static_cast<std::size_t>(j)] = scaledY;
            }
            rt->lastYWire = yWire;
            return yWire;
        };

        auto recordCurrentCosimFrame = [rt]() {
            for (std::size_t i = 0; i < rt->inputHistoryPerFrame.size(); ++i)
                rt->inputHistoryPerFrame[i].push_back(i < rt->lastUWire.size() ? rt->lastUWire[i] : 0.0);
            for (std::size_t j = 0; j < rt->outputHistoryPerFrame.size(); ++j)
                rt->outputHistoryPerFrame[j].push_back(j < rt->lastYWire.size() ? rt->lastYWire[j] : 0.0);
        };

        hooks->postAssembleInitial = [&, rt](MotionOcc::NativeMotionSystem& system, const MotionOcc::NativeMotionInput& in) {
            // 绑定运动副驱动 (drives:<id>:Command) 以及无驱动运动副直接力/力矩 (joints:<id>:ControlTorque / ControlForce)
            for (auto& bi : rt->boundInputs)
            {
                const QStringList parts = bi.spec.bindingKey.split(QLatin1Char(':'), QString::SkipEmptyParts);
                if (parts.size() < 3)
                    continue;
                const QString col = parts[0];
                const int id = parts[1].toInt();
                const QString field = parts[2];

                if (col == QLatin1String("drives"))
                {
                    const auto effIt = system.effortMotors.find(id);
                    if (effIt != system.effortMotors.end() && effIt->second)
                    {
                        effIt->second->command = bi.setpoint;
                        bi.unitFactor = 1.0;
                    }
                    else
                    {
                        const auto motIt = system.nativeMotors.find(id);
                        if (motIt == system.nativeMotors.end() || !motIt->second)
                            throw std::runtime_error(QStringLiteral("联合仿真输入端口绑定的运动副驱动 %1 不存在或未启用。").arg(id).toUtf8().constData());
                        const QJsonObject drow = in.document.entity(QStringLiteral("drives"), id);
                        const bool angular = drow.value(QStringLiteral("motionType")).toString() == QLatin1String("Rotation");
                        bi.unitFactor = angular ? kDegToRad : 1.0;
                        bi.setpoint->SetSetpointAndDerivatives((bi.spec.initialValue*bi.spec.scale+bi.spec.offset)*bi.unitFactor,0.,0.);
                        motIt->second->SetMotorFunction(bi.setpoint);
                    }
                }
                else if (col == QLatin1String("joints")
                         && (field == QLatin1String("ControlTorque") || field == QLatin1String("ControlForce")))
                {
                    const auto jIt = system.joints_map.find(std::to_string(id));
                    if (jIt == system.joints_map.end() || !jIt->second)
                        throw std::runtime_error(QStringLiteral("联合仿真输入端口绑定的运动副 %1 不存在或未启用。").arg(id).toUtf8().constData());
                    const auto mI = system.SearchMarker(jIt->second->marker_I.c_str());
                    const auto mJ = system.SearchMarker(jIt->second->marker_J.c_str());
                    if (!mI || !mJ || !mI->GetBody() || !mJ->GetBody())
                        throw std::runtime_error(QStringLiteral("运动副 %1 的连接 Marker 无效。").arg(id).toUtf8().constData());
                    const auto bI = system.SearchBody(mI->GetBody()->GetName());
                    const auto bJ = system.SearchBody(mJ->GetBody()->GetName());
                    if (!bI || !bJ)
                        throw std::runtime_error(QStringLiteral("运动副 %1 关联的刚体无效。").arg(id).toUtf8().constData());

                    // N·mm / N -> kg-mm-s 内核单位系数 1000
                    auto scaledFn = std::make_shared<ScaledSetpointFunction>(bi.setpoint, 1000.0);
                    if (field == QLatin1String("ControlTorque"))
                    {
                        auto rotary = std::make_shared<motion::MotionLinkMotorRotationTorque>();
                        rotary->SetNameString("COSIM_JT_" + std::to_string(id));
                        rotary->SetSpindleConstraint(motion::MotionLinkMotorRotation::SpindleConstraint::FREE);
                        rotary->Initialize(bI, bJ, false,
                                           motion::MotionFrame<>(mI->GetAbsCoord()),
                                           motion::MotionFrame<>(mJ->GetAbsCoord()));
                        rotary->SetTorqueFunction(scaledFn);
                        system.AddLink(rotary);
                    }
                    else
                    {
                        auto linear = std::make_shared<motion::MotionLinkMotorLinearForce>();
                        linear->SetNameString("COSIM_JF_" + std::to_string(id));
                        linear->SetGuideConstraint(motion::MotionLinkMotorLinear::GuideConstraint::FREE);
                        linear->Initialize(bI, bJ, false,
                                           makeLinearMotorFrame(motion::MotionFrame<>(mI->GetAbsCoord())),
                                           makeLinearMotorFrame(motion::MotionFrame<>(mJ->GetAbsCoord())));
                        linear->SetForceFunction(scaledFn);
                        system.AddLink(linear);
                    }
                    system.Setup();
                    system.Update(0.0, false);
                }
            }

            // 等待外部 MATLAB/Simulink（或回环测试控制器）TCP 客户端接入
            QElapsedTimer waitTimer;
            waitTimer.start();
            const qint64 maxAcceptMs = static_cast<qint64>(std::max(2.0, cfg.timeoutSec) * 1000.0);
            while (rt->clientSock.s == INVALID_SOCKET)
            {
                if (callbacks.stopRequested && callbacks.stopRequested())
                {
                    rt->userCancelled = true;
                    throw std::runtime_error("__COSIM_USER_CANCELLED__");
                }
                if (waitTimer.elapsed() > maxAcceptMs)
                    throw std::runtime_error(QStringLiteral("等待 MATLAB/Simulink 客户端连接端口 %1 超时 (> %2 s)。")
                                                 .arg(actualPort).arg(cfg.timeoutSec, 0, 'f', 0).toUtf8().constData());

                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(listenSock.s, &rfds);
                timeval tv{0, 50000}; // 50 ms
                const int sel = ::select(0, &rfds, nullptr, nullptr, &tv);
                if (sel > 0)
                {
                    sockaddr_in peer{};
                    int peerLen = sizeof(peer);
                    SOCKET accepted = ::accept(listenSock.s, reinterpret_cast<sockaddr*>(&peer), &peerLen);
                    if (accepted != INVALID_SOCKET)
                    {
                        enableTcpLowLatency(accepted);
                        rt->clientSock.reset(accepted);
                        char ipBuf[64] = {0};
                        ::inet_ntop(AF_INET, &peer.sin_addr, ipBuf, sizeof(ipBuf));
                        if (callbacks.onClientConnected)
                            callbacks.onClientConnected(QStringLiteral("%1:%2").arg(QString::fromLatin1(ipBuf)).arg(ntohs(peer.sin_port)));
                        break;
                    }
                }
            }
            // 已接受客户端连接，立即释放监听端口避免残留
            listenSock.reset();

            // 发送 32 字节握手头 [20260808.0, n_in, n_out, comm_step] 与 t=0 初始观测包 [1.0, 0.0, y(0)]
            const std::vector<double> y0 = sampleOutputVectorWire(system, in);
            const bool alreadyAtEnd = (rt->endTime <= 1e-12);
            std::vector<double> helloAndY0;
            helloAndY0.reserve(6 + y0.size());
            helloAndY0.push_back(kCosimWireMagic);
            helloAndY0.push_back(static_cast<double>(cfg.inputs.size()));
            helloAndY0.push_back(static_cast<double>(cfg.outputs.size()));
            helloAndY0.push_back(rt->commStep);
            helloAndY0.push_back(alreadyAtEnd ? 0.0 : 1.0);
            helloAndY0.push_back(0.0);
            helloAndY0.insert(helloAndY0.end(), y0.begin(), y0.end());

            QString ioErr;
            if (!sendDoubles(rt->clientSock.s, helloAndY0, ioErr))
                throw std::runtime_error(ioErr.toUtf8().constData());

            if (!alreadyAtEnd)
            {
                std::vector<double> u0Pkt;
                const auto rr = recvDoublesCancellable(rt->clientSock.s, u0Pkt, 2 + cfg.inputs.size(),
                                                       cfg.timeoutSec, callbacks.stopRequested, ioErr);
                if (rr == RecvResult::Cancelled)
                {
                    rt->userCancelled = true;
                    throw std::runtime_error("__COSIM_USER_CANCELLED__");
                }
                if (rr != RecvResult::Ok)
                    throw std::runtime_error(ioErr.toUtf8().constData());

                if (u0Pkt[0] <= 0.0)
                {
                    rt->clientRequestedEarlyStop = true;
                    system.RequestStopSolve();
                }
                else
                {
                    std::vector<double> u0(u0Pkt.begin() + 2, u0Pkt.end());
                    applyInputVectorToSetpoints(u0, 0.0);
                    rt->commStepsExchanged = 1;
                }
            }

            recordCurrentCosimFrame();
            rt->nextCommTime = rt->commStep;
            if (callbacks.onCommStep)
                callbacks.onCommStep(0.0, rt->commStepsExchanged, rt->lastUWire, rt->lastYWire, captureLiveRigidFrame(system, 0.0));
        };

        hooks->onAcceptedStep = [&, rt](MotionOcc::NativeMotionSystem& system, double simTime) {
            const std::vector<double> yNow = sampleOutputVectorWire(system, effectiveInput);
            const double endTol = std::max(1e-9, 1e-6 * rt->commStep);
            const bool reachedEnd = (simTime >= rt->endTime - endTol);
            const bool hitCommPoint = reachedEnd || (simTime >= rt->nextCommTime - endTol);

            if (hitCommPoint && rt->clientSock.s != INVALID_SOCKET && !rt->clientRequestedEarlyStop)
            {
                std::vector<double> yPkt;
                yPkt.reserve(2 + yNow.size());
                yPkt.push_back(reachedEnd ? 0.0 : 1.0);
                yPkt.push_back(simTime);
                yPkt.insert(yPkt.end(), yNow.begin(), yNow.end());

                QString ioErr;
                if (!sendDoubles(rt->clientSock.s, yPkt, ioErr))
                    throw std::runtime_error(ioErr.toUtf8().constData());

                if (!reachedEnd)
                {
                    std::vector<double> uPkt;
                    const auto rr = recvDoublesCancellable(rt->clientSock.s, uPkt, 2 + cfg.inputs.size(),
                                                           cfg.timeoutSec, callbacks.stopRequested, ioErr);
                    if (rr == RecvResult::Cancelled)
                    {
                        rt->userCancelled = true;
                        system.RequestStopSolve();
                        recordCurrentCosimFrame();
                        return;
                    }
                    if (rr == RecvResult::ClosedOrError)
                    {
                        // Simulink 端提前到达其自身 StopTime 并关闭连接：安全结束求解并保留已计算帧
                        rt->clientRequestedEarlyStop = true;
                        rt->clientSock.reset();
                        system.RequestStopSolve();
                        recordCurrentCosimFrame();
                        return;
                    }
                    if (rr == RecvResult::Timeout)
                        throw std::runtime_error(ioErr.toUtf8().constData());

                    if (uPkt[0] <= 0.0)
                    {
                        rt->clientRequestedEarlyStop = true;
                        rt->clientSock.reset();
                        system.RequestStopSolve();
                    }
                    else
                    {
                        std::vector<double> uNext(uPkt.begin() + 2, uPkt.end());
                        applyInputVectorToSetpoints(uNext, simTime);
                        ++rt->commStepsExchanged;
                    }
                }
                else
                {
                    rt->clientSock.reset();
                }

                while (rt->nextCommTime <= simTime + endTol)
                    rt->nextCommTime += rt->commStep;

                if (callbacks.onCommStep)
                    callbacks.onCommStep(simTime, rt->commStepsExchanged, rt->lastUWire, rt->lastYWire, captureLiveRigidFrame(system, simTime));
            }

            recordCurrentCosimFrame();
        };

        hooks->appendResultChannels = [rt, &cfg](MotionOcc::RigidResult& res) {
            const std::size_t nFrames = res.frames.size();
            if (nFrames == 0)
                return;

            auto fitToFrames = [nFrames](const std::vector<double>& src) {
                std::vector<double> out = src;
                if (out.size() > nFrames)
                    out.resize(nFrames);
                else if (out.size() < nFrames)
                    out.resize(nFrames, out.empty() ? 0.0 : out.back());
                return out;
            };

            for (int i = 0; i < cfg.inputs.size(); ++i)
            {
                MotionOcc::ResultChannel ch;
                ch.sourceType = QStringLiteral("cosimInputs");
                ch.sourceId = i + 1;
                ch.variable = cfg.inputs[i].portName;
                ch.unit = cfg.inputs[i].unit;
                ch.components = 1;
                ch.values = fitToFrames(rt->inputHistoryPerFrame[static_cast<std::size_t>(i)]);
                res.channels.push_back(std::move(ch));
            }
            for (int j = 0; j < cfg.outputs.size(); ++j)
            {
                MotionOcc::ResultChannel ch;
                ch.sourceType = QStringLiteral("cosimOutputs");
                ch.sourceId = j + 1;
                ch.variable = cfg.outputs[j].portName;
                ch.unit = cfg.outputs[j].unit;
                ch.components = 1;
                ch.values = fitToFrames(rt->outputHistoryPerFrame[static_cast<std::size_t>(j)]);
                res.channels.push_back(std::move(ch));
            }
            res.diagnostics.append(QStringLiteral("MATLAB/Simulink TCP 联合仿真完成：共交互 %1 个通信步（输入 %2 路，输出 %3 路，通信步长 %4 ms）。")
                                       .arg(rt->commStepsExchanged)
                                       .arg(cfg.inputs.size())
                                       .arg(cfg.outputs.size())
                                       .arg(rt->commStep * 1000.0, 0, 'g', 6));
        };

        MotionOcc::SolverCallbacks solverCb;
        solverCb.cosimHooks = hooks;
        solverCb.stopRequested = [&, rt]() {
            if (rt->userCancelled)
                return true;
            return callbacks.stopRequested ? callbacks.stopRequested() : false;
        };
        solverCb.progress = callbacks.onProgress;

        const auto st = MotionOcc::solveNativeMotion(effectiveInput, outResult, outError, solverCb);
        if (rt->userCancelled || outError.contains(QStringLiteral("__COSIM_USER_CANCELLED__")))
        {
            outError.clear();
            return MotionOcc::SolveStatus::Stopped;
        }
        return st;
    }

    bool MotionSimulinkCosimEngine::runBuiltinTcpControllerClient(const QString& host,
                                                                  int tcpPort,
                                                                  CosimControllerLaw controllerLaw,
                                                                  int* outCommSteps,
                                                                  QString& outError,
                                                                  std::function<bool()> stopRequested,
                                                                  double connectTimeoutSec)
    {
        outError.clear();
        if (outCommSteps)
            *outCommSteps = 0;

        WsaScope wsa;
        if (!wsa.ok)
        {
            outError = QStringLiteral("客户端初始化 WinSock2 失败。");
            return false;
        }

        const QString targetHost = (host.trimmed().isEmpty() || host.trimmed() == QLatin1String("0.0.0.0"))
            ? QStringLiteral("127.0.0.1")
            : host.trimmed();

        ScopedSocket sock;
        QElapsedTimer connTimer;
        connTimer.start();
        const qint64 maxConnMs = static_cast<qint64>(std::max(1.0, connectTimeoutSec) * 1000.0);

        while (sock.s == INVALID_SOCKET)
        {
            if (stopRequested && stopRequested())
            {
                outError = QStringLiteral("回环客户端已取消连接。");
                return false;
            }
            SOCKET cand = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (cand == INVALID_SOCKET)
            {
                outError = QStringLiteral("创建客户端 TCP Socket 失败。");
                return false;
            }
            sockaddr_in srv{};
            srv.sin_family = AF_INET;
            srv.sin_port = htons(static_cast<u_short>(tcpPort));
            const QByteArray ipAscii = targetHost.toLatin1();
            if (::inet_pton(AF_INET, ipAscii.constData(), &srv.sin_addr) != 1)
                srv.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

            if (::connect(cand, reinterpret_cast<const sockaddr*>(&srv), sizeof(srv)) == 0)
            {
                enableTcpLowLatency(cand);
                sock.reset(cand);
                break;
            }
            ::closesocket(cand);
            if (connTimer.elapsed() > maxConnMs)
            {
                outError = QStringLiteral("连接联合仿真服务端 %1:%2 超时。").arg(targetHost).arg(tcpPort);
                return false;
            }
            ::Sleep(30);
        }

        // 1) 读取 4-double 握手头 [20260808.0, n_in, n_out, dt_comm]
        std::vector<double> hdr;
        if (recvDoublesCancellable(sock.s, hdr, 4, 30.0, stopRequested, outError) != RecvResult::Ok)
            return false;
        if (std::abs(hdr[0] - kCosimWireMagic) > 0.5)
        {
            outError = QStringLiteral("联合仿真协议握手魔数不匹配 (%1)。").arg(hdr[0]);
            return false;
        }
        const int nIn = static_cast<int>(std::llround(hdr[1]));
        const int nOut = static_cast<int>(std::llround(hdr[2]));
        if (nIn <= 0 || nOut <= 0 || nIn > 1024 || nOut > 4096)
        {
            outError = QStringLiteral("联合仿真握手端口数非法 (in=%1, out=%2)。").arg(nIn).arg(nOut);
            return false;
        }

        // 2) 循环读取 [status, t_sim, y...] 并回传 [1.0, t_sim, u...]
        int steps = 0;
        std::vector<double> yPkt;
        std::vector<double> uVec(static_cast<std::size_t>(nIn), 0.0);
        std::vector<double> uPkt(static_cast<std::size_t>(2 + nIn), 0.0);

        while (true)
        {
            const auto rr = recvDoublesCancellable(sock.s, yPkt, 2 + nOut, 60.0, stopRequested, outError);
            if (rr != RecvResult::Ok)
                return false;

            const double statusFlag = yPkt[0];
            const double simTime = yPkt[1];
            if (statusFlag < -0.5)
            {
                outError = QStringLiteral("三维多体服务端在 t=%1 s 报告求解异常。").arg(simTime);
                return false;
            }
            if (statusFlag <= 0.5)
            {
                // 正常到达终时
                break;
            }

            std::vector<double> yVec(yPkt.begin() + 2, yPkt.end());
            std::fill(uVec.begin(), uVec.end(), 0.0);
            if (controllerLaw)
                controllerLaw(simTime, yVec, uVec);
            if (static_cast<int>(uVec.size()) != nIn)
                uVec.resize(static_cast<std::size_t>(nIn), 0.0);

            uPkt[0] = 1.0;
            uPkt[1] = simTime;
            for (int i = 0; i < nIn; ++i)
                uPkt[static_cast<std::size_t>(2 + i)] = uVec[static_cast<std::size_t>(i)];

            if (!sendDoubles(sock.s, uPkt, outError))
                return false;
            ++steps;
        }

        if (outCommSteps)
            *outCommSteps = steps;
        return true;
    }
} // namespace MxMotionExt
