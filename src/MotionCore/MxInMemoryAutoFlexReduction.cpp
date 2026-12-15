#include "NativeReducedAutoFlex.h"
#include "NativeMotionRuntime.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace MotionOcc
{
    // 新一代全内存多接口模态缩减桥接：
    // 统一在进程内通过 MotionEngine_modal::FlexBodyBuilder 完成单接口/多独立接口 Herting / Craig-Bampton
    // 主模态 + 静力残余矢量增广缩减，彻底消除旧架构落盘临时 .mx 与拉起外部子进程 MxSim.exe 的开销。

    QJsonObject autoFlexJointBindings(const NativeFlexGeometry& flex, const std::vector<int>& masterIds)
    {
        QJsonObject bindings;
        const std::size_t n = std::min(masterIds.size(), flex.interfaceJointGroups.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            for (const int jointId : flex.interfaceJointGroups[i])
                bindings.insert(QString::number(jointId), masterIds[i]);
        }
        return bindings;
    }

    bool usesIndependentReduction(const NativeFlexGeometry& flex)
    {
        return flex.independentInterfaces ||
               flex.definition.value(QStringLiteral("interfaceMode")).toString() == QLatin1String("Independent");
    }

    bool prepareReducedAutoFlexInput(const NativeMotionInput& source,
                                     NativeMotionInput& prepared,
                                     const SolverCallbacks& callbacks)
    {
        if (!source.geometry)
            return true;
        if (std::none_of(source.geometry->flexBodies.begin(),
                         source.geometry->flexBodies.end(),
                         usesIndependentReduction))
        {
            return true;
        }
        if (callbacks.stopRequested && callbacks.stopRequested())
            return false;

        prepared = source;
        auto geometry = std::make_shared<NativeMotionGeometry>(*source.geometry);
        QJsonObject motionData = prepared.document.root.value(QStringLiteral("motionData")).toObject();
        QJsonArray bodiesJson  = motionData.value(QStringLiteral("bodies")).toArray();
        QJsonArray jointsJson  = motionData.value(QStringLiteral("joints")).toArray();

        int maxBodyId = 0;
        for (const auto& pb : prepared.bodies)
            maxBodyId = std::max(maxBodyId, pb.body.id);
        for (const auto& bv : bodiesJson)
            maxBodyId = std::max(maxBodyId, bv.toObject().value(QStringLiteral("id")).toInt(0));

        bool modifiedJson = false;
        for (auto& flex : geometry->flexBodies)
        {
            if (!usesIndependentReduction(flex))
                continue;

            QStringList diag;
            std::vector<std::vector<int>> groups = resolveFlexAttachmentGroups(flex, diag);
            flex.attachPositions.clear();
            if (groups.size() <= 1)
            {
                // 单接口组 Independent 与单参考系 Craig-Bampton 完全等价，直接复用目标运动体作为唯一边界接口
                flex.independentInterfaces = false;
                if (!groups.empty())
                    flex.attachGroups = std::move(groups);
                flex.interfaceBodyIds.clear();
                continue;
            }

            // K >= 2 多独立接口：端口 0 复用原运动体，端口 1..K-1 在内存中建立轻量虚拟边界接口刚体并重路由对应运动副
            flex.independentInterfaces = true;
            flex.attachGroups = groups;
            flex.attachPositions.clear();
            flex.interfaceBodyIds.clear();
            flex.interfaceBodyIds.reserve(groups.size());
            flex.interfaceBodyIds.push_back(flex.bodyId);

            const auto origIt = std::find_if(prepared.bodies.begin(), prepared.bodies.end(),
                [&](const PreparedBody& b) { return b.body.id == flex.bodyId; });
            const double origMass = (origIt != prepared.bodies.end()) ? std::max(1.0e-4, origIt->properties.massKg) : 1.0e-2;
            const double virtualPortMass = std::max(1.0e-6, origMass * 1.0e-3 / static_cast<double>(groups.size()));

            std::vector<Vector3d> portCenters(groups.size(), Vector3d{0.0, 0.0, 0.0});
            const int nNodes = static_cast<int>(flex.nodes.size() / 3);
            for (std::size_t gi = 0; gi < groups.size(); ++gi)
            {
                int validCnt = 0;
                for (int ni : groups[gi])
                {
                    if (ni >= 0 && ni < nNodes)
                    {
                        portCenters[gi][0] += flex.nodes[3 * static_cast<std::size_t>(ni) + 0];
                        portCenters[gi][1] += flex.nodes[3 * static_cast<std::size_t>(ni) + 1];
                        portCenters[gi][2] += flex.nodes[3 * static_cast<std::size_t>(ni) + 2];
                        ++validCnt;
                    }
                }
                if (validCnt > 0)
                {
                    for (double& c : portCenters[gi])
                        c /= static_cast<double>(validCnt);
                }
            }

            for (std::size_t gi = 1; gi < groups.size(); ++gi)
            {
                const int portId = ++maxBodyId;
                flex.interfaceBodyIds.push_back(portId);

                PreparedBody vpb;
                vpb.body.id     = portId;
                vpb.body.name   = QStringLiteral("%1_Port%2").arg(flex.definition.value(QStringLiteral("name")).toString()).arg(gi + 1);
                vpb.body.fixed  = false;
                vpb.body.massKg = virtualPortMass;
                vpb.properties.massKg      = virtualPortMass;
                vpb.properties.centerMm    = portCenters[gi];
                vpb.properties.inertiaKgM2 = {1.0e-8, 1.0e-8, 1.0e-8, 0.0, 0.0, 0.0};
                prepared.bodies.push_back(vpb);

                bodiesJson.append(QJsonObject{
                    {QStringLiteral("id"), portId},
                    {QStringLiteral("name"), vpb.body.name},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("isFixed"), false},
                    {QStringLiteral("isCustomMassProps"), true},
                    {QStringLiteral("mass"), virtualPortMass},
                    {QStringLiteral("centerOfMass"), QJsonObject{
                        {QStringLiteral("x"), portCenters[gi][0]},
                        {QStringLiteral("y"), portCenters[gi][1]},
                        {QStringLiteral("z"), portCenters[gi][2]}}},
                    {QStringLiteral("inertia"), QJsonArray{1.0e-2, 1.0e-2, 1.0e-2, 0.0, 0.0, 0.0}},
                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}
                });
                modifiedJson = true;

                std::set<int> portJoints;
                if (gi < flex.interfaceJointGroups.size())
                    portJoints.insert(flex.interfaceJointGroups[gi].begin(), flex.interfaceJointGroups[gi].end());

                for (int ji = 0; ji < jointsJson.size(); ++ji)
                {
                    QJsonObject jo = jointsJson[ji].toObject();
                    const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                    if (!portJoints.count(jid))
                        continue;
                    bool jChanged = false;
                    if (jo.value(QStringLiteral("actionBodyId")).toInt(-1) == flex.bodyId)
                    {
                        jo[QStringLiteral("actionBodyId")] = portId;
                        jChanged = true;
                    }
                    if (jo.value(QStringLiteral("baseBodyId")).toInt(-1) == flex.bodyId)
                    {
                        jo[QStringLiteral("baseBodyId")] = portId;
                        jChanged = true;
                    }
                    if (jChanged)
                        jointsJson[ji] = jo;
                }
            }
        }

        if (modifiedJson)
        {
            motionData[QStringLiteral("bodies")] = bodiesJson;
            motionData[QStringLiteral("joints")] = jointsJson;
            prepared.document.root[QStringLiteral("motionData")] = motionData;
        }
        prepared.geometry = std::move(geometry);
        return true;
    }
}
