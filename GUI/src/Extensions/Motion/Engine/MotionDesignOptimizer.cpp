#pragma execution_character_set("utf-8")

#include "MotionDesignOptimizer.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionLinearizationEngine.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionGeometry.h"

#include "mGlobalSignals.h"
#include "motion/utils/BoundedOptimization.h"

#include <Eigen/QR>
#include <Eigen/SVD>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QQuaternion>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <random>

namespace MxMotionExt
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kRadToDeg = 180.0 / kPi;
        constexpr double kDegToRad = kPi / 180.0;

        Eigen::Vector3d jsonToEigenVec3(const QJsonValue& val, const Eigen::Vector3d& fallback = Eigen::Vector3d::Zero())
        {
            if (val.isArray())
            {
                const QJsonArray a = val.toArray();
                if (a.size() >= 3)
                    return Eigen::Vector3d(a[0].toDouble(fallback.x()), a[1].toDouble(fallback.y()), a[2].toDouble(fallback.z()));
            }
            else if (val.isObject())
            {
                const QJsonObject o = val.toObject();
                return Eigen::Vector3d(
                    o.value(QStringLiteral("x")).toDouble(fallback.x()),
                    o.value(QStringLiteral("y")).toDouble(fallback.y()),
                    o.value(QStringLiteral("z")).toDouble(fallback.z()));
            }
            return fallback;
        }

        QJsonObject vec3ToJson(const QVector3D& v)
        {
            return QJsonObject{
                {QStringLiteral("x"), static_cast<double>(v.x())},
                {QStringLiteral("y"), static_cast<double>(v.y())},
                {QStringLiteral("z"), static_cast<double>(v.z())}};
        }

        QVector3D jsonToQVec3(const QJsonValue& val, const QVector3D& fallback = QVector3D(0.0f, 0.0f, 0.0f))
        {
            const Eigen::Vector3d v = jsonToEigenVec3(val, Eigen::Vector3d(fallback.x(), fallback.y(), fallback.z()));
            return QVector3D(static_cast<float>(v.x()), static_cast<float>(v.y()), static_cast<float>(v.z()));
        }

        bool readJsonFieldByPath(const QJsonObject& item, const QString& fieldPath, double& outVal)
        {
            const QStringList keys = fieldPath.split(QLatin1Char('.'), QString::SkipEmptyParts);
            if (keys.isEmpty())
                return false;

            if (keys.size() == 1)
            {
                const QJsonValue v = item.value(keys[0]);
                if (!v.isDouble())
                    return false;
                outVal = v.toDouble();
                return std::isfinite(outVal);
            }

            if (keys.size() == 2)
            {
                if (keys[0] == QLatin1String("placementOffset"))
                {
                    if (item.value(QStringLiteral("placementOffset")).isObject())
                    {
                        const QJsonObject po = item.value(QStringLiteral("placementOffset")).toObject();
                        if (po.contains(keys[1]))
                        {
                            outVal = po.value(keys[1]).toDouble(0.0);
                            return true;
                        }
                    }
                    outVal = 0.0;
                    return true;
                }

                const QJsonValue first = item.value(keys[0]);
                if (first.isObject())
                {
                    QJsonObject sub = first.toObject();
                    // 兼容标记点 localPosition 与 position 两种命名
                    if (sub.isEmpty() && keys[0] == QLatin1String("localPosition") && item.value(QStringLiteral("position")).isObject())
                        sub = item.value(QStringLiteral("position")).toObject();
                    else if (sub.isEmpty() && keys[0] == QLatin1String("position") && item.value(QStringLiteral("localPosition")).isObject())
                        sub = item.value(QStringLiteral("localPosition")).toObject();

                    const QJsonValue leaf = sub.value(keys[1]);
                    if (!leaf.isDouble())
                        return false;
                    outVal = leaf.toDouble();
                    return std::isfinite(outVal);
                }
                if (first.isArray())
                {
                    bool idxOk = false;
                    const int idx = keys[1].toInt(&idxOk);
                    const QJsonArray arr = first.toArray();
                    if (!idxOk || idx < 0 || idx >= arr.size() || !arr[idx].isDouble())
                        return false;
                    outVal = arr[idx].toDouble();
                    return std::isfinite(outVal);
                }
            }
            return false;
        }

        bool writeJsonFieldByPath(QJsonObject& item, const QString& fieldPath, double value)
        {
            if (!std::isfinite(value))
                return false;
            const QStringList keys = fieldPath.split(QLatin1Char('.'), QString::SkipEmptyParts);
            if (keys.isEmpty())
                return false;

            if (keys.size() == 1)
            {
                item.insert(keys[0], value);
                return true;
            }
            if (keys.size() == 2)
            {
                const QJsonValue first = item.value(keys[0]);
                bool idxOk = false;
                const int arrIdx = keys[1].toInt(&idxOk);
                if (idxOk && (first.isArray() || keys[0] == QLatin1String("stiffness") || keys[0] == QLatin1String("damping")))
                {
                    QJsonArray arr = first.toArray();
                    while (arr.size() <= arrIdx)
                        arr.append(0.0);
                    arr[arrIdx] = value;
                    item.insert(keys[0], arr);
                    return true;
                }

                QJsonObject sub = first.toObject();
                sub.insert(keys[1], value);
                item.insert(keys[0], sub);
                if (keys[0] == QLatin1String("localPosition") && item.contains(QStringLiteral("position")))
                    item.remove(QStringLiteral("position"));
                return true;
            }
            return false;
        }

        bool mutateCollectionEntityField(QJsonObject& motionData,
                                         const QString& collection,
                                         int entityId,
                                         const QString& fieldPath,
                                         double value)
        {
            QJsonArray arr = motionData.value(collection).toArray();
            for (int i = 0; i < arr.size(); ++i)
            {
                QJsonObject row = arr[i].toObject();
                if (row.value(QStringLiteral("id")).toInt(-1) != entityId)
                    continue;
                if (!writeJsonFieldByPath(row, fieldPath, value))
                    return false;
                arr[i] = row;
                motionData.insert(collection, arr);
                return true;
            }
            return false;
        }

        QString detectAutoInertiaConventionLocal(const MotionOcc::NativeMotionDocument& doc)
        {
            const QString decl = doc.root.value(QStringLiteral("generatorNotes")).toObject()
                                     .value(QStringLiteral("coordinateAndInertiaConvention")).toObject()
                                     .value(QStringLiteral("inertia")).toString();
            if (decl.contains(QStringLiteral("-CAD_tensor_xy")) || decl.contains(QStringLiteral("正定义惯性积")))
                return QStringLiteral("products");
            return QStringLiteral("tensor");
        }

        int resolveDefaultScenarioId(const MotionOcc::NativeMotionDocument& doc, int requestedScenarioId)
        {
            if (requestedScenarioId >= 0 && !doc.entity(QStringLiteral("scenarios"), requestedScenarioId).isEmpty())
                return requestedScenarioId;
            const QJsonArray scArr = doc.collection(QStringLiteral("scenarios"));
            for (const auto& v : scArr)
            {
                const int sid = v.toObject().value(QStringLiteral("id")).toInt(-1);
                if (sid >= 0)
                    return sid;
            }
            return -1;
        }

        bool prepareTrialMotionInput(const MotionOcc::NativeMotionDocument& sourceDoc,
                                     int scenarioId,
                                     double stepOverride,
                                     const MotionOcc::NativeMotionInput* preparedBaseline,
                                     MotionOcc::NativeMotionInput& outInput,
                                     QString& error)
        {
            MotionOcc::NativeMotionDocument doc = sourceDoc;
            const int sid = resolveDefaultScenarioId(doc, scenarioId);
            if (sid < 0)
            {
                error = QStringLiteral("模型中不存在有效的求解方案。");
                return false;
            }

            {
                QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
                const bool hasFlexOrHydOrContact =
                    !md.value(QStringLiteral("importedMnfBodies")).toArray().isEmpty()
                    || !md.value(QStringLiteral("autoFlexBodies")).toArray().isEmpty()
                    || !md.value(QStringLiteral("hydraulicCylinders")).toArray().isEmpty()
                    || !md.value(QStringLiteral("hydraulicMotors")).toArray().isEmpty()
                    || !md.value(QStringLiteral("hydraulicNodes")).toArray().isEmpty()
                    || !md.value(QStringLiteral("contacts")).toArray().isEmpty();

                QJsonArray scArr = md.value(QStringLiteral("scenarios")).toArray();
                for (int i = 0; i < scArr.size(); ++i)
                {
                    QJsonObject sc = scArr[i].toObject();
                    if (sc.value(QStringLiteral("id")).toInt(-1) == sid)
                    {
                        const double endT = std::max(1e-4, sc.value(QStringLiteral("endTime")).toDouble(1.0));
                        const double curStep = std::max(1e-6, sc.value(QStringLiteral("stepSize")).toDouble(0.01));
                        if (stepOverride > 1e-6)
                        {
                            const double useStep = std::clamp(stepOverride, curStep, std::max(curStep, endT / 16.0));
                            sc.insert(QStringLiteral("stepSize"), useStep);
                            sc.insert(QStringLiteral("positionAssemblyIterations"), 6);
                        }
                        else if (!sc.contains(QStringLiteral("positionAssemblyIterations")))
                        {
                            sc.insert(QStringLiteral("positionAssemblyIterations"), 12);
                        }

                        // 闭环刚体机构在 HHT 预设下易因冗余约束乘子触发极小步长缩步；试算自动切换为线性化隐式欧拉 + 稀疏 QR
                        if (!hasFlexOrHydOrContact
                            && sc.value(QStringLiteral("usePreset")).toBool(true)
                            && sc.value(QStringLiteral("presetMode")).toString(QStringLiteral("FAST")) == QLatin1String("ROBUST"))
                        {
                            sc.insert(QStringLiteral("usePreset"), false);
                            sc.insert(QStringLiteral("integratorType"), QStringLiteral("EULER_IMPLICIT_LINEARIZED"));
                            sc.insert(QStringLiteral("solverType"), QStringLiteral("SPARSE_QR"));
                        }

                        // 移除试算不需要的 UI 曲线请求，避免单通道降级校核移除副驱动时触发悬空引用校验失败
                        sc.insert(QStringLiteral("curveRequests"), QJsonArray());
                        sc.remove(QStringLiteral("currentCurveRequest"));
                        scArr[i] = sc;
                        break;
                    }
                }
                md.insert(QStringLiteral("scenarios"), scArr);
                doc.root.insert(QStringLiteral("motionData"), md);
            }

            QStringList issues;
            if (!MotionOcc::validateNativeMotionDocument(doc, issues))
            {
                error = issues.join(QLatin1Char('\n'));
                return false;
            }

            const QJsonObject scObj = doc.entity(QStringLiteral("scenarios"), sid);
            MotionOcc::NativeMotionInput next;
            next.document = doc;
            next.scenario.id = sid;
            next.scenario.name = scObj.value(QStringLiteral("name")).toString();
            next.scenario.duration = scObj.value(QStringLiteral("endTime")).toDouble(1.0);
            next.scenario.step = scObj.value(QStringLiteral("stepSize")).toDouble(0.01);
            const Eigen::Vector3d grav = jsonToEigenVec3(scObj.value(QStringLiteral("gravity")), Eigen::Vector3d(0.0, 0.0, -9810.0));
            next.scenario.gravityMS2 = {grav.x() * 0.001, grav.y() * 0.001, grav.z() * 0.001};

            std::map<int, MotionOcc::BodyProperties> baselineProps;
            if (preparedBaseline)
            {
                for (const auto& pb : preparedBaseline->bodies)
                    baselineProps[pb.body.id] = pb.properties;
            }

            const QString autoConv = detectAutoInertiaConventionLocal(doc);
            for (const auto& v : doc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bObj = v.toObject();
                MotionOcc::PreparedBody pb;
                pb.body.id = bObj.value(QStringLiteral("id")).toInt(-1);
                pb.body.name = bObj.value(QStringLiteral("name")).toString();
                pb.body.fixed = bObj.value(QStringLiteral("isFixed")).toBool(false);
                pb.body.partId = doc.bodyPartBindings.value(pb.body.id).value(0, -1);

                const auto baseIt = baselineProps.find(pb.body.id);
                if (baseIt != baselineProps.end())
                    pb.properties = baseIt->second;

                if (bObj.contains(QStringLiteral("mass")))
                    pb.properties.massKg = std::max(pb.body.fixed ? 0.0 : 1e-6, bObj.value(QStringLiteral("mass")).toDouble(1.0));
                else if (pb.properties.massKg <= 0.0 && !pb.body.fixed)
                    pb.properties.massKg = 1.0;

                if (bObj.contains(QStringLiteral("centerOfMass")))
                {
                    const Eigen::Vector3d cm = jsonToEigenVec3(bObj.value(QStringLiteral("centerOfMass")));
                    pb.properties.centerMm = {cm.x(), cm.y(), cm.z()};
                }

                const QJsonArray jArr = bObj.value(QStringLiteral("inertia")).toArray();
                if (jArr.size() == 6)
                {
                    QString conv = bObj.value(QStringLiteral("inertiaConvention")).toString(QStringLiteral("auto"));
                    if (conv == QLatin1String("auto"))
                        conv = autoConv;
                    const double sign = (conv == QLatin1String("products")) ? -1.0 : 1.0;
                    pb.properties.inertiaKgM2 = {
                        std::max(1e-9, jArr[0].toDouble(100.0) * 1.0e-6),
                        std::max(1e-9, jArr[1].toDouble(100.0) * 1.0e-6),
                        std::max(1e-9, jArr[2].toDouble(100.0) * 1.0e-6),
                        sign * jArr[3].toDouble(0.0) * 1.0e-6,
                        sign * jArr[4].toDouble(0.0) * 1.0e-6,
                        sign * jArr[5].toDouble(0.0) * 1.0e-6};
                }
                else if (baseIt == baselineProps.end())
                {
                    const double diag = std::max(1e-5, pb.properties.massKg * 1.0e-3);
                    pb.properties.inertiaKgM2 = {diag, diag, diag, 0.0, 0.0, 0.0};
                }

                pb.body.massKg = pb.properties.massKg;
                next.bodies.push_back(pb);
            }

            if (preparedBaseline && preparedBaseline->geometry)
                next.geometry = preparedBaseline->geometry;
            else
                next.geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();

            outInput = std::move(next);
            error.clear();
            return true;
        }

        const MotionOcc::ResultChannel* findResultChannel(const MotionOcc::RigidResult& res,
                                                          const QString& sourceType,
                                                          int sourceId,
                                                          const QString& variable)
        {
            for (const auto& ch : res.channels)
            {
                if (ch.sourceId == sourceId && ch.sourceType == sourceType && ch.variable == variable)
                    return &ch;
            }
            return nullptr;
        }

        // 自动识别四连杆传动角三铰点 (A: 主动臂-连杆铰, B: 连杆-从动臂公共铰, O4: 从动臂机架铰)
        bool autoDetectTransmissionChain(const MotionOcc::NativeMotionDocument& doc,
                                         int& outJointA,
                                         int& outJointB,
                                         int& outJointO4)
        {
            QSet<int> fixedBodies;
            fixedBodies.insert(-1);
            for (const auto& v : doc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject b = v.toObject();
                if (b.value(QStringLiteral("isFixed")).toBool(false))
                    fixedBodies.insert(b.value(QStringLiteral("id")).toInt(-1));
            }

            QSet<int> drivenJointIds;
            for (const auto& v : doc.collection(QStringLiteral("drives")))
            {
                const QJsonObject d = v.toObject();
                if (d.value(QStringLiteral("enabled")).toBool(true))
                    drivenJointIds.insert(d.value(QStringLiteral("targetJointId")).toInt(-1));
            }

            struct JointNode
            {
                int id = -1;
                int bodyA = -1;
                int bodyB = -1;
            };
            std::vector<JointNode> joints;
            for (const auto& v : doc.collection(QStringLiteral("joints")))
            {
                const QJsonObject j = v.toObject();
                if (!j.value(QStringLiteral("enabled")).toBool(true))
                    continue;
                joints.push_back({
                    j.value(QStringLiteral("id")).toInt(-1),
                    j.value(QStringLiteral("actionBodyId")).toInt(-1),
                    j.value(QStringLiteral("baseBodyId")).toInt(-1)});
            }

            auto otherBody = [](const JointNode& j, int b) -> int {
                if (j.bodyA == b) return j.bodyB;
                if (j.bodyB == b) return j.bodyA;
                return -999;
            };

            for (const auto& jDrive : joints)
            {
                if (!drivenJointIds.isEmpty() && !drivenJointIds.contains(jDrive.id))
                    continue;
                int crankBody = -999;
                if (fixedBodies.contains(jDrive.bodyA) && !fixedBodies.contains(jDrive.bodyB))
                    crankBody = jDrive.bodyB;
                else if (fixedBodies.contains(jDrive.bodyB) && !fixedBodies.contains(jDrive.bodyA))
                    crankBody = jDrive.bodyA;
                if (crankBody < 0)
                    continue;

                for (const auto& jA : joints)
                {
                    if (jA.id == jDrive.id)
                        continue;
                    const int couplerBody = otherBody(jA, crankBody);
                    if (couplerBody < 0 || fixedBodies.contains(couplerBody))
                        continue;

                    for (const auto& jB : joints)
                    {
                        if (jB.id == jA.id || jB.id == jDrive.id)
                            continue;
                        const int followerBody = otherBody(jB, couplerBody);
                        if (followerBody < 0 || followerBody == crankBody || fixedBodies.contains(followerBody))
                            continue;

                        for (const auto& jO4 : joints)
                        {
                            if (jO4.id == jB.id || jO4.id == jA.id || jO4.id == jDrive.id)
                                continue;
                            const int groundCand = otherBody(jO4, followerBody);
                            if (fixedBodies.contains(groundCand))
                            {
                                outJointA = jA.id;
                                outJointB = jB.id;
                                outJointO4 = jO4.id;
                                return true;
                            }
                        }
                    }
                }
            }
            return false;
        }

        Eigen::Matrix3d quatToRotMatrix(const std::array<double, 4>& qArr)
        {
            QQuaternion q(static_cast<float>(qArr[0]),
                          static_cast<float>(qArr[1]),
                          static_cast<float>(qArr[2]),
                          static_cast<float>(qArr[3]));
            if (q.lengthSquared() > 1e-20f)
                q.normalize();
            else
                q = QQuaternion(1.0f, 0.0f, 0.0f, 0.0f);

            const double w = q.scalar(), x = q.x(), y = q.y(), z = q.z();
            Eigen::Matrix3d R;
            R << 1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w),       2.0 * (x * z + y * w),
                 2.0 * (x * y + z * w),       1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w),
                 2.0 * (x * z - y * w),       2.0 * (y * z + x * w),       1.0 - 2.0 * (x * x + y * y);
            return R;
        }

        void buildOrthonormalPerpBasis(const Eigen::Vector3d& axisUnit, Eigen::Vector3d& u1, Eigen::Vector3d& u2)
        {
            const Eigen::Vector3d ref = (std::abs(axisUnit.z()) < 0.85)
                ? Eigen::Vector3d::UnitZ()
                : Eigen::Vector3d::UnitX();
            u1 = axisUnit.cross(ref).normalized();
            u2 = axisUnit.cross(u1).normalized();
        }

        // 构造指定帧的从动速度约束雅可比 C_q_dep（归一化无量纲化，精确识别死点/卡死奇异）
        Eigen::MatrixXd buildFrameDependentConstraintJacobian(
            const MotionOcc::NativeMotionDocument& doc,
            const MotionOcc::RigidFrame& frame,
            const std::map<int, Eigen::Vector3d>& initBodyComs,
            double charLengthMm)
        {
            std::map<int, int> movingBodyCol;
            std::map<int, Eigen::Vector3d> curPos;
            std::map<int, Eigen::Matrix3d> curRot;

            QSet<int> fixedBodies;
            fixedBodies.insert(-1);
            for (const auto& v : doc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject b = v.toObject();
                const int bid = b.value(QStringLiteral("id")).toInt(-1);
                if (b.value(QStringLiteral("isFixed")).toBool(false))
                {
                    fixedBodies.insert(bid);
                    curPos[bid] = initBodyComs.count(bid) ? initBodyComs.at(bid) : Eigen::Vector3d::Zero();
                    curRot[bid] = Eigen::Matrix3d::Identity();
                }
                else
                {
                    const int idx = static_cast<int>(movingBodyCol.size());
                    movingBodyCol[bid] = 6 * idx;
                    curPos[bid] = initBodyComs.count(bid) ? initBodyComs.at(bid) : Eigen::Vector3d::Zero();
                    curRot[bid] = Eigen::Matrix3d::Identity();
                }
            }
            curPos[-1] = Eigen::Vector3d::Zero();
            curRot[-1] = Eigen::Matrix3d::Identity();

            for (const auto& bs : frame.bodies)
            {
                curPos[bs.bodyId] = Eigen::Vector3d(bs.positionMm[0], bs.positionMm[1], bs.positionMm[2]);
                curRot[bs.bodyId] = quatToRotMatrix(bs.rotation);
            }

            const int nv = 6 * static_cast<int>(movingBodyCol.size());
            if (nv == 0)
                return Eigen::MatrixXd();

            const double invL = 1.0 / std::max(10.0, charLengthMm);
            std::vector<Eigen::RowVectorXd> kinRows;
            std::vector<Eigen::RowVectorXd> drvRows;

            auto addPointTransConstraint = [&](int bodyA, int bodyB, const Eigen::Vector3d& worldPt, const Eigen::Vector3d& dir,
                                               std::vector<Eigen::RowVectorXd>& targetRows) {
                Eigen::RowVectorXd row = Eigen::RowVectorXd::Zero(nv);
                if (movingBodyCol.count(bodyA))
                {
                    const int c = movingBodyCol.at(bodyA);
                    const Eigen::Vector3d rA = worldPt - curPos[bodyA];
                    row.segment<3>(c) += dir.transpose();
                    // (omega_A x rA) . dir = omega_A . (rA x dir)；对缩放角速度 wHat = L * omega_A，系数除以 L
                    row.segment<3>(c + 3) += (rA.cross(dir) * invL).transpose();
                }
                if (movingBodyCol.count(bodyB))
                {
                    const int c = movingBodyCol.at(bodyB);
                    const Eigen::Vector3d rB = worldPt - curPos[bodyB];
                    row.segment<3>(c) -= dir.transpose();
                    row.segment<3>(c + 3) -= (rB.cross(dir) * invL).transpose();
                }
                targetRows.push_back(row);
            };

            auto addRotConstraint = [&](int bodyA, int bodyB, const Eigen::Vector3d& dir,
                                        std::vector<Eigen::RowVectorXd>& targetRows) {
                Eigen::RowVectorXd row = Eigen::RowVectorXd::Zero(nv);
                if (movingBodyCol.count(bodyA))
                    row.segment<3>(movingBodyCol.at(bodyA) + 3) += dir.transpose();
                if (movingBodyCol.count(bodyB))
                    row.segment<3>(movingBodyCol.at(bodyB) + 3) -= dir.transpose();
                targetRows.push_back(row);
            };

            QSet<int> drivenJoints;
            std::map<int, std::pair<bool, bool>> drivenJointModes; // {hasRotationDrive, hasTranslationDrive}
            for (const auto& dv : doc.collection(QStringLiteral("drives")))
            {
                const QJsonObject d = dv.toObject();
                if (!d.value(QStringLiteral("enabled")).toBool(true))
                    continue;
                const QString cm = d.value(QStringLiteral("controlMode")).toString(QStringLiteral("Position"));
                if (cm == QLatin1String("Force") || cm == QLatin1String("Torque"))
                    continue;
                const int djid = d.value(QStringLiteral("targetJointId")).toInt(-1);
                drivenJoints.insert(djid);
                const QString mt = d.value(QStringLiteral("motionType")).toString(QStringLiteral("Rotation"));
                if (mt == QLatin1String("Translation"))
                    drivenJointModes[djid].second = true;
                else
                    drivenJointModes[djid].first = true;
            }

            for (const auto& jv : doc.collection(QStringLiteral("joints")))
            {
                const QJsonObject j = jv.toObject();
                if (!j.value(QStringLiteral("enabled")).toBool(true))
                    continue;
                const int jid = j.value(QStringLiteral("id")).toInt(-1);
                const int bA = j.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int bB = j.value(QStringLiteral("baseBodyId")).toInt(-1);
                const QString jt = j.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));

                const Eigen::Vector3d p0 = jsonToEigenVec3(j.value(QStringLiteral("origin")));
                Eigen::Vector3d a0 = jsonToEigenVec3(j.value(QStringLiteral("axis")), Eigen::Vector3d::UnitZ());
                if (a0.norm() < 1e-12)
                    a0 = Eigen::Vector3d::UnitZ();
                a0.normalize();

                // 由基本体（或动作体）当前位姿推进铰点与轴向至当前瞬时世界系
                const int refBody = curRot.count(bB) ? bB : bA;
                const Eigen::Vector3d c0Ref = initBodyComs.count(refBody) ? initBodyComs.at(refBody) : Eigen::Vector3d::Zero();
                const Eigen::Matrix3d Rref = curRot.count(refBody) ? curRot.at(refBody) : Eigen::Matrix3d::Identity();
                const Eigen::Vector3d pRef = curPos.count(refBody) ? curPos.at(refBody) : Eigen::Vector3d::Zero();
                const Eigen::Vector3d pWorld = pRef + Rref * (p0 - c0Ref);
                const Eigen::Vector3d axisWorld = (Rref * a0).normalized();

                Eigen::Vector3d u1, u2;
                buildOrthonormalPerpBasis(axisWorld, u1, u2);

                if (jt == QLatin1String("Revolute"))
                {
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitX(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitY(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitZ(), kinRows);
                    addRotConstraint(bA, bB, u1, kinRows);
                    addRotConstraint(bA, bB, u2, kinRows);
                    if (drivenJoints.contains(jid))
                        addRotConstraint(bA, bB, axisWorld, drvRows);
                }
                else if (jt == QLatin1String("Spherical") || jt == QLatin1String("Sphere"))
                {
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitX(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitY(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitZ(), kinRows);
                }
                else if (jt == QLatin1String("Translational"))
                {
                    addPointTransConstraint(bA, bB, pWorld, u1, kinRows);
                    addPointTransConstraint(bA, bB, pWorld, u2, kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitX(), kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitY(), kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitZ(), kinRows);
                    if (drivenJoints.contains(jid))
                        addPointTransConstraint(bA, bB, pWorld, axisWorld, drvRows);
                }
                else if (jt == QLatin1String("Cylindrical"))
                {
                    addPointTransConstraint(bA, bB, pWorld, u1, kinRows);
                    addPointTransConstraint(bA, bB, pWorld, u2, kinRows);
                    addRotConstraint(bA, bB, u1, kinRows);
                    addRotConstraint(bA, bB, u2, kinRows);
                    if (drivenJoints.contains(jid))
                    {
                        const auto dm = drivenJointModes[jid];
                        if (dm.first)
                            addRotConstraint(bA, bB, axisWorld, drvRows);
                        if (dm.second)
                            addPointTransConstraint(bA, bB, pWorld, axisWorld, drvRows);
                    }
                }
                else if (jt == QLatin1String("Fixed"))
                {
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitX(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitY(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitZ(), kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitX(), kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitY(), kinRows);
                    addRotConstraint(bA, bB, Eigen::Vector3d::UnitZ(), kinRows);
                }
                else if (jt == QLatin1String("Universal") || jt == QLatin1String("Hooke"))
                {
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitX(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitY(), kinRows);
                    addPointTransConstraint(bA, bB, pWorld, Eigen::Vector3d::UnitZ(), kinRows);
                    const Eigen::Matrix3d Ra = curRot.count(bA) ? curRot.at(bA) : Eigen::Matrix3d::Identity();
                    const Eigen::Matrix3d Rb = curRot.count(bB) ? curRot.at(bB) : Eigen::Matrix3d::Identity();
                    Eigen::Vector3d pinA0 = jsonToEigenVec3(j.value(QStringLiteral("actionPin")), Eigen::Vector3d::UnitX());
                    Eigen::Vector3d pinB0 = jsonToEigenVec3(j.value(QStringLiteral("basePin")), Eigen::Vector3d::UnitY());
                    if (pinA0.norm() < 1e-12) pinA0 = Eigen::Vector3d::UnitX();
                    if (pinB0.norm() < 1e-12) pinB0 = Eigen::Vector3d::UnitY();
                    const Eigen::Vector3d pinAw = (Ra * pinA0.normalized()).normalized();
                    const Eigen::Vector3d pinBw = (Rb * pinB0.normalized()).normalized();
                    Eigen::Vector3d crossAx = pinAw.cross(pinBw);
                    if (crossAx.norm() > 1e-8)
                        crossAx.normalize();
                    else
                        crossAx = u1;
                    addRotConstraint(bA, bB, crossAx, kinRows);
                }
                else if (jt == QLatin1String("Planar"))
                {
                    addPointTransConstraint(bA, bB, pWorld, axisWorld, kinRows);
                    addRotConstraint(bA, bB, u1, kinRows);
                    addRotConstraint(bA, bB, u2, kinRows);
                }
                else if (jt == QLatin1String("PointLine"))
                {
                    addPointTransConstraint(bA, bB, pWorld, u1, kinRows);
                    addPointTransConstraint(bA, bB, pWorld, u2, kinRows);
                }
                else if (jt == QLatin1String("PointPlane"))
                {
                    addPointTransConstraint(bA, bB, pWorld, axisWorld, kinRows);
                }
            }

            if (kinRows.empty())
                return Eigen::MatrixXd();

            Eigen::MatrixXd PhiQ(static_cast<Eigen::Index>(kinRows.size()), nv);
            for (std::size_t r = 0; r < kinRows.size(); ++r)
                PhiQ.row(static_cast<Eigen::Index>(r)) = kinRows[r];

            if (drvRows.empty())
                return PhiQ;

            Eigen::MatrixXd Jd(static_cast<Eigen::Index>(drvRows.size()), nv);
            for (std::size_t r = 0; r < drvRows.size(); ++r)
                Jd.row(static_cast<Eigen::Index>(r)) = drvRows[r];

            // 提取与主动驱动正交的从动广义速度子空间基 N_d = ker(J_d)
            Eigen::JacobiSVD<Eigen::MatrixXd> svdDrv(Jd, Eigen::ComputeFullV);
            const auto& sDrv = svdDrv.singularValues();
            int rDrv = 0;
            const double tolDrv = 1e-7 * (sDrv.size() > 0 ? std::max(1.0, sDrv(0)) : 1.0);
            for (Eigen::Index i = 0; i < sDrv.size(); ++i)
            {
                if (sDrv(i) > tolDrv)
                    ++rDrv;
            }
            const int nDep = nv - rDrv;
            if (nDep <= 0)
                return PhiQ;

            const Eigen::MatrixXd Nd = svdDrv.matrixV().rightCols(nDep);
            return PhiQ * Nd;
        }

        void evaluateActuatorChannels(const MotionOcc::NativeMotionDocument& doc,
                                      const MotionOcc::RigidResult& res,
                                      const QString& actuatorCol,
                                      int actuatorId,
                                      bool& outIsRotational,
                                      double& outPeakEffort,
                                      double& outPeakPowerW,
                                      double& outUsedStroke,
                                      double* outSignedDeltaCoord = nullptr)
        {
            outPeakEffort = 0.0;
            outPeakPowerW = 0.0;
            outUsedStroke = 0.0;
            if (outSignedDeltaCoord)
                *outSignedDeltaCoord = 0.0;
            if (actuatorId < 0 || res.frames.empty())
                return;

            const std::size_t nF = res.frames.size();
            if (actuatorCol == QLatin1String("drives"))
            {
                const auto* chCoord = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ImposedValue"));
                if (!chCoord)
                    chCoord = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("Coordinate"));
                const auto* chSpeed = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ImposedSpeed"));
                if (!chSpeed)
                    chSpeed = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("Rate"));

                const QString mType = doc.entity(QStringLiteral("drives"), actuatorId)
                                          .value(QStringLiteral("motionType")).toString();
                outIsRotational = (mType == QLatin1String("Rotation"))
                               || (chCoord && chCoord->unit == QStringLiteral("°"))
                               || (chSpeed && chSpeed->unit == QStringLiteral("°/s"));

                const auto* chTorque = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ActuationTorque"));
                if (!chTorque)
                    chTorque = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ReactionTorque"));
                const auto* chForce = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ActuationForce"));
                if (!chForce)
                    chForce = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("ReactionForce"));
                const auto* chEffort = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("EffortApplied"));
                const auto* chPower = findResultChannel(res, QStringLiteral("drives"), actuatorId, QStringLiteral("MechanicalPower"));

                double minPos = std::numeric_limits<double>::infinity();
                double maxPos = -std::numeric_limits<double>::infinity();

                for (std::size_t k = 0; k < nF; ++k)
                {
                    double eff = 0.0;
                    if (chEffort && k < chEffort->values.size())
                    {
                        eff = std::abs(chEffort->values[k]) * (outIsRotational ? 1.0e-3 : 1.0);
                    }
                    else if (outIsRotational && chTorque && 3 * k + 2 < chTorque->values.size())
                    {
                        const double tx = chTorque->values[3 * k];
                        const double ty = chTorque->values[3 * k + 1];
                        const double tz = chTorque->values[3 * k + 2];
                        eff = std::sqrt(tx * tx + ty * ty + tz * tz) * 1.0e-3; // N·mm -> N·m
                    }
                    else if (!outIsRotational && chForce && 3 * k + 2 < chForce->values.size())
                    {
                        const double fx = chForce->values[3 * k];
                        const double fy = chForce->values[3 * k + 1];
                        const double fz = chForce->values[3 * k + 2];
                        eff = std::sqrt(fx * fx + fy * fy + fz * fz); // N
                    }
                    outPeakEffort = std::max(outPeakEffort, eff);

                    if (chPower && k < chPower->values.size())
                    {
                        outPeakPowerW = std::max(outPeakPowerW, std::abs(chPower->values[k]));
                    }
                    else if (chSpeed && k < chSpeed->values.size())
                    {
                        const double spd = std::abs(chSpeed->values[k]);
                        const double pw = outIsRotational
                            ? (eff * spd * kDegToRad)   // N·m * rad/s = W
                            : (eff * spd * 1.0e-3);     // N * m/s = W
                        outPeakPowerW = std::max(outPeakPowerW, pw);
                    }

                    if (chCoord && k < chCoord->values.size())
                    {
                        minPos = std::min(minPos, chCoord->values[k]);
                        maxPos = std::max(maxPos, chCoord->values[k]);
                    }
                }
                if (std::isfinite(minPos) && std::isfinite(maxPos))
                    outUsedStroke = std::max(0.0, maxPos - minPos);
                if (outSignedDeltaCoord && chCoord && chCoord->values.size() >= 2)
                    *outSignedDeltaCoord = chCoord->values.back() - chCoord->values.front();
                return;
            }

            // 液压缸 / 液压马达 / EHA / EMA / 伺服电机通道读取
            const bool isMotor = (actuatorCol == QLatin1String("hydraulicMotors") || actuatorCol == QLatin1String("electricMotors"));
            outIsRotational = isMotor;
            const auto* chEff = findResultChannel(res, actuatorCol, actuatorId,
                                                  isMotor ? QStringLiteral("Torque") : QStringLiteral("Force"));
            const auto* chPow = findResultChannel(res, actuatorCol, actuatorId,
                                                  (actuatorCol == QLatin1String("ehaActuators")
                                                   || actuatorCol == QLatin1String("emaActuators")
                                                   || actuatorCol == QLatin1String("electricMotors"))
                                                      ? QStringLiteral("MechPower")
                                                      : QStringLiteral("Power"));
            const auto* chStr = findResultChannel(res, actuatorCol, actuatorId,
                                                  isMotor ? QStringLiteral("Angle") : QStringLiteral("Stroke"));

            double minS = std::numeric_limits<double>::infinity();
            double maxS = -std::numeric_limits<double>::infinity();
            for (std::size_t k = 0; k < nF; ++k)
            {
                if (chEff && k < chEff->values.size())
                {
                    const double scale = isMotor ? 1.0e-3 : 1.0; // N·mm -> N·m
                    outPeakEffort = std::max(outPeakEffort, std::abs(chEff->values[k]) * scale);
                }
                if (chPow && k < chPow->values.size())
                    outPeakPowerW = std::max(outPeakPowerW, std::abs(chPow->values[k]));
                if (chStr && k < chStr->values.size())
                {
                    minS = std::min(minS, chStr->values[k]);
                    maxS = std::max(maxS, chStr->values[k]);
                }
            }
            if (std::isfinite(minS) && std::isfinite(maxS))
                outUsedStroke = std::max(0.0, maxS - minS);
        }

        double wrapAngleDiffDeg(double aDeg, double bDeg)
        {
            double d = std::fmod(aDeg - bDeg + 180.0, 360.0);
            if (d < 0.0)
                d += 360.0;
            return d - 180.0;
        }
    } // namespace

    QJsonObject MotionLinkedFieldTarget::toJson() const
    {
        return QJsonObject{
            {QStringLiteral("collection"), collection},
            {QStringLiteral("entityId"), entityId},
            {QStringLiteral("fieldPath"), fieldPath},
            {QStringLiteral("scale"), scale},
            {QStringLiteral("offset"), offset},
            {QStringLiteral("relativeDelta"), relativeDelta}};
    }

    MotionLinkedFieldTarget MotionLinkedFieldTarget::fromJson(const QJsonObject& obj)
    {
        MotionLinkedFieldTarget t;
        t.collection = obj.value(QStringLiteral("collection")).toString();
        t.entityId = obj.value(QStringLiteral("entityId")).toInt(-1);
        t.fieldPath = obj.value(QStringLiteral("fieldPath")).toString();
        t.scale = obj.value(QStringLiteral("scale")).toDouble(1.0);
        t.offset = obj.value(QStringLiteral("offset")).toDouble(0.0);
        t.relativeDelta = obj.value(QStringLiteral("relativeDelta")).toBool(false);
        return t;
    }

    QJsonObject MotionDesignVariable::toJson() const
    {
        QJsonArray linkedArr;
        for (const auto& lt : linkedTargets)
            linkedArr.append(lt.toJson());

        QJsonObject obj{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("kind"), MotionDesignOptimizer::variableKindToString(kind)},
            {QStringLiteral("collection"), collection},
            {QStringLiteral("entityId"), entityId},
            {QStringLiteral("fieldPath"), fieldPath},
            {QStringLiteral("unit"), unit},
            {QStringLiteral("lowerBound"), lowerBound},
            {QStringLiteral("initialValue"), initialValue},
            {QStringLiteral("upperBound"), upperBound},
            {QStringLiteral("enabled"), enabled}};
        if (hasOptimal)
        {
            obj.insert(QStringLiteral("hasOptimal"), true);
            obj.insert(QStringLiteral("optimalValue"), optimalValue);
        }
        if (!linkedArr.isEmpty())
            obj.insert(QStringLiteral("linkedTargets"), linkedArr);
        return obj;
    }

    MotionDesignVariable MotionDesignVariable::fromJson(const QJsonObject& obj)
    {
        MotionDesignVariable v;
        v.id = obj.value(QStringLiteral("id")).toInt(1);
        v.name = obj.value(QStringLiteral("name")).toString();
        v.kind = MotionDesignOptimizer::variableKindFromString(obj.value(QStringLiteral("kind")).toString());
        v.collection = obj.value(QStringLiteral("collection")).toString(QStringLiteral("joints"));
        v.entityId = obj.value(QStringLiteral("entityId")).toInt(1);
        v.fieldPath = obj.value(QStringLiteral("fieldPath")).toString(QStringLiteral("origin.x"));
        v.unit = obj.value(QStringLiteral("unit")).toString(QStringLiteral("mm"));
        v.lowerBound = obj.value(QStringLiteral("lowerBound")).toDouble(0.0);
        v.initialValue = obj.value(QStringLiteral("initialValue")).toDouble(0.0);
        v.upperBound = obj.value(QStringLiteral("upperBound")).toDouble(0.0);
        v.hasOptimal = obj.value(QStringLiteral("hasOptimal")).toBool(false);
        v.optimalValue = obj.value(QStringLiteral("optimalValue")).toDouble(v.initialValue);
        v.enabled = obj.value(QStringLiteral("enabled")).toBool(true);
        for (const auto& item : obj.value(QStringLiteral("linkedTargets")).toArray())
        {
            if (item.isObject())
                v.linkedTargets.push_back(MotionLinkedFieldTarget::fromJson(item.toObject()));
        }
        return v;
    }

    QJsonObject MotionTrajectoryTargetPoint::toJson() const
    {
        QJsonObject obj{
            {QStringLiteral("progress"), progress},
            {QStringLiteral("position"), vec3ToJson(positionMm)}};
        if (hasOrientation)
        {
            obj.insert(QStringLiteral("hasOrientation"), true);
            obj.insert(QStringLiteral("eulerDeg"), vec3ToJson(eulerDeg));
        }
        return obj;
    }

    MotionTrajectoryTargetPoint MotionTrajectoryTargetPoint::fromJson(const QJsonObject& obj)
    {
        MotionTrajectoryTargetPoint pt;
        pt.progress = obj.value(QStringLiteral("progress")).toDouble(obj.value(QStringLiteral("time")).toDouble(0.0));
        if (obj.contains(QStringLiteral("position")))
            pt.positionMm = jsonToQVec3(obj.value(QStringLiteral("position")));
        else
            pt.positionMm = QVector3D(
                static_cast<float>(obj.value(QStringLiteral("x")).toDouble(0.0)),
                static_cast<float>(obj.value(QStringLiteral("y")).toDouble(0.0)),
                static_cast<float>(obj.value(QStringLiteral("z")).toDouble(0.0)));
        pt.hasOrientation = obj.value(QStringLiteral("hasOrientation")).toBool(obj.contains(QStringLiteral("eulerDeg")));
        if (pt.hasOrientation)
            pt.eulerDeg = jsonToQVec3(obj.value(QStringLiteral("eulerDeg")));
        return pt;
    }

    QJsonObject MotionPerformanceConfig::toJson() const
    {
        QJsonArray trajArr;
        for (const auto& pt : targetTrajectory)
            trajArr.append(pt.toJson());

        return QJsonObject{
            {QStringLiteral("scenarioId"), scenarioId},
            {QStringLiteral("evalStepOverride"), evalStepOverride},
            {QStringLiteral("enableTransmissionCheck"), enableTransmissionCheck},
            {QStringLiteral("couplerJointAId"), couplerJointAId},
            {QStringLiteral("sharedJointBId"), sharedJointBId},
            {QStringLiteral("followerPivotJointO4Id"), followerPivotJointO4Id},
            {QStringLiteral("minAllowedTransmissionDeg"), minAllowedTransmissionDeg},
            {QStringLiteral("minAllowedSingularValue"), minAllowedSingularValue},
            {QStringLiteral("weightTransmission"), weightTransmission},
            {QStringLiteral("enableTrajectoryFit"), enableTrajectoryFit},
            {QStringLiteral("targetMarkerId"), targetMarkerId},
            {QStringLiteral("matchOrientation"), matchOrientation},
            {QStringLiteral("matchByProgress"), matchByProgress},
            {QStringLiteral("maxAllowedPosRmseMm"), maxAllowedPosRmseMm},
            {QStringLiteral("maxAllowedRotRmseDeg"), maxAllowedRotRmseDeg},
            {QStringLiteral("weightTrajectory"), weightTrajectory},
            {QStringLiteral("targetTrajectory"), trajArr},
            {QStringLiteral("enableActuatorCapability"), enableActuatorCapability},
            {QStringLiteral("actuatorCollection"), actuatorCollection},
            {QStringLiteral("primaryActuatorId"), primaryActuatorId},
            {QStringLiteral("secondaryActuatorId"), secondaryActuatorId},
            {QStringLiteral("checkSingleChannelDegraded"), checkSingleChannelDegraded},
            {QStringLiteral("jamResistiveLoad"), jamResistiveLoad},
            {QStringLiteral("ratedEffort"), ratedEffort},
            {QStringLiteral("ratedPowerW"), ratedPowerW},
            {QStringLiteral("maxStrokeLimit"), maxStrokeLimit},
            {QStringLiteral("minEffortMarginPct"), minEffortMarginPct},
            {QStringLiteral("minPowerMarginPct"), minPowerMarginPct},
            {QStringLiteral("minStrokeMarginPct"), minStrokeMarginPct},
            {QStringLiteral("weightActuatorLoad"), weightActuatorLoad},
            {QStringLiteral("enableVibrationIsolation"), enableVibrationIsolation},
            {QStringLiteral("vibOperatingPointMode"), vibOperatingPointMode},
            {QStringLiteral("vibOperatingTimeSec"), vibOperatingTimeSec},
            {QStringLiteral("vibInputChannelKey"), vibInputChannelKey},
            {QStringLiteral("vibOutputChannelKey"), vibOutputChannelKey},
            {QStringLiteral("vibFreqMinHz"), vibFreqMinHz},
            {QStringLiteral("vibFreqMaxHz"), vibFreqMaxHz},
            {QStringLiteral("vibFreqPoints"), vibFreqPoints},
            {QStringLiteral("maxAllowedPeakGainDb"), maxAllowedPeakGainDb},
            {QStringLiteral("targetExcitationFreqHz"), targetExcitationFreqHz},
            {QStringLiteral("minFreqSeparationPct"), minFreqSeparationPct},
            {QStringLiteral("weightVibration"), weightVibration},
            {QStringLiteral("doeMethod"), doeMethod == DoeSamplingMethod::OrthogonalArray ? QStringLiteral("Orthogonal") : QStringLiteral("LHS")},
            {QStringLiteral("doeSampleCount"), doeSampleCount},
            {QStringLiteral("randomSeed"), randomSeed},
            {QStringLiteral("sensitivityPerturbRatio"), sensitivityPerturbRatio},
            {QStringLiteral("algorithm"), algorithm == OptimizationAlgorithm::PowellDirection ? QStringLiteral("Powell") : QStringLiteral("NelderMead")},
            {QStringLiteral("maxIterations"), maxIterations},
            {QStringLiteral("functionTolerance"), functionTolerance},
            {QStringLiteral("warmStartFromDoe"), warmStartFromDoe}};
    }

    MotionPerformanceConfig MotionPerformanceConfig::fromJson(const QJsonObject& obj)
    {
        MotionPerformanceConfig c;
        if (obj.isEmpty())
            return c;
        c.scenarioId = obj.value(QStringLiteral("scenarioId")).toInt(c.scenarioId);
        c.evalStepOverride = obj.value(QStringLiteral("evalStepOverride")).toDouble(c.evalStepOverride);
        c.enableTransmissionCheck = obj.value(QStringLiteral("enableTransmissionCheck")).toBool(c.enableTransmissionCheck);
        c.couplerJointAId = obj.value(QStringLiteral("couplerJointAId")).toInt(c.couplerJointAId);
        c.sharedJointBId = obj.value(QStringLiteral("sharedJointBId")).toInt(c.sharedJointBId);
        c.followerPivotJointO4Id = obj.value(QStringLiteral("followerPivotJointO4Id")).toInt(c.followerPivotJointO4Id);
        c.minAllowedTransmissionDeg = obj.value(QStringLiteral("minAllowedTransmissionDeg")).toDouble(c.minAllowedTransmissionDeg);
        c.minAllowedSingularValue = obj.value(QStringLiteral("minAllowedSingularValue")).toDouble(c.minAllowedSingularValue);
        c.weightTransmission = obj.value(QStringLiteral("weightTransmission")).toDouble(c.weightTransmission);

        c.enableTrajectoryFit = obj.value(QStringLiteral("enableTrajectoryFit")).toBool(c.enableTrajectoryFit);
        c.targetMarkerId = obj.value(QStringLiteral("targetMarkerId")).toInt(c.targetMarkerId);
        c.matchOrientation = obj.value(QStringLiteral("matchOrientation")).toBool(c.matchOrientation);
        c.matchByProgress = obj.value(QStringLiteral("matchByProgress")).toBool(c.matchByProgress);
        c.maxAllowedPosRmseMm = obj.value(QStringLiteral("maxAllowedPosRmseMm")).toDouble(c.maxAllowedPosRmseMm);
        c.maxAllowedRotRmseDeg = obj.value(QStringLiteral("maxAllowedRotRmseDeg")).toDouble(c.maxAllowedRotRmseDeg);
        c.weightTrajectory = obj.value(QStringLiteral("weightTrajectory")).toDouble(c.weightTrajectory);
        c.targetTrajectory.clear();
        for (const auto& item : obj.value(QStringLiteral("targetTrajectory")).toArray())
        {
            if (item.isObject())
                c.targetTrajectory.push_back(MotionTrajectoryTargetPoint::fromJson(item.toObject()));
        }

        c.enableActuatorCapability = obj.value(QStringLiteral("enableActuatorCapability")).toBool(c.enableActuatorCapability);
        c.actuatorCollection = obj.value(QStringLiteral("actuatorCollection")).toString(c.actuatorCollection);
        c.primaryActuatorId = obj.value(QStringLiteral("primaryActuatorId")).toInt(c.primaryActuatorId);
        c.secondaryActuatorId = obj.value(QStringLiteral("secondaryActuatorId")).toInt(c.secondaryActuatorId);
        c.checkSingleChannelDegraded = obj.value(QStringLiteral("checkSingleChannelDegraded")).toBool(c.checkSingleChannelDegraded);
        c.jamResistiveLoad = obj.value(QStringLiteral("jamResistiveLoad")).toDouble(c.jamResistiveLoad);
        c.ratedEffort = obj.value(QStringLiteral("ratedEffort")).toDouble(c.ratedEffort);
        c.ratedPowerW = obj.value(QStringLiteral("ratedPowerW")).toDouble(c.ratedPowerW);
        c.maxStrokeLimit = obj.value(QStringLiteral("maxStrokeLimit")).toDouble(c.maxStrokeLimit);
        c.minEffortMarginPct = obj.value(QStringLiteral("minEffortMarginPct")).toDouble(c.minEffortMarginPct);
        c.minPowerMarginPct = obj.value(QStringLiteral("minPowerMarginPct")).toDouble(c.minPowerMarginPct);
        c.minStrokeMarginPct = obj.value(QStringLiteral("minStrokeMarginPct")).toDouble(c.minStrokeMarginPct);
        c.weightActuatorLoad = obj.value(QStringLiteral("weightActuatorLoad")).toDouble(c.weightActuatorLoad);

        c.enableVibrationIsolation = obj.value(QStringLiteral("enableVibrationIsolation")).toBool(c.enableVibrationIsolation);
        c.vibOperatingPointMode = std::clamp(obj.value(QStringLiteral("vibOperatingPointMode")).toInt(c.vibOperatingPointMode), 0, 2);
        c.vibOperatingTimeSec = std::max(0.0, obj.value(QStringLiteral("vibOperatingTimeSec")).toDouble(c.vibOperatingTimeSec));
        c.vibInputChannelKey = obj.value(QStringLiteral("vibInputChannelKey")).toString(c.vibInputChannelKey);
        c.vibOutputChannelKey = obj.value(QStringLiteral("vibOutputChannelKey")).toString(c.vibOutputChannelKey);
        c.vibFreqMinHz = std::max(1.0e-3, obj.value(QStringLiteral("vibFreqMinHz")).toDouble(c.vibFreqMinHz));
        c.vibFreqMaxHz = std::max(c.vibFreqMinHz * 1.01, obj.value(QStringLiteral("vibFreqMaxHz")).toDouble(c.vibFreqMaxHz));
        c.vibFreqPoints = std::clamp(obj.value(QStringLiteral("vibFreqPoints")).toInt(c.vibFreqPoints), 24, 2000);
        c.maxAllowedPeakGainDb = obj.value(QStringLiteral("maxAllowedPeakGainDb")).toDouble(c.maxAllowedPeakGainDb);
        c.targetExcitationFreqHz = std::max(0.0, obj.value(QStringLiteral("targetExcitationFreqHz")).toDouble(c.targetExcitationFreqHz));
        c.minFreqSeparationPct = std::clamp(obj.value(QStringLiteral("minFreqSeparationPct")).toDouble(c.minFreqSeparationPct), 0.0, 95.0);
        c.weightVibration = std::max(0.0, obj.value(QStringLiteral("weightVibration")).toDouble(c.weightVibration));

        const QString doeStr = obj.value(QStringLiteral("doeMethod")).toString();
        c.doeMethod = (doeStr == QLatin1String("Orthogonal"))
            ? DoeSamplingMethod::OrthogonalArray
            : DoeSamplingMethod::LatinHypercube;
        c.doeSampleCount = std::clamp(obj.value(QStringLiteral("doeSampleCount")).toInt(c.doeSampleCount), 4, 256);
        c.randomSeed = obj.value(QStringLiteral("randomSeed")).toInt(c.randomSeed);
        c.sensitivityPerturbRatio = std::clamp(obj.value(QStringLiteral("sensitivityPerturbRatio")).toDouble(c.sensitivityPerturbRatio), 1e-4, 0.25);

        const QString algStr = obj.value(QStringLiteral("algorithm")).toString();
        c.algorithm = (algStr == QLatin1String("Powell"))
            ? OptimizationAlgorithm::PowellDirection
            : OptimizationAlgorithm::NelderMeadSimplex;
        c.maxIterations = std::clamp(obj.value(QStringLiteral("maxIterations")).toInt(c.maxIterations), 5, 1000);
        c.functionTolerance = std::max(1e-9, obj.value(QStringLiteral("functionTolerance")).toDouble(c.functionTolerance));
        c.warmStartFromDoe = obj.value(QStringLiteral("warmStartFromDoe")).toBool(c.warmStartFromDoe);
        return c;
    }

    QString MotionDesignOptimizer::variableKindLabel(DesignVariableKind kind)
    {
        switch (kind)
        {
        case DesignVariableKind::JointOrigin:      return QStringLiteral("运动副坐标");
        case DesignVariableKind::MarkerPosition:   return QStringLiteral("标记点坐标");
        case DesignVariableKind::BodyPlacement:    return QStringLiteral("构件定位偏移");
        case DesignVariableKind::SpringStiffness:  return QStringLiteral("弹簧刚度/阻尼");
        case DesignVariableKind::SpringFreeLength: return QStringLiteral("弹簧自由值");
        case DesignVariableKind::BushingStiffness: return QStringLiteral("衬套刚度/阻尼");
        case DesignVariableKind::ActuatorMount:    return QStringLiteral("作动器安装点");
        case DesignVariableKind::ControllerGain:   return QStringLiteral("控制器增益");
        case DesignVariableKind::CustomField:      return QStringLiteral("通用参数");
        }
        return QStringLiteral("运动副坐标");
    }

    DesignVariableKind MotionDesignOptimizer::variableKindFromString(const QString& token)
    {
        if (token == QLatin1String("MarkerPosition"))   return DesignVariableKind::MarkerPosition;
        if (token == QLatin1String("BodyPlacement"))    return DesignVariableKind::BodyPlacement;
        if (token == QLatin1String("SpringStiffness"))  return DesignVariableKind::SpringStiffness;
        if (token == QLatin1String("SpringFreeLength")) return DesignVariableKind::SpringFreeLength;
        if (token == QLatin1String("BushingStiffness")) return DesignVariableKind::BushingStiffness;
        if (token == QLatin1String("ActuatorMount"))    return DesignVariableKind::ActuatorMount;
        if (token == QLatin1String("ControllerGain"))   return DesignVariableKind::ControllerGain;
        if (token == QLatin1String("CustomField"))      return DesignVariableKind::CustomField;
        return DesignVariableKind::JointOrigin;
    }

    QString MotionDesignOptimizer::variableKindToString(DesignVariableKind kind)
    {
        switch (kind)
        {
        case DesignVariableKind::JointOrigin:      return QStringLiteral("JointOrigin");
        case DesignVariableKind::MarkerPosition:   return QStringLiteral("MarkerPosition");
        case DesignVariableKind::BodyPlacement:    return QStringLiteral("BodyPlacement");
        case DesignVariableKind::SpringStiffness:  return QStringLiteral("SpringStiffness");
        case DesignVariableKind::SpringFreeLength: return QStringLiteral("SpringFreeLength");
        case DesignVariableKind::BushingStiffness: return QStringLiteral("BushingStiffness");
        case DesignVariableKind::ActuatorMount:    return QStringLiteral("ActuatorMount");
        case DesignVariableKind::ControllerGain:   return QStringLiteral("ControllerGain");
        case DesignVariableKind::CustomField:      return QStringLiteral("CustomField");
        }
        return QStringLiteral("JointOrigin");
    }

    QString MotionDesignOptimizer::defaultUnitForVariable(DesignVariableKind kind,
                                                          const MotionOcc::NativeMotionDocument& doc,
                                                          const QString& collection,
                                                          int entityId,
                                                          const QString& fieldPath)
    {
        switch (kind)
        {
        case DesignVariableKind::JointOrigin:
        case DesignVariableKind::MarkerPosition:
        case DesignVariableKind::BodyPlacement:
        case DesignVariableKind::ActuatorMount:
            return QStringLiteral("mm");
        case DesignVariableKind::SpringStiffness:
        {
            const QString st = doc.entity(collection, entityId).value(QStringLiteral("springType")).toString();
            const bool tors = (st == QLatin1String("Torsional") || st == QLatin1String("Torsion"));
            if (fieldPath == QLatin1String("damping"))
                return tors ? QStringLiteral("N·mm·s/°") : QStringLiteral("N·s/mm");
            if (fieldPath == QLatin1String("preload"))
                return tors ? QStringLiteral("N·mm") : QStringLiteral("N");
            return tors ? QStringLiteral("N·mm/°") : QStringLiteral("N/mm");
        }
        case DesignVariableKind::SpringFreeLength:
        {
            const QString st = doc.entity(collection, entityId).value(QStringLiteral("springType")).toString();
            const bool tors = (st == QLatin1String("Torsional") || st == QLatin1String("Torsion"));
            return tors ? QStringLiteral("°") : QStringLiteral("mm");
        }
        case DesignVariableKind::BushingStiffness:
        {
            const bool rot = fieldPath.endsWith(QLatin1String(".3"))
                          || fieldPath.endsWith(QLatin1String(".4"))
                          || fieldPath.endsWith(QLatin1String(".5"));
            if (fieldPath.startsWith(QLatin1String("damping.")))
                return rot ? QStringLiteral("N·mm·s/rad") : QStringLiteral("N·s/mm");
            return rot ? QStringLiteral("N·mm/rad") : QStringLiteral("N/mm");
        }
        case DesignVariableKind::ControllerGain:
            return QString();
        case DesignVariableKind::CustomField:
            break;
        }
        return QStringLiteral("mm");
    }

    void MotionDesignOptimizer::loadConfigFromDocument(const MotionOcc::NativeMotionDocument& doc,
                                                       std::vector<MotionDesignVariable>& outVars,
                                                       MotionPerformanceConfig& outConfig)
    {
        outVars.clear();
        const QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        const QJsonObject optObj = md.value(QStringLiteral("designOptimization")).toObject();
        outConfig = MotionPerformanceConfig::fromJson(optObj.value(QStringLiteral("config")).toObject());

        const QJsonArray varArr = optObj.value(QStringLiteral("variables")).toArray();
        for (const auto& item : varArr)
        {
            if (item.isObject())
                outVars.push_back(MotionDesignVariable::fromJson(item.toObject()));
        }

        if (outConfig.scenarioId < 0)
            outConfig.scenarioId = resolveDefaultScenarioId(doc, -1);
        if (outConfig.targetMarkerId < 0)
        {
            const QJsonArray mkArr = doc.collection(QStringLiteral("markers"));
            if (!mkArr.isEmpty())
                outConfig.targetMarkerId = mkArr.first().toObject().value(QStringLiteral("id")).toInt(-1);
        }
    }

    QJsonObject MotionDesignOptimizer::buildOptimizationJsonNode(const std::vector<MotionDesignVariable>& vars,
                                                                 const MotionPerformanceConfig& config)
    {
        QJsonArray varArr;
        for (const auto& v : vars)
            varArr.append(v.toJson());
        return QJsonObject{
            {QStringLiteral("variables"), varArr},
            {QStringLiteral("config"), config.toJson()}};
    }

    void MotionDesignOptimizer::saveConfigToRecord(ModelData::mModelData* model,
                                                   MotionModelRecord& rec,
                                                   const std::vector<MotionDesignVariable>& vars,
                                                   const MotionPerformanceConfig& config)
    {
        const QJsonObject optNode = buildOptimizationJsonNode(vars, config);
        if (model)
        {
            setDocumentObjectField(model, rec, QStringLiteral("designOptimization"), optNode);
        }
        else
        {
            QJsonObject md = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            md.insert(QStringLiteral("designOptimization"), optNode);
            rec.extDoc.root.insert(QStringLiteral("motionData"), md);
        }
    }

    std::vector<MotionDesignVariable> MotionDesignOptimizer::discoverCandidateVariables(
        const MotionOcc::NativeMotionDocument& doc)
    {
        std::vector<MotionDesignVariable> list;
        int nextId = 1;

        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const QJsonObject j = v.toObject();
            const int jid = j.value(QStringLiteral("id")).toInt(-1);
            const QString jName = j.value(QStringLiteral("name")).toString(QStringLiteral("运动副%1").arg(jid));
            const Eigen::Vector3d org = jsonToEigenVec3(j.value(QStringLiteral("origin")));
            const char* axes[2] = {"x", "y"};
            const double vals[2] = {org.x(), org.y()};
            for (int k = 0; k < 2; ++k)
            {
                MotionDesignVariable dv;
                dv.id = nextId++;
                dv.name = QStringLiteral("%1_%2").arg(jName, QString::fromLatin1(axes[k]).toUpper());
                dv.kind = DesignVariableKind::JointOrigin;
                dv.collection = QStringLiteral("joints");
                dv.entityId = jid;
                dv.fieldPath = QStringLiteral("origin.%1").arg(QLatin1String(axes[k]));
                dv.unit = QStringLiteral("mm");
                dv.initialValue = vals[k];
                const double span = std::max(20.0, 0.2 * std::abs(vals[k]));
                dv.lowerBound = vals[k] - span;
                dv.upperBound = vals[k] + span;
                dv.enabled = (list.size() < 4);
                list.push_back(dv);
                if (list.size() >= 6)
                    break;
            }
            if (list.size() >= 6)
                break;
        }

        int enabledCount = 0;
        for (const auto& item : list)
            if (item.enabled)
                ++enabledCount;

        for (const auto& v : doc.collection(QStringLiteral("springs")))
        {
            const QJsonObject sp = v.toObject();
            const int sid = sp.value(QStringLiteral("id")).toInt(-1);
            const QString spName = sp.value(QStringLiteral("name")).toString(QStringLiteral("弹簧%1").arg(sid));
            const double kVal = sp.value(QStringLiteral("stiffness")).toDouble(100.0);
            {
                MotionDesignVariable dv;
                dv.id = nextId++;
                dv.name = QStringLiteral("%1_刚度").arg(spName);
                dv.kind = DesignVariableKind::SpringStiffness;
                dv.collection = QStringLiteral("springs");
                dv.entityId = sid;
                dv.fieldPath = QStringLiteral("stiffness");
                dv.unit = defaultUnitForVariable(dv.kind, doc, dv.collection, sid, dv.fieldPath);
                dv.initialValue = kVal;
                dv.lowerBound = std::max(1e-3, 0.2 * kVal);
                dv.upperBound = std::max(1.0, 3.0 * kVal);
                dv.enabled = (list.empty() || enabledCount < 2) && (enabledCount < 4);
                if (dv.enabled)
                    ++enabledCount;
                list.push_back(dv);
            }
            if (sp.value(QStringLiteral("dampingEnabled")).toBool(true))
            {
                const double cVal = sp.value(QStringLiteral("damping")).toDouble(0.1);
                MotionDesignVariable dvC;
                dvC.id = nextId++;
                dvC.name = QStringLiteral("%1_阻尼").arg(spName);
                dvC.kind = DesignVariableKind::SpringStiffness;
                dvC.collection = QStringLiteral("springs");
                dvC.entityId = sid;
                dvC.fieldPath = QStringLiteral("damping");
                dvC.unit = defaultUnitForVariable(dvC.kind, doc, dvC.collection, sid, dvC.fieldPath);
                dvC.initialValue = cVal;
                dvC.lowerBound = std::max(1e-4, 0.2 * std::max(1e-3, cVal));
                dvC.upperBound = std::max(0.5, 4.0 * std::max(0.05, cVal));
                dvC.enabled = (enabledCount < 2);
                if (dvC.enabled)
                    ++enabledCount;
                list.push_back(dvC);
            }
        }

        const char* bushAxisLabels[6] = {"Kx", "Ky", "Kz", "Krx", "Kry", "Krz"};
        const char* bushDampLabels[6] = {"Cx", "Cy", "Cz", "Crx", "Cry", "Crz"};
        for (const auto& v : doc.collection(QStringLiteral("vectorForces")))
        {
            const QJsonObject bu = v.toObject();
            if (bu.value(QStringLiteral("loadType")).toString() != QLatin1String("Bushing"))
                continue;
            const int bid = bu.value(QStringLiteral("id")).toInt(-1);
            const QString bName = bu.value(QStringLiteral("name")).toString(QStringLiteral("衬套%1").arg(bid));
            const QJsonArray kArr = bu.value(QStringLiteral("stiffness")).toArray();
            const QJsonArray cArr = bu.value(QStringLiteral("damping")).toArray();

            std::vector<int> candidateAxes;
            for (int d = 0; d < 6; ++d)
            {
                const double kv = (d < kArr.size()) ? kArr[d].toDouble(0.0) : 0.0;
                const double cv = (d < cArr.size()) ? cArr[d].toDouble(0.0) : 0.0;
                if (kv > 1e-6 || cv > 1e-6)
                    candidateAxes.push_back(d);
            }
            if (candidateAxes.empty())
                candidateAxes.push_back(2); // 默认提取 Z 向隔振刚度/阻尼

            for (int d : candidateAxes)
            {
                const double kv = (d < kArr.size()) ? kArr[d].toDouble(100.0) : 100.0;
                MotionDesignVariable dvK;
                dvK.id = nextId++;
                dvK.name = QStringLiteral("%1_%2").arg(bName, QLatin1String(bushAxisLabels[d]));
                dvK.kind = DesignVariableKind::BushingStiffness;
                dvK.collection = QStringLiteral("vectorForces");
                dvK.entityId = bid;
                dvK.fieldPath = QStringLiteral("stiffness.%1").arg(d);
                dvK.unit = defaultUnitForVariable(dvK.kind, doc, dvK.collection, bid, dvK.fieldPath);
                dvK.initialValue = kv;
                dvK.lowerBound = std::max(1e-3, 0.2 * std::max(1.0, kv));
                dvK.upperBound = std::max(10.0, 3.0 * std::max(1.0, kv));
                dvK.enabled = (enabledCount < 2);
                if (dvK.enabled)
                    ++enabledCount;
                list.push_back(dvK);

                const double cv = (d < cArr.size()) ? cArr[d].toDouble(0.1) : 0.1;
                MotionDesignVariable dvC;
                dvC.id = nextId++;
                dvC.name = QStringLiteral("%1_%2").arg(bName, QLatin1String(bushDampLabels[d]));
                dvC.kind = DesignVariableKind::BushingStiffness;
                dvC.collection = QStringLiteral("vectorForces");
                dvC.entityId = bid;
                dvC.fieldPath = QStringLiteral("damping.%1").arg(d);
                dvC.unit = defaultUnitForVariable(dvC.kind, doc, dvC.collection, bid, dvC.fieldPath);
                dvC.initialValue = cv;
                dvC.lowerBound = std::max(1e-4, 0.2 * std::max(1e-3, cv));
                dvC.upperBound = std::max(0.5, 4.0 * std::max(0.05, cv));
                dvC.enabled = (enabledCount < 2);
                if (dvC.enabled)
                    ++enabledCount;
                list.push_back(dvC);
            }
        }

        for (const auto& v : doc.collection(QStringLiteral("controllers")))
        {
            const QJsonObject c = v.toObject();
            const int cid = c.value(QStringLiteral("id")).toInt(-1);
            const double kp = c.value(QStringLiteral("kp")).toDouble(1.0);
            MotionDesignVariable dv;
            dv.id = nextId++;
            dv.name = QStringLiteral("%1_Kp").arg(c.value(QStringLiteral("name")).toString(QStringLiteral("PID%1").arg(cid)));
            dv.kind = DesignVariableKind::ControllerGain;
            dv.collection = QStringLiteral("controllers");
            dv.entityId = cid;
            dv.fieldPath = QStringLiteral("kp");
            dv.unit.clear();
            dv.initialValue = kp;
            dv.lowerBound = std::max(0.01, 0.4 * kp);
            dv.upperBound = std::max(1.0, 2.0 * kp);
            dv.enabled = false;
            list.push_back(dv);
        }

        return list;
    }

    bool MotionDesignOptimizer::readVariableValue(const MotionOcc::NativeMotionDocument& doc,
                                                  const MotionDesignVariable& spec,
                                                  double& outValue)
    {
        const QJsonObject item = doc.entity(spec.collection, spec.entityId);
        if (item.isEmpty())
            return false;
        return readJsonFieldByPath(item, spec.fieldPath, outValue);
    }

    bool MotionDesignOptimizer::applyVariableToDocument(MotionOcc::NativeMotionDocument& doc,
                                                        const MotionDesignVariable& spec,
                                                        double value,
                                                        const MotionOcc::NativeMotionDocument* referenceBaseline)
    {
        if (!std::isfinite(value))
            return false;

        QJsonObject motionData = doc.root.value(QStringLiteral("motionData")).toObject();
        const MotionOcc::NativeMotionDocument& refDoc = referenceBaseline ? *referenceBaseline : doc;

        // 构件几何定位偏移：同步平移该构件质心及其附着标记点局部位置
        if (spec.kind == DesignVariableKind::BodyPlacement && spec.collection == QLatin1String("bodies")
            && spec.fieldPath.startsWith(QLatin1String("placementOffset.")))
        {
            const QString axisKey = spec.fieldPath.mid(16);
            const double delta = value - spec.initialValue;
            const QJsonObject refBody = refDoc.entity(QStringLiteral("bodies"), spec.entityId);
            if (refBody.isEmpty())
                return false;

            double baseCm = 0.0;
            readJsonFieldByPath(refBody, QStringLiteral("centerOfMass.") + axisKey, baseCm);
            mutateCollectionEntityField(motionData, QStringLiteral("bodies"), spec.entityId,
                                        QStringLiteral("centerOfMass.") + axisKey, baseCm + delta);
            mutateCollectionEntityField(motionData, QStringLiteral("bodies"), spec.entityId,
                                        spec.fieldPath, value);

            QJsonArray mkArr = motionData.value(QStringLiteral("markers")).toArray();
            for (int i = 0; i < mkArr.size(); ++i)
            {
                QJsonObject mk = mkArr[i].toObject();
                if (mk.value(QStringLiteral("bodyId")).toInt(-1) != spec.entityId)
                    continue;
                const int mid = mk.value(QStringLiteral("id")).toInt(-1);
                double baseMk = 0.0;
                if (readJsonFieldByPath(refDoc.entity(QStringLiteral("markers"), mid),
                                        QStringLiteral("localPosition.") + axisKey, baseMk))
                {
                    writeJsonFieldByPath(mk, QStringLiteral("localPosition.") + axisKey, baseMk + delta);
                    mkArr[i] = mk;
                }
            }
            motionData.insert(QStringLiteral("markers"), mkArr);
        }
        else
        {
            if (!mutateCollectionEntityField(motionData, spec.collection, spec.entityId, spec.fieldPath, value))
                return false;
        }

        // 同步更新所有对称/联动目标参数（如双通道左右对称铰点、同步弹簧或对称安装点）
        for (const auto& lt : spec.linkedTargets)
        {
            if (lt.collection.isEmpty() || lt.entityId < 0 || lt.fieldPath.isEmpty())
                continue;
            double targetValue = lt.scale * value + lt.offset;
            if (lt.relativeDelta)
            {
                double baseTarget = 0.0;
                readJsonFieldByPath(refDoc.entity(lt.collection, lt.entityId), lt.fieldPath, baseTarget);
                targetValue = baseTarget + lt.scale * (value - spec.initialValue) + lt.offset;
            }
            mutateCollectionEntityField(motionData, lt.collection, lt.entityId, lt.fieldPath, targetValue);
        }

        doc.root.insert(QStringLiteral("motionData"), motionData);
        return true;
    }

    void MotionDesignOptimizer::applyVectorToDocument(MotionOcc::NativeMotionDocument& doc,
                                                      const std::vector<MotionDesignVariable>& activeVars,
                                                      const Eigen::VectorXd& x,
                                                      const MotionOcc::NativeMotionDocument& baselineDoc)
    {
        const int n = std::min(static_cast<int>(activeVars.size()), static_cast<int>(x.size()));
        for (int i = 0; i < n; ++i)
            applyVariableToDocument(doc, activeVars[static_cast<std::size_t>(i)], x(i), &baselineDoc);
    }

    double MotionDesignOptimizer::computeLinkageTransmissionAngleDeg(const Eigen::Vector3d& couplerPinA,
                                                                     const Eigen::Vector3d& sharedPinB,
                                                                     const Eigen::Vector3d& followerPivotO4)
    {
        const Eigen::Vector3d uCoupler = sharedPinB - couplerPinA;
        const Eigen::Vector3d uFollower = sharedPinB - followerPivotO4;
        const double n1 = uCoupler.norm();
        const double n2 = uFollower.norm();
        if (n1 < 1e-9 || n2 < 1e-9)
            return 0.0;
        const double cosAng = std::clamp(uCoupler.dot(uFollower) / (n1 * n2), -1.0, 1.0);
        const double angDeg = std::acos(cosAng) * kRadToDeg;
        return std::min(angDeg, 180.0 - angDeg);
    }

    double MotionDesignOptimizer::computeDeadCenterSingularMargin(const Eigen::MatrixXd& dependentCq)
    {
        if (dependentCq.rows() == 0 || dependentCq.cols() == 0 || !dependentCq.allFinite())
            return 0.0;
        Eigen::JacobiSVD<Eigen::MatrixXd> svd(dependentCq);
        const auto& s = svd.singularValues();
        if (s.size() == 0)
            return 0.0;
        // 对冗余空间闭环机构（方程数 >= 从动自由度数），第 cols 个奇异值精确度量从动速度核空间死点裕度
        const Eigen::Index targetIdx = std::min(dependentCq.rows(), dependentCq.cols()) - 1;
        return std::max(0.0, s(std::max<Eigen::Index>(0, targetIdx)));
    }

    double MotionDesignOptimizer::computeTrajectoryPositionRmseMm(
        const QVector<QVector3D>& simulatedPath,
        const QVector<MotionTrajectoryTargetPoint>& targetPoints,
        const std::vector<double>& timeSec,
        bool matchByProgress,
        double* outMaxErrorMm)
    {
        if (outMaxErrorMm)
            *outMaxErrorMm = 0.0;
        if (simulatedPath.isEmpty() || targetPoints.isEmpty())
            return 0.0;

        const int nTarget = targetPoints.size();
        const int nSim = simulatedPath.size();
        const double tEnd = (!timeSec.empty() && timeSec.back() > 1e-9) ? timeSec.back() : 1.0;

        double sumSq = 0.0;
        double maxErr = 0.0;
        for (int i = 0; i < nTarget; ++i)
        {
            double u = 0.0;
            if (matchByProgress)
            {
                const double rawP = targetPoints[i].progress;
                if (rawP >= 0.0 && rawP <= 1.0 && (nTarget <= 1 || targetPoints.back().progress <= 1.0001))
                    u = rawP;
                else
                    u = (nTarget > 1) ? static_cast<double>(i) / (nTarget - 1) : 0.0;
            }
            else
            {
                u = std::clamp(targetPoints[i].progress / tEnd, 0.0, 1.0);
            }

            const double fIdx = std::clamp(u * (nSim - 1), 0.0, static_cast<double>(nSim - 1));
            const int i0 = std::clamp(static_cast<int>(std::floor(fIdx)), 0, nSim - 1);
            const int i1 = std::min(i0 + 1, nSim - 1);
            const float w = static_cast<float>(fIdx - i0);
            const QVector3D pSim = simulatedPath[i0] * (1.0f - w) + simulatedPath[i1] * w;
            const double d2 = static_cast<double>((pSim - targetPoints[i].positionMm).lengthSquared());
            sumSq += d2;
            maxErr = std::max(maxErr, std::sqrt(d2));
        }

        if (outMaxErrorMm)
            *outMaxErrorMm = maxErr;
        return std::sqrt(sumSq / nTarget);
    }

    double MotionDesignOptimizer::computeTrajectoryOrientationRmseDeg(
        const QVector<QVector3D>& simulatedEulerDeg,
        const QVector<MotionTrajectoryTargetPoint>& targetPoints,
        const std::vector<double>& timeSec,
        bool matchByProgress)
    {
        if (simulatedEulerDeg.isEmpty() || targetPoints.isEmpty())
            return 0.0;

        const int nTarget = targetPoints.size();
        const int nSim = simulatedEulerDeg.size();
        const double tEnd = (!timeSec.empty() && timeSec.back() > 1e-9) ? timeSec.back() : 1.0;

        double sumSq = 0.0;
        int counted = 0;
        for (int i = 0; i < nTarget; ++i)
        {
            if (!targetPoints[i].hasOrientation)
                continue;
            double u = 0.0;
            if (matchByProgress)
            {
                const double rawP = targetPoints[i].progress;
                u = (rawP >= 0.0 && rawP <= 1.0 && targetPoints.back().progress <= 1.0001)
                    ? rawP
                    : ((nTarget > 1) ? static_cast<double>(i) / (nTarget - 1) : 0.0);
            }
            else
            {
                u = std::clamp(targetPoints[i].progress / tEnd, 0.0, 1.0);
            }

            const double fIdx = std::clamp(u * (nSim - 1), 0.0, static_cast<double>(nSim - 1));
            const int i0 = std::clamp(static_cast<int>(std::floor(fIdx)), 0, nSim - 1);
            const int i1 = std::min(i0 + 1, nSim - 1);
            const double w = fIdx - i0;

            const QVector3D e0 = simulatedEulerDeg[i0];
            const QVector3D e1 = simulatedEulerDeg[i1];
            const QVector3D et = targetPoints[i].eulerDeg;
            const double rx = e0.x() + w * wrapAngleDiffDeg(e1.x(), e0.x());
            const double ry = e0.y() + w * wrapAngleDiffDeg(e1.y(), e0.y());
            const double rz = e0.z() + w * wrapAngleDiffDeg(e1.z(), e0.z());

            const double dx = wrapAngleDiffDeg(rx, et.x());
            const double dy = wrapAngleDiffDeg(ry, et.y());
            const double dz = wrapAngleDiffDeg(rz, et.z());
            sumSq += dx * dx + dy * dy + dz * dz;
            ++counted;
        }
        return counted > 0 ? std::sqrt(sumSq / counted) : 0.0;
    }

    bool MotionDesignOptimizer::importTargetTrajectoryCsv(const QString& filePath,
                                                          QVector<MotionTrajectoryTargetPoint>& outPoints,
                                                          bool& outHasOrientation,
                                                          QString& error)
    {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            error = QStringLiteral("无法打开轨迹 CSV 文件：%1").arg(filePath);
            return false;
        }
        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        const QString content = ts.readAll();
        f.close();

        QVector<MotionTrajectoryTargetPoint> parsed;
        bool anyOrient = false;
        const QStringList lines = content.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
        for (const QString& rawLine : lines)
        {
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('$')))
                continue;
            const QStringList cols = line.split(QRegularExpression(QStringLiteral("[,;\t\\s]+")), QString::SkipEmptyParts);
            if (cols.size() < 3)
                continue;

            bool ok0 = false, ok1 = false, ok2 = false;
            const double c0 = cols[0].toDouble(&ok0);
            const double c1 = cols[1].toDouble(&ok1);
            const double c2 = cols[2].toDouble(&ok2);
            if (!ok0 || !ok1 || !ok2)
                continue; // 跳过表头行

            MotionTrajectoryTargetPoint pt;
            if (cols.size() == 3)
            {
                pt.progress = static_cast<double>(parsed.size());
                pt.positionMm = QVector3D(static_cast<float>(c0), static_cast<float>(c1), static_cast<float>(c2));
            }
            else
            {
                bool ok3 = false;
                const double c3 = cols[3].toDouble(&ok3);
                if (!ok3)
                    continue;
                pt.progress = c0;
                pt.positionMm = QVector3D(static_cast<float>(c1), static_cast<float>(c2), static_cast<float>(c3));
                if (cols.size() >= 7)
                {
                    bool ok4 = false, ok5 = false, ok6 = false;
                    const double rx = cols[4].toDouble(&ok4);
                    const double ry = cols[5].toDouble(&ok5);
                    const double rz = cols[6].toDouble(&ok6);
                    if (ok4 && ok5 && ok6)
                    {
                        pt.hasOrientation = true;
                        pt.eulerDeg = QVector3D(static_cast<float>(rx), static_cast<float>(ry), static_cast<float>(rz));
                        anyOrient = true;
                    }
                }
            }
            parsed.push_back(pt);
        }

        if (parsed.size() < 2)
        {
            error = QStringLiteral("CSV 文件中有效三维轨迹点少于 2 行。");
            return false;
        }

        // 若首列仅提供了行序号，自动归一化为 [0, 1]
        if (parsed.front().progress == 0.0 && std::abs(parsed.back().progress - (parsed.size() - 1)) < 1e-6 && parsed.size() > 2)
        {
            for (int i = 0; i < parsed.size(); ++i)
                parsed[i].progress = static_cast<double>(i) / (parsed.size() - 1);
        }

        outPoints = std::move(parsed);
        outHasOrientation = anyOrient;
        error.clear();
        return true;
    }

    bool MotionDesignOptimizer::exportTargetTrajectoryCsv(const QString& filePath,
                                                          const QVector<MotionTrajectoryTargetPoint>& points,
                                                          QString& error)
    {
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            error = QStringLiteral("无法写入轨迹 CSV 文件：%1").arg(filePath);
            return false;
        }
        f.write("\xEF\xBB\xBF");
        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        ts << QStringLiteral("progress,x_mm,y_mm,z_mm,rx_deg,ry_deg,rz_deg\n");
        for (const auto& pt : points)
        {
            ts << QString::number(pt.progress, 'f', 6) << QLatin1Char(',')
               << QString::number(pt.positionMm.x(), 'f', 4) << QLatin1Char(',')
               << QString::number(pt.positionMm.y(), 'f', 4) << QLatin1Char(',')
               << QString::number(pt.positionMm.z(), 'f', 4) << QLatin1Char(',')
               << QString::number(pt.eulerDeg.x(), 'f', 4) << QLatin1Char(',')
               << QString::number(pt.eulerDeg.y(), 'f', 4) << QLatin1Char(',')
               << QString::number(pt.eulerDeg.z(), 'f', 4) << QLatin1Char('\n');
        }
        f.close();
        error.clear();
        return true;
    }

    MotionEvaluationMetrics MotionDesignOptimizer::evaluateCandidate(
        const MotionOcc::NativeMotionDocument& baselineDoc,
        const std::vector<MotionDesignVariable>& activeVars,
        const Eigen::VectorXd& x,
        const MotionPerformanceConfig& config,
        const MotionOcc::NativeMotionInput* preparedBaseline,
        MotionOcc::RigidResult* outSolvedResult)
    {
        MotionEvaluationMetrics m;

        MotionOcc::NativeMotionDocument trialDoc = baselineDoc;
        applyVectorToDocument(trialDoc, activeVars, x, baselineDoc);

        MotionOcc::NativeMotionInput input;
        QString prepErr;
        if (!prepareTrialMotionInput(trialDoc, config.scenarioId, config.evalStepOverride, preparedBaseline, input, prepErr))
        {
            m.feasible = false;
            m.statusNote = prepErr;
            m.objective = 1.0e9;
            return m;
        }

        MotionOcc::RigidResult res;
        const bool needTransientSolve =
            config.enableTransmissionCheck
            || config.enableTrajectoryFit
            || config.enableActuatorCapability
            || !config.enableVibrationIsolation
            || (config.vibOperatingPointMode == 1);

        if (needTransientSolve)
        {
            QString solveErr;
            const MotionOcc::SolveStatus st = MotionOcc::solveNativeMotion(input, res, solveErr);
            if (st != MotionOcc::SolveStatus::Completed || res.frames.empty())
            {
                m.feasible = false;
                m.statusNote = solveErr.isEmpty() ? QStringLiteral("运动装配或死点奇异求解中断") : solveErr;
                m.objective = 5.0e6;
                return m;
            }

            const double totalDur = std::max(1e-6, input.scenario.duration);
            m.completedStrokeFraction = std::clamp(res.frames.back().seconds / totalDur, 0.0, 1.0);
            m.feasible = (m.completedStrokeFraction >= 0.995);
            const std::size_t nF = res.frames.size();
            m.timeSeriesSec.resize(nF);
            for (std::size_t k = 0; k < nF; ++k)
                m.timeSeriesSec[k] = res.frames[k].seconds;

            // 1. 计算全行程空间传动角 gamma(t) 与从动雅可比最小奇异值 sigma_min(t)
            int jA = config.couplerJointAId;
            int jB = config.sharedJointBId;
            int jO4 = config.followerPivotJointO4Id;
            if (jA < 0 || jB < 0 || jO4 < 0)
                autoDetectTransmissionChain(trialDoc, jA, jB, jO4);

            const auto* chJA = (jA >= 0) ? findResultChannel(res, QStringLiteral("joints"), jA, QStringLiteral("Position")) : nullptr;
            const auto* chJB = (jB >= 0) ? findResultChannel(res, QStringLiteral("joints"), jB, QStringLiteral("Position")) : nullptr;
            const auto* chJO4 = (jO4 >= 0) ? findResultChannel(res, QStringLiteral("joints"), jO4, QStringLiteral("Position")) : nullptr;

            if (chJA && chJB && chJO4
                && chJA->values.size() >= 3 * nF
                && chJB->values.size() >= 3 * nF
                && chJO4->values.size() >= 3 * nF)
            {
                m.transmissionSeriesDeg.resize(nF);
                double gMin = 90.0;
                double gSum = 0.0;
                for (std::size_t k = 0; k < nF; ++k)
                {
                    const Eigen::Vector3d pA(chJA->values[3 * k], chJA->values[3 * k + 1], chJA->values[3 * k + 2]);
                    const Eigen::Vector3d pB(chJB->values[3 * k], chJB->values[3 * k + 1], chJB->values[3 * k + 2]);
                    const Eigen::Vector3d pO4(chJO4->values[3 * k], chJO4->values[3 * k + 1], chJO4->values[3 * k + 2]);
                    const double g = computeLinkageTransmissionAngleDeg(pA, pB, pO4);
                    m.transmissionSeriesDeg[k] = g;
                    gMin = std::min(gMin, g);
                    gSum += g;
                }
                m.minTransmissionDeg = gMin;
                m.meanTransmissionDeg = gSum / static_cast<double>(nF);
            }
            else
            {
                m.minTransmissionDeg = 90.0;
                m.meanTransmissionDeg = 90.0;
            }

            std::map<int, Eigen::Vector3d> initComs;
            for (const auto& pb : input.bodies)
                initComs[pb.body.id] = Eigen::Vector3d(pb.properties.centerMm[0], pb.properties.centerMm[1], pb.properties.centerMm[2]);

            double charLengthMm = 120.0;
            {
                double sumR = 0.0;
                int cntR = 0;
                for (const auto& jv : trialDoc.collection(QStringLiteral("joints")))
                {
                    const double r = jsonToEigenVec3(jv.toObject().value(QStringLiteral("origin"))).norm();
                    if (r > 1.0)
                    {
                        sumR += r;
                        ++cntR;
                    }
                }
                if (cntR > 0)
                    charLengthMm = std::max(25.0, sumR / cntR);
            }

            // 在全行程关键采样帧（含首尾极限位姿）计算从动约束雅可比最小奇异值
            const std::size_t maxJacSamples = (config.evalStepOverride > 1e-6) ? 18 : 36;
            const std::size_t stride = std::max<std::size_t>(1, nF / maxJacSamples);
            double minSigma = std::numeric_limits<double>::infinity();
            m.singularValueSeries.assign(nF, 0.0);
            std::size_t prevSampleIdx = 0;
            double prevSigma = 0.0;
            for (std::size_t k = 0; k < nF; k += stride)
            {
                const Eigen::MatrixXd cqDep = buildFrameDependentConstraintJacobian(trialDoc, res.frames[k], initComs, charLengthMm);
                const double sig = computeDeadCenterSingularMargin(cqDep);
                m.singularValueSeries[k] = sig;
                minSigma = std::min(minSigma, sig);
                if (k > prevSampleIdx)
                {
                    for (std::size_t mid = prevSampleIdx + 1; mid < k; ++mid)
                    {
                        const double alpha = static_cast<double>(mid - prevSampleIdx) / static_cast<double>(k - prevSampleIdx);
                        m.singularValueSeries[mid] = (1.0 - alpha) * prevSigma + alpha * sig;
                    }
                }
                prevSampleIdx = k;
                prevSigma = sig;
            }
            if (prevSampleIdx != nF - 1)
            {
                const Eigen::MatrixXd cqEnd = buildFrameDependentConstraintJacobian(trialDoc, res.frames.back(), initComs, charLengthMm);
                const double sigEnd = computeDeadCenterSingularMargin(cqEnd);
                m.singularValueSeries.back() = sigEnd;
                minSigma = std::min(minSigma, sigEnd);
                for (std::size_t mid = prevSampleIdx + 1; mid + 1 < nF; ++mid)
                {
                    const double alpha = static_cast<double>(mid - prevSampleIdx) / static_cast<double>((nF - 1) - prevSampleIdx);
                    m.singularValueSeries[mid] = (1.0 - alpha) * prevSigma + alpha * sigEnd;
                }
            }
            m.minSingularValue = std::isfinite(minSigma) ? minSigma : 0.0;

            // 2. 提取三维测点轨迹与期望空间轨迹拟合误差
            int markerId = config.targetMarkerId;
            if (markerId < 0)
            {
                const QJsonArray mkArr = trialDoc.collection(QStringLiteral("markers"));
                if (!mkArr.isEmpty())
                    markerId = mkArr.first().toObject().value(QStringLiteral("id")).toInt(-1);
            }
            if (markerId >= 0)
            {
                const auto* chPos = findResultChannel(res, QStringLiteral("markers"), markerId, QStringLiteral("Position"));
                const auto* chRot = findResultChannel(res, QStringLiteral("markers"), markerId, QStringLiteral("Rotation"));
                if (chPos && chPos->values.size() >= 3 * nF)
                {
                    m.simulatedPathMm.reserve(static_cast<int>(nF));
                    for (std::size_t k = 0; k < nF; ++k)
                    {
                        m.simulatedPathMm.push_back(QVector3D(
                            static_cast<float>(chPos->values[3 * k]),
                            static_cast<float>(chPos->values[3 * k + 1]),
                            static_cast<float>(chPos->values[3 * k + 2])));
                    }
                }
                if (chRot && chRot->values.size() >= 3 * nF)
                {
                    m.simulatedEulerDeg.reserve(static_cast<int>(nF));
                    for (std::size_t k = 0; k < nF; ++k)
                    {
                        m.simulatedEulerDeg.push_back(QVector3D(
                            static_cast<float>(chRot->values[3 * k]),
                            static_cast<float>(chRot->values[3 * k + 1]),
                            static_cast<float>(chRot->values[3 * k + 2])));
                    }
                }
            }

            if (config.enableTrajectoryFit && !config.targetTrajectory.isEmpty() && !m.simulatedPathMm.isEmpty())
            {
                m.trajectoryPosRmseMm = computeTrajectoryPositionRmseMm(
                    m.simulatedPathMm, config.targetTrajectory, m.timeSeriesSec,
                    config.matchByProgress, &m.trajectoryMaxPosErrorMm);
                if (config.matchOrientation && !m.simulatedEulerDeg.isEmpty())
                {
                    m.trajectoryRotRmseDeg = computeTrajectoryOrientationRmseDeg(
                        m.simulatedEulerDeg, config.targetTrajectory, m.timeSeriesSec, config.matchByProgress);
                }
            }

            // 3. 作动器正常双通道与单通道降级+不对称卡阻剩余能力校核
            double signedDriveDelta = -1.0;
            evaluateActuatorChannels(trialDoc, res, config.actuatorCollection, config.primaryActuatorId,
                                     m.actuatorIsRotational, m.peakEffortNormal, m.peakPowerW, m.usedStroke,
                                     &signedDriveDelta);
            m.peakEffortDegraded = m.peakEffortNormal;

            if (config.enableActuatorCapability && config.checkSingleChannelDegraded && config.secondaryActuatorId >= 0)
            {
                MotionOcc::NativeMotionDocument degDoc = trialDoc;
                QJsonObject md = degDoc.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray drvArr = md.value(config.actuatorCollection).toArray();
                QJsonArray keptDrv;
                int secTargetJointId = -1;
                for (const auto& dv : drvArr)
                {
                    const QJsonObject dobj = dv.toObject();
                    if (dobj.value(QStringLiteral("id")).toInt(-1) == config.secondaryActuatorId)
                    {
                        secTargetJointId = dobj.value(QStringLiteral("targetJointId")).toInt(-1);
                        continue; // 断开失效/降级副通道驱动
                    }
                    keptDrv.append(dobj);
                }
                md.insert(config.actuatorCollection, keptDrv);

                // 同步清理引用已断开副驱动的传感器或控制器，避免单通道试算被关联校验拦截
                if (config.actuatorCollection == QLatin1String("drives"))
                {
                    for (const char* refCol : {"sensors", "controllers"})
                    {
                        QJsonArray origArr = md.value(QLatin1String(refCol)).toArray();
                        QJsonArray filteredArr;
                        for (const auto& rv : origArr)
                        {
                            const QJsonObject ro = rv.toObject();
                            if (ro.value(QStringLiteral("targetDriveId")).toInt(-1) == config.secondaryActuatorId)
                                continue;
                            filteredArr.append(ro);
                        }
                        md.insert(QLatin1String(refCol), filteredArr);
                    }
                }

                // 在降级侧铰链施加反向不对称卡阻阻力矩/阻力，考核主通道单发驱动余量
                if (std::abs(config.jamResistiveLoad) > 1e-6 && secTargetJointId >= 0)
                {
                    const QJsonObject secJoint = degDoc.entity(QStringLiteral("joints"), secTargetJointId);
                    const int jamBodyId = secJoint.value(QStringLiteral("actionBodyId")).toInt(-1);
                    if (jamBodyId >= 0)
                    {
                        int maxVfId = 0;
                        for (const char* col : {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques"})
                        {
                            for (const auto& fv : md.value(QLatin1String(col)).toArray())
                                maxVfId = std::max(maxVfId, fv.toObject().value(QStringLiteral("id")).toInt(0));
                        }
                        QJsonArray vfArr = md.value(QStringLiteral("vectorForces")).toArray();
                        const bool isRot = (secJoint.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute")) != QLatin1String("Translational"));
                        const QJsonObject jOrg = secJoint.value(QStringLiteral("origin")).isObject()
                            ? secJoint.value(QStringLiteral("origin")).toObject()
                            : QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 0.0}, {QStringLiteral("z"), 0.0}};
                        const QJsonObject jAxis = secJoint.value(QStringLiteral("axis")).isObject()
                            ? secJoint.value(QStringLiteral("axis")).toObject()
                            : QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 0.0}, {QStringLiteral("z"), 1.0}};
                        // 卡阻载荷始终与主驱动运动方向相反（阻碍运动）
                        const double opposeSign = (signedDriveDelta > 1e-6) ? -1.0 : 1.0;
                        const double signedJam = opposeSign * std::abs(config.jamResistiveLoad);
                        QJsonObject jamLoad{
                            {QStringLiteral("id"), maxVfId + 1},
                            {QStringLiteral("name"), QStringLiteral("单通道降级不对称卡阻附加载荷")},
                            {QStringLiteral("enabled"), true},
                            {QStringLiteral("loadType"), isRot ? QStringLiteral("Torque") : QStringLiteral("Force")},
                            {QStringLiteral("bodyId"), jamBodyId},
                            {QStringLiteral("actionPoint"), jOrg},
                            {QStringLiteral("direction"), jAxis},
                            {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")},
                            {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                            // N·m 转为引擎输入 N·mm（内部再乘 1000 转为 mN·mm），即 JSON 中 Torque 单位为 N·mm
                            {QStringLiteral("magnitude"), isRot ? (signedJam * 1000.0) : signedJam}};
                        vfArr.append(jamLoad);
                        md.insert(QStringLiteral("vectorForces"), vfArr);
                    }
                }
                degDoc.root.insert(QStringLiteral("motionData"), md);

                const double degStep = (config.evalStepOverride > 1e-6)
                    ? std::max(config.evalStepOverride, totalDur / 16.0)
                    : input.scenario.step;
                MotionOcc::NativeMotionInput degInput;
                QString degErr;
                if (prepareTrialMotionInput(degDoc, config.scenarioId, degStep, preparedBaseline, degInput, degErr))
                {
                    MotionOcc::RigidResult degRes;
                    if (MotionOcc::solveNativeMotion(degInput, degRes, degErr) == MotionOcc::SolveStatus::Completed
                        && !degRes.frames.empty())
                    {
                        bool degRot = m.actuatorIsRotational;
                        double degPow = 0.0, degStr = 0.0;
                        evaluateActuatorChannels(degDoc, degRes, config.actuatorCollection, config.primaryActuatorId,
                                                 degRot, m.peakEffortDegraded, degPow, degStr);
                        m.peakPowerW = std::max(m.peakPowerW, degPow);
                        m.usedStroke = std::max(m.usedStroke, degStr);
                    }
                }
            }
        }
        else
        {
            // 纯频域减振/隔振优化模式：免除瞬态时程积分，直接进入工作点切空间线性化与频响求解
            m.completedStrokeFraction = 1.0;
            m.feasible = true;
            m.minTransmissionDeg = 90.0;
            m.meanTransmissionDeg = 90.0;
            m.minSingularValue = 1.0;
        }

        // 3b. 频域强迫振动响应与减振/隔振传递特性评价
        bool hasUnstableVibrationMode = false;
        if (config.enableVibrationIsolation)
        {
            QVector<MotionOcc::LinearizationChannelSpec> allIn, allOut;
            MotionOcc::MotionLinearizationEngine::discoverChannels(input.document, allIn, allOut);
            if (allIn.isEmpty() || allOut.isEmpty())
            {
                m.feasible = false;
                m.statusNote = QStringLiteral("频域减振优化缺少可用的激励输入或响应输出通道。");
                m.objective = 5.0e6;
                return m;
            }

            MotionOcc::LinearizationConfig linCfg;
            linCfg.operatingPointMode = static_cast<MotionOcc::LinearizationOperatingPointMode>(
                std::clamp(config.vibOperatingPointMode, 0, 2));
            linCfg.operatingTimeSec = std::max(0.0, config.vibOperatingTimeSec);

            int pickedIn = -1;
            for (int i = 0; i < allIn.size(); ++i)
            {
                if (!config.vibInputChannelKey.isEmpty() && allIn[i].key == config.vibInputChannelKey)
                {
                    pickedIn = i;
                    break;
                }
                if (pickedIn < 0 && allIn[i].defaultSelected)
                    pickedIn = i;
            }
            if (pickedIn < 0)
                pickedIn = 0;
            linCfg.selectedInputs.push_back(allIn[pickedIn]);

            int pickedOut = -1;
            for (int i = 0; i < allOut.size(); ++i)
            {
                if (!config.vibOutputChannelKey.isEmpty() && allOut[i].key == config.vibOutputChannelKey)
                {
                    pickedOut = i;
                    break;
                }
                if (pickedOut < 0 && allOut[i].defaultSelected)
                    pickedOut = i;
            }
            if (pickedOut < 0)
                pickedOut = 0;
            linCfg.selectedOutputs.push_back(allOut[pickedOut]);

            MotionOcc::LinearizedStateSpaceResult ssRes;
            QString linErr;
            if (!MotionOcc::MotionLinearizationEngine::compute(
                    input, linCfg, ssRes, linErr, needTransientSolve ? &res : nullptr)
                || !ssRes.valid)
            {
                m.feasible = false;
                m.statusNote = linErr.isEmpty() ? QStringLiteral("工作点切空间线性化失败") : linErr;
                m.objective = 5.0e6;
                return m;
            }

            double firstFn = 0.0;
            double minSepPct = 100.0;
            for (const auto& em : ssRes.modes)
            {
                if (em.stabilityStatus == QLatin1String("发散"))
                    hasUnstableVibrationMode = true;
                if (em.undampedFreqHz > 1.0e-2)
                {
                    if (firstFn <= 0.0 || em.undampedFreqHz < firstFn)
                        firstFn = em.undampedFreqHz;
                    if (config.targetExcitationFreqHz > 1.0e-3)
                    {
                        const double sep = std::abs(em.undampedFreqHz - config.targetExcitationFreqHz)
                                         / config.targetExcitationFreqHz * 100.0;
                        minSepPct = std::min(minSepPct, sep);
                    }
                }
            }
            m.vibFirstNaturalFreqHz = firstFn;
            m.vibMinFreqSeparationPct = minSepPct;

            const double bandMin = std::max(1.0e-3, config.vibFreqMinHz);
            const double bandMax = std::max(bandMin * 1.01, config.vibFreqMaxHz);

            MotionOcc::FrequencyResponseConfig frfCfg;
            frfCfg.freqMinHz = std::min(0.5, bandMin * 0.5);
            frfCfg.freqMaxHz = bandMax;
            frfCfg.numPoints = std::clamp(config.vibFreqPoints, 32, 1200);
            frfCfg.logScale = true;
            frfCfg.adaptiveResonanceGrid = true;
            frfCfg.excitationAmplitude = 1.0;

            MotionOcc::FrequencyResponseResult frfRes;
            QString frfErr;
            if (!MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(ssRes, frfCfg, frfRes, frfErr)
                || !frfRes.valid || frfRes.frequenciesHz.empty())
            {
                m.feasible = false;
                m.statusNote = frfErr.isEmpty() ? QStringLiteral("频域传递函数求解失败") : frfErr;
                m.objective = 5.0e6;
                return m;
            }

            const std::size_t nFreq = frfRes.frequenciesHz.size();
            m.vibFreqSeriesHz = frfRes.frequenciesHz;
            m.vibMagDbSeries.resize(nFreq);

            double bandPeakLin = 0.0;
            double bandPeakFreq = bandMin;
            double bandIntSq = 0.0;
            double bandAccSpan = 0.0;
            bool anyInBand = false;

            for (std::size_t k = 0; k < nFreq; ++k)
            {
                const double f = frfRes.frequenciesHz[k];
                const double mag = std::abs(frfRes.H[k](0, 0));
                m.vibMagDbSeries[k] = 20.0 * std::log10(std::max(1.0e-12, mag));

                if (f >= bandMin - 1.0e-9 && f <= bandMax + 1.0e-9)
                {
                    anyInBand = true;
                    if (mag > bandPeakLin)
                    {
                        bandPeakLin = mag;
                        bandPeakFreq = f;
                    }
                    if (k > 0 && frfRes.frequenciesHz[k - 1] >= bandMin - 1.0e-9)
                    {
                        const double magPrev = std::abs(frfRes.H[k - 1](0, 0));
                        const double df = std::max(0.0, f - frfRes.frequenciesHz[k - 1]);
                        bandIntSq += 0.5 * (magPrev * magPrev + mag * mag) * df;
                        bandAccSpan += df;
                    }
                }
            }
            if (!anyInBand && !frfRes.channelMetrics.isEmpty())
            {
                bandPeakLin = frfRes.channelMetrics.front().peakGainLinear;
                bandPeakFreq = frfRes.channelMetrics.front().peakFreqHz;
            }

            m.hasVibrationMetrics = true;
            m.vibBandPeakGainLinear = std::max(0.0, bandPeakLin);
            m.vibBandPeakGainDb = 20.0 * std::log10(std::max(1.0e-12, m.vibBandPeakGainLinear));
            const double rmsLin = (bandAccSpan > 1.0e-9) ? std::sqrt(bandIntSq / bandAccSpan) : m.vibBandPeakGainLinear;
            m.vibBandRmsGainDb = 20.0 * std::log10(std::max(1.0e-12, rmsLin));
            m.vibPeakFreqHz = bandPeakFreq;
        }

        m.governingPeakEffort = std::max(m.peakEffortNormal, m.peakEffortDegraded);
        m.effortMarginPct = (config.ratedEffort > 1e-9)
            ? (1.0 - m.governingPeakEffort / config.ratedEffort) * 100.0
            : 100.0;
        m.powerMarginPct = (config.ratedPowerW > 1e-9)
            ? (1.0 - m.peakPowerW / config.ratedPowerW) * 100.0
            : 100.0;
        m.strokeMarginPct = (config.maxStrokeLimit > 1e-9)
            ? (1.0 - m.usedStroke / config.maxStrokeLimit) * 100.0
            : 100.0;

        // 4. 综合目标函数与不等式约束外点罚函数合成
        double obj = 0.0;
        double pen = 0.0;
        bool allSatisfied = m.feasible;

        if (!m.feasible)
            pen += (1.0 - m.completedStrokeFraction) * 2.5e5 + 1.0e4;

        if (config.enableTrajectoryFit && !config.targetTrajectory.isEmpty())
        {
            obj += config.weightTrajectory * (m.trajectoryPosRmseMm * m.trajectoryPosRmseMm);
            if (config.matchOrientation)
                obj += 0.5 * config.weightTrajectory * (m.trajectoryRotRmseDeg * m.trajectoryRotRmseDeg);

            if (m.trajectoryPosRmseMm > config.maxAllowedPosRmseMm)
            {
                const double ex = m.trajectoryPosRmseMm - config.maxAllowedPosRmseMm;
                pen += 12.0 * ex * ex;
                allSatisfied = false;
            }
            if (config.matchOrientation && m.trajectoryRotRmseDeg > config.maxAllowedRotRmseDeg)
            {
                const double ex = m.trajectoryRotRmseDeg - config.maxAllowedRotRmseDeg;
                pen += 8.0 * ex * ex;
                allSatisfied = false;
            }
        }

        if (config.enableTransmissionCheck)
        {
            // 最大化最小传动角（理想 90°，越远离 0° 死点越好）并抬升从动雅可比最小奇异值
            const double gammaShortfall = std::max(0.0, 65.0 - m.minTransmissionDeg);
            obj += config.weightTransmission * 0.08 * gammaShortfall * gammaShortfall;

            if (m.minTransmissionDeg < config.minAllowedTransmissionDeg)
            {
                const double dg = config.minAllowedTransmissionDeg - m.minTransmissionDeg;
                pen += 28.0 * dg * dg;
                allSatisfied = false;
            }
            if (m.minSingularValue < config.minAllowedSingularValue)
            {
                const double ds = (config.minAllowedSingularValue - m.minSingularValue) / std::max(0.02, config.minAllowedSingularValue);
                pen += 180.0 * ds * ds;
                allSatisfied = false;
            }
        }

        if (config.enableActuatorCapability)
        {
            if (config.ratedEffort > 1e-9)
                obj += config.weightActuatorLoad * 8.0 * (m.governingPeakEffort / config.ratedEffort);

            if (m.effortMarginPct < config.minEffortMarginPct)
            {
                const double de = config.minEffortMarginPct - m.effortMarginPct;
                pen += 4.5 * de * de;
                allSatisfied = false;
            }
            if (m.powerMarginPct < config.minPowerMarginPct)
            {
                const double dp = config.minPowerMarginPct - m.powerMarginPct;
                pen += 2.5 * dp * dp;
                allSatisfied = false;
            }
            if (m.strokeMarginPct < config.minStrokeMarginPct)
            {
                const double dst = config.minStrokeMarginPct - m.strokeMarginPct;
                pen += 3.0 * dst * dst;
                allSatisfied = false;
            }
        }

        if (config.enableVibrationIsolation && m.hasVibrationMetrics)
        {
            if (hasUnstableVibrationMode)
            {
                pen += 5.0e4;
                allSatisfied = false;
            }

            // 平滑单调减振目标：同时压低考核频带峰值增益 (dB) 与频带 RMS 能量传递率
            const double shiftedPeakDb = std::max(0.0, m.vibBandPeakGainDb + 60.0);
            const double shiftedRmsDb = std::max(0.0, m.vibBandRmsGainDb + 60.0);
            obj += config.weightVibration * (0.20 * shiftedPeakDb + 0.08 * shiftedRmsDb + 4.0 * m.vibBandPeakGainLinear);

            if (m.vibBandPeakGainDb > config.maxAllowedPeakGainDb)
            {
                const double exDb = m.vibBandPeakGainDb - config.maxAllowedPeakGainDb;
                pen += 18.0 * exDb * exDb;
                allSatisfied = false;
            }
            if (config.targetExcitationFreqHz > 1.0e-3 && m.vibMinFreqSeparationPct < config.minFreqSeparationPct)
            {
                const double exSep = config.minFreqSeparationPct - m.vibMinFreqSeparationPct;
                pen += 10.0 * exSep * exSep;
                allSatisfied = false;
            }
        }

        m.penalty = pen;
        m.objective = obj + pen;
        m.constraintsSatisfied = allSatisfied;
        m.statusNote = allSatisfied ? QStringLiteral("满足全部约束")
                     : (m.feasible ? QStringLiteral("越界惩罚（死点/轨迹/能力/隔振峰值待改善）")
                                   : QStringLiteral("机构卡死或求解中断"));

        if (outSolvedResult)
            *outSolvedResult = std::move(res);
        return m;
    }

    std::vector<Eigen::VectorXd> MotionDesignOptimizer::generateDoeSamples(
        const std::vector<MotionDesignVariable>& activeVars,
        DoeSamplingMethod method,
        int requestedSamples,
        int randomSeed)
    {
        const int n = static_cast<int>(activeVars.size());
        if (n <= 0)
            return {};

        Eigen::VectorXd lb(n), ub(n), x0(n);
        for (int i = 0; i < n; ++i)
        {
            lb(i) = activeVars[static_cast<std::size_t>(i)].lowerBound;
            ub(i) = activeVars[static_cast<std::size_t>(i)].upperBound;
            x0(i) = std::clamp(activeVars[static_cast<std::size_t>(i)].initialValue, lb(i), ub(i));
        }

        const auto engineMethod = (method == DoeSamplingMethod::OrthogonalArray)
            ? motion::utils::DoeMethod::OrthogonalArray
            : motion::utils::DoeMethod::LatinHypercube;
        return motion::utils::GenerateDoeSamples(lb, ub, x0, engineMethod, requestedSamples, randomSeed);
    }

    MotionDoeResult MotionDesignOptimizer::runDoeStudy(
        const MotionOcc::NativeMotionDocument& baselineDoc,
        const std::vector<MotionDesignVariable>& vars,
        const MotionPerformanceConfig& config,
        const MotionOcc::NativeMotionInput* preparedBaseline,
        const OptimizationCallbacks& callbacks)
    {
        MotionDoeResult out;
        out.method = config.doeMethod;

        std::vector<MotionDesignVariable> activeVars;
        for (const auto& v : vars)
        {
            if (v.enabled)
                activeVars.push_back(v);
        }
        if (activeVars.empty())
            return out;

        const auto samplePts = generateDoeSamples(activeVars, config.doeMethod, config.doeSampleCount, config.randomSeed);
        const int total = static_cast<int>(samplePts.size());
        double bestObj = std::numeric_limits<double>::infinity();

        MotionPerformanceConfig fastCfg = config;
        if (fastCfg.evalStepOverride <= 0.0)
            fastCfg.evalStepOverride = 0.025;

        for (int i = 0; i < total; ++i)
        {
            if (callbacks.stopRequested && callbacks.stopRequested())
                break;
            if (callbacks.progress)
                callbacks.progress(i + 1, total, QStringLiteral("试验设计采样 %1/%2").arg(i + 1).arg(total));

            MotionDoeSampleRow row;
            row.sampleIndex = i + 1;
            row.parameters = samplePts[static_cast<std::size_t>(i)];
            row.metrics = evaluateCandidate(baselineDoc, activeVars, row.parameters, fastCfg, preparedBaseline);
            if (row.metrics.objective < bestObj)
            {
                bestObj = row.metrics.objective;
                out.bestSampleIndex = i;
            }
            out.rows.push_back(std::move(row));
        }
        return out;
    }

    std::vector<MotionSensitivityEntry> MotionDesignOptimizer::runSensitivityAnalysis(
        const MotionOcc::NativeMotionDocument& baselineDoc,
        const std::vector<MotionDesignVariable>& vars,
        const MotionPerformanceConfig& config,
        const MotionOcc::NativeMotionInput* preparedBaseline,
        const OptimizationCallbacks& callbacks)
    {
        std::vector<MotionSensitivityEntry> entries;
        std::vector<MotionDesignVariable> activeVars;
        for (const auto& v : vars)
        {
            if (v.enabled)
                activeVars.push_back(v);
        }
        const int n = static_cast<int>(activeVars.size());
        if (n <= 0)
            return entries;

        Eigen::VectorXd x0(n), lb(n), ub(n);
        for (int i = 0; i < n; ++i)
        {
            lb(i) = activeVars[static_cast<std::size_t>(i)].lowerBound;
            ub(i) = activeVars[static_cast<std::size_t>(i)].upperBound;
            x0(i) = std::clamp(activeVars[static_cast<std::size_t>(i)].initialValue, lb(i), ub(i));
        }

        MotionPerformanceConfig fastCfg = config;
        if (fastCfg.evalStepOverride <= 0.0)
            fastCfg.evalStepOverride = 0.025;

        const MotionEvaluationMetrics m0 = evaluateCandidate(baselineDoc, activeVars, x0, fastCfg, preparedBaseline);

        for (int i = 0; i < n; ++i)
        {
            if (callbacks.stopRequested && callbacks.stopRequested())
                break;
            if (callbacks.progress)
                callbacks.progress(i + 1, n, QStringLiteral("灵敏度差分 %1/%2").arg(i + 1).arg(n));

            const auto& spec = activeVars[static_cast<std::size_t>(i)];
            const double span = std::max(1e-3, ub(i) - lb(i));
            const double h = std::max(1e-4, config.sensitivityPerturbRatio * span);

            Eigen::VectorXd xp = x0, xm = x0;
            xp(i) = std::min(ub(i), x0(i) + h);
            xm(i) = std::max(lb(i), x0(i) - h);
            const double dh = xp(i) - xm(i);

            MotionSensitivityEntry se;
            se.variableId = spec.id;
            se.variableName = spec.name;
            se.unit = spec.unit;
            se.baseValue = x0(i);

            if (dh > 1e-9)
            {
                const MotionEvaluationMetrics mp = evaluateCandidate(baselineDoc, activeVars, xp, fastCfg, preparedBaseline);
                const MotionEvaluationMetrics mm = evaluateCandidate(baselineDoc, activeVars, xm, fastCfg, preparedBaseline);
                if (mp.feasible && mm.feasible)
                {
                    se.normalizedObjectiveGrad = (mp.objective - mm.objective) / dh * span;
                    se.normalizedTransmissionGrad = (mp.minTransmissionDeg - mm.minTransmissionDeg) / dh * span;
                    se.normalizedTrajectoryGrad = (mp.trajectoryPosRmseMm - mm.trajectoryPosRmseMm) / dh * span;
                    se.normalizedEffortGrad = (mp.governingPeakEffort - mm.governingPeakEffort) / dh * span;
                    se.normalizedVibrationGrad = (mp.vibBandPeakGainDb - mm.vibBandPeakGainDb) / dh * span;
                }
                else if (mp.feasible)
                {
                    const double dhp = std::max(1e-9, xp(i) - x0(i));
                    se.normalizedObjectiveGrad = (mp.objective - m0.objective) / dhp * span;
                    se.normalizedTransmissionGrad = (mp.minTransmissionDeg - m0.minTransmissionDeg) / dhp * span;
                    se.normalizedTrajectoryGrad = (mp.trajectoryPosRmseMm - m0.trajectoryPosRmseMm) / dhp * span;
                    se.normalizedEffortGrad = (mp.governingPeakEffort - m0.governingPeakEffort) / dhp * span;
                    se.normalizedVibrationGrad = (mp.vibBandPeakGainDb - m0.vibBandPeakGainDb) / dhp * span;
                }
                else if (mm.feasible)
                {
                    const double dhm = std::max(1e-9, x0(i) - xm(i));
                    se.normalizedObjectiveGrad = (m0.objective - mm.objective) / dhm * span;
                    se.normalizedTransmissionGrad = (m0.minTransmissionDeg - mm.minTransmissionDeg) / dhm * span;
                    se.normalizedTrajectoryGrad = (m0.trajectoryPosRmseMm - mm.trajectoryPosRmseMm) / dhm * span;
                    se.normalizedEffortGrad = (m0.governingPeakEffort - mm.governingPeakEffort) / dhm * span;
                    se.normalizedVibrationGrad = (m0.vibBandPeakGainDb - mm.vibBandPeakGainDb) / dhm * span;
                }
            }
            entries.push_back(se);
        }

        double maxAbsGrad = 0.0;
        for (const auto& se : entries)
            maxAbsGrad = std::max(maxAbsGrad, std::abs(se.normalizedObjectiveGrad));
        if (maxAbsGrad > 1e-12)
        {
            for (auto& se : entries)
                se.contributionPercent = (se.normalizedObjectiveGrad / maxAbsGrad) * 100.0;
        }

        std::sort(entries.begin(), entries.end(), [](const MotionSensitivityEntry& a, const MotionSensitivityEntry& b) {
            return std::abs(a.contributionPercent) > std::abs(b.contributionPercent);
        });
        return entries;
    }

    MotionOptimizationResult MotionDesignOptimizer::runOptimization(
        const MotionOcc::NativeMotionDocument& baselineDoc,
        std::vector<MotionDesignVariable>& inOutVars,
        const MotionPerformanceConfig& config,
        const MotionOcc::NativeMotionInput* preparedBaseline,
        const OptimizationCallbacks& callbacks)
    {
        MotionOptimizationResult result;

        std::vector<std::size_t> activeIdx;
        std::vector<MotionDesignVariable> activeVars;
        for (std::size_t i = 0; i < inOutVars.size(); ++i)
        {
            if (inOutVars[i].enabled)
            {
                activeIdx.push_back(i);
                activeVars.push_back(inOutVars[i]);
            }
        }
        const int n = static_cast<int>(activeVars.size());
        if (n <= 0)
        {
            result.summaryText = QStringLiteral("未启用任何设计变量，请先勾选至少 1 个活跃设计变量。");
            return result;
        }

        Eigen::VectorXd x0(n), lb(n), ub(n);
        for (int i = 0; i < n; ++i)
        {
            lb(i) = activeVars[static_cast<std::size_t>(i)].lowerBound;
            ub(i) = activeVars[static_cast<std::size_t>(i)].upperBound;
            if (ub(i) < lb(i))
                std::swap(lb(i), ub(i));
            x0(i) = std::clamp(activeVars[static_cast<std::size_t>(i)].initialValue, lb(i), ub(i));
        }

        auto clampVec = [&](const Eigen::VectorXd& v) -> Eigen::VectorXd {
            return v.cwiseMax(lb).cwiseMin(ub);
        };

        // 1. 先按全精度评估初始基准模型
        MotionPerformanceConfig fullCfg = config;
        fullCfg.evalStepOverride = 0.0;
        result.initialParameters = x0;
        result.initialMetrics = evaluateCandidate(baselineDoc, activeVars, x0, fullCfg, preparedBaseline);

        MotionPerformanceConfig fastCfg = config;
        if (fastCfg.evalStepOverride <= 0.0)
            fastCfg.evalStepOverride = 0.025;

        int evalCount = 1;
        std::map<std::vector<long long>, MotionEvaluationMetrics> fastEvalCache;
        auto makeCacheKey = [&](const Eigen::VectorXd& pt) {
            std::vector<long long> key(static_cast<std::size_t>(pt.size()));
            for (Eigen::Index k = 0; k < pt.size(); ++k)
                key[static_cast<std::size_t>(k)] = std::llround(pt(k) * 1.0e5);
            return key;
        };
        auto evalFast = [&](const Eigen::VectorXd& cand) -> MotionEvaluationMetrics {
            const Eigen::VectorXd clamped = clampVec(cand);
            const auto key = makeCacheKey(clamped);
            const auto it = fastEvalCache.find(key);
            if (it != fastEvalCache.end())
                return it->second;
            ++evalCount;
            MotionEvaluationMetrics m = evaluateCandidate(baselineDoc, activeVars, clamped, fastCfg, preparedBaseline);
            fastEvalCache.emplace(key, m);
            return m;
        };

        // 2. 灵敏度分析（龙卷风图）
        result.sensitivities = runSensitivityAnalysis(baselineDoc, activeVars, fastCfg, preparedBaseline);
        evalCount += 2 * n;

        // 3. 可选拉丁超立方 DOE 预探（避免死点局部陷阱）
        const MotionEvaluationMetrics initFastM = evalFast(x0);
        Eigen::VectorXd xStart = x0;
        MotionEvaluationMetrics startFastMetrics = initFastM;
        if (config.warmStartFromDoe)
        {
            MotionPerformanceConfig warmDoeCfg = fastCfg;
            warmDoeCfg.doeSampleCount = std::clamp(config.doeSampleCount, 8, 24);
            result.doe = runDoeStudy(baselineDoc, activeVars, warmDoeCfg, preparedBaseline);
            evalCount += static_cast<int>(result.doe.rows.size());
            if (result.doe.bestSampleIndex >= 0
                && result.doe.bestSampleIndex < static_cast<int>(result.doe.rows.size()))
            {
                const auto& bestDoe = result.doe.rows[static_cast<std::size_t>(result.doe.bestSampleIndex)];
                if (bestDoe.metrics.objective < startFastMetrics.objective)
                {
                    xStart = bestDoe.parameters;
                    startFastMetrics = bestDoe.metrics;
                }
            }
        }

        auto recordIter = [&](int iterIdx, const Eigen::VectorXd& pt, const MotionEvaluationMetrics& m) {
            MotionOptimizationIteration it;
            it.iteration = iterIdx;
            it.evaluationCount = evalCount;
            it.objectiveValue = m.objective;
            it.minTransmissionDeg = m.minTransmissionDeg;
            it.minSingularValue = m.minSingularValue;
            it.trajectoryPosRmseMm = m.trajectoryPosRmseMm;
            it.governingPeakEffort = m.governingPeakEffort;
            it.effortMarginPct = m.effortMarginPct;
            it.vibBandPeakGainDb = m.vibBandPeakGainDb;
            it.constraintsSatisfied = m.constraintsSatisfied;
            it.parameters = pt;
            result.history.push_back(it);
            if (callbacks.onIteration)
                callbacks.onIteration(it);
        };

        // 记录第 0 步（初始点），确保收敛曲线完整体现从初始设计到最优设计的全过程下降轨迹
        recordIter(0, x0, initFastM);

        Eigen::VectorXd bestX = xStart;
        MotionEvaluationMetrics bestFastM = startFastMetrics;
        if ((xStart - x0).norm() > 1e-9)
            recordIter(1, xStart, startFastMetrics);

        const int iterOffset = static_cast<int>(result.history.size());
        const int maxIter = std::max(5, config.maxIterations);

        auto evalObjectiveCached = [&](const Eigen::VectorXd& pt) -> double {
            const MotionEvaluationMetrics m = evalFast(pt);
            if (m.objective < bestFastM.objective)
            {
                bestFastM = m;
                bestX = clampVec(pt);
            }
            return m.objective;
        };

        if (config.algorithm == OptimizationAlgorithm::PowellDirection)
        {
            const auto optRes = motion::utils::SolveBoundedPowell(
                bestX, bestFastM.objective, lb, ub, maxIter, config.functionTolerance,
                evalObjectiveCached,
                callbacks.stopRequested,
                [&](int iter, const Eigen::VectorXd& curBestX, double) {
                    if (callbacks.progress)
                        callbacks.progress(iter + 1, maxIter, QStringLiteral("Powell 方向寻优 %1/%2").arg(iter + 1).arg(maxIter));
                    bestX = curBestX;
                    recordIter(iterOffset + iter, bestX, bestFastM);
                });
            result.converged = optRes.converged;
            bestX = optRes.bestX;
        }
        else
        {
            const auto optRes = motion::utils::SolveBoundedNelderMead(
                bestX, bestFastM.objective, lb, ub, maxIter, config.functionTolerance,
                evalObjectiveCached,
                callbacks.stopRequested,
                [&](int iter, const Eigen::VectorXd& curBestX, double) -> bool {
                    if (callbacks.progress)
                        callbacks.progress(iter + 1, maxIter, QStringLiteral("Nelder-Mead 单纯形迭代 %1/%2").arg(iter + 1).arg(maxIter));
                    bestX = curBestX;
                    recordIter(iterOffset + iter, bestX, bestFastM);
                    if (iter >= 8 && bestFastM.constraintsSatisfied
                        && !config.enableVibrationIsolation
                        && (!config.enableTrajectoryFit || bestFastM.trajectoryPosRmseMm <= 0.40 * std::max(1.0, config.maxAllowedPosRmseMm))
                        && result.history.size() >= 6)
                    {
                        const double oldObj = result.history[result.history.size() - 6].objectiveValue;
                        if (std::abs(oldObj - bestFastM.objective) < 0.35)
                            return true;
                    }
                    return false;
                });
            result.converged = optRes.converged;
            bestX = optRes.bestX;
        }

        // 4. 在最优解处执行一次原始步长全精度验证评估
        MotionEvaluationMetrics finalFullM = evaluateCandidate(baselineDoc, activeVars, bestX, fullCfg, preparedBaseline);
        ++evalCount;
        if (finalFullM.objective > result.initialMetrics.objective)
        {
            bestX = x0;
            finalFullM = result.initialMetrics;
        }

        for (int i = 0; i < n; ++i)
        {
            auto& origVar = inOutVars[activeIdx[static_cast<std::size_t>(i)]];
            origVar.optimalValue = bestX(i);
            origVar.hasOptimal = true;
        }

        result.success = finalFullM.feasible;
        result.totalEvaluations = evalCount;
        result.bestParameters = bestX;
        result.bestMetrics = std::move(finalFullM);
        if (config.enableVibrationIsolation && result.bestMetrics.hasVibrationMetrics)
        {
            result.summaryText = QStringLiteral(
                "评估 %1 次 | 目标 J: %2 → %3 | 频带峰值传递增益: %4 → %5 dB (共振峰 %6 Hz, 一阶固有频率 %7 Hz)")
                .arg(result.totalEvaluations)
                .arg(result.initialMetrics.objective, 0, 'f', 2)
                .arg(result.bestMetrics.objective, 0, 'f', 2)
                .arg(result.initialMetrics.vibBandPeakGainDb, 0, 'f', 2)
                .arg(result.bestMetrics.vibBandPeakGainDb, 0, 'f', 2)
                .arg(result.bestMetrics.vibPeakFreqHz, 0, 'f', 2)
                .arg(result.bestMetrics.vibFirstNaturalFreqHz, 0, 'f', 2);
        }
        else
        {
            result.summaryText = QStringLiteral(
                "评估 %1 次 | 目标 J: %2 → %3 | 最小传动角: %4° → %5° | 轨迹误差: %6 → %7 mm | 峰值载荷余量: %8%")
                .arg(result.totalEvaluations)
                .arg(result.initialMetrics.objective, 0, 'f', 2)
                .arg(result.bestMetrics.objective, 0, 'f', 2)
                .arg(result.initialMetrics.minTransmissionDeg, 0, 'f', 1)
                .arg(result.bestMetrics.minTransmissionDeg, 0, 'f', 1)
                .arg(result.initialMetrics.trajectoryPosRmseMm, 0, 'f', 2)
                .arg(result.bestMetrics.trajectoryPosRmseMm, 0, 'f', 2)
                .arg(result.bestMetrics.effortMarginPct, 0, 'f', 1);
        }
        return result;
    }

    bool MotionDesignOptimizer::exportOptimizationReportCsv(
        const QString& filePath,
        const std::vector<MotionDesignVariable>& vars,
        const MotionPerformanceConfig& config,
        const MotionOptimizationResult& result,
        QString& error)
    {
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            error = QStringLiteral("无法写入优化报告文件：%1").arg(filePath);
            return false;
        }
        f.write("\xEF\xBB\xBF");
        QTextStream ts(&f);
        ts.setCodec("UTF-8");

        ts << QStringLiteral("# MxSim.Motion 空间机构参数化 DOE、灵敏度与非线性寻优分析报告\n");
        ts << QStringLiteral("指标项,初始设计,最优设计,许用约束阈值,单位\n");
        ts << QStringLiteral("综合目标函数 J,%1,%2,--,--\n")
              .arg(result.initialMetrics.objective, 0, 'f', 4)
              .arg(result.bestMetrics.objective, 0, 'f', 4);
        ts << QStringLiteral("全行程最小空间传动角,%1,%2,>= %3,deg\n")
              .arg(result.initialMetrics.minTransmissionDeg, 0, 'f', 3)
              .arg(result.bestMetrics.minTransmissionDeg, 0, 'f', 3)
              .arg(config.minAllowedTransmissionDeg, 0, 'f', 2);
        ts << QStringLiteral("从动约束雅可比最小奇异值,%1,%2,>= %3,--\n")
              .arg(result.initialMetrics.minSingularValue, 0, 'f', 4)
              .arg(result.bestMetrics.minSingularValue, 0, 'f', 4)
              .arg(config.minAllowedSingularValue, 0, 'f', 3);
        ts << QStringLiteral("三维轨迹位置拟合误差 RMSE,%1,%2,<= %3,mm\n")
              .arg(result.initialMetrics.trajectoryPosRmseMm, 0, 'f', 4)
              .arg(result.bestMetrics.trajectoryPosRmseMm, 0, 'f', 4)
              .arg(config.maxAllowedPosRmseMm, 0, 'f', 2);
        const QString effUnit = result.bestMetrics.actuatorIsRotational ? QStringLiteral("N·m") : QStringLiteral("N");
        ts << QStringLiteral("控制工况峰值作动载荷,%1,%2,<= %3,%4\n")
              .arg(result.initialMetrics.governingPeakEffort, 0, 'f', 3)
              .arg(result.bestMetrics.governingPeakEffort, 0, 'f', 3)
              .arg(config.ratedEffort, 0, 'f', 2)
              .arg(effUnit);
        ts << QStringLiteral("作动载荷剩余能力裕度,%1,%2,>= %3,%\n")
              .arg(result.initialMetrics.effortMarginPct, 0, 'f', 2)
              .arg(result.bestMetrics.effortMarginPct, 0, 'f', 2)
              .arg(config.minEffortMarginPct, 0, 'f', 1);
        ts << QStringLiteral("峰值功率剩余裕度,%1,%2,>= %3,%\n")
              .arg(result.initialMetrics.powerMarginPct, 0, 'f', 2)
              .arg(result.bestMetrics.powerMarginPct, 0, 'f', 2)
              .arg(config.minPowerMarginPct, 0, 'f', 1);
        ts << QStringLiteral("行程储备裕度,%1,%2,>= %3,%\n")
              .arg(result.initialMetrics.strokeMarginPct, 0, 'f', 2)
              .arg(result.bestMetrics.strokeMarginPct, 0, 'f', 2)
              .arg(config.minStrokeMarginPct, 0, 'f', 1);
        if (config.enableVibrationIsolation || result.bestMetrics.hasVibrationMetrics)
        {
            ts << QStringLiteral("考核频带峰值传递增益,%1,%2,<= %3,dB\n")
                  .arg(result.initialMetrics.vibBandPeakGainDb, 0, 'f', 3)
                  .arg(result.bestMetrics.vibBandPeakGainDb, 0, 'f', 3)
                  .arg(config.maxAllowedPeakGainDb, 0, 'f', 2);
            ts << QStringLiteral("考核频带峰值频率,%1,%2,[%3..%4],Hz\n")
                  .arg(result.initialMetrics.vibPeakFreqHz, 0, 'f', 3)
                  .arg(result.bestMetrics.vibPeakFreqHz, 0, 'f', 3)
                  .arg(config.vibFreqMinHz, 0, 'f', 1)
                  .arg(config.vibFreqMaxHz, 0, 'f', 1);
            ts << QStringLiteral("一阶振荡固有频率,%1,%2,--,Hz\n")
                  .arg(result.initialMetrics.vibFirstNaturalFreqHz, 0, 'f', 3)
                  .arg(result.bestMetrics.vibFirstNaturalFreqHz, 0, 'f', 3);
            if (config.targetExcitationFreqHz > 1.0e-3)
            {
                ts << QStringLiteral("主激励频率避频裕度,%1,%2,>= %3,%\n")
                      .arg(result.initialMetrics.vibMinFreqSeparationPct, 0, 'f', 2)
                      .arg(result.bestMetrics.vibMinFreqSeparationPct, 0, 'f', 2)
                      .arg(config.minFreqSeparationPct, 0, 'f', 1);
            }
        }
        ts << QLatin1Char('\n');

        ts << QStringLiteral("[设计变量对比]\n");
        ts << QStringLiteral("编号,变量名称,绑定集合,实体ID,字段路径,下限,初始值,最优值,上限,单位,启用\n");
        for (const auto& v : vars)
        {
            ts << v.id << QLatin1Char(',')
               << v.name << QLatin1Char(',')
               << v.collection << QLatin1Char(',')
               << v.entityId << QLatin1Char(',')
               << v.fieldPath << QLatin1Char(',')
               << QString::number(v.lowerBound, 'f', 4) << QLatin1Char(',')
               << QString::number(v.initialValue, 'f', 4) << QLatin1Char(',')
               << QString::number(v.hasOptimal ? v.optimalValue : v.initialValue, 'f', 4) << QLatin1Char(',')
               << QString::number(v.upperBound, 'f', 4) << QLatin1Char(',')
               << v.unit << QLatin1Char(',')
               << (v.enabled ? 1 : 0) << QLatin1Char('\n');
        }
        ts << QLatin1Char('\n');

        if (!result.sensitivities.empty())
        {
            ts << QStringLiteral("[归一化参数灵敏度龙卷风排序]\n");
            ts << QStringLiteral("变量名称,基准值,目标梯度dJ,最小传动角灵敏度(deg),轨迹RMSE灵敏度(mm),峰值载荷灵敏度,频带峰值增益灵敏度(dB),归一化贡献率(%)\n");
            for (const auto& s : result.sensitivities)
            {
                ts << s.variableName << QLatin1Char(',')
                   << QString::number(s.baseValue, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.normalizedObjectiveGrad, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.normalizedTransmissionGrad, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.normalizedTrajectoryGrad, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.normalizedEffortGrad, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.normalizedVibrationGrad, 'f', 4) << QLatin1Char(',')
                   << QString::number(s.contributionPercent, 'f', 2) << QLatin1Char('\n');
            }
            ts << QLatin1Char('\n');
        }

        if (!result.doe.rows.empty())
        {
            ts << QStringLiteral("[DOE 试验设计采样结果]\n");
            ts << QStringLiteral("样本号,可行,目标函数J,最小传动角(deg),最小奇异值,轨迹RMSE(mm),峰值载荷,载荷余量(%)\n");
            for (const auto& r : result.doe.rows)
            {
                ts << r.sampleIndex << QLatin1Char(',')
                   << (r.metrics.feasible ? 1 : 0) << QLatin1Char(',')
                   << QString::number(r.metrics.objective, 'f', 4) << QLatin1Char(',')
                   << QString::number(r.metrics.minTransmissionDeg, 'f', 3) << QLatin1Char(',')
                   << QString::number(r.metrics.minSingularValue, 'f', 4) << QLatin1Char(',')
                   << QString::number(r.metrics.trajectoryPosRmseMm, 'f', 4) << QLatin1Char(',')
                   << QString::number(r.metrics.governingPeakEffort, 'f', 3) << QLatin1Char(',')
                   << QString::number(r.metrics.effortMarginPct, 'f', 2) << QLatin1Char('\n');
            }
            ts << QLatin1Char('\n');
        }

        if (!result.history.empty())
        {
            ts << QStringLiteral("[寻优迭代收敛历程]\n");
            ts << QStringLiteral("迭代步,累计评估次数,目标函数J,最小传动角(deg),最小奇异值,轨迹RMSE(mm),载荷余量(%),满足约束\n");
            for (const auto& h : result.history)
            {
                ts << h.iteration << QLatin1Char(',')
                   << h.evaluationCount << QLatin1Char(',')
                   << QString::number(h.objectiveValue, 'f', 4) << QLatin1Char(',')
                   << QString::number(h.minTransmissionDeg, 'f', 3) << QLatin1Char(',')
                   << QString::number(h.minSingularValue, 'f', 4) << QLatin1Char(',')
                   << QString::number(h.trajectoryPosRmseMm, 'f', 4) << QLatin1Char(',')
                   << QString::number(h.effortMarginPct, 'f', 2) << QLatin1Char(',')
                   << (h.constraintsSatisfied ? 1 : 0) << QLatin1Char('\n');
            }
        }

        f.close();
        error.clear();
        return true;
    }

    bool MotionDesignOptimizer::writeOptimalParametersToModel(
        ModelData::mModelData* model,
        MotionModelRecord& rec,
        std::vector<MotionDesignVariable>& inOutVars,
        const MotionPerformanceConfig& config,
        const Eigen::VectorXd& optimalParams,
        MotionOptimizationSnapshot& outUndoSnapshot,
        QString& error)
    {
        if (model)
            syncRecordToDocument(model, rec);

        std::vector<MotionDesignVariable> activeVars;
        std::vector<std::size_t> activeIndices;
        for (std::size_t i = 0; i < inOutVars.size(); ++i)
        {
            if (inOutVars[i].enabled)
            {
                activeVars.push_back(inOutVars[i]);
                activeIndices.push_back(i);
            }
        }
        if (activeVars.empty() || optimalParams.size() < static_cast<Eigen::Index>(activeVars.size()))
        {
            error = QStringLiteral("无有效的最优参数向量可写回。");
            return false;
        }

        // 1. 生成可撤销完整模型快照
        outUndoSnapshot.modelId = model ? model->getModelDataID() : 0;
        outUndoSnapshot.documentBackup = rec.extDoc;
        outUndoSnapshot.variablesBackup = inOutVars;
        if (model)
            outUndoSnapshot.serializedStorePayload = MotionModelStore::instance().serializeModel(outUndoSnapshot.modelId);
        outUndoSnapshot.valid = true;

        // 2. 应用最优参数至副本并更新变量当前初始值
        MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
        applyVectorToDocument(updatedDoc, activeVars, optimalParams, rec.extDoc);
        for (std::size_t k = 0; k < activeIndices.size(); ++k)
        {
            auto& v = inOutVars[activeIndices[k]];
            v.optimalValue = optimalParams(static_cast<Eigen::Index>(k));
            v.initialValue = v.optimalValue;
            v.hasOptimal = true;
        }

        QJsonObject md = updatedDoc.root.value(QStringLiteral("motionData")).toObject();
        md.insert(QStringLiteral("designOptimization"), buildOptimizationJsonNode(inOutVars, config));
        updatedDoc.root.insert(QStringLiteral("motionData"), md);

        // 3. 重新装入多体数据仓库并同步最优工况求解结果，保证树节点、参数面板与动画曲线立即可用
        if (model)
        {
            QString warn;
            if (!loadDocumentIntoRecord(updatedDoc, model, rec, &warn))
            {
                error = warn.isEmpty() ? QStringLiteral("写回最优参数到模型管理器失败。") : warn;
                return false;
            }

            const int sid = resolveDefaultScenarioId(rec.extDoc, config.scenarioId);
            if (sid >= 0)
            {
                MotionOcc::NativeMotionInput solvedIn;
                QString prepErr;
                if (prepareBaseNativeMotion(model, rec, sid, solvedIn, prepErr))
                {
                    MotionOcc::RigidResult solvedRes;
                    QString solveErr;
                    if (MotionOcc::solveNativeMotion(solvedIn, solvedRes, solveErr) == MotionOcc::SolveStatus::Completed)
                    {
                        syncSolvedResultToScenario(model, rec, sid, solvedIn, solvedRes);
                        emit MotionWorkbenchSignals::instance()->solveFinishedSig(sid, true);
                    }
                }
            }
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(model->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
        }
        else
        {
            rec.extDoc = updatedDoc;
        }

        error.clear();
        return true;
    }

    bool MotionDesignOptimizer::restoreModelFromSnapshot(
        ModelData::mModelData* model,
        MotionModelRecord& rec,
        const MotionOptimizationSnapshot& snapshot,
        std::vector<MotionDesignVariable>& outVars,
        QString& error)
    {
        if (!snapshot.valid)
        {
            error = QStringLiteral("当前没有可恢复的写回前参数快照。");
            return false;
        }

        if (model && !snapshot.serializedStorePayload.isEmpty())
        {
            MotionModelStore::instance().deserializeModel(model->getModelDataID(), snapshot.serializedStorePayload);
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(model->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
        }
        else if (model)
        {
            QString warn;
            if (!loadDocumentIntoRecord(snapshot.documentBackup, model, rec, &warn))
            {
                error = warn;
                return false;
            }
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(model->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
        }
        else
        {
            rec.extDoc = snapshot.documentBackup;
        }

        outVars = snapshot.variablesBackup;
        error.clear();
        return true;
    }

    bool MotionDesignOptimizer::runHeadlessSelfTest(const QString& caseJsonPath,
                                                    const QString& outDir,
                                                    QString& outSummary)
    {
        MotionOcc::NativeMotionDocument doc;
        QString err;
        if (!MotionOcc::readNativeMotionDocument(caseJsonPath, doc, err))
        {
            outSummary = QStringLiteral("读取算例失败: %1").arg(err);
            return false;
        }

        std::vector<MotionDesignVariable> vars;
        MotionPerformanceConfig cfg;
        loadConfigFromDocument(doc, vars, cfg);
        if (vars.empty() || cfg.targetTrajectory.isEmpty())
        {
            outSummary = QStringLiteral("优化变量或目标轨迹为空");
            return false;
        }

        // 1. 验证正交试验表与拉丁超立方 DOE
        MotionPerformanceConfig oaCfg = cfg;
        oaCfg.doeMethod = DoeSamplingMethod::OrthogonalArray;
        oaCfg.doeSampleCount = 9;
        const MotionDoeResult oaRes = runDoeStudy(doc, vars, oaCfg);

        // 2. 验证灵敏度分析与有界 Nelder-Mead 多目标避死点轨迹寻优
        const MotionOptimizationResult optRes = runOptimization(doc, vars, cfg);

        QString csvErr;
        const QString csvPath = QDir(outDir).filePath(QStringLiteral("fowler_flap_opt_report.csv"));
        const bool csvOk = exportOptimizationReportCsv(csvPath, vars, cfg, optRes, csvErr)
                        && QFileInfo::exists(csvPath) && QFileInfo(csvPath).size() > 200;

        const bool oaOk = !oaRes.rows.empty();
        const bool sensOk = (optRes.sensitivities.size() == vars.size());
        const bool gammaImproved = (optRes.bestMetrics.minTransmissionDeg > optRes.initialMetrics.minTransmissionDeg + 15.0)
                                && (optRes.bestMetrics.minTransmissionDeg >= cfg.minAllowedTransmissionDeg - 1.0);
        const bool sigmaValid = std::isfinite(optRes.bestMetrics.minSingularValue) && (optRes.bestMetrics.minSingularValue > 0.05);
        const bool rmseImproved = (optRes.bestMetrics.trajectoryPosRmseMm < optRes.initialMetrics.trajectoryPosRmseMm * 0.35)
                               && (optRes.bestMetrics.trajectoryPosRmseMm <= cfg.maxAllowedPosRmseMm + 0.5);
        const bool marginImproved = (optRes.bestMetrics.effortMarginPct > optRes.initialMetrics.effortMarginPct + 15.0)
                                 && (optRes.bestMetrics.effortMarginPct > 0.0);

        outSummary = QStringLiteral(
            "OA样本=%1, 灵敏度项=%2, 传动角=%3°->%4°, 奇异值=%5->%6, 轨迹RMSE=%7->%8 mm, 降级载荷余量=%9%->%10%, CSV=%11")
            .arg(oaRes.rows.size())
            .arg(optRes.sensitivities.size())
            .arg(optRes.initialMetrics.minTransmissionDeg, 0, 'f', 2)
            .arg(optRes.bestMetrics.minTransmissionDeg, 0, 'f', 2)
            .arg(optRes.initialMetrics.minSingularValue, 0, 'f', 3)
            .arg(optRes.bestMetrics.minSingularValue, 0, 'f', 3)
            .arg(optRes.initialMetrics.trajectoryPosRmseMm, 0, 'f', 2)
            .arg(optRes.bestMetrics.trajectoryPosRmseMm, 0, 'f', 2)
            .arg(optRes.initialMetrics.effortMarginPct, 0, 'f', 1)
            .arg(optRes.bestMetrics.effortMarginPct, 0, 'f', 1)
            .arg(csvOk ? 1 : 0);

        return optRes.success && oaOk && sensOk && gammaImproved && sigmaValid && rmseImproved && marginImproved && csvOk;
    }
} // namespace MxMotionExt
