#include "MotionCore/MxNextMotionBridge.h"
#include "motion/core/Matrix.h"

#include <QQuaternion>
#include <QSet>

#include <Eigen/Dense>
#include <Eigen/Eigenvalues>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace MxMotionCore
{
    namespace
    {
        QJsonObject makeVec3Obj(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        MotionOcc::Vector3d readVec3(const QJsonValue& val, MotionOcc::Vector3d fallback = {0.0, 0.0, 0.0})
        {
            if (val.isArray())
            {
                const QJsonArray a = val.toArray();
                if (a.size() >= 3)
                    return {a[0].toDouble(fallback[0]), a[1].toDouble(fallback[1]), a[2].toDouble(fallback[2])};
            }
            else if (val.isObject())
            {
                const QJsonObject o = val.toObject();
                return {o.value(QStringLiteral("x")).toDouble(fallback[0]),
                        o.value(QStringLiteral("y")).toDouble(fallback[1]),
                        o.value(QStringLiteral("z")).toDouble(fallback[2])};
            }
            return fallback;
        }

        bool isPositiveDefiniteInertia(const std::array<double, 6>& a)
        {
            Eigen::Matrix3d I;
            I << a[0], a[3], a[4],
                 a[3], a[1], a[5],
                 a[4], a[5], a[2];
            if (!I.allFinite())
                return false;
            Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(I, Eigen::EigenvaluesOnly);
            if (eig.info() != Eigen::Success)
                return false;
            const Eigen::Vector3d ev = eig.eigenvalues();
            return ev(0) > 1.0e-14 &&
                   (ev(0) + ev(1) > ev(2) * 0.999999) &&
                   (ev(1) + ev(2) > ev(0) * 0.999999) &&
                   (ev(2) + ev(0) > ev(1) * 0.999999);
        }

        // 计算一组装配叶子节点的联合精确质量、质心 (mm) 与相对合质心的惯量张量 (kg·mm²)
        bool computeCombinedPartsMassInertia(
            const MxGeo::MxAssemblyDocument& assembly,
            const QVector<int>& partNodeIds,
            double overrideDensityKgMm3,
            double& outMassKg,
            MotionOcc::Vector3d& outComMm,
            std::array<double, 6>& outInertiaKgMm2)
        {
            struct LeafProp
            {
                double mass = 0.0;
                Eigen::Vector3d com = Eigen::Vector3d::Zero();
                Eigen::Matrix3d tensorAtCom = Eigen::Matrix3d::Zero();
            };

            std::vector<LeafProp> leaves;
            double totalMass = 0.0;
            Eigen::Vector3d weightedCom = Eigen::Vector3d::Zero();

            for (int rawId : partNodeIds)
            {
                if (rawId <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawId);
                const MxGeo::AssemblyNode* nd = assembly.node(nid);
                if (!nd)
                    continue;

                const MxGeo::MassProperties mp = assembly.computeSubtreeRigidMassProperties(nid, 0.0f);
                if (mp.volumeMm3 <= 1.0e-9 || mp.massKg <= 1.0e-15)
                    continue;

                const double scale = (overrideDensityKgMm3 > 0.0 && nd->densityKgPerMm3 > 0.0)
                    ? (overrideDensityKgMm3 / nd->densityKgPerMm3)
                    : 1.0;

                LeafProp lp;
                lp.mass = mp.massKg * scale;
                lp.com = Eigen::Vector3d(mp.centroidMm.x(), mp.centroidMm.y(), mp.centroidMm.z());
                lp.tensorAtCom << mp.inertiaAtCentroid[0], mp.inertiaAtCentroid[1], mp.inertiaAtCentroid[2],
                                  mp.inertiaAtCentroid[3], mp.inertiaAtCentroid[4], mp.inertiaAtCentroid[5],
                                  mp.inertiaAtCentroid[6], mp.inertiaAtCentroid[7], mp.inertiaAtCentroid[8];
                lp.tensorAtCom *= scale;

                totalMass += lp.mass;
                weightedCom += lp.mass * lp.com;
                leaves.push_back(lp);
            }

            if (totalMass <= 1.0e-12 || leaves.empty())
                return false;

            const Eigen::Vector3d com = weightedCom / totalMass;
            Eigen::Matrix3d totalI = Eigen::Matrix3d::Zero();
            for (const auto& lp : leaves)
            {
                const Eigen::Vector3d d = lp.com - com;
                const double d2 = d.squaredNorm();
                totalI += lp.tensorAtCom + lp.mass * (d2 * Eigen::Matrix3d::Identity() - d * d.transpose());
            }

            outMassKg = totalMass;
            outComMm = {com.x(), com.y(), com.z()};
            outInertiaKgMm2 = {
                totalI(0, 0), totalI(1, 1), totalI(2, 2),
                totalI(0, 1), totalI(0, 2), totalI(1, 2)
            };
            return true;
        }

        // 由享元原型的表面三角网格焊接构建相对运动体质心的接触/曲面约束网格
        MotionOcc::NativeTriangleMesh buildWeldedMeshFromAssemblyNodes(
            const MxGeo::MxAssemblyDocument& assembly,
            const QVector<int>& partNodeIds,
            const MotionOcc::Vector3d& bodyCenterMm)
        {
            MotionOcc::NativeTriangleMesh out;
            std::map<std::array<long long, 3>, int> welded;

            auto addVert = [&](const QVector3D& wp) -> int {
                const double lx = static_cast<double>(wp.x()) - bodyCenterMm[0];
                const double ly = static_cast<double>(wp.y()) - bodyCenterMm[1];
                const double lz = static_cast<double>(wp.z()) - bodyCenterMm[2];
                const std::array<long long, 3> key{
                    std::llround(lx * 1.0e5),
                    std::llround(ly * 1.0e5),
                    std::llround(lz * 1.0e5)
                };
                auto ins = welded.emplace(key, static_cast<int>(welded.size()));
                if (ins.second)
                {
                    out.nodes.push_back(lx);
                    out.nodes.push_back(ly);
                    out.nodes.push_back(lz);
                }
                return ins.first->second;
            };

            for (int rawId : partNodeIds)
            {
                if (rawId <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawId);
                const auto* nd = assembly.node(nid);
                if (!nd || nd->isSubAssembly)
                    continue;
                const auto* proto = assembly.prototype(nd->protoId);
                if (!proto || proto->triIndices.empty())
                    continue;

                const QMatrix4x4 worldMat = assembly.effectiveWorldMatrix(nid, 0.0f);
                MotionOcc::NativeTriangleMesh::PartSubMesh sub;
                sub.partId = rawId;
                std::map<uint32_t, int> subMap;

                for (std::size_t t = 0; t + 2 < proto->triIndices.size(); t += 3)
                {
                    const uint32_t i0 = proto->triIndices[t + 0];
                    const uint32_t i1 = proto->triIndices[t + 1];
                    const uint32_t i2 = proto->triIndices[t + 2];
                    if (i0 >= proto->triVertices.size() ||
                        i1 >= proto->triVertices.size() ||
                        i2 >= proto->triVertices.size())
                    {
                        continue;
                    }
                    const auto& v0 = proto->triVertices[i0];
                    const auto& v1 = proto->triVertices[i1];
                    const auto& v2 = proto->triVertices[i2];
                    const QVector3D w0 = worldMat.map(QVector3D(v0.px, v0.py, v0.pz));
                    const QVector3D w1 = worldMat.map(QVector3D(v1.px, v1.py, v1.pz));
                    const QVector3D w2 = worldMat.map(QVector3D(v2.px, v2.py, v2.pz));

                    if (QVector3D::crossProduct(w1 - w0, w2 - w0).lengthSquared() <= 1.0e-14f)
                        continue;

                    const int a = addVert(w0);
                    const int b = addVert(w1);
                    const int c = addVert(w2);
                    if (a != b && b != c && c != a)
                        out.triangles.insert(out.triangles.end(), {a, b, c});

                    auto addSubV = [&](uint32_t srcIdx, const QVector3D& wp) -> int {
                        auto it = subMap.find(srcIdx);
                        if (it != subMap.end())
                            return it->second;
                        const int idx = static_cast<int>(sub.nodes.size() / 3);
                        sub.nodes.push_back(static_cast<double>(wp.x()) - bodyCenterMm[0]);
                        sub.nodes.push_back(static_cast<double>(wp.y()) - bodyCenterMm[1]);
                        sub.nodes.push_back(static_cast<double>(wp.z()) - bodyCenterMm[2]);
                        subMap[srcIdx] = idx;
                        return idx;
                    };
                    const int sa = addSubV(i0, w0);
                    const int sb = addSubV(i1, w1);
                    const int sc = addSubV(i2, w2);
                    if (sa != sb && sb != sc && sc != sa)
                        sub.triangles.insert(sub.triangles.end(), {sa, sb, sc});
                }
                if (!sub.triangles.empty())
                    out.subPartMeshes.push_back(std::move(sub));
            }
            return out;
        }
    }

    void MxNextMotionBridge::ensureInitializedDocument(MotionOcc::NativeMotionDocument& doc)
    {
        if (!doc.root.contains(QStringLiteral("formatVersion")))
            doc.root[QStringLiteral("formatVersion")] = 1;
        QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        QJsonArray scenarios = md.value(QStringLiteral("scenarios")).toArray();
        if (scenarios.isEmpty())
        {
            scenarios.append(QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("默认动力学方案")},
                {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                {QStringLiteral("endTime"), 1.0},
                {QStringLiteral("stepSize"), 0.005},
                {QStringLiteral("gravity"), makeVec3Obj(0.0, 0.0, -9806.65)},
                {QStringLiteral("usePreset"), false},
                {QStringLiteral("solverType"), QStringLiteral("SPARSE_QR")},
                {QStringLiteral("integratorType"), QStringLiteral("EULER_IMPLICIT_LINEARIZED")},
                {QStringLiteral("integratorAlpha"), -0.2},
                {QStringLiteral("integratorMaxIters"), 50},
                {QStringLiteral("integratorTol"), 1.0e-7}
            });
            md[QStringLiteral("scenarios")] = scenarios;
        }
        else
        {
            bool normalized = false;
            for (int i = 0; i < scenarios.size(); ++i)
            {
                QJsonObject sc = scenarios[i].toObject();
                const QString at = sc.value(QStringLiteral("analysisType")).toString();
                if (at == QLatin1String("Dynamics"))
                {
                    sc[QStringLiteral("analysisType")] = QStringLiteral("Dynamic");
                    normalized = true;
                }
                else if (at == QLatin1String("Kinematics"))
                {
                    sc[QStringLiteral("analysisType")] = QStringLiteral("Kinematic");
                    normalized = true;
                }
                if (normalized)
                    scenarios[i] = sc;
            }
            if (normalized)
                md[QStringLiteral("scenarios")] = scenarios;
        }
        doc.root[QStringLiteral("motionData")] = md;
        doc.ownsTopologyCad = true;
    }

    QJsonArray MxNextMotionBridge::getCollection(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        return doc.collection(collection);
    }

    void MxNextMotionBridge::setCollection(MotionOcc::NativeMotionDocument& doc, const QString& collection, const QJsonArray& arr)
    {
        ensureInitializedDocument(doc);
        QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        md[collection] = arr;
        doc.root[QStringLiteral("motionData")] = md;
    }

    int MxNextMotionBridge::allocateEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        int maxId = -1;
        for (const auto& v : doc.collection(collection))
            maxId = std::max(maxId, v.toObject().value(QStringLiteral("id")).toInt(-1));
        return maxId + 1;
    }

    int MxNextMotionBridge::upsertEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, QJsonObject row)
    {
        ensureInitializedDocument(doc);
        int id = row.value(QStringLiteral("id")).toInt(-1);
        QJsonArray arr = doc.collection(collection);
        if (id < 0)
        {
            id = allocateEntityId(doc, collection);
            row[QStringLiteral("id")] = id;
            arr.append(row);
        }
        else
        {
            bool replaced = false;
            for (int i = 0; i < arr.size(); ++i)
            {
                if (arr[i].toObject().value(QStringLiteral("id")).toInt(-1) == id)
                {
                    arr[i] = row;
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                arr.append(row);
        }
        setCollection(doc, collection, arr);
        return id;
    }

    bool MxNextMotionBridge::removeEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, int id)
    {
        QJsonArray arr = doc.collection(collection);
        QJsonArray next;
        bool removed = false;
        for (const auto& v : arr)
        {
            if (v.toObject().value(QStringLiteral("id")).toInt(-1) == id)
            {
                removed = true;
                continue;
            }
            next.append(v);
        }
        if (removed)
        {
            setCollection(doc, collection, next);
            if (collection == QLatin1String("bodies"))
                doc.bodyPartBindings.remove(id);
        }
        return removed;
    }

    int MxNextMotionBridge::autoCreateBodiesFromAssembly(
        const MxGeo::MxAssemblyDocument& assembly,
        MotionOcc::NativeMotionDocument& doc,
        bool groupByTopSubAssembly,
        bool autoFixLowestOrFirstHousing,
        QStringList* outLog)
    {
        ensureInitializedDocument(doc);

        // 记录已被绑定的装配叶子节点，避免重复建体
        QSet<int> boundParts;
        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            for (int pid : it.value())
                boundParts.insert(pid);
        }

        struct CandidateGroup
        {
            QString name;
            QVector<int> leafNodeIds;
            bool suggestFixed = false;
        };
        std::vector<CandidateGroup> groups;

        const auto collectLeaves = [&](auto&& self, uint32_t nid, QVector<int>& outLeaves) -> void {
            const auto* nd = assembly.node(nid);
            if (!nd || !nd->visible)
                return;
            if (!nd->isSubAssembly)
            {
                if (!boundParts.contains(static_cast<int>(nid)))
                    outLeaves.push_back(static_cast<int>(nid));
                return;
            }
            for (uint32_t cid : nd->childIds)
                self(self, cid, outLeaves);
        };

        const auto* rootNode = assembly.node(assembly.rootNodeId());
        if (!rootNode)
            return 0;

        if (groupByTopSubAssembly)
        {
            for (uint32_t cid : rootNode->childIds)
            {
                const auto* nd = assembly.node(cid);
                if (!nd || !nd->visible)
                    continue;
                QVector<int> leaves;
                collectLeaves(collectLeaves, cid, leaves);
                if (!leaves.empty())
                    groups.push_back({nd->name, leaves, false});
            }
        }
        else
        {
            for (const auto& nd : assembly.nodes())
            {
                if (nd.isSubAssembly || !nd.visible || boundParts.contains(static_cast<int>(nd.nodeId)))
                    continue;
                groups.push_back({nd.name, QVector<int>{static_cast<int>(nd.nodeId)}, false});
            }
        }

        if (groups.empty())
            return 0;

        bool alreadyHasFixed = false;
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            if (v.toObject().value(QStringLiteral("isFixed")).toBool(false))
            {
                alreadyHasFixed = true;
                break;
            }
        }

        if (autoFixLowestOrFirstHousing && !alreadyHasFixed)
        {
            int fixedIdx = -1;
            for (std::size_t i = 0; i < groups.size(); ++i)
            {
                const QString& n = groups[i].name;
                if (n.contains(QStringLiteral("机架")) || n.contains(QStringLiteral("底座")) ||
                    n.contains(QStringLiteral("箱体")) || n.contains(QStringLiteral("法兰")) ||
                    n.contains(QStringLiteral("支座")) || n.contains(QStringLiteral("固定")) ||
                    n.contains(QStringLiteral("Base"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Ground"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Housing"), Qt::CaseInsensitive))
                {
                    fixedIdx = static_cast<int>(i);
                    break;
                }
            }
            if (fixedIdx < 0)
                fixedIdx = 0;
            groups[static_cast<std::size_t>(fixedIdx)].suggestFixed = true;
        }

        int createdCount = 0;
        for (const auto& g : groups)
        {
            double massKg = 0.0;
            MotionOcc::Vector3d comMm{0.0, 0.0, 0.0};
            std::array<double, 6> inertiaKgMm2{1.0, 1.0, 1.0, 0.0, 0.0, 0.0};
            if (!computeCombinedPartsMassInertia(assembly, g.leafNodeIds, 0.0, massKg, comMm, inertiaKgMm2))
                continue;

            const int bodyId = allocateEntityId(doc, QStringLiteral("bodies"));
            QJsonArray inertiaArr;
            for (double v : inertiaKgMm2)
                inertiaArr.append(v);

            QJsonObject row{
                {QStringLiteral("id"), bodyId},
                {QStringLiteral("name"), g.name},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("isFixed"), g.suggestFixed},
                {QStringLiteral("useCustomMass"), false},
                {QStringLiteral("mass"), massKg},
                {QStringLiteral("centerOfMass"), makeVec3Obj(comMm[0], comMm[1], comMm[2])},
                {QStringLiteral("inertia"), inertiaArr},
                {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}
            };
            upsertEntity(doc, QStringLiteral("bodies"), row);
            doc.bodyPartBindings[bodyId] = g.leafNodeIds;
            ++createdCount;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("生成运动体《%1》(%2)：质量 %3 kg，质心 (%4, %5, %6) mm")
                    .arg(g.name, g.suggestFixed ? QStringLiteral("固定机架") : QStringLiteral("活动构件"))
                    .arg(massKg, 0, 'f', 4)
                    .arg(comMm[0], 0, 'f', 2).arg(comMm[1], 0, 'f', 2).arg(comMm[2], 0, 'f', 2));
            }
        }
        return createdCount;
    }

    int MxNextMotionBridge::autoCreateCoaxialJoints(
        const MxGeo::MxAssemblyDocument& assembly,
        MotionOcc::NativeMotionDocument& doc,
        const QString& defaultJointType,
        QStringList* outLog)
    {
        ensureInitializedDocument(doc);

        std::unordered_map<uint32_t, int> nodeToBody;
        std::unordered_map<int, bool> bodyFixed;
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const auto b = v.toObject();
            const int bid = b.value(QStringLiteral("id")).toInt(-1);
            bodyFixed[bid] = b.value(QStringLiteral("isFixed")).toBool(false);
            for (int pid : doc.bodyPartBindings.value(bid))
            {
                if (pid > 0)
                    nodeToBody[static_cast<uint32_t>(pid)] = bid;
            }
        }

        const auto candidates = assembly.scanCoaxialJointCandidates(0.0f);
        std::set<std::pair<int, int>> connectedPairs;
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const auto j = v.toObject();
            const int a = j.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int b = j.value(QStringLiteral("baseBodyId")).toInt(-1);
            connectedPairs.insert(std::minmax(a, b));
        }

        int created = 0;
        for (const auto& cand : candidates)
        {
            auto itA = nodeToBody.find(cand.nodeA);
            auto itB = nodeToBody.find(cand.nodeB);
            if (itA == nodeToBody.end() || itB == nodeToBody.end())
                continue;
            int bodyA = itA->second;
            int bodyB = itB->second;
            if (bodyA == bodyB)
                continue;
            if (bodyFixed[bodyA] && bodyFixed[bodyB])
                continue;
            // 确保 actionBody 为活动体（若其中一个为固定机架，固定机架作为 baseBody）
            if (bodyFixed[bodyA] && !bodyFixed[bodyB])
                std::swap(bodyA, bodyB);

            const auto pairKey = std::minmax(bodyA, bodyB);
            if (!connectedPairs.insert(pairKey).second)
                continue;

            const int jid = allocateEntityId(doc, QStringLiteral("joints"));
            const QString bNameA = doc.entity(QStringLiteral("bodies"), bodyA).value(QStringLiteral("name")).toString();
            const QString bNameB = doc.entity(QStringLiteral("bodies"), bodyB).value(QStringLiteral("name")).toString();
            const QString jName = QStringLiteral("同轴%1_%2").arg(
                defaultJointType == QLatin1String("Cylindrical") ? QStringLiteral("柱面副") : QStringLiteral("旋转副"))
                .arg(jid + 1);

            QJsonObject jRow{
                {QStringLiteral("id"), jid},
                {QStringLiteral("name"), jName},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("jointType"), defaultJointType},
                {QStringLiteral("actionBodyId"), bodyA},
                {QStringLiteral("baseBodyId"), bodyB},
                {QStringLiteral("origin"), makeVec3Obj(cand.worldOrigin.x(), cand.worldOrigin.y(), cand.worldOrigin.z())},
                {QStringLiteral("axis"), makeVec3Obj(cand.worldAxis.x(), cand.worldAxis.y(), cand.worldAxis.z())}
            };
            upsertEntity(doc, QStringLiteral("joints"), jRow);
            ++created;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("智能生成%1《%2》：《%3》<->《%4》 @ (%5, %6, %7) mm")
                    .arg(defaultJointType, jName, bNameA, bNameB)
                    .arg(cand.worldOrigin.x(), 0, 'f', 2)
                    .arg(cand.worldOrigin.y(), 0, 'f', 2)
                    .arg(cand.worldOrigin.z(), 0, 'f', 2));
            }
        }
        return created;
    }

    MxNextMotionBridge::SmartJointPickSeed MxNextMotionBridge::resolvePickToMotionSeed(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MxGeo::SmartPickHit& hit)
    {
        SmartJointPickSeed seed;
        if (!hit.isValid())
            return seed;

        seed.valid = true;
        seed.nodeId = hit.instanceNodeId;
        seed.originMm = hit.worldHitPoint;
        seed.axisDir = (hit.hasAnalyticInference && hit.worldFeature.axis.lengthSquared() > 1.0e-6f)
            ? hit.worldFeature.axis.normalized()
            : QVector3D(0.0f, 0.0f, 1.0f);

        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            if (it.value().contains(static_cast<int>(hit.instanceNodeId)))
            {
                seed.bodyId = it.key();
                break;
            }
        }

        if (hit.hasAnalyticInference && hit.worldFeature.hasInferredAxis())
        {
            seed.originMm = hit.snappedWorldCenter;
            seed.axisDir = hit.worldFeature.axis.normalized();
            seed.summary = QStringLiteral("已捕捉解析圆孔轴心 (%1, %2, %3) mm, R=%4 mm")
                .arg(seed.originMm.x(), 0, 'f', 2)
                .arg(seed.originMm.y(), 0, 'f', 2)
                .arg(seed.originMm.z(), 0, 'f', 2)
                .arg(hit.worldFeature.radius, 0, 'f', 2);
            return seed;
        }

        seed.summary = QStringLiteral("已拾取参考点 (%1, %2, %3) mm")
            .arg(seed.originMm.x(), 0, 'f', 2)
            .arg(seed.originMm.y(), 0, 'f', 2)
            .arg(seed.originMm.z(), 0, 'f', 2);
        return seed;
    }

    bool MxNextMotionBridge::prepareMotionInput(
        const MxGeo::MxAssemblyDocument& assembly,
        std::unordered_map<uint32_t, MxMesh::PartMeshData>& inOutProtoMeshes,
        const MotionOcc::NativeMotionDocument& doc,
        int scenarioId,
        MotionOcc::NativeMotionInput& outInput,
        QString& outError,
        const std::function<void(const QString&)>& log)
    {
        try
        {
            QStringList issues;
            if (!MotionOcc::validateNativeMotionDocument(doc, issues))
            {
                outError = issues.join(QLatin1Char('\n'));
                return false;
            }

            int targetScenarioId = scenarioId;
            if (targetScenarioId < 0)
            {
                const auto scArr = doc.collection(QStringLiteral("scenarios"));
                if (scArr.isEmpty())
                {
                    outError = QStringLiteral("当前文档未定义任何求解方案。");
                    return false;
                }
                targetScenarioId = scArr.first().toObject().value(QStringLiteral("id")).toInt(0);
            }

            const QJsonObject scObj = doc.entity(QStringLiteral("scenarios"), targetScenarioId);
            if (scObj.isEmpty())
            {
                outError = QStringLiteral("未找到 ID=%1 的求解方案。").arg(targetScenarioId);
                return false;
            }

            MotionOcc::NativeMotionInput next;
            next.document = doc;
            next.scenario.id = targetScenarioId;
            next.scenario.name = scObj.value(QStringLiteral("name")).toString(QStringLiteral("求解方案"));
            next.scenario.duration = scObj.value(QStringLiteral("endTime")).toDouble(1.0);
            next.scenario.step = scObj.value(QStringLiteral("stepSize")).toDouble(0.01);
            const auto gravMmS2 = readVec3(scObj.value(QStringLiteral("gravity")), {0.0, 0.0, -9806.65});
            for (int d = 0; d < 3; ++d)
                next.scenario.gravityMS2[static_cast<std::size_t>(d)] = gravMmS2[static_cast<std::size_t>(d)] * 0.001;

            if (!(next.scenario.duration > 0.0) || !(next.scenario.step > 0.0))
            {
                outError = QStringLiteral("求解时长与步长必须大于 0。");
                return false;
            }

            auto geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();
            std::map<int, MotionOcc::Vector3d> bodyCenters;

            // 1. 准备全部运动体精确质量属性
            for (const auto& bv : doc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bObj = bv.toObject();
                MotionOcc::PreparedBody pb;
                pb.body.id = bObj.value(QStringLiteral("id")).toInt(-1);
                pb.body.name = bObj.value(QStringLiteral("name")).toString();
                pb.body.fixed = bObj.value(QStringLiteral("isFixed")).toBool(false);
                const QVector<int> boundParts = doc.bodyPartBindings.value(pb.body.id);
                pb.body.partId = boundParts.value(0, -1);

                const bool useCustom = bObj.value(QStringLiteral("useCustomMass")).toBool(false);
                pb.properties.massKg = bObj.value(QStringLiteral("mass")).toDouble(0.0);
                pb.properties.centerMm = readVec3(bObj.value(QStringLiteral("centerOfMass")));
                const QJsonArray inerArr = bObj.value(QStringLiteral("inertia")).toArray();
                bool hasValidJsonInertia = (inerArr.size() == 6);
                if (hasValidJsonInertia)
                {
                    for (int i = 0; i < 6; ++i)
                        pb.properties.inertiaKgM2[static_cast<std::size_t>(i)] = inerArr[i].toDouble() * 1.0e-6;
                    hasValidJsonInertia = isPositiveDefiniteInertia(pb.properties.inertiaKgM2);
                }

                if ((!useCustom || !hasValidJsonInertia || pb.properties.massKg <= 0.0) && !boundParts.isEmpty())
                {
                    double geoMass = 0.0;
                    MotionOcc::Vector3d geoCom{};
                    std::array<double, 6> geoInerMm2{};
                    if (computeCombinedPartsMassInertia(assembly, boundParts, 0.0, geoMass, geoCom, geoInerMm2))
                    {
                        const double ratio = (useCustom && pb.properties.massKg > 0.0) ? (pb.properties.massKg / geoMass) : 1.0;
                        if (!useCustom || pb.properties.massKg <= 0.0)
                            pb.properties.massKg = geoMass;
                        if (!useCustom)
                            pb.properties.centerMm = geoCom;
                        for (int i = 0; i < 6; ++i)
                            pb.properties.inertiaKgM2[static_cast<std::size_t>(i)] = geoInerMm2[static_cast<std::size_t>(i)] * ratio * 1.0e-6;
                    }
                }

                if (!pb.body.fixed)
                {
                    if (pb.properties.massKg <= 0.0 || !isPositiveDefiniteInertia(pb.properties.inertiaKgM2))
                    {
                        outError = QStringLiteral("活动运动体《%1》(ID=%2) 缺少有效的正定质量与转动惯量，请绑定几何部件或输入自定义质量惯量。")
                            .arg(pb.body.name).arg(pb.body.id);
                        return false;
                    }
                }

                pb.body.massKg = pb.properties.massKg;
                bodyCenters[pb.body.id] = pb.properties.centerMm;
                next.bodies.push_back(pb);
            }

            // 2. 为接触对与曲面副按需提取享元三角网格（仅实际参与接触/曲面约束的运动体提取，零冗余拷贝）
            auto ensureBodyMesh = [&](int bodyId) -> const MotionOcc::NativeTriangleMesh& {
                auto it = geometry->bodyMeshes.find(bodyId);
                if (it != geometry->bodyMeshes.end())
                    return it->second;
                const auto cIt = bodyCenters.find(bodyId);
                const MotionOcc::Vector3d center = (cIt != bodyCenters.end()) ? cIt->second : MotionOcc::Vector3d{0, 0, 0};
                return geometry->bodyMeshes.emplace(
                    bodyId,
                    buildWeldedMeshFromAssemblyNodes(assembly, doc.bodyPartBindings.value(bodyId), center)).first->second;
            };

            for (const auto& cv : doc.collection(QStringLiteral("contacts")))
            {
                const QJsonObject cObj = cv.toObject();
                if (!cObj.value(QStringLiteral("enabled")).toBool(true) || cObj.contains(QStringLiteral("analyticContact")))
                    continue;
                const int aId = cObj.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int bId = cObj.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (aId >= 0) ensureBodyMesh(aId);
                if (bId >= 0) ensureBodyMesh(bId);
            }

            for (const auto& jv : doc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jObj = jv.toObject();
                const QString jType = jObj.value(QStringLiteral("jointType")).toString();
                if (jType == QLatin1String("PointOnSurface"))
                {
                    const int jId = jObj.value(QStringLiteral("id")).toInt(-1);
                    const int bId = jObj.value(QStringLiteral("baseBodyId")).toInt(-1);
                    if (jId >= 0 && bId >= 0)
                        geometry->joints[jId].surface = ensureBodyMesh(bId);
                }
            }

            // 3. 内存直连自研 MxMeshEngine 准备自动柔性体 (AutoFlex -> Craig-Bampton / 残余矢量缩减)
            for (const auto& fv : doc.collection(QStringLiteral("autoFlexBodies")))
            {
                const QJsonObject fObj = fv.toObject();
                if (!fObj.value(QStringLiteral("enabled")).toBool(true))
                    continue;

                MotionOcc::NativeFlexGeometry flex;
                flex.id = fObj.value(QStringLiteral("id")).toInt(-1);
                flex.bodyId = fObj.value(QStringLiteral("targetBodyId")).toInt(-1);
                flex.definition = fObj;

                const QJsonObject mat = fObj.value(QStringLiteral("material")).toObject();
                const double youngMPa = mat.value(QStringLiteral("youngModulus")).toDouble(206000.0);
                flex.youngModulus = youngMPa * 1000.0; // mN/mm^2
                flex.poissonRatio = mat.value(QStringLiteral("poissonRatio")).toDouble(0.30);
                flex.density      = mat.value(QStringLiteral("density")).toDouble(7.85e-6); // kg/mm^3

                const QVector<int> boundParts = doc.bodyPartBindings.value(flex.bodyId);
                if (boundParts.isEmpty())
                {
                    outError = QStringLiteral("自动柔性体《%1》关联的运动体未绑定几何部件。").arg(fObj.value(QStringLiteral("name")).toString());
                    return false;
                }

                // 汇总或现场调用 MxMeshEngine 生成四面体体网格（世界参考坐标 mm）
                for (int rawPid : boundParts)
                {
                    if (rawPid <= 0)
                        continue;
                    const uint32_t nid = static_cast<uint32_t>(rawPid);
                    const auto* nd = assembly.node(nid);
                    if (!nd || nd->isSubAssembly)
                        continue;
                    const auto* proto = assembly.prototype(nd->protoId);
                    if (!proto)
                        continue;

                    auto itMesh = inOutProtoMeshes.find(nd->protoId);
                    if (itMesh == inOutProtoMeshes.end() || itMesh->second.tets.empty())
                    {
                        MxMesh::MeshSizingConfig mOpts;
                        const double diag = std::max(10.0, static_cast<double>(proto->localBounds.diagonal()));
                        mOpts.globalMaxSizeMm = fObj.value(QStringLiteral("elementSize")).toDouble(std::clamp(diag * 0.11, 2.5, 14.0));
                        mOpts.globalMinSizeMm = std::max(0.8, mOpts.globalMaxSizeMm * 0.30);
                        mOpts.generateVolumeTetMesh = true;
                        mOpts.optimizeRcmNumbering = true;
                        mOpts.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;

                        if (log)
                        {
                            log(QStringLiteral("  [自研网格直连] 正在为柔性体《%1》内存剖分四面体网格 (h=%2 mm)...")
                                .arg(nd->name).arg(mOpts.globalMaxSizeMm, 0, 'f', 2));
                        }

                        MxMesh::PartMeshData generated;
                        QString meshErr;
                        if (!MxMesh::MxMeshEngine::generatePrototypeMesh(*proto, mOpts, generated, meshErr) ||
                            generated.tets.empty())
                        {
                            outError = QStringLiteral("自动柔性体《%1》体网格剖分失败：%2").arg(nd->name, meshErr);
                            return false;
                        }
                        itMesh = inOutProtoMeshes.emplace(nd->protoId, std::move(generated)).first;
                    }

                    const MxMesh::PartMeshData& pm = itMesh->second;
                    const QMatrix4x4 worldMat = assembly.effectiveWorldMatrix(nid, 0.0f);
                    const int baseNodeOffset = static_cast<int>(flex.nodes.size() / 3);
                    const int pmNodeCount = static_cast<int>(pm.nodes.size());
                    for (const auto& v : pm.nodes)
                    {
                        const QVector3D wp = worldMat.map(v.pos);
                        flex.nodes.push_back(static_cast<double>(wp.x()));
                        flex.nodes.push_back(static_cast<double>(wp.y()));
                        flex.nodes.push_back(static_cast<double>(wp.z()));
                    }
                    for (const auto& tet : pm.tets)
                    {
                        const int n0 = static_cast<int>(tet.nodes[0]) - 1;
                        const int n1 = static_cast<int>(tet.nodes[1]) - 1;
                        const int n2 = static_cast<int>(tet.nodes[2]) - 1;
                        const int n3 = static_cast<int>(tet.nodes[3]) - 1;
                        if (n0 >= 0 && n1 >= 0 && n2 >= 0 && n3 >= 0 &&
                            n0 < pmNodeCount && n1 < pmNodeCount && n2 < pmNodeCount && n3 < pmNodeCount)
                        {
                            flex.tetrahedra.push_back(baseNodeOffset + n0);
                            flex.tetrahedra.push_back(baseNodeOffset + n1);
                            flex.tetrahedra.push_back(baseNodeOffset + n2);
                            flex.tetrahedra.push_back(baseNodeOffset + n3);
                        }
                    }
                    // 若零件网格已建立圆孔 RBE2 蜘蛛束，直接继承其从节点集作为高质量附着面片！
                    for (const auto& rbe : pm.rbeSpiders)
                    {
                        if (rbe.slaveNodeIds.size() >= 6)
                        {
                            std::vector<int> grp;
                            grp.reserve(rbe.slaveNodeIds.size());
                            for (uint32_t sId : rbe.slaveNodeIds)
                            {
                                const int sIdx = static_cast<int>(sId) - 1;
                                if (sIdx >= 0 && sIdx < pmNodeCount)
                                    grp.push_back(baseNodeOffset + sIdx);
                            }
                            std::sort(grp.begin(), grp.end());
                            if (grp.size() >= 6)
                                flex.attachGroups.push_back(std::move(grp));
                        }
                    }
                }

                // 自动收集连接在该柔性运动体上的运动副作用点，若尚未显式分组则按作用点半径自动锁定孔口附着片
                std::vector<MotionOcc::Vector3d> jointPts;
                for (const auto& jv : doc.collection(QStringLiteral("joints")))
                {
                    const QJsonObject jObj = jv.toObject();
                    if (!jObj.value(QStringLiteral("enabled")).toBool(true))
                        continue;
                    if (jObj.value(QStringLiteral("actionBodyId")).toInt(-1) == flex.bodyId ||
                        jObj.value(QStringLiteral("baseBodyId")).toInt(-1) == flex.bodyId)
                    {
                        const auto p = readVec3(jObj.value(QStringLiteral("origin")));
                        flex.attachPositions.insert(flex.attachPositions.end(), {p[0], p[1], p[2]});
                        jointPts.push_back(p);
                    }
                }

                if (flex.attachGroups.empty() && !jointPts.empty())
                {
                    const int nFlexNodes = static_cast<int>(flex.nodes.size() / 3);
                    const double searchRad = std::max(3.0, fObj.value(QStringLiteral("connectionRadius")).toDouble(10.0));
                    for (const auto& jp : jointPts)
                    {
                        std::vector<std::pair<double, int>> distIdx;
                        distIdx.reserve(static_cast<std::size_t>(nFlexNodes));
                        for (int ni = 0; ni < nFlexNodes; ++ni)
                        {
                            const double d = std::hypot(
                                flex.nodes[3 * static_cast<std::size_t>(ni) + 0] - jp[0],
                                std::hypot(flex.nodes[3 * static_cast<std::size_t>(ni) + 1] - jp[1],
                                           flex.nodes[3 * static_cast<std::size_t>(ni) + 2] - jp[2]));
                            distIdx.emplace_back(d, ni);
                        }
                        std::sort(distIdx.begin(), distIdx.end());
                        std::vector<int> grp;
                        for (const auto& pr : distIdx)
                        {
                            if (pr.first <= searchRad || grp.size() < 8)
                                grp.push_back(pr.second);
                            else
                                break;
                        }
                        std::sort(grp.begin(), grp.end());
                        if (!grp.empty())
                            flex.attachGroups.push_back(std::move(grp));
                    }
                }

                geometry->flexBodies.push_back(std::move(flex));
            }

            next.geometry = geometry;
            outInput = std::move(next);
            return true;
        }
        catch (const std::exception& ex)
        {
            outError = QString::fromUtf8(ex.what());
            return false;
        }
    }

    void MxNextMotionBridge::evaluateFrameNodeTransforms(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MotionOcc::NativeMotionInput& preparedInput,
        const MotionOcc::RigidResult& result,
        std::size_t leftFrame,
        std::size_t rightFrame,
        double alpha,
        std::unordered_map<uint32_t, QMatrix4x4>& outNodeWorldTransforms,
        std::unordered_map<int, QMatrix4x4>& outBodyDeltaTransforms)
    {
        outNodeWorldTransforms.clear();
        outBodyDeltaTransforms.clear();
        if (result.frames.empty())
            return;

        const std::size_t nF = result.frames.size();
        leftFrame  = std::min(leftFrame,  nF - 1);
        rightFrame = std::min(rightFrame, nF - 1);
        const float t = static_cast<float>(std::clamp(alpha, 0.0, 1.0));

        std::unordered_map<int, QVector3D> initialComMap;
        for (const auto& pb : preparedInput.bodies)
        {
            initialComMap[pb.body.id] = QVector3D(
                static_cast<float>(pb.properties.centerMm[0]),
                static_cast<float>(pb.properties.centerMm[1]),
                static_cast<float>(pb.properties.centerMm[2]));
        }

        const auto& fL = result.frames[leftFrame];
        const auto& fR = result.frames[rightFrame];

        std::unordered_map<int, const MotionOcc::BodyState*> rMap;
        for (const auto& bs : fR.bodies)
            rMap[bs.bodyId] = &bs;

        for (const auto& bsL : fL.bodies)
        {
            const MotionOcc::BodyState* bsR = rMap.count(bsL.bodyId) ? rMap[bsL.bodyId] : &bsL;

            const QVector3D posL(static_cast<float>(bsL.positionMm[0]),
                                 static_cast<float>(bsL.positionMm[1]),
                                 static_cast<float>(bsL.positionMm[2]));
            const QVector3D posR(static_cast<float>(bsR->positionMm[0]),
                                 static_cast<float>(bsR->positionMm[1]),
                                 static_cast<float>(bsR->positionMm[2]));
            const QVector3D curCom = (1.0f - t) * posL + t * posR;

            const QQuaternion qL(static_cast<float>(bsL.rotation[0]),
                                 static_cast<float>(bsL.rotation[1]),
                                 static_cast<float>(bsL.rotation[2]),
                                 static_cast<float>(bsL.rotation[3]));
            const QQuaternion qR(static_cast<float>(bsR->rotation[0]),
                                 static_cast<float>(bsR->rotation[1]),
                                 static_cast<float>(bsR->rotation[2]),
                                 static_cast<float>(bsR->rotation[3]));
            const QQuaternion curRot = QQuaternion::slerp(qL.normalized(), qR.normalized(), t).normalized();

            const QVector3D c0 = initialComMap.count(bsL.bodyId) ? initialComMap[bsL.bodyId] : posL;

            // T_delta = Translate(curCom) * Rotate(curRot) * Translate(-c0)
            QMatrix4x4 delta;
            delta.translate(curCom);
            delta.rotate(curRot);
            delta.translate(-c0);
            outBodyDeltaTransforms[bsL.bodyId] = delta;

            for (int rawPid : doc.bodyPartBindings.value(bsL.bodyId))
            {
                if (rawPid <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawPid);
                const QMatrix4x4 initWorld = assembly.effectiveWorldMatrix(nid, 0.0f);
                outNodeWorldTransforms[nid] = delta * initWorld;
            }
        }
    }
}
