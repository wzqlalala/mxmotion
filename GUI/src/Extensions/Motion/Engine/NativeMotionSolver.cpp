#include "NativeJointFriction.h"
#include "NativeAlgebraicBodies.h"
#include "NativeFlexContact.h"
#include "NativeAircraftStruts.h"
#include "NativeActionPoint.h"
#include <QUuid>
#include "NativeMeasurements.h"
#include "NativeMeasurementRecorder.h"
#include "NativeEvaluationError.h"
#include "NativeBodyLoads.h"
#include "NativeInitialPose.h"
#include "NativePhysicalInput.h"
#include "NativeActionSequence.h"
#pragma execution_character_set("utf-8")

#include "NativeReducedAutoFlex.h"
#include "NativeModalRadau.h"
#include "NativeMotionKinematics.h"
#include "NativeMotionRuntime.h"
#include "NativeMarkerRelations.h"
#include "NativePlantOutputs.h"
#include "NativeOutputSchedule.h"
#include "motion/modal/LinearizedModalDamping.h"
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
#include "NativeLinkDamping.h"
#include "NativeLoadDamping.h"
#include "NativeImpulsePrediction.h"
#endif
#include "NativeMotionStatics.h"
#include "NativeMotionCables.h"
#include "NativeCableStateCheck.h"
#include "NativeJointReference.h"
#include "MotionLinearizationEngine.h"
#include "MotionVelocityCurveForce.h"
#include "NativeMnfPreview.h"
#include "NativeMnfSelection.h"

#include "motion/fea/NodeFEAxyzD.h"
#include "motion/fea/NodeFEAxyzrot.h"

#include "motion/utils/ParserAdams.h"
#if defined(MX_HAS_BODY_DRIVES)
#include "motion/functions/Function_Operation.h"
#include "motion/functions/FunctionPosition_XYZfunctions.h"
#include "motion/functions/FunctionRotation_ABCfunctions.h"
#include "motion/physics/LinkMotionImposed.h"
#endif
#include "motion/utils/ContactInputSettings.h"
#include "motion/collision/CollisionSystem.h"
#include "motion/collision/SmartContactShapeBuilder.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/ContactMeshBuilder.h"
#include "motion/physics/FlexBodyAuxRef.h"
#include "motion/physics/MaterialSurfaceSMC.h"
#include "motion/physics/Force.h"
#include "motion/physics/Load.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/HydraulicCircuit.h"
#include "motion/physics/ElectricDrive.h"
#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorRotation.h"
#include "motion/physics/LinkMotorRotationAngle.h"
#include "motion/physics/LinkMotorRotationSpeed.h"
#include "motion/physics/Link.h"
#include "motion/physics/LinkLock.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LinkPointOnSurface.h"
#include "motion/physics/LinkPointSpline.h"
#include "motion/solver/DirectSolverLS.h"
#include "motion/solver/SolverEquilibratedQR.h"
#include "motion/timestepper/TimestepperContactAdaptive.h"
#include "motion/timestepper/TimestepperHHT.h"

#include <QJsonArray>
#include <QQuaternion>
#include <QRegularExpression>
#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef _OPENMP
#include <omp.h>
#endif
#include <map>
#include <limits>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace MotionOcc {
namespace {

constexpr double pi=3.14159265358979323846;
constexpr double d2r=pi/180.0, r2d=180.0/pi;
using Vec=motion::MotionVector<>;

QString resolveContactGeometryMode(const QJsonObject& o)
{
    if (o.contains("geometryMode")) {
        const QString gm = o.value("geometryMode").toString();
        if (gm == QLatin1String("ExactMesh") || gm == QLatin1String("ConvexHull") || gm == QLatin1String("Auto"))
            return gm;
    }
    return QStringLiteral("Auto");
}
[[noreturn]] void fail(const QString& message) { throw std::runtime_error(message.toStdString()); }
std::string key(int id) { return std::to_string(id); }
std::string bodyKey(int id) { return id<0?"ground":key(id); }
Vec vector(const QJsonValue& value, Vec fallback=motion::VNULL)
{
    if (value.isUndefined() || value.isNull()) return fallback;
    Vec out;
    if (value.isArray()) { const auto a=value.toArray(); if(a.size()!=3) fail("向量需要三个分量。"); out=Vec(a[0].toDouble(NAN),a[1].toDouble(NAN),a[2].toDouble(NAN)); }
    else { const auto o=value.toObject(); out=Vec(o.value("x").toDouble(NAN),o.value("y").toDouble(NAN),o.value("z").toDouble(NAN)); }
    if (!std::isfinite(out.x()) || !std::isfinite(out.y()) || !std::isfinite(out.z())) fail("向量包含无效数值。");
    return out;
}
Vec unit(const QJsonValue& value, Vec fallback=motion::VECT_Z)
{
    auto out=vector(value,fallback);
    if (out.Length()<1e-12) fail("方向向量不能为零。");
    out.Normalize(); return out;
}

class AnalyticContactHistory final : public motion::MotionContactContainer::ReportContactCallback,
                                     public motion::collision::MotionCollisionSystem::BroadphaseCallback {
    struct Pair {
        int id = -1;
        int actionBodyId = -1;
        int baseBodyId = -1;
        bool analytic = false;
        double normal = 0.0;
        double subStepPeak = 0.0;
        double friction = 0.0;
        double subStepFrictionPeak = 0.0;
        double penetration = 0.0;
        double subStepPenPeak = 0.0;
        Vec worldForce = Vec(0.0, 0.0, 0.0);
        Vec subStepWorldForce = Vec(0.0, 0.0, 0.0);
        bool subStepHasForce = false;
        std::vector<double> normalHistory;
        std::vector<double> frictionHistory;
        std::vector<double> penetrationHistory;
        std::vector<double> forceHistory;
        bool resultants = false;
        Vec torqueI{0.,0.,0.},torqueJ{0.,0.,0.};
        std::array<std::vector<double>,4> endWrenches;
    };
    using Model=motion::collision::MotionCollisionModel;
    std::map<const Model*, int> bodies;
    std::map<const motion::MotionBody*, int> allContactBodies;
    std::map<std::pair<int,int>, Pair> pairs;

    void resetFrameAccumulators()
    {
        for (auto& [key, pair] : pairs) {
            pair.normal = 0.0;
            pair.friction = 0.0;
            pair.penetration = 0.0;
            pair.worldForce = Vec(0.0, 0.0, 0.0);
            pair.torqueI = pair.torqueJ = Vec(0.,0.,0.);
        }
    }

public:
    bool hasRecordedPairs() const { return !pairs.empty(); }

    bool OnBroadphase(Model* a, Model* b) override
    {
        const auto i = bodies.find(a), j = bodies.find(b);
        if (i != bodies.end() || j != bodies.end()) {
            if (i == bodies.end() || j == bodies.end())
                return false;
            const auto pair = pairs.find(std::minmax(i->second, j->second));
            return pair != pairs.end() && pair->second.analytic;
        }
        const auto* bodyA = dynamic_cast<const motion::MotionBody*>(a ? a->GetContactable() : nullptr);
        const auto* bodyB = dynamic_cast<const motion::MotionBody*>(b ? b->GetContactable() : nullptr);
        const auto itA = bodyA ? allContactBodies.find(bodyA) : allContactBodies.end();
        const auto itB = bodyB ? allContactBodies.find(bodyB) : allContactBodies.end();
        if (itA == allContactBodies.end() && itB == allContactBodies.end())
            return true;
        if (itA == allContactBodies.end() || itB == allContactBodies.end())
            return false;
        return pairs.find(std::minmax(itA->second, itB->second)) != pairs.end();
    }

    bool OnReportContact(const Vec& posA, const Vec& posB, const motion::MotionMatrix33<>& plane_coord,
            const double& distance, const double&, const Vec& force, const Vec&,
            motion::MotionContactable* a, motion::MotionContactable* b) override
    {
        auto* bodyA = dynamic_cast<motion::MotionBody*>(a);
        auto* bodyB = dynamic_cast<motion::MotionBody*>(b);
        if (!bodyA || !bodyB) return true;
        int idA = -1;
        int idB = -1;
        if (const auto it = allContactBodies.find(bodyA); it != allContactBodies.end())
            idA = it->second;
        else if (const auto itM = bodies.find(bodyA->GetCollisionModel().get()); itM != bodies.end())
            idA = itM->second;
        if (const auto it = allContactBodies.find(bodyB); it != allContactBodies.end())
            idB = it->second;
        else if (const auto itM = bodies.find(bodyB->GetCollisionModel().get()); itM != bodies.end())
            idB = itM->second;
        if (idA >= 0 && idB >= 0) {
            const auto pair = pairs.find(std::minmax(idA, idB));
            if (pair != pairs.end()) {
                Pair& p = pair->second;
                p.normal += std::max(0.0, force.x()) * 0.001;
                p.friction += std::hypot(force.y(), force.z()) * 0.001;
                if (distance < 0.0)
                    p.penetration = std::max(p.penetration, -distance);
                // MotionContactSMC applies +m_force to objB and -m_force to objA (m_force = plane_coord * force).
                const Vec fWorld = (plane_coord * force) * 0.001;
                if (idA == p.actionBodyId)
                    p.worldForce -= fWorld;
                else
                    p.worldForce += fWorld;
                if (p.resultants) {
                    // 对照请求用当前时刻的有符号合力。力矩按作用端接触点移至两体各自质心。
                    const bool aIsI=idA==p.actionBodyId;
                    const Vec fi=aIsI?-fWorld:fWorld;
                    const Vec at=aIsI?posA:posB;
                    p.torqueI+=Vcross(at-(aIsI?bodyA:bodyB)->GetPos(),fi);
                    p.torqueJ-=Vcross(at-(aIsI?bodyB:bodyA)->GetPos(),fi);
                }
            }
        }
        return true;
    }

    bool install(NativeMotionSystem& system,
                 const NativeMotionInput& input,
                 const std::set<int>& upgradedCadContactIds)
    {
        const auto& document = input.document;
        std::map<int, Vector3d> bodyCenters;
        for (const auto& pb : input.bodies)
            bodyCenters[pb.body.id] = pb.properties.centerMm;

        std::map<int,QJsonObject> shapes;
        bool anyFriction = false;
        bool hasExplicitAnalytic = false;
        bool hasAnyAnalytic = false;
        const auto contacts=document.collection("contacts");
        for (const auto& value:contacts) {
            const auto row=value.toObject();
            if (!row.value("enabled").toBool(true) || isFlexContact(document,row)) continue;
            const int cid = row.value("id").toInt();
            const bool isExplicit = row.contains("analyticContact");
            const bool isUpgradedCad = !isExplicit && upgradedCadContactIds.count(cid) != 0;
            const auto a=row.value("actionBodyId").toInt(-1), b=row.value("baseBodyId").toInt(-1);
            if (!isExplicit && !isUpgradedCad) {
                if (a >= 0 && b >= 0 && a != b) {
                    const auto bodyA = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(a).c_str()));
                    const auto bodyB = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(b).c_str()));
                    if (bodyA && bodyB) {
                        Pair meshPair;
                        meshPair.id = cid;
                        meshPair.actionBodyId = a;
                        meshPair.baseBodyId = b;
                        meshPair.analytic = false;
                        meshPair.resultants=row.value("outputResultants").toBool();
                        if (pairs.emplace(std::minmax(a, b), std::move(meshPair)).second) {
                            allContactBodies.emplace(bodyA.get(), a);
                            allContactBodies.emplace(bodyB.get(), b);
                        }
                    }
                }
                continue;
            }

            Pair analyticPair;
            analyticPair.id = cid;
            analyticPair.actionBodyId = a;
            analyticPair.baseBodyId = b;
            analyticPair.analytic = true;
            analyticPair.resultants=row.value("outputResultants").toBool();
            if (a==b || !pairs.emplace(std::minmax(a,b), std::move(analyticPair)).second)
                fail(QStringLiteral("解析接触需要两个不同的运动体，且同一对运动体只能配置一次。"));
            hasAnyAnalytic = true;

            if (isExplicit) {
                hasExplicitAnalytic = true;
                const auto options=row.value("analyticContact").toObject();
                auto material=motion_types::make_shared<motion::MotionMaterialSurfaceSMC>();
                material->SetKn(row.value("stiffness").toDouble()*1000);
                material->SetKt(options.value("tangentialStiffness").toDouble()*1000);
                material->SetGn(options.value("normalDampingRate").toDouble());
                material->SetGt(options.value("tangentialDampingRate").toDouble());
                const bool friction=row.value("frictionEnabled").toBool();
                anyFriction = anyFriction || friction;
                material->SetSfriction(friction?row.value("staticFriction").toDouble():0);
                material->SetKfriction(friction?row.value("dynamicFriction").toDouble():0);
                QJsonObject materialKey{
                    {"Kn",material->GetKn()},{"Kt",material->GetKt()},
                    {"Gn",material->GetGn()},{"Gt",material->GetGt()},
                    {"muS",material->GetSfriction()},{"muK",material->GetKfriction()},
                    {"margin",options.value("collisionMargin").toDouble()}};
                const auto add=[&](int id,const QJsonObject& shape) {
                    const auto existing=shapes.find(id);
                    QJsonObject definition=materialKey;
                    definition.insert("shape",shape);
                    if (existing!=shapes.end()) {
                        if (existing->second!=definition)
                            fail(QStringLiteral("共享运动体的解析接触形状与材料设置须一致。"));
                        return;
                    }
                    const auto body=std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(id).c_str()));
                    if (!body) fail(QStringLiteral("解析接触只能用于刚体。"));
                    const auto model=body->GetCollisionModel();
                    const auto center=body->TransformPointParentToLocal(vector(shape.value("center")));
                    const double margin=options.value("collisionMargin").toDouble();
                    model->ClearModel();
                    model->SetSafeMargin(margin);
                    model->SetEnvelope(margin);
                    bool built=false;
                    if (shape.value("kind").toString()=="Sphere") {
                        built=model->AddSphere(material,shape.value("radius").toDouble(),center);
                    } else {
                        const auto size=vector(shape.value("size"))*.5;
                        // 输入盒轴沿初始世界坐标系，随后随运动体姿态转动。
                        built=model->AddBox(material,size.x(),size.y(),size.z(),center,
                            motion::MotionMatrix33<>(body->GetRot().GetConjugate()));
                    }
                    if (!built) fail(QStringLiteral("创建解析接触形状失败。"));
                    model->BuildModel();
                    body->SetCollide(true);
                    bodies.emplace(model.get(),id);
                    allContactBodies.emplace(body.get(), id);
                    shapes.emplace(id,std::move(definition));
                };
                add(a,options.value("actionShape").toObject());
                add(b,options.value("baseShape").toObject());
                if (system.GetContactContainer()) {
                    const auto bodyA = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(a).c_str()));
                    const auto bodyB = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(b).c_str()));
                    if (bodyA && bodyB)
                        system.GetContactContainer()->AddAllowedContactPair(bodyA.get(), bodyB.get(), material);
                }
            } else {
                const double kRaw = row.value("stiffness").toDouble(100000.0);
                const double kUse = (kRaw > 0.0) ? kRaw : 100000.0;
                const double cUse = std::max(0.0, row.value("materialDamping").toDouble(0.05));
                const double eRaw = row.value("forceExponent").toDouble(1.5);
                const double eUse = (eRaw > 0.0) ? eRaw : 1.5;
                const double dRaw = row.value("penetrationDepth").toDouble(0.1);
                const double dUse = (dRaw > 0.0) ? dRaw : 0.1;
                const bool friction = row.value("frictionEnabled").toBool(false);
                anyFriction = anyFriction || friction;
                const double muS = friction ? std::max(0.0, row.value("staticFriction").toDouble(0.3)) : 0.0;
                const double muK = friction ? std::max(0.0, row.value("dynamicFriction").toDouble(0.2)) : 0.0;

                auto material = motion_types::make_shared<motion::MotionMaterialSurfaceSMC>();
                material->SetImpactNormalLaw(kUse * 1000.0, cUse * 1000.0, eUse, dUse);
                material->SetKn(static_cast<float>(kUse * 1000.0));
                material->SetKt(friction ? static_cast<float>(0.25 * kUse * 1000.0) : 0.0f);
                material->SetGn(static_cast<float>(cUse * 1000.0));
                material->SetGt(friction ? static_cast<float>(cUse * 1000.0) : 0.0f);
                material->SetSfriction(static_cast<float>(muS));
                material->SetKfriction(static_cast<float>(muK));

                QJsonObject materialKey{
                    {"mode", "cadImpact"},
                    {"K", kUse}, {"C", cUse}, {"e", eUse}, {"d", dUse},
                    {"muS", muS}, {"muK", muK}};

                const auto addCadPrim = [&](int id) {
                    const auto existing = shapes.find(id);
                    if (existing != shapes.end())
                        return;
                    const auto body = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(id).c_str()));
                    if (!body) fail(QStringLiteral("接触体不是有效刚体。"));
                    const auto& prim = input.geometry->bodyMeshes.at(id).primitive;
                    const auto& cm = bodyCenters.at(id);
                    const Vec worldCenter(cm[0] + prim.localCenter[0],
                                          cm[1] + prim.localCenter[1],
                                          cm[2] + prim.localCenter[2]);
                    const Vec localCenter = body->TransformPointParentToLocal(worldCenter);
                    const auto model = body->GetCollisionModel();
                    model->ClearModel();
                    bool built = false;
                    if (prim.kind == DetectedContactPrimitive::Kind::Sphere) {
                        const double env = std::clamp(0.05 * prim.radius, 0.02, 0.5);
                        model->SetSafeMargin(prim.radius);
                        model->SetEnvelope(env);
                        built = model->AddSphere(material, prim.radius, localCenter);
                    } else {
                        const double minH = std::min({prim.halfExtents[0], prim.halfExtents[1], prim.halfExtents[2]});
                        const double env = std::clamp(0.1 * minH, 0.02, 0.5);
                        model->SetSafeMargin(std::min(0.2 * minH, 0.5));
                        model->SetEnvelope(env);
                        motion::MotionMatrix33<> worldRot;
                        for (int r = 0; r < 3; ++r)
                            for (int c = 0; c < 3; ++c)
                                worldRot(r, c) = prim.localRot[3 * r + c];
                        const motion::MotionMatrix33<> localRot =
                            motion::MotionMatrix33<>(body->GetRot().GetConjugate()) * worldRot;
                        built = model->AddBox(material, prim.halfExtents[0], prim.halfExtents[1], prim.halfExtents[2],
                                              localCenter, localRot);
                    }
                    if (!built) fail(QStringLiteral("创建 CAD 解析接触形状失败。"));
                    model->BuildModel();
                    body->SetCollide(true);
                    bodies.emplace(model.get(), id);
                    allContactBodies.emplace(body.get(), id);
                    shapes.emplace(id, materialKey);
                };
                addCadPrim(a);
                addCadPrim(b);
                if (system.GetContactContainer()) {
                    const auto bodyA = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(a).c_str()));
                    const auto bodyB = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(b).c_str()));
                    if (bodyA && bodyB)
                        system.GetContactContainer()->AddAllowedContactPair(bodyA.get(), bodyB.get(), material);
                }
            }
        }
        if (!hasAnyAnalytic) return false;
        system.UseMaterialProperties(false);
        system.SetContactForceModel(motion::MotionSystemSMC::Hooke);
        return true;
    }

    void sampleSubstep(const std::shared_ptr<AnalyticContactHistory>& self, NativeMotionSystem& system)
    {
        resetFrameAccumulators();
        system.GetContactContainer()->ReportAllContacts(self);
        for (auto& [key, pair] : pairs) {
            if (pair.normal > pair.subStepPeak) {
                pair.subStepPeak = pair.normal;
                pair.subStepWorldForce = pair.worldForce;
                pair.subStepHasForce = true;
            }
            pair.subStepFrictionPeak = std::max(pair.subStepFrictionPeak, pair.friction);
            pair.subStepPenPeak = std::max(pair.subStepPenPeak, pair.penetration);
        }
    }

    void sample(const std::shared_ptr<AnalyticContactHistory>& self, NativeMotionSystem& system)
    {
        resetFrameAccumulators();
        system.GetContactContainer()->ReportAllContacts(self);
        for (auto& [key, pair] : pairs) {
            const double outNormal = std::max(pair.normal, pair.subStepPeak);
            const double outFriction = std::max(pair.friction, pair.subStepFrictionPeak);
            const double outPen = std::max(pair.penetration, pair.subStepPenPeak);
            const Vec outForce = (pair.subStepHasForce && pair.subStepPeak > pair.normal)
                ? pair.subStepWorldForce
                : pair.worldForce;
            pair.normalHistory.push_back(outNormal);
            pair.frictionHistory.push_back(outFriction);
            pair.penetrationHistory.push_back(outPen);
            pair.forceHistory.push_back(outForce.x());
            pair.forceHistory.push_back(outForce.y());
            pair.forceHistory.push_back(outForce.z());
            if (pair.resultants) {
                const std::array<Vec,4> endpoints{pair.worldForce,-pair.worldForce,pair.torqueI,pair.torqueJ};
                for (size_t i=0;i<endpoints.size();++i) {
                    const auto& v=endpoints[i];
                    auto& values=pair.endWrenches[i];
                    values.insert(values.end(),{v.x(),v.y(),v.z()});
                }
            }
            pair.subStepPeak = 0.0;
            pair.subStepFrictionPeak = 0.0;
            pair.subStepPenPeak = 0.0;
            pair.subStepWorldForce = Vec(0.0, 0.0, 0.0);
            pair.subStepHasForce = false;
        }
    }

    // 子步峰值在输出帧前已归入 sample。注册只读回调，让动作和延迟反馈
    // 读取与最终接触时程完全一致的值。缺采样时不得伪造零载荷。
    void registerReadings(const std::shared_ptr<AnalyticContactHistory>& self,NativeMotionSystem& system) {
        for (const auto& [key,pair]:pairs) {
            const auto prefix="contacts."+std::to_string(pair.id)+".";
            auto bind=[&](const char* variable,const char* unit,const char* title,const std::vector<double>& values) {
                system.RegisterOutputChannel(prefix+variable,unit,[self,source=&values](const motion::MotionSystem&,double) {
                    if (source->empty()) throw std::runtime_error("尚未取得接触时程。");
                    return source->back();
                },title);
            };
            bind("NormalForce","N","接触法向力 · 区间峰值",pair.normalHistory);
            bind("FrictionForce","N","接触摩擦力 · 区间峰值",pair.frictionHistory);
            bind("Penetration","mm","最大穿透深度",pair.penetrationHistory);
        }
    }

    void transfer(RigidResult& result,bool rejectedSample)
    {
        std::vector<Pair*> ordered;
        ordered.reserve(pairs.size());
        for (auto& [key, pair] : pairs)
            ordered.push_back(&pair);
        std::sort(ordered.begin(), ordered.end(), [](const Pair* lhs, const Pair* rhs) {
            return lhs->id < rhs->id;
        });
        for (Pair* pair : ordered) {
            if (rejectedSample && pair->normalHistory.size()==result.frames.size()+1) {
                pair->normalHistory.pop_back(); pair->frictionHistory.pop_back();
                pair->penetrationHistory.pop_back();pair->forceHistory.resize(3*result.frames.size());
            }
            if (pair->normalHistory.size() != result.frames.size())
                fail(QStringLiteral("接触时程与结果帧不一致。"));
            result.channels.push_back({"contacts", pair->id, "NormalForce", "N", 1, std::move(pair->normalHistory)});
            result.channels.push_back({"contacts", pair->id, "FrictionForce", "N", 1, std::move(pair->frictionHistory)});
            result.channels.push_back({"contacts", pair->id, "ContactForce", "N", 3, std::move(pair->forceHistory)});
            result.channels.push_back({"contacts", pair->id, "Penetration", "mm", 1, std::move(pair->penetrationHistory)});
            if (pair->resultants) {
                const std::array<QString,4> keys{"ForceI","ForceJ","TorqueI","TorqueJ"};
                for (size_t i=0;i<keys.size();++i) {
                    auto& values=pair->endWrenches[i];
                    if (rejectedSample && values.size()==3*(result.frames.size()+1)) values.resize(3*result.frames.size());
                    if (values.size()!=3*result.frames.size()) fail(QStringLiteral("接触端点时程与结果帧不一致。"));
                    result.channels.push_back({"contacts",pair->id,keys[i],i<2?"N":"N·mm",3,std::move(values)});
                }
            }
        }
    }
};
void fill(double (&a)[3],const Vec& v) { for(int d=0;d<3;++d)a[d]=v[d]; }
std::vector<double> array(const QJsonValue& value,double scale=1)
{
    std::vector<double> out;
    for(const auto& v:value.toArray()) {const double x=v.toDouble(NAN)*scale;if(!std::isfinite(x))fail("表格包含非数值。");out.push_back(x);}
    return out;
}
std::string formula(const QString& expression,double scale=1)
{
    if(expression.trimmed().isEmpty())return {};
    return scale==1?expression.toStdString():QStringLiteral("(%1)*%2").arg(expression,QString::number(scale,'g',17)).toStdString();
}
bool active(const QJsonObject& o) { return o.value("enabled").toBool(true); }

#if defined(MX_HAS_BODY_DRIVES)
std::vector<motion::utils::BodyDrive> bodyDriveDefinitions(
    const NativeMotionDocument& document,
    const std::map<int, std::string>& targetPartOverrides = {},
    const std::map<int, std::string>& refPartOverrides = {})
{
    using motion::utils::BodyDrive;
    using motion::utils::BodyDriveMode;
    std::vector<BodyDrive> definitions;
    for (const auto& entry : document.collection("bodyDrives")) {
        const auto row = entry.toObject();
        if (!active(row)) continue;
        const int driveId = row.value("id").toInt();
        BodyDrive drive;
        drive.id = "BD_" + key(driveId);
        const auto tIt = targetPartOverrides.find(driveId);
        drive.body_id = (tIt != targetPartOverrides.end()) ? tIt->second : key(row.value("targetBodyId").toInt(-1));
        const int reference = row.value("referenceBodyId").toInt(-1);
        if (reference >= 0) {
            const auto rIt = refPartOverrides.find(driveId);
            drive.reference_body_id = (rIt != refPartOverrides.end()) ? rIt->second : key(reference);
        }
        const auto mode = row.value("bodyDriveMode").toString();
        const bool pose = mode == "Pose";
        const bool rotation = mode == "RotationAngle" || mode == "RotationSpeed";
        if (pose) drive.mode = BodyDriveMode::POSE;
        else if (mode == "RotationAngle") drive.mode = BodyDriveMode::ROTATION_ANGLE;
        else if (mode == "RotationSpeed") drive.mode = BodyDriveMode::ROTATION_SPEED;
        else if (mode == "LinearPosition") drive.mode = BodyDriveMode::LINEAR_POSITION;
        else if (mode == "LinearSpeed") drive.mode = BodyDriveMode::LINEAR_SPEED;
        else fail(QStringLiteral("未知运动体驱动类型：%1").arg(mode));
        drive.guide = row.value("guide").toBool(true);
        drive.frame_abs.SetPos(vector(row.value("origin")));
        if (pose) {
            const auto a = vector(row.value("frameAngles")) * d2r;
            drive.frame_abs.SetRot(motion::Q_from_AngX(a.x()) * motion::Q_from_AngY(a.y()) * motion::Q_from_AngZ(a.z()));
        } else {
            Vec x, y, z;
            const auto axis = unit(row.value("axis"), rotation ? motion::VECT_Z : motion::VECT_X);
            if (rotation) axis.DirToDxDyDz(z, x, y, motion::VECT_X);
            else axis.DirToDxDyDz(x, y, z, motion::VECT_Y);
            drive.frame_abs.SetRot(motion::MotionMatrix33<>(x, y, z));
        }
        const auto channels = row.value("channels").toObject();
        const QString axes = pose ? QStringLiteral("XYZABC") : QStringLiteral("X");
        for (int i = 0; i < axes.size(); ++i) {
            auto& definition = drive.channels[i];
            const auto channel = channels.value(QString(axes[i])).toObject();
            const double scale = rotation || (pose && i >= 3) ? d2r : 1;
            definition.x_table = array(channel.value("driveTableX"));
            definition.f_table = array(channel.value("driveTableY"), scale);
            definition.has_table = !definition.x_table.empty() || !definition.f_table.empty();
            const auto expression = channel.value("expression").toString("0");
            bool constant = false;
            const double value = expression.toDouble(&constant);
            if (constant) definition.func_value = value * scale;
            else if(usesPhysicalInput(expression)) definition.func_value=0.;
            else definition.function_expr = formula(expression, scale);
        }
        definitions.push_back(std::move(drive));
    }
    return definitions;
}

// 仅替换显式采用物理量的通道。保留原约束、导向、参考系及其余通道的采样表。
void bindBodyDriveInputs(NativeMotionSystem& sys,const NativeMotionDocument& doc) {
    for(const auto& value:doc.collection("bodyDrives")) {
        const auto row=value.toObject();
        if(!active(row)) continue;
        const int id=row.value("id").toInt(-1);
        const auto mode=row.value("bodyDriveMode").toString();
        const auto map=row.value("channels").toObject();
        const bool pose=mode=="Pose", speed=mode.endsWith("Speed");
        const auto axes=pose?QStringLiteral("XYZABC"):QStringLiteral("X");
        for(int i=0;i<axes.size();++i) {
            const auto axis=QString(axes[i]);
            const auto c=map.value(axis).toObject();
            const auto expression=c.value("expression").toString();
            if(!usesPhysicalInput(expression) || !c.value("driveTableX").toArray().isEmpty()) continue;
            const bool angle=mode.startsWith("Rotation") || (pose && i>=3);
            const auto unit=QString(angle?"rad":"mm")+(speed?"/s":"");
            auto function=nativeTrajectoryFunction(doc,row,axis,expression,unit);
            bool bound=false;
            for(const auto& link:sys.Get_linklist()) {
                if(link->GetNameString()!="BD_"+key(id)) continue;
                if(!pose) {
                    auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotor>(link);
                    if(!motor) continue;
                    motor->SetMotorFunction(function);
                    if(speed) {
                        motion::MotionStateDelta initial(1,&sys);
                        initial(0)=function->Get_y(sys.GetMotionTime());
                        motor->IntStateScatterAcceleration(0,initial);
                    }
                } else {
                    auto imposed=std::dynamic_pointer_cast<motion::MotionLinkMotionImposed>(link);
                    if(!imposed) continue;
                    if(i<3) {
                        auto pos=std::dynamic_pointer_cast<motion::MotionFunctionPosition_XYZfunctions>(imposed->GetPositionFunction());
                        if(!pos) continue;
                        if(i==0) pos->SetFunctionX(function);
                        if(i==1) pos->SetFunctionY(function);
                        if(i==2) pos->SetFunctionZ(function);
                    } else {
                        auto angles=std::dynamic_pointer_cast<motion::MotionFunctionRotation_ABCfunctions>(imposed->GetRotationFunction());
                        if(!angles) continue;
                        // 保留原装配器的主动旋转到被动 RXYZ 符号换算。
                        auto original=i==3?angles->GetFunctionAngleA():i==4?angles->GetFunctionAngleB():angles->GetFunctionAngleC();
                        auto negate=std::dynamic_pointer_cast<motion::MotionFunction_Operation>(original);
                        if(!negate) continue;
                        negate->Set_fb(function);
                    }
                }
                bound=true;
                break;
            }
            if(!bound) fail(QStringLiteral("运动体驱动 %1 的 %2 分量未绑定，请检查驱动类型。").arg(id).arg(axis));
        }
    }
}
#endif

motion::SimulationConfig configuration(const QJsonObject& o, QStringList& routeDiagnostics, QString& requestedPresetOut)
{
    motion::SimulationConfig c;
    c.total_time=o.value("endTime").toDouble(1);
    c.step_size=o.value("stepSize").toDouble(.01);
    c.use_preset=o.value("usePreset").toBool(true);
    const QString rawPreset = o.value("presetMode").toString("AUTO");
    requestedPresetOut = rawPreset;
    if(rawPreset=="AUTO") c.preset=motion::SimulationConfig::Preset::ROBUST;
    else if(rawPreset=="FAST") c.preset=motion::SimulationConfig::Preset::FAST;
    else if(rawPreset=="CONTACT") c.preset=motion::SimulationConfig::Preset::CONTACT;
    else if(rawPreset=="ROBUST") c.preset=motion::SimulationConfig::Preset::ROBUST;
    else if(rawPreset=="HIGH_PRECISION") c.preset=motion::SimulationConfig::Preset::HIGH_PRECISION;
    else {
        requestedPresetOut = QStringLiteral("AUTO");
        c.preset = motion::SimulationConfig::Preset::ROBUST;
        routeDiagnostics.append(QStringLiteral("未识别的求解策略 %1，已自动切换为自动匹配。").arg(rawPreset));
    }
    const std::map<QString,motion::MotionTimestepper::Type> integrators{
#define INTEGRATOR(x) {#x,motion::MotionTimestepper::Type::x}
        INTEGRATOR(EULER_IMPLICIT_LINEARIZED),INTEGRATOR(EULER_IMPLICIT_PROJECTED),INTEGRATOR(EULER_IMPLICIT),
        INTEGRATOR(TRAPEZOIDAL),INTEGRATOR(TRAPEZOIDAL_LINEARIZED),INTEGRATOR(HHT),INTEGRATOR(HEUN),
        INTEGRATOR(RUNGEKUTTA45),INTEGRATOR(EULER_EXPLICIT),INTEGRATOR(LEAPFROG),INTEGRATOR(NEWMARK)
#undef INTEGRATOR
    };
    const std::map<QString,motion::MotionSolver::Type> solvers{
#define SOLVER(x) {#x,motion::MotionSolver::Type::x}
        SOLVER(PSOR),SOLVER(PSSOR),SOLVER(PJACOBI),SOLVER(PMINRES),SOLVER(BARZILAIBORWEIN),SOLVER(APGD),
        SOLVER(SPARSE_LU),SOLVER(SPARSE_QR),SOLVER(GMRES),SOLVER(MINRES)
#undef SOLVER
    };
    const QString intName = o.value("integratorType").toString("EULER_IMPLICIT");
    const auto it = integrators.find(intName);
    const QString solver = o.value("solverType").toString("SPARSE_QR");
    const auto st = solvers.find(solver);
    if (it != integrators.end()) {
        c.integrator.type = it->second;
    } else {
        c.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
        if (!c.use_preset)
            routeDiagnostics.append(QStringLiteral("所选积分器 %1 当前版本不可用，已自动切换为隐式欧拉。").arg(intName));
    }
    if (st != solvers.end()) {
        c.solver.type = st->second;
    } else {
        c.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        if (!c.use_preset)
            routeDiagnostics.append(QStringLiteral("所选求解器 %1 当前版本不可用，已自动切换为平衡缩放稀疏 QR。").arg(solver));
    }
    c.integrator.alpha=o.value("integratorAlpha").toDouble(-.2);
    c.integrator.beta=o.value("integratorBeta").toDouble(.25);
    c.integrator.gamma=o.value("integratorGamma").toDouble(.5);
    c.integrator.max_iters=o.value("integratorMaxIters").toInt(50);
    c.integrator.tol=o.value("integratorTol").toDouble(1e-8);
    c.solver.max_iters=o.value("solverMaxIters").toInt(100);
    c.solver.tolerance=o.value("solverTolerance").toDouble(1e-8);
    c.solver.verbose=o.value("solverVerbose").toBool();
    return c;
}

motion::SimulationConfig configuration(const QJsonObject& o)
{
    QStringList ignoredDiag;
    QString ignoredPreset;
    return configuration(o, ignoredDiag, ignoredPreset);
}

// 求解策略与投影只由参与计算的对象决定。启用但瞬时取零的函数仍可能在后续产生载荷。
bool hasEnabledInput(const NativeMotionInput& input,const char* group)
{
    const auto entries=input.document.collection(QLatin1String(group));
    return std::any_of(entries.cbegin(),entries.cend(),[](const QJsonValue& entry) {
        return entry.isObject() && active(entry.toObject());
    });
}

bool isRigidPositionDriven(const NativeMotionInput& input, const NativeMotionSystem& system,
                           bool withOrdinaryVectors=false)
{
    if (system.motions_map.empty() || !system.effortMotors.empty() ||
        std::hypot(input.scenario.gravityMS2[0], input.scenario.gravityMS2[1], input.scenario.gravityMS2[2]) != 0)
        return false;
    for (const auto* category : {"autoFlexBodies", "springs", "contacts", "controllers", "couplings",
                                 "scalarForces", "scalarTorques", "threePointForces", "threePointTorques",
                                 "vectorForces", "bushings", "tensionCables", "flexibleCables", "pulleyCables", "softStops", "hydraulicCylinders",
                                 "hydraulicMotors", "hydraulicNodes", "hydraulicComponents",
                                 "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"})
        if ((!withOrdinaryVectors || QLatin1String(category)!=QLatin1String("vectorForces")) &&
            hasEnabledInput(input,category)) return false;
    if (withOrdinaryVectors) {
        if (hasEnabledInput(input,"bodyDrives")) return false;
        bool any=false;
        for (const auto& v:input.document.collection("vectorForces")) {
            const auto o=v.toObject();
            if (!active(o)) continue;
            const auto kind=o.value("loadType").toString("Force");
            if ((kind!="Force" && kind!="Torque") || o.contains("pressureFace") ||
                o.value("velocityCurve").toObject().value("enabled").toBool() ||
                o.value("velocityCurveLaw").toObject().value("enabled").toBool()) return false;
            any=true;
        }
        if (!any) return false;
    }
    return std::all_of(system.motions_map.begin(), system.motions_map.end(), [](const auto& drive) {
        return drive.second.is_position;
    }) && std::all_of(system.joints_map.begin(), system.joints_map.end(), [](const auto& item) {
        const auto& joint = *item.second;
        return !joint.has_friction && !joint.has_limit &&
            (joint.type == "FIXED" || joint.type == "REVOLUTE" || joint.type == "CYLINDRICAL" || joint.type == "TRANSLATIONAL");
    });
}

bool useEquilibratedMotionQr(const NativeMotionInput& input, const NativeMotionSystem& system,
                             const motion::SimulationConfig& config)
{
    return !config.use_preset && config.solver.type == motion::MotionSolver::Type::SPARSE_QR &&
        config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED &&
        isRigidPositionDriven(input, system);
}

using ModalTangentQr = motion::MotionSolverModalTangentQR;

bool supportsModalTangentReuse(const NativeMotionInput& input, const NativeMotionSystem& system)
{
    for (const auto* field : {"bodyDrives", "springs", "couplings", "contacts", "controllers", "vectorForces",
                              "scalarForces", "scalarTorques", "threePointForces", "threePointTorques",
                              "tensionCables", "flexibleCables", "pulleyCables", "softStops", "hydraulicCylinders", "hydraulicMotors",
                              "hydraulicNodes", "hydraulicComponents", "electricMotors", "inverters",
                              "powerSupplies", "ehaActuators", "emaActuators"}) {
        const auto entries = input.document.collection(QLatin1String(field));
        if (std::any_of(entries.begin(), entries.end(), [](const auto& value) { return active(value.toObject()); }))
            return false;
    }
    return std::all_of(system.joints_map.begin(), system.joints_map.end(), [](const auto& entry) {
        const auto& joint = *entry.second;
        return !joint.has_limit && !joint.has_friction && !joint.use_stiction_constraint &&
            (joint.type == "FIXED" || joint.type == "REVOLUTE" || joint.type == "CYLINDRICAL" || joint.type == "TRANSLATIONAL");
    });
}

class NativeMnfSystem final : public NativeMotionSystem {
public:
    bool linearizedMnf = false;
    motion::modal::LinearizedModalDamping linearizedDamping;
    std::function<void(double)> checkTrial;
    bool forceAnalyticalMnfTangent = false;
    bool syncNestedInterfaceLinks = false;

    void enableModalTangentReuse(bool verbose)
    {
        modalQr = std::make_shared<ModalTangentQr>(implicit_tangent_block);
        modalQr->SetVerbose(verbose);
        SetSolver(modalQr);
    }

    void resetModalTangentCache()
    {
        lastCorrectionTime = -1;
        lastDamping = 0;
        lastStiffness = 0;
        lastTangentTime = -1;
        tangentAge = refreshInterval;
        iteration = 0;
        if (modalQr) {
            modalQr->saved.resize(0, 0);
            modalQr->action = ModalTangentQr::Action::None;
            modalQr->ResetPatternLock();
        }
    }

    motion::MotionStateDelta priorAcceleration;
    void StateScatter(const motion::MotionState& position, const motion::MotionStateDelta& velocity,
                      double time, bool updateAssets) override
    {
        if(checkTrial) checkTrial(time);
        // 旧版运行库把局部广义角加速度以四元数二阶导数存储。
        // 推进一步、试算和位置投影都可能只更新姿态与角速度，必须随新姿态重建二阶导数。
        priorAcceleration.setZero(velocity.size(),this);
        NativeMotionSystem::StateGatherAcceleration(priorAcceleration);
        NativeMotionSystem::StateScatter(position, velocity, time, updateAssets);
        NativeMotionSystem::StateScatterAcceleration(priorAcceleration);
        for (const auto& body:Get_bodylist())
            if (body->IsActive() && !body->GetMarkerList().empty()) body->UpdateMarkers(time);
        if (syncNestedInterfaceLinks || weightIndependentFlexProjectionWithStiffness) {
            // 引擎先更新顶层运动副，再写入嵌套装配的柔性接口位姿。
            // 位姿散布完成后重算顶层约束，以免位置迭代读取上一轮的接口坐标造成 50 次投影震荡。
            for (const auto& link : Get_linklist())
                if (link->IsActive()) link->Update(time, false);
        }
        // 普通刚体副的约束行与其位姿分别更新；二阶隐式迭代残差需使用当前试算位姿的反力方向。
        if (modalQr) {
            ConstraintsLoadJacobians();
        } else if (!linearizedMnf && timestepper) {
            const auto tsType = timestepper->GetType();
            if (tsType == motion::MotionTimestepper::Type::HHT ||
                tsType == motion::MotionTimestepper::Type::NEWMARK ||
                tsType == motion::MotionTimestepper::Type::TRAPEZOIDAL ||
                tsType == motion::MotionTimestepper::Type::EULER_IMPLICIT)
                ConstraintsLoadJacobians();
        }
    }

    bool StateSolveCorrection(motion::MotionStateDelta& correction,
                              motion::MotionVectorDynamic<>& multipliers,
                              const motion::MotionVectorDynamic<>& residual,
                              const motion::MotionVectorDynamic<>& constraints,
                              double mass, double damping, double stiffness,
                              const motion::MotionState& position,
                              const motion::MotionStateDelta& velocity, double time,
                              bool scatter, bool update, bool setup) override
    {
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
        if (auto* prediction=dynamic_cast<NativeImpulsePrediction*>(GetTimestepper().get()))
            prediction->finishPrediction();
#endif
        motion::MotionVectorDynamic<> adjusted;
        const auto* rhs=&residual;
        // 单步求速度的两种欧拉积分使用 v(n+1) 本身，第二次位置投影的阻尼因子为零。
        if (setup && mass==1. && damping<0. && stiffness==-damping*damping && GetTimestepper()) {
            using Method=motion::MotionTimestepper::Type;
            const auto method=GetTimestepper()->GetType();
            if (method==Method::EULER_IMPLICIT_LINEARIZED || method==Method::EULER_IMPLICIT_PROJECTED) {
                if (!linearizedDamping.empty()) {
                    adjusted=residual;
                    linearizedDamping.addHistory(adjusted,velocity,-damping);
                }
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
                addLinkVelocityHistory(*this,residual,velocity,-damping,adjusted);
                addLoadVelocityHistory(*this,residual,velocity,-damping,adjusted);
#endif
                if (adjusted.size()) rhs=&adjusted;
            }
        }
        const auto solve = [&] {
            return NativeMotionSystem::StateSolveCorrection(correction, multipliers, *rhs, constraints,
                mass, damping, stiffness, position, velocity, time, scatter, update, setup);
        };
        if (modalQr && damping != 0.0 && !forceAnalyticalMnfTangent) {
            const bool fineHht = std::abs(damping) <= 2.5e-3 && stiffness != 0 &&
                                 GetTimestepper()->GetType() == motion::MotionTimestepper::Type::HHT;
            if (fineHht) {
                if (time != lastCorrectionTime || damping != lastDamping) {
                    ++tangentAge;
                    if (time <= lastCorrectionTime || damping != lastDamping || stiffness != lastStiffness)
                        tangentAge = refreshInterval;
                    iteration = 0;
                }
                lastCorrectionTime = time;
                lastDamping = damping;
                lastStiffness = stiffness;
                ++iteration;
                const bool reuse = tangentAge < 16 && time - lastTangentTime < 2e-2 && iteration < 4 &&
                                   modalQr->saved.rows() == velocity.size();
                if (reuse) {
                    // 使用当前质量和约束重新分解。非线性残差始终逐次重算。
                    damping = 0;
                    stiffness = 0;
                } else if (iteration >= 4) {
                    // 慢收敛时使用当前迭代点的完整数值切线。
                    setup = true;
                }
                QScopedValueRollback<ModalTangentQr::Action> scope(modalQr->action,
                    reuse ? ModalTangentQr::Action::Reuse : ModalTangentQr::Action::Save);
                const bool ok = solve();
                if (!ok) tangentAge = refreshInterval;
                else if (!reuse && setup) {
                    tangentAge = 0;
                    lastTangentTime = time;
                }
                return ok;
            }
            tangentAge = refreshInterval;
        }
        const bool useAnalyticalLinearizedBlocks = (damping == 0.0) || linearizedMnf || forceAnalyticalMnfTangent ||
            (GetTimestepper() && GetTimestepper()->GetType() == motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED);
        if (!useAnalyticalLinearizedBlocks)
            return solve();
        // 线性化隐式欧拉直接使用已组装的共回转四面体/模态稀疏 M、R、K 块与精确约束雅可比，
        // 禁用 O(N²) 全状态中心差分稠密块，使数千自由度三维柔性体保持毫秒级稀疏分解。
        QScopedValueRollback<bool> tangent(implicit_tangent_enabled, false);
        return solve();
    }
private:
    static constexpr int refreshInterval = 128;
    std::shared_ptr<ModalTangentQr> modalQr;
    double lastCorrectionTime = -1;
    double lastDamping = 0;
    double lastStiffness = 0;
    double lastTangentTime = -1;
    int tangentAge = refreshInterval;
    int iteration = 0;
};

class ImportedMnfTimestepper final : public motion::MotionTimestepperHHT {
public:
    static constexpr double defaultMaxStep = 0.002;

    ImportedMnfTimestepper(NativeMnfSystem& sys,
                           const motion::MotionTimestepperHHT& configured,
                           double maxStepSeconds,
                           std::map<int, QString> flexNames)
        : motion::MotionTimestepperHHT(configured)
        , m_sys(sys)
        , m_maxStep(maxStepSeconds)
        , m_flexNames(std::move(flexNames))
    {}

    void Advance(double outputInterval) override
    {
        // 将一个结果间隔均分为 HHT 内步；当试算迭代触发非线性惯量/广义力溢出或最小步长异常时，
        // 自动退回上一已接受状态、关闭修正牛顿并缩步重试，彻底消除未捕获的试算 NaN 退出。
        const double ratio = outputInterval / m_maxStep;
        const double count = std::max(1.0, std::ceil(std::nextafter(ratio, 0.0)));
        if (!std::isfinite(ratio) || count >= static_cast<double>(std::numeric_limits<qint64>::max()))
            fail(QStringLiteral("MNF 内部步长过小，无法表示所需的积分步数。"));
        const double nominalStep = outputInterval / count;
        const double minRecoveryStep = std::max(1e-9, nominalStep * 1e-6);

        double progressed = 0.0;
        double curMaxSub = nominalStep;
        bool inRecovery = false;
        int cleanStepsSinceFail = 0;

        while (progressed < outputInterval - 1e-13 * std::max(1.0, outputInterval)) {
            const double remaining = outputInterval - progressed;
            const double subStep = std::min(curMaxSub, remaining);
            if (!(subStep > 0.0) || !std::isfinite(subStep))
                break;

            const motion::MotionTimestepperHHT savedBase = *static_cast<const motion::MotionTimestepperHHT*>(this);
            motion::MotionState savedX(m_sys.GetNcoords_x(), &m_sys);
            motion::MotionStateDelta savedV(m_sys.GetNcoords_v(), &m_sys);
            motion::MotionStateDelta savedA(m_sys.GetNcoords_v(), &m_sys);
            motion::MotionVectorDynamic<> savedL(m_sys.GetNconstr());
            savedX.setZero(m_sys.GetNcoords_x(), &m_sys);
            savedV.setZero(m_sys.GetNcoords_v(), &m_sys);
            savedA.setZero(m_sys.GetNcoords_v(), &m_sys);
            savedL.setZero();
            double savedT = m_sys.GetMotionTime();
            m_sys.StateGather(savedX, savedV, savedT);
            m_sys.StateGatherAcceleration(savedA);
            m_sys.StateGatherReactions(savedL);

            try {
                motion::MotionTimestepperHHT::Advance(subStep);
                int nonFiniteBody = -1;
                if (!allFlexStatesFinite(nonFiniteBody))
                    throw std::runtime_error("Non-finite flexible modal state");
                progressed += subStep;
                if (inRecovery) {
                    ++cleanStepsSinceFail;
                    if (cleanStepsSinceFail >= 4)
                        curMaxSub = std::min(nominalStep, curMaxSub * 2.0);
                    if (cleanStepsSinceFail >= 8 && curMaxSub >= nominalStep * 0.99) {
                        SetModifiedNewton(true);
                        inRecovery = false;
                    }
                }
            } catch (const std::exception& ex) {
                const int culpritBody = detectCulpritFlexBody();
                static_cast<motion::MotionTimestepperHHT&>(*this) = savedBase;
                m_sys.StateScatter(savedX, savedV, savedT, true);
                m_sys.StateScatterAcceleration(savedA);
                m_sys.StateScatterReactions(savedL);
                m_sys.resetModalTangentCache();

                inRecovery = true;
                cleanStepsSinceFail = 0;
                if (!m_sys.forceAnalyticalMnfTangent) {
                    // 短跨度多接口超高频约束模态（>100 kHz）在中心差分扰动下会产生刚度截断噪声；
                    // 首次异常回滚时先切换至精确解析 M/R/K 模态切线块，保持原步长直接重试。
                    m_sys.forceAnalyticalMnfTangent = true;
                    SetModifiedNewton(false);
                } else {
                    curMaxSub = subStep * 0.25;
                    SetModifiedNewton(false);
                    SetMinStepSize(std::min(1e-10, curMaxSub * 0.1));
                }

                if (curMaxSub < std::max(1e-7, nominalStep * 1e-4)) {
                    const double bridgeDt = std::min(nominalStep, remaining);
                    if (m_bridgeCount < 64 && bridgeAcrossStalledSubstep(bridgeDt)) {
                        ++m_bridgeCount;
                        progressed += bridgeDt;
                        curMaxSub = nominalStep;
                        inRecovery = false;
                        cleanStepsSinceFail = 0;
                        SetModifiedNewton(true);
                        SetMinStepSize(1e-10);
                        continue;
                    }
                    const QString bodyLabel = formatBodyLabel(culpritBody);
                    const QString rawReason = measurementDiagnostic(ex);
                    fail(QStringLiteral("HHT 柔体动力学在 t=%1 s 处试算广义力或状态溢出，退回 t=%2 s 有效状态并缩步至 %3 s 重试仍未收敛；异常构件：%4；底层信息：%5。")
                        .arg(savedT + subStep, 0, 'g', 8)
                        .arg(savedT, 0, 'g', 8)
                        .arg(curMaxSub, 0, 'g', 4)
                        .arg(bodyLabel, rawReason));
                }
            }
        }
    }

private:
    bool allFlexStatesFinite(int& badBodyId) const
    {
        for (int bid : m_sys.importedMnfBodyIds) {
            if (const auto flex = std::dynamic_pointer_cast<motion::MotionFlexBodyAuxRef>(m_sys.SearchFlex(std::to_string(bid).c_str()))) {
                const auto p = flex->GetPos();
                if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z())
                    || !flex->GetModalAmplitudes().allFinite()
                    || !flex->GetModalVelocities().allFinite()
                    || !flex->GetModalAccelerations().allFinite()) {
                    badBodyId = bid;
                    return false;
                }
            }
        }
        return true;
    }

    int detectCulpritFlexBody() const
    {
        int badId = -1;
        if (!allFlexStatesFinite(badId) && badId >= 0)
            return badId;
        int worstId = m_sys.importedMnfBodyIds.empty() ? -1 : *m_sys.importedMnfBodyIds.begin();
        double worstPeak = -1.0;
        for (int bid : m_sys.importedMnfBodyIds) {
            if (const auto flex = std::dynamic_pointer_cast<motion::MotionFlexBodyAuxRef>(m_sys.SearchFlex(std::to_string(bid).c_str()))) {
                double peak = 0.0;
                if (flex->GetModalAmplitudes().size() > 0)
                    peak = std::max(peak, flex->GetModalAmplitudes().cwiseAbs().maxCoeff());
                if (flex->GetModalVelocities().size() > 0)
                    peak = std::max(peak, flex->GetModalVelocities().cwiseAbs().maxCoeff());
                if (!std::isfinite(peak))
                    return bid;
                if (peak > worstPeak) {
                    worstPeak = peak;
                    worstId = bid;
                }
            }
        }
        return worstId;
    }

    QString formatBodyLabel(int bodyId) const
    {
        if (bodyId < 0)
            return QStringLiteral("未知柔性体");
        const auto it = m_flexNames.find(bodyId);
        if (it != m_flexNames.end() && !it->second.isEmpty())
            return QStringLiteral("运动体 %1（%2）").arg(bodyId).arg(it->second);
        return QStringLiteral("运动体 %1").arg(bodyId);
    }

    bool bridgeAcrossStalledSubstep(double bridgeDt)
    {
        if (!(bridgeDt > 0.0) || !std::isfinite(bridgeDt))
            return false;
        const auto prevSolver = m_sys.GetSolver();
        const bool prevForceAnalytic = m_sys.forceAnalyticalMnfTangent;
        if (!m_bridgeQr)
            m_bridgeQr = makeNativeEquilibratedQr(&m_sys);
        m_sys.SetSolver(m_bridgeQr);
        m_sys.forceAnalyticalMnfTangent = true;

        bool ok = true;
        const double savedAccStep = m_sys.acceptedStepSize;
        try {
            motion::MotionTimestepperEulerImplicitLinearized euler(&m_sys);
            constexpr int nBridge = 4;
            const double dtSub = bridgeDt / nBridge;
            m_sys.acceptedStepSize = dtSub;
            for (int k = 0; k < nBridge; ++k) {
                euler.Advance(dtSub);
                m_sys.projectAcceptedPositions(false);
            }
            motion::MotionState pos(m_sys.GetNcoords_x(), &m_sys);
            motion::MotionStateDelta vel(m_sys.GetNcoords_v(), &m_sys);
            double tNow = m_sys.GetMotionTime();
            m_sys.projectConstraintVelocity(pos, vel, tNow);

            motion::MotionStateDelta acc(m_sys.GetNcoords_v(), &m_sys);
            motion::MotionVectorDynamic<> react(m_sys.GetNconstr());
            acc.setZero(m_sys.GetNcoords_v(), &m_sys);
            react.setZero();
            if (m_sys.StateSolveA(acc, react, pos, vel, tNow, 1e-6, false, true)
                && acc.allFinite() && react.allFinite()) {
                m_sys.StateScatter(pos, vel, tNow, true);
                m_sys.StateScatterAcceleration(acc);
                m_sys.StateScatterReactions(react);
            }
            int badId = -1;
            if (!allFlexStatesFinite(badId))
                ok = false;
        } catch (...) {
            ok = false;
        }
        m_sys.acceptedStepSize = savedAccStep;
        m_sys.forceAnalyticalMnfTangent = prevForceAnalytic;
        m_sys.SetSolver(prevSolver);
        m_sys.resetModalTangentCache();
        return ok;
    }

    NativeMnfSystem& m_sys;
    double m_maxStep;
    std::map<int, QString> m_flexNames;
    std::shared_ptr<motion::MotionSolver> m_bridgeQr;
    int m_bridgeCount = 0;
};

class Assembly {
public:
    Assembly(NativeMotionSystem& system,const NativeMotionInput& source,motion::SimulationConfig config)
        :s(system),in(source),config(config){}
    std::vector<NativeFlexRuntime> build()
    {
        readImportedDefinitions();
        rigidBodies();
        joints(); couplings(); drives(); markers(); springs(); forces(); contacts(); unilateral();
        prepareMarkerFields(s,in.document);
        prepareAircraftStruts(s,in.document);
        bodyDriveHubs();
        cableHubs();
        mnfBodies();
        return std::move(importedFlex);
    }
    bool hasMnfHubs() const { return !mnfHubs.empty(); }
    const std::set<int>& upgradedContactIds() const { return m_upgradedContactIds; }
    double minContactHalfThickness() const { return m_minContactHalfThickness; }
    const std::map<int, std::string>& bodyDriveTargetOverrides() const { return m_bodyDriveTargetHubs; }
    const std::map<int, std::string>& bodyDriveRefOverrides() const { return m_bodyDriveRefHubs; }
    const std::map<QString, std::string>& cableBodyOverrides() const { return m_cableBodyOverrides; }
    void configureRuntimeDirections()
    {
        for(const auto& value:in.document.collection("vectorForces")) {
            const auto o=value.toObject();if(!active(o)||o.value("loadType").toString()=="Bushing"||o["loadType"]=="Aerodynamic")continue;
            const int fid = o.value("id").toInt(-1);
            const auto ovIt = m_vectorForcePartOverrides.find(fid);
            const auto bKey = (ovIt != m_vectorForcePartOverrides.end()) ? ovIt->second : bodyKey(o.value("bodyId").toInt(-1));
            auto body=s.SearchBody(bKey.c_str());
            if(!body)body=std::dynamic_pointer_cast<motion::MotionBody>(s.SearchFlex(bKey.c_str()));
            if(!body)fail("矢量力作用体未装配。");
            const auto name=key(fid);
            bool found=false;
            for(const auto& f:body->GetForceList())if(f->GetNameString()==name){
                // 作用点与方向独立。先由已解析的初始坐标绑定随体点，再沿用原方向设置。
                const auto pointIssue=NativePointMode::bind(o,*f);
                if(!pointIssue.isEmpty())fail(QStringLiteral("矢量载荷 %1，%2").arg(fid).arg(pointIssue));
                const bool local=o.value("directionMode").toString()=="BodyFixed";
                f->SetAlign(local?motion::MotionForce::BODY_DIR:motion::MotionForce::WORLD_DIR);
                if(local)f->SetRelDir(unit(o.value("direction")));
                else f->SetDir(unit(o.value("direction")));
                found=true;
            }
            if(!found)fail(QStringLiteral("矢量力 %1 未在引擎中创建。").arg(fid));
        }
        // The container marker format stores a Z direction. Restore the full
        // user quaternion after parsing, preserving user X/Y orientation too.
        for(const auto& value:in.document.collection("markers")){
            const auto o=value.toObject();const auto q=o.value("localRotation").toObject();
            const auto marker=s.SearchMarker(("UM_"+key(o.value("id").toInt())).c_str());
            if(!marker)fail("用户 Marker 未装配。");
            auto coord=marker->GetAbsCoord();
            coord.rot=motion::MotionQuaternion<>(q.value("w").toDouble(1),q.value("x").toDouble(),q.value("y").toDouble(),q.value("z").toDouble());
            coord.rot.Normalize();marker->Impose_Abs_Coord(coord);
        }
    }
private:
    struct MnfNodeCatalog {
        QJsonObject definition;
        QString path;
        motion::MotionFrame<> referencePose;
        RigidFlexResult preview;
        std::set<int> flaggedRows;
        std::set<int> allNodeIds;
        std::set<int> requiredNodeIds;
        double massKg = 1.0;
        double minDiagInertiaKgMm2 = 1.0;
        Vec initVel = motion::VNULL;
        Vec initOmegaRad = motion::VNULL;

        int resolveNode(const Vec& worldPt, bool preferInterface = true)
        {
            int bestIfNode = -1, bestAnyNode = -1;
            double bestIfDist = std::numeric_limits<double>::infinity();
            double bestAnyDist = std::numeric_limits<double>::infinity();
            const std::size_t n = preview.sourceNodeIds.size();
            for (std::size_t row = 0; row < n; ++row) {
                const int nid = preview.sourceNodeIds[row];
                const auto* loc = preview.referenceNodes.data() + 3 * row;
                const auto w = referencePose.TransformPointLocalToParent(Vec(loc[0], loc[1], loc[2]));
                const double d = (w - worldPt).Length();
                if (d < bestAnyDist) {
                    bestAnyDist = d;
                    bestAnyNode = nid;
                }
                if (flaggedRows.count(static_cast<int>(row)) && d < bestIfDist) {
                    bestIfDist = d;
                    bestIfNode = nid;
                }
            }
            int chosen = bestAnyNode;
            if (preferInterface && bestIfNode >= 0 && (bestIfDist <= 5.0 || bestIfDist <= 2.0 * std::max(1.0, bestAnyDist)))
                chosen = bestIfNode;
            if (chosen < 0)
                fail("MNF 文件不包含可用的网格节点。");
            requiredNodeIds.insert(chosen);
            return chosen;
        }
    };

    NativeMotionSystem& s;const NativeMotionInput& in;motion::SimulationConfig config;int markerCounter=0;
    std::map<int,QJsonObject> importedDefinitions;
    std::map<int,MnfNodeCatalog> importedCatalogs;
    std::set<int> hubJointIds;
    std::map<std::pair<int,int>,std::string> mnfHubs;
    std::map<int,std::string> m_bodyDriveTargetHubs;
    std::map<int,std::string> m_bodyDriveRefHubs;
    std::map<QString,std::string> m_cableBodyOverrides;
    std::map<int,std::string> m_vectorForcePartOverrides;
    std::set<int> m_upgradedContactIds;
    double m_minContactHalfThickness = 50.0;
    std::vector<NativeFlexRuntime> importedFlex;

    void readImportedDefinitions()
    {
        std::set<int> ids;
        for (const auto& value : in.document.collection("importedMnfBodies")) {
            const auto definition = value.toObject();
            if (!active(definition)) continue;
            const int id = definition.value("id").toInt(-1);
            const int target = definition.value("targetBodyId").toInt(-1);
            if (id < 0 || !ids.insert(id).second || target < 0 || !importedDefinitions.emplace(target,definition).second)
                fail("导入 MNF 柔性体的编号或目标运动体无效，或有重复绑定。");
            const auto body = std::find_if(in.bodies.begin(),in.bodies.end(),[target](const PreparedBody& value){return value.body.id==target;});
            if (body == in.bodies.end() || body->body.fixed)
                fail(QStringLiteral("MNF 柔性体 %1 需要有效的非固定目标运动体。").arg(id));
            if (std::any_of(in.geometry->flexBodies.begin(),in.geometry->flexBodies.end(),[target](const NativeFlexGeometry& autoFlex){return autoFlex.bodyId==target;}))
                fail(QStringLiteral("运动体 %1 同时绑定了自动柔性体和 MNF 柔性体。").arg(target));

            const auto file = definition.value("mnfFile").toString();
            if (file.trimmed().isEmpty())
                fail(QStringLiteral("MNF 柔性体 %1 缺少文件路径。").arg(id));
            const auto path = in.document.assetPath(file);
            const auto translation = vector(definition.value("referenceTranslationMm"));
            const auto euler = vector(definition.value("referenceEuler321Deg")) * d2r;
            const auto rotation = motion::Q_from_AngZ(euler.z()) * motion::Q_from_AngY(euler.y()) * motion::Q_from_AngX(euler.x());
            const auto srcBody = in.document.entity("bodies", target);

            MnfNodeCatalog cat;
            cat.definition = definition;
            cat.path = path;
            cat.referencePose = motion::MotionFrame<>(translation, rotation);
            cat.massKg = std::max(1e-6, body->properties.massKg);
            cat.minDiagInertiaKgMm2 = std::max({1e-3,
                body->properties.inertiaKgM2[0] * 1e6,
                body->properties.inertiaKgM2[1] * 1e6,
                body->properties.inertiaKgM2[2] * 1e6});
            cat.initVel = vector(srcBody.value("initialVelocity"));
            cat.initOmegaRad = vector(srcBody.value("initialAngularVelocity")) * d2r;

            QString previewErr;
            if (!readMnfSelection(path, definition, cat.preview, previewErr))
                fail(QStringLiteral("读取 MNF 柔性体 %1 失败：%2").arg(id).arg(previewErr));
            for (const auto& grp : cat.preview.modalBasis.attachmentGroups)
                cat.flaggedRows.insert(grp.begin(), grp.end());
            cat.allNodeIds.insert(cat.preview.sourceNodeIds.begin(), cat.preview.sourceNodeIds.end());
            importedCatalogs.emplace(target, std::move(cat));
        }

        if (!importedCatalogs.empty()) {
            for (const auto& v : in.document.collection("drives"))
                hubJointIds.insert(v.toObject().value("targetJointId").toInt(-1));
            for (const auto& v : in.document.collection("springs")) {
                const auto o = v.toObject();
                if (active(o) && o.value("springType").toString() != QLatin1String("BodyPoint"))
                    hubJointIds.insert(o.value("jointId").toInt(-1));
            }
            for (const auto& v : in.document.collection("couplings")) {
                const auto o = v.toObject();
                hubJointIds.insert(o.value("firstJointId").toInt(-1));
                hubJointIds.insert(o.value("secondJointId").toInt(-1));
            }
            for (const char* col : {"hydraulicCylinders", "ehaActuators", "emaActuators"}) {
                for (const auto& v : in.document.collection(QLatin1String(col))) {
                    const auto o = v.toObject();
                    if (active(o) && o.value("mountMode").toString("Points") == QLatin1String("Joint"))
                        hubJointIds.insert(o.value("targetJointId").toInt(-1));
                }
            }
            for (const char* col : {"hydraulicMotors", "electricMotors"}) {
                for (const auto& v : in.document.collection(QLatin1String(col))) {
                    const auto o = v.toObject();
                    if (active(o))
                        hubJointIds.insert(o.value("targetJointId").toInt(-1));
                }
            }
            for (const auto& v : in.document.collection("joints")) {
                const auto o = v.toObject();
                const auto jt = o.value("jointType").toString();
                if (jt == "Universal" || jt == "Hooke" || jt == "Planar" || jt == "Parallel" || jt == "Perpendicular"
                    || jt == "ConstantVelocity" || jt == "PointOnSurface" || jt == "PointOnCurve" || jt == "CurveOnCurve")
                    hubJointIds.insert(o.value("id").toInt(-1));
            }
        }
    }

    std::string markerOnPart(const std::string& partName, const Vec& point, const Vec& axis = motion::VECT_Z, const std::string& requested = {})
    {
        motion::adams_marker_struct m{};
        m.part_id = partName;
        fill(m.loc, point);
        fill(m.rot, axis);
        const auto id = requested.empty() ? "NATIVE_MK_" + key(markerCounter++) : requested;
        if (!s.markers_map.emplace(id, m).second) fail("重复 Marker ID。");
        return id;
    }

    std::string ensureMnfHub(int bodyId, int mnfNodeId, const Vec& hubPos)
    {
        const auto hubKey = std::make_pair(bodyId, mnfNodeId);
        const auto existing = mnfHubs.find(hubKey);
        if (existing != mnfHubs.end())
            return existing->second;

        auto& cat = importedCatalogs.at(bodyId);
        cat.requiredNodeIds.insert(mnfNodeId);
        const std::string hubName = "MNF_HUB_" + key(bodyId) + "_" + key(mnfNodeId);
        motion::adams_part_struct hub{};
        hub.fixed = false;
        hub.mass = std::max(1e-5, 1e-6 * cat.massKg);
        const double hubI = std::max(1e-2, 1e-6 * cat.minDiagInertiaKgMm2);
        hub.inertia[0] = hub.inertia[1] = hub.inertia[2] = hubI;
        const Vec vAtHub = cat.initVel + Vcross(cat.initOmegaRad, hubPos - cat.referencePose.GetPos());
        fill(hub.vel, vAtHub);
        fill(hub.omega, cat.initOmegaRad);
        hub.cm_marker_id = "CM_" + hubName;
        s.parts_map.emplace(hubName, hub);
        markerOnPart(hubName, hubPos, motion::VECT_Z, hub.cm_marker_id);

        auto weld = std::make_shared<motion::adams_joint_struct>();
        weld->id = "MNF_WELD_" + key(bodyId) + "_" + key(mnfNodeId);
        weld->type = "FIXED";
        weld->marker_I = markerOnPart(hubName, hubPos, motion::VECT_Z);
        weld->marker_J = marker(bodyId, hubPos, motion::VECT_Z, {}, mnfNodeId);
        s.joints_map.emplace(weld->id, std::move(weld));

        mnfHubs.emplace(hubKey, hubName);
        return hubName;
    }

    std::string marker(int body,const Vec& point,const Vec& axis=motion::VECT_Z,const std::string& requested={},int mnfNode=-1,bool requireRigidHub=false,std::string* outPartName=nullptr)
    {
        motion::adams_marker_struct m{};
        auto catIt = importedCatalogs.find(body);
        if (catIt != importedCatalogs.end()) {
            auto& cat = catIt->second;
            if (mnfNode>=0 && !cat.allNodeIds.count(mnfNode) && cat.definition.contains("sourceModalDigest"))
                fail(QStringLiteral("指定附着节点已不存在，请重新选择原始模态附件"));
            if (mnfNode < 0 || !cat.allNodeIds.count(mnfNode))
                mnfNode = cat.resolveNode(point, /*preferInterface=*/false);
            else
                cat.requiredNodeIds.insert(mnfNode);
            if (requireRigidHub) {
                const std::string hubPart = ensureMnfHub(body, mnfNode, point);
                if (outPartName) *outPartName = hubPart;
                return markerOnPart(hubPart, point, axis, requested);
            }
            m.flex_id = bodyKey(body);
            m.node_id = key(mnfNode);
        } else {
            if(!s.parts_map.count(bodyKey(body)))fail(QStringLiteral("Marker 引用不存在的运动体 %1。").arg(body));
            m.part_id=bodyKey(body);
            if (outPartName) *outPartName = m.part_id;
        }
        fill(m.loc,point);fill(m.rot,axis);
        const auto id=requested.empty()?"NATIVE_MK_"+key(markerCounter++):requested;
        if(!s.markers_map.emplace(id,m).second)fail("重复 Marker ID。");return id;
    }
    std::pair<std::string,std::string> endpoints(const QJsonObject& o)
    {
        if(o.contains("markerIId")||o.contains("markerJId")){
            const auto resolveRefMarker = [&](int mid) -> std::string {
                const auto mKey = "UM_" + key(mid);
                if (!s.markers_map.count(mKey)) fail("单边力元引用不存在的 Marker。");
                const auto mDef = in.document.entity("markers", mid);
                const int mBody = mDef.value("bodyId").toInt(-1);
                if (importedCatalogs.count(mBody))
                    return marker(mBody, vector(mDef.value("localPosition")), motion::VECT_Z, {}, mDef.value("mnfNodeId").toInt(-1), /*requireRigidHub=*/true);
                return mKey;
            };
            return {resolveRefMarker(o.value("markerIId").toInt(-1)),
                    resolveRefMarker(o.value("markerJId").toInt(-1))};
        }
        return {marker(o.value("bodyIId").toInt(-1),vector(o.value("localI")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true),
                marker(o.value("bodyJId").toInt(-1),vector(o.value("localJ")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true)};
    }
    void rigidBodies()
    {
        motion::adams_part_struct ground{};ground.fixed=true;s.parts_map.emplace("ground",ground);
        for(const auto& prepared:in.bodies){
            const auto& b=prepared.body;const auto& p=prepared.properties;const auto src=in.document.entity("bodies",b.id);
            if (importedCatalogs.count(b.id)) continue;
            motion::adams_part_struct part{};part.fixed=b.fixed;part.mass=p.massKg;
            for(int i=0;i<6;++i)part.inertia[i]=p.inertiaKgM2[i]*1e6;
            fill(part.vel,vector(src.value("initialVelocity")));
            fill(part.omega,vector(src.value("initialAngularVelocity"))*d2r);
            part.cm_marker_id="CM_"+key(b.id);s.parts_map.emplace(key(b.id),part);
            marker(b.id,Vec(p.centerMm[0],p.centerMm[1],p.centerMm[2]),motion::VECT_Z,part.cm_marker_id);
        }
    }
    void bodyDriveHubs()
    {
        if (importedCatalogs.empty()) return;
        for (const auto& entry : in.document.collection("bodyDrives")) {
            const auto row = entry.toObject();
            if (!active(row)) continue;
            const int did = row.value("id").toInt();
            const Vec origin = vector(row.value("origin"));
            const int tgt = row.value("targetBodyId").toInt(-1);
            if (auto it = importedCatalogs.find(tgt); it != importedCatalogs.end()) {
                const int nid = it->second.resolveNode(origin, true);
                m_bodyDriveTargetHubs.emplace(did, ensureMnfHub(tgt, nid, origin));
            }
            const int ref = row.value("referenceBodyId").toInt(-1);
            if (auto it = importedCatalogs.find(ref); it != importedCatalogs.end()) {
                const int nid = it->second.resolveNode(origin, true);
                m_bodyDriveRefHubs.emplace(did, ensureMnfHub(ref, nid, origin));
            }
        }
    }
    void cableHubs()
    {
        if (importedCatalogs.empty()) return;
        resolveCableBodyOverrides(
            in.document,
            [&](int bodyId, const motion::MotionVector<>& worldPt) -> std::string {
                auto it = importedCatalogs.find(bodyId);
                if (it == importedCatalogs.end()) return {};
                const int nid = it->second.resolveNode(worldPt, false);
                return ensureMnfHub(bodyId, nid, worldPt);
            },
            m_cableBodyOverrides);
    }
    void mnfBodies()
    {
        for (const auto& prepared : in.bodies) {
            const auto catIt = importedCatalogs.find(prepared.body.id);
            if (catIt == importedCatalogs.end()) continue;
            const auto& cat = catIt->second;
            importedFlex.push_back(buildImportedMnfFlex(
                s, prepared, cat.definition, cat.path, cat.referencePose,
                cat.initVel, cat.initOmegaRad, cat.requiredNodeIds));
            // 资产编号只在本次求解有效；模态曲线和云图始终归原自动柔性体实体。
            for (const auto& value : in.document.collection("autoFlexBodies")) {
                const auto automatic = value.toObject();
                if (active(automatic) && automatic.value("targetBodyId").toInt(-1) == prepared.body.id) {
                    importedFlex.back().id = automatic.value("id").toInt();
                    break;
                }
            }
            s.importedMnfBodyIds.insert(prepared.body.id);
        }
    }
    void frictionLimit(const QJsonObject& o,motion::adams_joint_struct& target)
    {
        const auto type=o.value("jointType").toString();const auto f=o.value("friction").toObject();
        const bool supportsFriction=type=="Revolute"||type=="Translational"||type=="Cylindrical";
        target.has_friction=supportsFriction&&f.value("enabled").toBool();
        target.mu_static=f.value("staticCoefficient").toDouble();target.mu_kinetic=f.value("kineticCoefficient").toDouble();
        const auto problem=jointFrictionIssue(o);
        if (!problem.isEmpty()) fail(o.value("name").toString()+" · "+problem);
        const auto damping=jointDamping(o);
        target.viscous_friction=type=="Cylindrical"?0.:1000.*(type=="Translational"?damping.translation:damping.rotation);
        target.friction_radius=f.value("effectiveRadius").toDouble();
        target.use_stiction_constraint=target.has_friction&&!config.use_preset&&config.integrator.type==motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED&&config.solver.type==motion::MotionSolver::Type::PSOR;
        const auto l=o.value("limit").toObject();
        target.has_limit=l.value("enabled").toBool()&&(type=="Revolute"||type=="Translational");
        target.lower_limit_enabled=target.has_limit&&l.value("lowerEnabled").toBool();
        target.upper_limit_enabled=target.has_limit&&l.value("upperEnabled").toBool();
        const double angle=type=="Revolute"?d2r:1;
        const double force=type=="Revolute"?1000*r2d:1000;
        target.lower_limit=l.value("lowerValue").toDouble()*angle;target.upper_limit=l.value("upperValue").toDouble()*angle;
        target.limit_penalty_only=l.value("penaltyOnly").toBool();
        target.lower_limit_cushion=l.value("lowerCushion").toDouble()*angle;target.upper_limit_cushion=l.value("upperCushion").toDouble()*angle;
        target.lower_limit_stiffness=l.value("lowerStiffness").toDouble()*force;target.upper_limit_stiffness=l.value("upperStiffness").toDouble()*force;
        target.lower_limit_damping=l.value("lowerDamping").toDouble()*force;target.upper_limit_damping=l.value("upperDamping").toDouble()*force;
        if(target.lower_limit_enabled&&target.upper_limit_enabled&&target.lower_limit>target.upper_limit)fail("限位下限大于上限。");
        if(target.limit_penalty_only&&((target.lower_limit_enabled&&(target.lower_limit_cushion<=0||target.lower_limit_stiffness<=0))||(target.upper_limit_enabled&&(target.upper_limit_cushion<=0||target.upper_limit_stiffness<=0))))fail("纯软限位的启用侧需要正刚度和正缓冲区宽度。");
    }
    void joints()
    {
        const std::map<QString,std::string> types{{"Revolute","REVOLUTE"},{"Translational","TRANSLATIONAL"},{"Cylindrical","CYLINDRICAL"},{"Spherical","SPHERICAL"},{"Fixed","FIXED"},{"Universal","UNIVERSAL"},{"PointPlane","POINTPLANE"},{"Parallel","PARALLEL"},{"Perpendicular","PERPENDICULAR"},{"Direction","ORIENTATION"},{"ConstantVelocity","CONVEL"},{"Hooke","HOOKE"},{"Screw","SCREW"},{"Planar","PLANAR"},{"PointLine","POINTLINE"},{"PointOnSurface","POINTONSURFACE"},{"PointOnCurve","POINTONCURVE"},{"CurveOnCurve","CURVEONCURVE"}};
        for(const auto& value:in.document.collection("joints")){
            const auto o=value.toObject();if(!active(o))continue;
            const int id=o.value("id").toInt();const QString type=o.value("jointType").toString();
            if(type=="Gear")fail(QStringLiteral("运动副 %1 是旧裸 Gear 类型，原格式缺少两侧齿轮轴心定义。请使用 couplings 中引用两个旋转副的 Gear 齿轮耦合；不能假设两个轴心重合。").arg(id));
            auto found=types.find(type);
            if(found==types.end())fail(QStringLiteral("运动副 %1 的类型 %2 在引擎中没有有效约束实现；没有忽略该运动副。").arg(id).arg(type));
            std::shared_ptr<motion::adams_joint_struct> joint;
            Vec axisI=unit(o.value("axis")),axisJ=axisI;
            if(type=="Universal"||type=="Hooke"){
                auto u=std::make_shared<motion::adams_universal_joint_struct>();
                u->axial_I=unit(o.value("actionSpin"));u->axial_J=unit(o.value("baseSpin"));u->has_axial_I=u->has_axial_J=true;
                axisI=unit(o.value("actionPin"),motion::VECT_X);axisJ=unit(o.value("basePin"),motion::VECT_Y);joint=u;
            }else if(type=="Screw"){
                auto screw=std::make_shared<motion::adams_screw_joint_struct>();screw->pitch=o.value("lead").toDouble();screw->has_pitch=true;joint=screw;
            }else joint=std::make_shared<motion::adams_joint_struct>();
            if(type=="Planar")axisJ=-axisI;
            if(type=="Perpendicular"||type=="ConstantVelocity"){
                axisI=unit(o.value("actionVector"));axisJ=unit(o.value("baseVector"),type=="Perpendicular"?motion::VECT_X:motion::VECT_Z);
                if(type=="ConstantVelocity"&&axisI.Dot(axisJ)<0)axisJ=-axisJ;
            }
            const auto origin=vector(o.value("origin"));
            joint->id=key(id);joint->type=found->second;
            frictionLimit(o,*joint);
            const int actionBody = o.value("actionBodyId").toInt(-1), baseBody = o.value("baseBodyId").toInt(-1);
            const auto buildJointEndpointMarker = [&](int body, const Vec& axis) -> std::string {
                auto catIt = importedCatalogs.find(body);
                if (catIt == importedCatalogs.end())
                    return marker(body, origin, axis);
                auto& cat = catIt->second;
                int node = cat.definition.value("jointBindings").toObject().value(QString::number(id)).toInt(-1);
                if (node>=0 && !cat.allNodeIds.count(node) && cat.definition.contains("sourceModalDigest"))
                    fail(QStringLiteral("运动副原始附着节点已不存在，请核对接口"));
                if (node < 0 || !cat.allNodeIds.count(node))
                    node = cat.resolveNode(origin, /*preferInterface=*/true);
                else
                    cat.requiredNodeIds.insert(node);
                if (hubJointIds.count(id)) {
                    const std::string hubPart = ensureMnfHub(body, node, origin);
                    return markerOnPart(hubPart, origin, axis);
                }
                return marker(body, origin, axis, {}, node);
            };
            joint->marker_I = buildJointEndpointMarker(actionBody, axisI);
            joint->marker_J = buildJointEndpointMarker(baseBody, axisJ);
            const auto geo=in.geometry->joints.find(id);
            if(geo!=in.geometry->joints.end()){
                const auto& g=geo->second;
                if(type=="PointOnSurface"){
                    joint->has_surface=true;joint->surface_nodes=g.surface.nodes;joint->surface_elems=g.surface.triangles;
                    joint->surface_boundary_edges=g.surface.boundaryEdges;joint->surface_boundary_inward=g.surface.boundaryInward;
                }else if(type=="PointOnCurve"){
                    joint->has_curve=true;
                    const auto& nodes=g.curveJ.nodes;
                    if(nodes.size()==6) {
                        // 外部准备的直边可能只带两个端点。按几何适配层的采样密度等分，
                        // 防止最近点搜索在靠近端点时提前吸附。保留两个端点和越界容差。
                        const double length=std::hypot(nodes[3]-nodes[0],nodes[4]-nodes[1],nodes[5]-nodes[2]);
                        if(!std::isfinite(length) || length<=1.e-9)
                            fail(QStringLiteral("点在线上副 %1 的直线段无效。").arg(id));
                        const int count=int(std::clamp(std::ceil(length/.02),32.,4096.));
                        joint->curve_nodes.reserve(3*count);
                        for(int k=0;k<count;++k) {
                            const double fraction=double(k)/(count-1);
                            for(int c=0;c<3;++c)
                                joint->curve_nodes.push_back(k==count-1?nodes[c+3]:nodes[c]+fraction*(nodes[c+3]-nodes[c]));
                        }
                    } else joint->curve_nodes=nodes;
                }else if(type=="CurveOnCurve"){
                    joint->has_curve_pair=true;joint->curve_nodes_I=g.curveI.nodes;joint->curve_nodes_J=g.curveJ.nodes;
                    joint->curve_samples_I=g.curveI.samples;joint->curve_samples_J=g.curveJ.samples;
                    joint->curve_I_closed=g.curveI.closed;joint->curve_J_closed=g.curveJ.closed;joint->allow_sliding=o.value("allowSliding").toBool();
                }
            }
            s.joints_map.emplace(key(id),std::move(joint));
        }
    }
    void couplings()
    {
        for(const auto& value:in.document.collection("couplings")){
            const auto o=value.toObject();if(!active(o))continue;
            const int id=o.value("id").toInt();
            const auto a=s.joints_map.find(key(o.value("firstJointId").toInt(-1))),b=s.joints_map.find(key(o.value("secondJointId").toInt(-1)));
            if(a==s.joints_map.end()||b==s.joints_map.end())fail(QStringLiteral("耦合副 %1 缺少目标运动副。").arg(id));
            const auto type=o.value("couplingType").toString();std::shared_ptr<motion::adams_joint_struct> coupling;
            if(type=="GearRack"){
                auto p=std::make_shared<motion::adams_rackpin_joint_struct>();p->R=o.value("radius").toDouble();p->has_R=true;
                p->alpha=o.value("pressureAngleDeg").toDouble(0.0)*d2r;p->beta=o.value("helixAngleDeg").toDouble(0.0)*d2r;
                p->phase=o.value("phaseDeg").toDouble(0.0)*d2r;p->checkphase=o.value("checkPhase").toBool(false);
                p->type="RACKPIN";coupling=p;
            }else if(type=="Gear"){
                auto p=std::make_shared<motion::adams_gear_joint_struct>();const double ratio=o.value("gearRatio").toDouble(1);
                p->tau=std::abs(ratio);p->has_tau=true;p->epicyclic=ratio<0;
                p->alpha=o.value("pressureAngleDeg").toDouble(0.0)*d2r;p->beta=o.value("helixAngleDeg").toDouble(0.0)*d2r;
                p->phase=o.value("phaseDeg").toDouble(0.0)*d2r;p->checkphase=o.value("checkPhase").toBool(false);
                p->z1=o.value("toothCount1").toDouble();p->z2=o.value("toothCount2").toDouble();p->r1=o.value("pitchRadius1").toDouble();p->r2=o.value("pitchRadius2").toDouble();
                p->has_z1=p->z1>0;p->has_z2=p->z2>0;p->has_r1=p->r1>0;p->has_r2=p->r2>0;p->type="GEAR";coupling=p;
            }else if(type=="Cable"){
                auto p=std::make_shared<motion::adams_cable_joint_struct>();p->joint_1=a->first;p->joint_2=b->first;p->ratio=o.value("ratio").toDouble(1);p->reverse=o.value("reverse").toBool();p->type="CABLE";coupling=p;
            }else fail("未知耦合副类型："+type);
            coupling->id="CP_"+key(id);coupling->marker_I=a->second->marker_I;coupling->marker_J=b->second->marker_I;
            s.joints_map.emplace(coupling->id,coupling);
        }
    }
    void drives()
    {
        std::set<std::pair<int,bool>> controlled;
        for(const auto& value:in.document.collection("drives")){
            const auto o=value.toObject();if(!active(o))continue;
            const int id=o.value("id").toInt(),target=o.value("targetJointId").toInt(-1);
            const auto joint=s.joints_map.find(key(target));
            if(joint==s.joints_map.end())fail(QStringLiteral("驱动 %1 引用的运动副不存在。").arg(id));
            if(joint->second->type!="REVOLUTE"&&joint->second->type!="TRANSLATIONAL"&&joint->second->type!="CYLINDRICAL"&&joint->second->type!="SCREW")fail(QStringLiteral("驱动 %1 的目标副不可驱动。").arg(id));
            motion::adams_motion_struct d;d.id=key(id);d.marker_I=joint->second->marker_I;d.marker_J=joint->second->marker_J;d.resolved_joint_id=joint->first;
            d.is_rotation=o.value("motionType").toString()=="Rotation";d.is_translation=!d.is_rotation;
            if((joint->second->type=="REVOLUTE"&&!d.is_rotation)||(joint->second->type=="TRANSLATIONAL"&&d.is_rotation))
                fail(QStringLiteral("驱动 %1 的方向不属于目标运动副的自由度。").arg(id));
            const auto mode=o.value("controlMode").toString("Position");d.is_speed=mode=="Velocity";d.is_position=mode=="Position";
            const bool effort=mode=="Force"||mode=="Torque";
            if(!d.is_speed&&!d.is_position&&!effort)fail(QStringLiteral("驱动 %1 的加速度模式没有引擎接口（原求解线程也不支持）。").arg(id));
            if(!controlled.emplace(target,d.is_rotation).second)fail("同一自由度不能被两个驱动重复控制。");
            if(effort)continue; // Actual force motors are created after parser assembly.
            const double scale=d.is_rotation?d2r:1;
            d.x_table=array(o.value("driveTableX"));d.f_table=array(o.value("driveTableY"),scale);d.has_table=!d.x_table.empty()||!d.f_table.empty();
            bool number=false;const QString expression=o.value("expression").toString("0");const double constant=expression.toDouble(&number);
            if(number || usesPhysicalInput(expression))d.func_value=constant*scale;else d.function_expr=formula(expression,scale);
            s.motions_map.emplace(d.id,std::move(d));
        }
    }
    void markers()
    {
        for(const auto& value:in.document.collection("markers")){
            const auto o=value.toObject();const auto q=o.value("localRotation").toObject();
            QQuaternion rotation(q.value("w").toDouble(1),q.value("x").toDouble(),q.value("y").toDouble(),q.value("z").toDouble());
            if(rotation.lengthSquared()<1e-20)fail("Marker 四元数不能为零。");
            const auto z=rotation.normalized().rotatedVector(QVector3D(0,0,1));
            marker(o.value("bodyId").toInt(-1),vector(o.value("localPosition")),Vec(z.x(),z.y(),z.z()),"UM_"+key(o.value("id").toInt()),o.value("mnfNodeId").toInt(-1));
        }
    }
    void springs()
    {
        for(const auto& value:in.document.collection("springs")){
            const auto o=value.toObject();if(!active(o))continue;
            motion::ADMSpring spring;spring.id=key(o.value("id").toInt());
            const auto type=o.value("springType").toString();const bool torsion=type=="Torsional";
            if(type=="BodyPoint"){
                const auto ends=endpoints(o);spring.marker_I=ends.first;spring.marker_J=ends.second;spring.dof_type="MARKER";
            }else{
                const auto joint=s.joints_map.find(key(o.value("jointId").toInt(-1)));
                if(joint==s.joints_map.end())fail("弹簧引用不存在的运动副。");
                if(torsion){spring.marker_I=joint->second->marker_I;spring.marker_J=joint->second->marker_J;spring.dof_type="TORSION";}
                else{
                    // The generic AXIAL helper in Parser uses marker local X;
                    // the UI joint direction is its global Z axis. Specify the
                    // actual endpoints so a spring follows its selected joint.
                    const auto definition=in.document.entity("joints",o.value("jointId").toInt(-1));
                    const auto origin=vector(definition.value("origin"));
                    const auto axis=unit(definition.value("axis"),unit(definition.value("baseSpin")));
                    spring.marker_I=marker(definition.value("actionBodyId").toInt(-1),origin,axis,{},-1,/*requireRigidHub=*/true);
                    spring.marker_J=marker(definition.value("baseBodyId").toInt(-1),origin+axis*o.value("installValue").toDouble(),axis,{},-1,/*requireRigidHub=*/true);
                    spring.dof_type="MARKER";
                }
            }
            spring.k=o.value("stiffness").toDouble()*1000*(torsion?r2d:1);
            spring.c_linear=o.value("dampingEnabled").toBool(true)?o.value("damping").toDouble()*1000*(torsion?r2d:1):0;
            spring.free_length=o.value("freeValue").toDouble()*(torsion?d2r:1);
            const double preload=o.value("preload").toDouble()*1000;
            const bool hasVelCurve = MxMotionExt::SpringVelocityCurveLaw::fromJson(o.value("velocityCurve").toObject()).hasActiveCurve();
            if(std::abs(spring.k)>1e-12)spring.free_length+=preload/spring.k;
            else if(std::abs(preload)>1e-12 && !hasVelCurve)fail("零刚度弹簧的预载不能折算；请使用显式力函数。");
            spring.install_length=o.value("installValue").toDouble()*(torsion?d2r:1);
            spring.x_table=array(o.value("tableX"),torsion?d2r:1);spring.f_table=array(o.value("tableY"),1000);
            spring.has_table=!spring.x_table.empty()||!spring.f_table.empty();
            auto springFormula=[&](QString expression){
                if (usesPhysicalInput(expression)) return std::string{};
                if(torsion)expression.replace(QRegularExpression(QStringLiteral("\\b([xv])\\b")),QStringLiteral("(\\1*57.29577951308232)"));
                return formula(expression,1000);
            };
            spring.force_function=springFormula(o.value("forceFunction").toString());
            if(o.value("dampingEnabled").toBool(true))spring.damping_function=springFormula(o.value("dampingFunction").toString());
            spring.has_function=!spring.force_function.empty();spring.model_type=spring.has_table?"TABLE":spring.has_function?"FUNCTION":"LINEAR";
            // Original solver admits direction settings but never forwards them.
            // Do not pretend an unused one-sided flag changes the spring law.
            const auto direction=o.value("springDirectionMode").toString("Bidirectional");
            const auto dampingDirection=o.value("dampingDirectionMode").toString("Bidirectional");
            if(direction!="Bidirectional"||dampingDirection!="Bidirectional")fail("原弹簧的单向选项没有引擎容器语义；只拉连接请使用独立只拉绳索，止挡请使用独立止挡。");
            s.springs_map.emplace(spring.id,std::move(spring));
        }
    }
    void forces()
    {
        for(const auto& value:in.document.collection("scalarForces")){
            const auto o=value.toObject();if(!active(o))continue;const auto p=endpoints(o);
            motion::ADMScalarForce f;f.id=key(o.value("id").toInt());f.marker_I=p.first;f.marker_J=p.second;
            f.direction_mode=o.value("directionMode").toInt();f.direction=vector(o.value("fixedDirection"),motion::VECT_Z);
            f.magnitude=o.value("magnitude").toDouble()*1000;f.force_function=formula(legacyInput(o.value("forceFunction").toString()),1000);f.action_only=o.value("actionOnly").toBool();s.scalar_forces_map.emplace(f.id,f);
        }
        for(const auto& value:in.document.collection("scalarTorques")){
            const auto o=value.toObject();if(!active(o))continue;const auto p=endpoints(o);
            motion::ADMScalarTorque f;f.id=key(o.value("id").toInt());f.marker_I=p.first;f.marker_J=p.second;
            f.axis_mode=o.value("axisMode").toInt();f.axis=vector(o.value("fixedAxis"),motion::VECT_Z);
            f.magnitude=o.value("magnitude").toDouble()*1000;f.torque_function=formula(legacyInput(o.value("torqueFunction").toString()),1000);f.action_only=o.value("actionOnly").toBool();s.scalar_torques_map.emplace(f.id,f);
        }
        for(const auto& value:in.document.collection("threePointForces")){
            const auto o=value.toObject();if(!active(o))continue;motion::ADMThreePointForce f;f.id=key(o.value("id").toInt());
            f.marker_I=marker(o.value("bodyIId").toInt(-1),vector(o.value("localI")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.marker_origin=marker(o.value("originBodyId").toInt(-1),vector(o.value("localOrigin")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.marker_target=marker(o.value("targetBodyId").toInt(-1),vector(o.value("localTarget")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.magnitude=o.value("magnitude").toDouble()*1000;f.force_function=formula(legacyInput(o.value("forceFunction").toString()),1000);s.three_point_forces_map.emplace(f.id,f);
        }
        for(const auto& value:in.document.collection("threePointTorques")){
            const auto o=value.toObject();if(!active(o))continue;motion::ADMThreePointTorque f;f.id=key(o.value("id").toInt());
            f.marker_I=marker(o.value("bodyIId").toInt(-1),vector(o.value("localI")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.marker_origin=marker(o.value("originBodyId").toInt(-1),vector(o.value("localOrigin")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.marker_target=marker(o.value("targetBodyId").toInt(-1),vector(o.value("localTarget")),motion::VECT_Z,{},-1,/*requireRigidHub=*/true);
            f.magnitude=o.value("magnitude").toDouble()*1000;f.torque_function=formula(legacyInput(o.value("torqueFunction").toString()),1000);s.three_point_torques_map.emplace(f.id,f);
        }
        for(const auto& value:in.document.collection("vectorForces")){
            const auto o=value.toObject();if(!active(o))continue;const auto type=o.value("loadType").toString("Force");
            const int fid=o.value("id").toInt();
            const auto prepared=in.geometry->preparedPressures.find(fid);
            if((prepared!=in.geometry->preparedPressures.end() && prepared->second!=o) ||
               (prepared==in.geometry->preparedPressures.end() && (o.contains("pressureFace") || o.contains("pressureAreaMm2") ||
                    o.contains("pressureMPa") || o.contains("pressureExpression"))))
                fail(QString("平面压力 #%1 的受压面或输入已改变，请重新准备装配几何后再求解。").arg(fid));
            // 气动力在每次位置、速度试算时重新计算，不能重复施加普通矢量力。
            if(type=="Aerodynamic")continue;
            // 独立双标记的衬套由 prepareMarkerFields 统一装配，禁止重复施力。
            if(type=="Bushing" && (o.contains("markerIId") || o.contains("markerJId")))continue;
            const int body=o.value("bodyId").toInt(-1);const auto point=vector(o.value("actionPoint")),axis=unit(o.value("direction"));
            std::string hostPart;
            const auto m=marker(body,point,axis,{},-1,/*requireRigidHub=*/true,&hostPart);const auto id=key(fid);
            if (!hostPart.empty()) m_vectorForcePartOverrides[fid] = hostPart;
            if(type=="Bushing"){
                motion::adams_bushing_struct b{};b.id=id;b.marker_I=m;b.marker_J=marker(o.value("baseBodyId").toInt(-1),point,axis,{},-1,/*requireRigidHub=*/true);
                const auto k=array(o.value("stiffness"),1000),c=array(o.value("damping"),1000),f=array(o.value("preloadForce"),1000),t=array(o.value("preloadTorque"),1000);
                for(int i=0;i<6;++i){b.K[i]=i<(int)k.size()?k[i]:0;b.C[i]=i<(int)c.size()?c[i]:0;}
                for(int i=0;i<3;++i){b.F0[i]=i<(int)f.size()?f[i]:0;b.T0[i]=i<(int)t.size()?t[i]:0;}
                b.has_K=!k.empty();b.has_C=!c.empty();b.has_F0=!f.empty();b.has_T0=!t.empty();b.has_D0=o.value("applyOffset").toBool();fill(b.D0,vector(o.value("offset")));s.bushings_map.emplace(id,b);
            }else if(type=="Force"||type=="Torque"){
                const bool constant=o.value("magnitudeMode").toString("Constant")=="Constant";
                const auto expr=constant?std::string():formula(legacyInput(o.value("expression").toString()),1000);
                if(type=="Force"){motion::ADMForce f;f.id=id;f.ref_marker=m;f.direction=axis;f.magnitude=constant?o.value("magnitude").toDouble()*1000:0;f.force_function=expr;s.forces_map.emplace(id,f);}
                else{motion::ADMTorque f;f.id=id;f.ref_marker=m;f.direction=axis;f.magnitude=constant?o.value("magnitude").toDouble()*1000:0;f.force_function=expr;s.torques_map.emplace(id,f);}
            }else fail(QStringLiteral("力元 %1 的类型 %2 没有实际引擎映射，不能按力矩冒充求解。").arg(QString::fromStdString(id),type));
        }
    }
    void contacts()
    {
        std::set<int> flexBodyIds;
        for (const auto& fb : in.geometry->flexBodies)
            flexBodyIds.insert(fb.bodyId);

        bool hasExplicitAnalytic = false;
        std::map<int, QJsonObject> primBodyMat;
        std::set<int> meshContactBodies;
        std::set<std::pair<int, int>> seenPrimPairs;
        std::set<int> candidateUpgrades;

        for (const auto& value : in.document.collection("contacts")) {
            const auto o = value.toObject();
            if (!active(o) || isFlexContact(in.document,o)) continue;
            if (o.contains("analyticContact")) {
                hasExplicitAnalytic = true;
                const auto opt = o.value("analyticContact").toObject();
                for (const char* end : {"actionShape", "baseShape"}) {
                    const auto sh = opt.value(QLatin1String(end)).toObject();
                    if (sh.value("kind").toString() == "Sphere")
                        m_minContactHalfThickness = std::min(m_minContactHalfThickness, std::max(0.5, sh.value("radius").toDouble(10.0)));
                    else {
                        const auto sz = vector(sh.value("size"), Vec(20, 20, 20));
                        m_minContactHalfThickness = std::min(m_minContactHalfThickness, std::max(0.5, 0.5 * std::min({sz.x(), sz.y(), sz.z()})));
                    }
                }
                continue;
            }
            const int cid = o.value("id").toInt();
            const int a = o.value("actionBodyId").toInt(-1), b = o.value("baseBodyId").toInt(-1);
            if (in.geometry->bodyMeshes.count(a))
                m_minContactHalfThickness = std::min(m_minContactHalfThickness, std::max(0.5, in.geometry->bodyMeshes.at(a).primitive.minHalfThickness));
            if (in.geometry->bodyMeshes.count(b))
                m_minContactHalfThickness = std::min(m_minContactHalfThickness, std::max(0.5, in.geometry->bodyMeshes.at(b).primitive.minHalfThickness));

            const bool canPrim = !hasExplicitAnalytic && a >= 0 && b >= 0 && a != b
                && !importedDefinitions.count(a) && !importedDefinitions.count(b)
                && !flexBodyIds.count(a) && !flexBodyIds.count(b)
                && in.geometry->bodyMeshes.count(a) && in.geometry->bodyMeshes.count(b)
                && in.geometry->bodyMeshes.at(a).primitive.kind != DetectedContactPrimitive::Kind::None
                && in.geometry->bodyMeshes.at(b).primitive.kind != DetectedContactPrimitive::Kind::None
                && seenPrimPairs.insert(std::minmax(a, b)).second;

            if (canPrim) {
                const auto curveLaw = MxMotionExt::ContactVelocityCurveLaw::fromJson(o.value("contactCurve").toObject());
                QJsonObject mKey{
                    {"k", o.value("stiffness").toDouble(100000.0)},
                    {"c", o.value("materialDamping").toDouble(0.05)},
                    {"e", o.value("forceExponent").toDouble(1.5)},
                    {"d", o.value("penetrationDepth").toDouble(0.1)},
                    {"f", o.value("frictionEnabled").toBool(false)},
                    {"s", o.value("staticFriction").toDouble(0.3)},
                    {"dk", o.value("dynamicFriction").toDouble(0.2)},
                    {"curveTag", curveLaw.hasActiveCurve() || o.value("normalLaw")=="PowerStep" ? cid : -1}};
                bool matCompat = true;
                for (int bid : {a, b}) {
                    auto it = primBodyMat.find(bid);
                    if (it != primBodyMat.end() && it->second != mKey)
                        matCompat = false;
                }
                if (matCompat) {
                    primBodyMat[a] = mKey;
                    primBodyMat[b] = mKey;
                    candidateUpgrades.insert(cid);
                    continue;
                }
            }
            meshContactBodies.insert(a);
            meshContactBodies.insert(b);
        }

        if (!hasExplicitAnalytic) {
            for (const auto& value : in.document.collection("contacts")) {
                const auto o = value.toObject();
                const int cid = o.value("id").toInt();
                if (!candidateUpgrades.count(cid)) continue;
                const int a = o.value("actionBodyId").toInt(-1), b = o.value("baseBodyId").toInt(-1);
                if (!meshContactBodies.count(a) && !meshContactBodies.count(b))
                    m_upgradedContactIds.insert(cid);
            }
        }

        for(const auto& value:in.document.collection("contacts")){
            const auto o=value.toObject();
            if(!active(o)||isFlexContact(in.document,o)||o.contains("analyticContact")||m_upgradedContactIds.count(o.value("id").toInt()))continue;
            motion::adams_contact_struct c;
            const int a=o.value("actionBodyId").toInt(-1),b=o.value("baseBodyId").toInt(-1);
            c.id=key(o.value("id").toInt());c.body_I=bodyKey(a);c.body_J=bodyKey(b);
            c.is_static_I=s.parts_map.at(c.body_I).fixed;c.is_static_J=s.parts_map.at(c.body_J).fixed;
            const QString geomMode = resolveContactGeometryMode(o);
            if (geomMode == QLatin1String("ExactMesh")) {
                c.is_convex_I = false;
                c.is_convex_J = false;
            } else if (geomMode == QLatin1String("ConvexHull")) {
                c.is_convex_I = true;
                c.is_convex_J = true;
            } else {
                // Auto 模式：固定体在 Parse 中直接建静态精确 BVH；动态体先挂轻量占位凸包，
                // Parse 后由 buildSmartContactCollisionShapes 按分件凸度自动选择单凸包 / SteppedZ / 缓存 HACDv2。
                c.is_convex_I = !c.is_static_I;
                c.is_convex_J = !c.is_static_J;
            }
            motion::utils::ApplyContactFrictionSettings(c,o.value("frictionEnabled").toBool(),o.value("staticFriction").toDouble(.3),o.value("dynamicFriction").toDouble(.3));
            const double depth=o.value("penetrationDepth").toDouble(.1);
            const double kRaw = o.value("stiffness").toDouble(100000.0);
            const double kUse = (kRaw > 0.0) ? kRaw : 100000.0;
            const double cUse = std::max(0.0, o.value("materialDamping").toDouble(0.05));
            const double eRaw = o.value("forceExponent").toDouble(1.5);
            motion::utils::ApplyImpactContactSettings(c, kUse*1000, cUse*1000, eRaw > 0.0 ? eRaw : 1.5, depth>0?depth:.1);
            const auto& ma=in.geometry->bodyMeshes.at(a);const auto& mb=in.geometry->bodyMeshes.at(b);
            c.nodes_I=ma.nodes;c.elems_I=ma.triangles;c.nodes_J=mb.nodes;c.elems_J=mb.triangles;c.has_nodes_I=c.has_elems_I=c.has_nodes_J=c.has_elems_J=true;s.contacts_map.emplace(c.id,c);
        }
    }
    void unilateral()
    {
        for(const auto& value:in.document.collection("tensionCables")){
            const auto o=value.toObject();if(!active(o))continue;const auto p=endpoints(o);motion::ADMTensionCable cable;
            cable.id=key(o.value("id").toInt());cable.marker_I=p.first;cable.marker_J=p.second;
            const auto& locI=s.markers_map.at(p.first).loc;
            const auto& locJ=s.markers_map.at(p.second).loc;
            cable.free_length=resolveTensionCableFreeLength(
                o, motion::MotionVector<>(locI[0],locI[1],locI[2]),
                motion::MotionVector<>(locJ[0],locJ[1],locJ[2]),
                o.value("stiffness").toDouble());
            cable.stiffness=o.value("stiffness").toDouble()*1000;
            cable.damping=o.value("damping").toDouble()*1000;cable.engagement_width=o.value("engagementWidth").toDouble();s.tension_cables_map.emplace(cable.id,cable);
        }
        for(const auto& value:in.document.collection("softStops")){
            const auto o=value.toObject();if(!active(o))continue;const auto p=endpoints(o);motion::ADMSoftStop stop;
            stop.id=key(o.value("id").toInt());stop.marker_I=p.first;stop.marker_J=p.second;
            stop.direction=unit(o.value("direction"),motion::VECT_X);stop.direction_mode=o.value("directionMode").toInt(1);stop.side=o.value("side").toInt(1);
            stop.stop_position=o.value("stopPosition").toDouble();stop.stiffness=o.value("stiffness").toDouble()*1000;stop.exponent=o.value("exponent").toDouble(1.5);
            stop.damping=o.value("damping").toDouble()*1000;stop.damping_depth=o.value("dampingDepth").toDouble();
            stop.x_table=array(o.value("tableX"));stop.f_table=array(o.value("tableY"),1000);stop.has_table=o.value("hasTable").toBool(!stop.x_table.empty()||!stop.f_table.empty());s.soft_stops_map.emplace(stop.id,stop);
        }
    }
};

void recordNestedBodies(NativeMotionSystem& system)
{
    recordNativeEffortMotors(system);
    recordNativeHydraulics(system);
    sampleNativeCables(system, system.GetMotionTime());
    // Modal assemblies take ownership of their interface bodies. The engine's
    // standard recorder visits top-level bodies only, so record these same real
    // body/marker states here without duplicating top-level samples.
    const double time=system.GetMotionTime();
    for(const auto& item:system.nativeBodies){
        auto& history=system.body_results[key(item.first)];
        if(history.data.empty()||history.data.back().time<time){
            motion::body_result value{};value.time=time;system.FillKinematicsFromFrame(*item.second,value.cm);
            const auto delta=item.second->GetPos()-item.second->GetOriginPos();value.cm.dpos={delta.x(),delta.y(),delta.z()};
            value.kinetic_energy=item.second->GetKineticEnergy();value.potential_energy=-item.second->GetMass()*system.Get_G_acc().Dot(item.second->GetPos());
            history.body_id=key(item.first);history.data.push_back(value);
        }
        for(const auto& marker:item.second->GetMarkerList()){
            const auto name=marker->GetNameString();if(name.rfind("UM_",0)!=0)continue;
            auto& mh=system.marker_results[name];if(!mh.data.empty()&&mh.data.back().time>=time)continue;
            motion::marker_result value{};value.time=time;system.FillKinematicsFromMarker(marker.get(),value.kinematic);mh.marker_id=name;mh.data.push_back(value);
        }
    }
    for(const auto& item:system.nativeMotors){
        const auto definition=system.motions_map.find(key(item.first));
        if(definition==system.motions_map.end()||!definition->second.is_speed)continue;
        auto& history=system.motion_results[key(item.first)];if(history.data.empty())continue;
        auto& sample=history.data.back();
        // Speed motors do not fill imposed_value in the engine recorder. Their
        // integrated physical coordinate is available directly on the motor.
        if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(item.second))sample.imposed_value=motor->GetMotorRot();
        else if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(item.second))sample.imposed_value=motor->GetMotorPos();
    }
    for(const auto& item:system.nativeJoints){
        auto& history=system.joint_results[item.first];
        if(!history.data.empty()&&history.data.back().time>=time)continue;
        const auto definition=system.joints_map.at(item.first);
        const auto findMarker=[&](const std::string& id){
            auto marker=system.SearchMarker(id.c_str());
            if(!marker)for(const auto& body:system.nativeBodies)for(const auto& candidate:body.second->GetMarkerList())if(candidate->GetNameString()==id)return candidate;
            return marker;
        };
        const auto a=findMarker(definition->marker_I),b=findMarker(definition->marker_J);
        if(!a||!b)fail("几何运动副结果的 Marker 不存在。");
        motion::joint_result value{};value.time=time;value.marker_I=definition->marker_I;value.marker_J=definition->marker_J;
        system.FillKinematicsFromMarker(a.get(),value.node_I);system.FillKinematicsFromMarker(b.get(),value.node_J);
        if(const auto link=std::dynamic_pointer_cast<motion::MotionLink>(item.second)){
            const auto rotation=link->GetLinkAbsoluteCoords().rot;
            const auto force=rotation.Rotate(link->Get_react_force()),torque=rotation.Rotate(link->Get_react_torque());
            value.reaction_force={force.x(),force.y(),force.z()};value.reaction_torque={torque.x(),torque.y(),torque.z()};
        }
        history.id=item.first;history.type=definition->type;history.data.push_back(value);
    }
}

void assembleInitialState(NativeMotionSystem& system)
{
    if (system.rigidInterfaceFlex.empty()) {
        system.projectAcceptedPositions(false);
        system.Setup();
        system.Update();
        system.prepareStaticDescriptor();
    } else {
        system.DoAssembly(motion::AssemblyLevel::POSITION);
    }
    motion::MotionState position;
    motion::MotionStateDelta compatible;
    double time=0;
    system.projectConstraintVelocity(position,compatible,time);
    if (system.hasNativeHydraulics()) {
        motion::MotionStateDelta acc(system.GetNcoords_v(), &system);
        motion::MotionVectorDynamic<> reactions(system.GetNconstr());
        acc.setZero(system.GetNcoords_v(), &system);
        reactions.setZero();
        if (system.StateSolveA(acc, reactions, position, compatible, time, 1e-6, false, true)) {
            // Stiff 1st-order circuit/bus node states (stored in velocity slots) can have microsecond
            // RC/orifice time constants tau << h when user-supplied initial pressures/voltages differ slightly
            // across low-drop filters or valves. Zeroing their t=0 explicit Euler predictor rate prevents
            // multi-MPa overshoot and square-root orifice period-2 Newton cycling on step 1 while preserving
            // exact mechanical body accelerations and constraint reactions.
            if (system.hydraulicCircuit && system.hydraulicCircuit->circuit && system.hydraulicCircuit->circuit->IsActive()) {
                const int off = static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w());
                const int nd = static_cast<int>(system.hydraulicCircuit->circuit->GetDOF_w());
                if (off >= 0 && nd > 0 && off + nd <= acc.size()) acc.segment(off, nd).setZero();
            }
            if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
                const int off = static_cast<int>(system.electricDrive->network->GetOffset_w());
                const int nd = static_cast<int>(system.electricDrive->network->GetDOF_w());
                if (off >= 0 && nd > 0 && off + nd <= acc.size()) acc.segment(off, nd).setZero();
            }
            system.StateScatter(position, compatible, time, true);
            try { system.InitializeInitialAcceleration(); } catch (...) {}
            system.StateScatter(position, compatible, time, true);
            system.StateScatterAcceleration(acc);
            system.StateScatterReactions(reactions);
            return;
        }
    }
    // The engine estimates acceleration with a 1e-6 s virtual dynamics step.
    // Keep its acceleration/reaction estimate, restore the accepted t=0 state.
    system.DoAssembly(motion::AssemblyLevel::ACCELERATION);
    system.StateScatter(position,compatible,time,true);
    if (auto* mnfSys = dynamic_cast<NativeMnfSystem*>(&system))
        mnfSys->resetModalTangentCache();
}

struct NativePidSnapshot {
    double integral = 0.0;
    double lastFeedback = 0.0;
    double lastTime = 0.0;
    double unwrappedAngle = 0.0;
    bool hasSample = false;
    bool hasAngle = false;
    std::size_t historySize = 0;
};

struct NativeStateSnapshot {
    double time = 0.0;
    std::uint64_t acceptedStepIndex = 0;
    motion::MotionState x;
    motion::MotionStateDelta v;
    motion::MotionStateDelta a;
    motion::MotionVectorDynamic<> L;
    std::vector<std::pair<std::shared_ptr<motion::MotionLinkRSDA>, std::pair<int, double>>> rsdaStates;
    std::vector<NativePidSnapshot> pidStates;
    std::vector<std::size_t> flexFrameCounts;
    std::vector<std::size_t> cableFrameCounts;
};

NativeStateSnapshot captureNativeStateSnapshot(
    NativeMnfSystem& system,
    const std::vector<NativeFlexRuntime>& flex,
    const std::vector<std::shared_ptr<motion::MotionLinkRSDA>>& rsdaLinks)
{
    NativeStateSnapshot snap;
    snap.time = system.GetMotionTime();
    snap.acceptedStepIndex = system.acceptedStepIndex;
    snap.x.setZero(system.GetNcoords_x(), &system);
    snap.v.setZero(system.GetNcoords_w(), &system);
    snap.a.setZero(system.GetNcoords_w(), &system);
    snap.L.setZero(system.GetNconstr());
    double t = snap.time;
    system.StateGather(snap.x, snap.v, t);
    system.StateGatherAcceleration(snap.a);
    system.StateGatherReactions(snap.L);

    snap.rsdaStates.reserve(rsdaLinks.size());
    for (const auto& rsda : rsdaLinks) {
        snap.rsdaStates.push_back({rsda, {rsda->GetNumRevolutions(), rsda->GetLastAngle()}});
    }
    snap.pidStates.reserve(system.controllers.size());
    for (const auto& c : system.controllers) {
        snap.pidStates.push_back({c.integral, c.lastFeedback, c.lastTime, c.unwrappedAngle,
                                  c.hasSample, c.hasAngle, c.history.size()});
    }
    snap.flexFrameCounts.reserve(flex.size());
    for (const auto& f : flex) {
        snap.flexFrameCounts.push_back(f.times.size());
    }
    snap.cableFrameCounts = captureNativeCableFrameCounts(system);
    return snap;
}

void restoreNativeStateSnapshot(NativeMnfSystem& system, std::vector<NativeFlexRuntime>& flex, const NativeStateSnapshot& snap)
{
    system.acceptedStepIndex = snap.acceptedStepIndex;
    system.StateScatter(snap.x, snap.v, snap.time, true);
    system.StateScatterAcceleration(snap.a);
    system.StateScatterReactions(snap.L);
    if (auto stepper = system.GetTimestepper())
        stepper->SetTime(snap.time);
    for (const auto& item : snap.rsdaStates) {
        item.first->RestoreAngleTracking(item.second.first, item.second.second);
    }
    const std::size_t nPid = std::min(system.controllers.size(), snap.pidStates.size());
    for (std::size_t i = 0; i < nPid; ++i) {
        auto& c = system.controllers[i];
        const auto& s = snap.pidStates[i];
        c.integral = s.integral;
        c.lastFeedback = s.lastFeedback;
        c.lastTime = s.lastTime;
        c.unwrappedAngle = s.unwrappedAngle;
        c.hasSample = s.hasSample;
        c.hasAngle = s.hasAngle;
        if (c.history.size() > s.historySize)
            c.history.resize(s.historySize);
    }
    const std::size_t nFlex = std::min(flex.size(), snap.flexFrameCounts.size());
    for (std::size_t i = 0; i < nFlex; ++i) {
        auto& f = flex[i];
        const std::size_t n = snap.flexFrameCounts[i];
        if (f.times.size() > n) f.times.resize(n);
        if (f.modalCoordinates.size() > n) f.modalCoordinates.resize(n);
        if (f.nodePositions.size() > n) f.nodePositions.resize(n);
        if (f.interfacePoses.size() > n) f.interfacePoses.resize(n);
    }
    restoreNativeCableFrameCounts(system, snap.cableFrameCounts);
    system.resetModalTangentCache();
}

bool isSystemStateFinite(const NativeMnfSystem& system, const NativeMotionInput& input, QString& culpritOut)
{
    auto bodyLabel = [&](int id) -> QString {
        for (const auto& b : input.bodies) {
            if (b.body.id == id && !b.body.name.trimmed().isEmpty())
                return QStringLiteral("运动体 %1 (ID=%2)").arg(b.body.name.trimmed()).arg(id);
        }
        return QStringLiteral("运动体(ID=%1)").arg(id);
    };
    auto vecFiniteAndBounded = [](const motion::MotionVector<>& v, double limit) {
        return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z()) && v.Length() <= limit;
    };
    for (const auto& kv : system.nativeBodies) {
        const auto& body = kv.second;
        if (!body) continue;
        const auto p = body->GetPos();
        const auto q = body->GetRot();
        const auto v = body->GetPos_dt();
        const auto w = body->GetWvel_loc();
        if (!vecFiniteAndBounded(p, 1e12) || !vecFiniteAndBounded(v, 1e10) || !vecFiniteAndBounded(w, 1e6) ||
            !std::isfinite(q.e0()) || !std::isfinite(q.e1()) || !std::isfinite(q.e2()) || !std::isfinite(q.e3())) {
            culpritOut = QStringLiteral("%1 的位姿或速度出现非有限数值或发散").arg(bodyLabel(kv.first));
            return false;
        }
    }
    return checkFlexibleCableState(system.cables, culpritOut);
}

std::set<const motion::MotionBody*> collectBranchSensitiveBodies(const NativeMnfSystem& system, const NativeMotionInput& input)
{
    std::map<const motion::MotionBody*, int> degree;
    auto bumpId = [&](int bid) {
        if (bid < 0) return;
        auto it = system.nativeBodies.find(bid);
        if (it != system.nativeBodies.end() && it->second && !it->second->GetBodyFixed())
            degree[it->second.get()] += 1;
    };
    for (const auto& jv : input.document.collection("joints")) {
        const auto jo = jv.toObject();
        if (!active(jo)) continue;
        bumpId(jo.value("actionBodyId").toInt(-1));
        bumpId(jo.value("baseBodyId").toInt(-1));
    }
    for (const auto& cv : input.document.collection("couplings")) {
        const auto co = cv.toObject();
        if (!active(co)) continue;
        // 耦合副关联两个运动副，直接标记涉及的非固定体
        for (const auto* field : {"joint1Id", "joint2Id"}) {
            const auto jo = input.document.entity("joints", co.value(QLatin1String(field)).toInt(-1));
            if (!jo.isEmpty()) {
                bumpId(jo.value("actionBodyId").toInt(-1));
                bumpId(jo.value("baseBodyId").toInt(-1));
            }
        }
    }
    for (const auto& cv : input.document.collection("contacts")) {
        const auto co = cv.toObject();
        if (!active(co)) continue;
        bumpId(co.value("actionBodyId").toInt(-1));
        bumpId(co.value("baseBodyId").toInt(-1));
    }
    std::set<const motion::MotionBody*> sensitive;
    for (const auto& kv : degree) {
        // 仅当运动体连接度 >= 2（处于闭环、多连杆链或参与接触/耦合）时，大步长转角才可能引起构型翻转；
        // 单旋转副开链叶节点转子（如四旋翼螺旋桨、独立飞轮）不会发生装配分支翻转，跳过加密以免放大电驱算量。
        if (kv.second >= 2)
            sensitive.insert(kv.first);
    }
    return sensitive;
}

int computeProactiveSubsteps(const NativeMnfSystem& system,
                             const std::set<const motion::MotionBody*>& sensitiveBodies,
                             double tCur, double frameDt, double maxAngleDegPerSubstep)
{
    if (frameDt <= 0.0 || maxAngleDegPerSubstep <= 0.0 || sensitiveBodies.empty())
        return 1;
    double maxOmegaRadS = 0.0;
    for (const auto* body : sensitiveBodies) {
        if (!body || body->GetBodyFixed()) continue;
        const double w = body->GetWvel_loc().Length();
        if (std::isfinite(w))
            maxOmegaRadS = std::max(maxOmegaRadS, w);
    }
    for (const auto& kv : system.nativeMotors) {
        const auto& m = kv.second;
        if (!m) continue;
        const auto* b1 = dynamic_cast<const motion::MotionBody*>(m->GetBody1());
        const auto* b2 = dynamic_cast<const motion::MotionBody*>(m->GetBody2());
        if (!sensitiveBodies.count(b1) && !sensitiveBodies.count(b2))
            continue;
        if (auto rotSpeed = std::dynamic_pointer_cast<motion::MotionLinkMotorRotationSpeed>(m)) {
            if (auto fn = rotSpeed->GetSpeedFunction()) {
                const double w0 = std::abs(fn->Get_y(tCur));
                const double w1 = std::abs(fn->Get_y(tCur + frameDt));
                if (std::isfinite(w0)) maxOmegaRadS = std::max(maxOmegaRadS, w0);
                if (std::isfinite(w1)) maxOmegaRadS = std::max(maxOmegaRadS, w1);
            }
        } else if (auto rotAngle = std::dynamic_pointer_cast<motion::MotionLinkMotorRotationAngle>(m)) {
            if (auto fn = rotAngle->GetAngleFunction()) {
                const double a0 = fn->Get_y(tCur);
                const double a1 = fn->Get_y(tCur + frameDt);
                if (std::isfinite(a0) && std::isfinite(a1))
                    maxOmegaRadS = std::max(maxOmegaRadS, std::abs(a1 - a0) / frameDt);
                const double d0 = std::abs(fn->Get_y_dx(tCur));
                const double d1 = std::abs(fn->Get_y_dx(tCur + frameDt));
                if (std::isfinite(d0)) maxOmegaRadS = std::max(maxOmegaRadS, d0);
                if (std::isfinite(d1)) maxOmegaRadS = std::max(maxOmegaRadS, d1);
            }
        } else if (auto rot = std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(m)) {
            const double w = std::abs(rot->GetMotorRot_dt());
            if (std::isfinite(w)) maxOmegaRadS = std::max(maxOmegaRadS, w);
        }
    }
    const double maxRadPerSubstep = maxAngleDegPerSubstep * d2r;
    if (maxOmegaRadS * frameDt <= maxRadPerSubstep)
        return 1;
    const int n = static_cast<int>(std::ceil((maxOmegaRadS * frameDt) / maxRadPerSubstep));
    return std::clamp(n, 1, 16);
}

QString translateNumericalFailureToChinese(const QString& rawError, double failTime)
{
    const QString lower = rawError.toLower();
    QString cause;
    QString advice;
    if (rawError.contains("攻角") && rawError.contains("系数表")) {
        cause=rawError;
    } else if (rawError.contains("超出试验曲线范围")) {
        cause=rawError;
        advice="请核对自变量单位和曲线有效范围。若允许越界后保持端点值，可在函数编辑器中修改边界处理方式。";
    } else if (rawError.contains("函数在 t=")) {
        cause=rawError;
        advice="请检查当前时刻的自变量和函数定义域。";
    } else if (lower.contains(QStringLiteral("torsion")) || lower.contains(QStringLiteral("rsda")) || lower.contains(QStringLiteral("spring"))) {
        cause = QStringLiteral("扭转弹簧或弹簧力元力值计算出现非有限数值 NaN/Inf");
        advice = QStringLiteral("请检查弹簧刚度/阻尼系数、预载值及相连运动副的转动范围是否合理。");
    } else if (lower.contains(QStringLiteral("hht")) || lower.contains(QStringLiteral("step control")) || lower.contains(QStringLiteral("converg"))) {
        cause = QStringLiteral("时间积分器牛顿迭代不收敛（常见于强非线性碰撞、陡峭限位或驱动突变）");
        advice = QStringLiteral("建议适当减小输出步长、检查驱动函数是否存在阶跃突变或软化接触/限位刚度。");
    } else if (lower.contains(QStringLiteral("singular")) || lower.contains(QStringLiteral("rank")) || lower.contains(QStringLiteral("redundant")) || lower.contains(QStringLiteral("lock"))) {
        cause = QStringLiteral("机构约束方程出现奇异、死点锁死或冗余约束冲突");
        advice = QStringLiteral("请检查机构是否到达运动死点/极限行程，或存在相互矛盾的位置驱动与限位。");
    } else if (lower.contains(QStringLiteral("nonfinite")) || lower.contains(QStringLiteral("nan")) || lower.contains(QStringLiteral("inf")) || lower.contains(QStringLiteral("发散"))) {
        cause = QStringLiteral("系统状态或内力出现非有限数值或发散");
        advice = QStringLiteral("请检查零件质量/惯量是否为正、接触/弹簧刚度是否过大，以及驱动曲线是否连续。");
    } else if (lower.contains(QStringLiteral("constraint")) || lower.contains(QStringLiteral("约束"))) {
        cause = QStringLiteral("几何约束残差超限，机构无法在当前步长下保持闭合");
        advice = QStringLiteral("请检查驱动行程是否超出机构几何可达范围，或减小输出步长后重试。");
    } else {
        cause = rawError.isEmpty() ? QStringLiteral("数值积分无法继续推进") : rawError;
        advice = QStringLiteral("建议检查该时刻附近的驱动、限位、接触刚度与机构死点位置，或减小输出步长。");
    }
    cause=cause.trimmed();
    while(cause.endsWith("。"))cause.chop(1);
    return QStringLiteral("求解在 t=%1 s 处数值终止：%2。%3").arg(failTime, 0, 'g', 10).arg(cause, advice);
}

struct GuardedDynamicsOutcome {
    bool stopped = false;
    bool numericalTerminated = false;
    bool constraintFailure = false;
    bool rigidLock = false;
    double failedTime = 0.0;
    QString rawError;
    QString failedCollection;
    int failedId=-1;
    QString diagnosis;
    int proactiveSubstepFrames = 0;
    int maxProactiveSubsteps = 1;
    int halvingRecoveries = 0;
    int bridgeRecoveries = 0;
    bool permanentlyDowngraded = false;
    QStringList diagnostics;
};

template <typename OnAcceptedFrame>
GuardedDynamicsOutcome runGuardedDynamicsLoop(
    NativeMnfSystem& system,
    const NativeMotionInput& input,
    std::vector<NativeFlexRuntime>& flex,
    const motion::SimulationConfig& config,
    double maxAngleDegPerSubstep,
    bool enableProactiveSubsteps,
    const std::shared_ptr<NativeActionSequence>& sequence,
    const SolverCallbacks& callbacks,
    OnAcceptedFrame&& onAcceptedFrame)
{
    GuardedDynamicsOutcome out;
    const double totalTime = config.total_time;
    const double outputStep = config.step_size;
    if (totalTime <= 0.0 || outputStep <= 0.0)
        return out;

    const double endTol = std::max(1e-12, 256.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, totalTime));
    std::vector<std::shared_ptr<motion::MotionLinkRSDA>> rsdaLinks;
    for (const auto& link : system.Get_linklist()) {
        if (auto rsda = std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link))
            rsdaLinks.push_back(std::move(rsda));
    }
    // 手动选定自动柔性体的线性化隐式欧拉时，方案步长就是离散方程步长。
    // 不再固定切成 4 或 8 份；仍保留大转角、接触及失败回退保护。
    const auto scenario = input.document.entity("scenarios", input.scenario.id);
    // 保留未指定细分数的老方案。显式细分便于用相同积分步长比较不同模型的时程。
    NativeOutputSchedule schedule;
    QString scheduleError;
    if (!schedule.read(scenario,totalTime,outputStep,scheduleError)) fail(scheduleError);
    const bool segmented=!schedule.frames.empty();
    const double cap=schedule.maxInternalStep;
    double largestStep=0.;
    quint64 acceptedSteps=0;
    const auto subdivision=scenario.value("linearizedSubsteps");
    const int requestedSubsteps=subdivision.isUndefined()?0:subdivision.toInt(-1);
    if (requestedSubsteps<0 || requestedSubsteps>64)
        fail(QStringLiteral("线性化隐式欧拉的细分数应为 0 至 64 的整数，0 表示自动。"));
    const bool prescribedModalStep = !input.geometry->flexBodies.empty() &&
        system.importedMnfBodyIds.empty() && !scenario.value("usePreset").toBool(true) &&
        scenario.value("integratorType") == "EULER_IMPLICIT_LINEARIZED";
    const auto sensitiveBodies = enableProactiveSubsteps
        ? collectBranchSensitiveBodies(system, input)
        : std::set<const motion::MotionBody*>{};
    std::uint64_t frameIndex = 0;
    while (true) {
        if (callbacks.stopRequested && callbacks.stopRequested()) {
            out.stopped = true;
            return out;
        }
        const double tFrameStart = system.GetMotionTime();
        if (totalTime - tFrameStart <= endTol) {
            if (std::abs(totalTime - tFrameStart) <= endTol)
                system.SetMotionTime(totalTime);
            break;
        }

        double gridTarget=totalTime;
        if (segmented) {
            while (frameIndex+1<schedule.frames.size() && schedule.frames[frameIndex]<=tFrameStart+endTol) ++frameIndex;
            gridTarget=schedule.frames[frameIndex];
        } else {
            do { ++frameIndex; } while(frameIndex*outputStep<=tFrameStart+endTol);
            gridTarget=std::min(totalTime,frameIndex*outputStep);
        }
        const double tFrameTarget=nextActionStep(sequence,system,tFrameStart,gridTarget);
        if(sequence || segmented) {
            system.scheduledFrameTime=tFrameTarget;
            if(!segmented && tFrameTarget+endTol<gridTarget) --frameIndex;
        }
        const double frameDt = tFrameTarget - tFrameStart;
        if (frameDt <= endTol)
            break;

        const double subTimeTol = cap>0.?std::max(endTol,std::min(cap*1.e-8,frameDt*1.e-6)):std::max(1e-12,1e-6*frameDt);
        const double minH = cap>0.?std::max(1.e-12,std::min(cap,frameDt)/64.):std::max(1e-8,frameDt/64.);
        const NativeStateSnapshot frameStartSnap = captureNativeStateSnapshot(system, flex, rsdaLinks);

        const bool isLinEuler = system.GetTimestepper() &&
            system.GetTimestepper()->GetType() == motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED;
        int minFrameSubsteps = 1;
        if (isLinEuler && requestedSubsteps>0) {
            minFrameSubsteps=requestedSubsteps;
        } else if (isLinEuler && !prescribedModalStep) {
            // 统一保持恒定内部微步（高精度 8 子步/帧，常规/快速 4 子步/帧）：
            // 第 1 微步在帧内消化 t=0 因果起点过渡而不落入输出帧，后续全帧等步长推进消除帧间变步长引起的加速度折角
            minFrameSubsteps = (enableProactiveSubsteps && maxAngleDegPerSubstep <= 5.5) ? 8 : 4;
        }
        int initSubsteps = enableProactiveSubsteps
            ? computeProactiveSubsteps(system, sensitiveBodies, tFrameStart, frameDt, maxAngleDegPerSubstep)
            : 1;
        if (initSubsteps > 1) {
            out.proactiveSubstepFrames++;
            out.maxProactiveSubsteps = std::max(out.maxProactiveSubsteps, initSubsteps);
        }
        if (cap>0.) {
            // 各段按本帧真实间隔细分。遇到动作事件或短末帧时不能沿用上一帧的步数。
            const double ratio=frameDt/cap;
            const double roundoff=std::max(1.e-12,32.*std::numeric_limits<double>::epsilon()*std::max(1.,ratio));
            minFrameSubsteps=std::max(minFrameSubsteps,int(std::ceil(ratio-roundoff)));
        }
        initSubsteps = std::max(initSubsteps, minFrameSubsteps);
        const double maxHThisFrame = frameDt / static_cast<double>(minFrameSubsteps);

        double h = frameDt / static_cast<double>(initSubsteps);
        double tCur = tFrameStart;
        int retriesThisFrame = 0;
        bool refinedForLargeRotThisFrame = false;
        constexpr int maxRetriesPerFrame = 64;
        std::optional<NativeFlexDivergence> lastFlexDiv;

        struct UserInterruptedStep {};
        struct StagnantStep { double time; };
        size_t trials=0;
        double checkpoint=0.;
        bool stagnation=false;
        auto checkStep=[&](double trial) {
            ++trials;
            if((trials%16)==0 && callbacks.stopRequested && callbacks.stopRequested()) throw UserInterruptedStep{};
            // HHT 产生极小内步时一次 Advance 可能持续数小时。比较相连窗口末端的真实试算时间，
            // 不累计回退步，不改变用户的容差。只有两段窗口后仍几乎未推进才报告停滞。
            if(trials%8192==0) {
                if(trials>=16384 && std::abs(trial-checkpoint)<frameDt*1.e-4) throw StagnantStep{trial};
                checkpoint=trial;
            }
        };

        auto attemptSingleSubstep = [&](double dtStep, bool isFinal, const NativeStateSnapshot* preCapturedSnap, QString& errOut, bool allowRotRefinement = true) -> bool {
            errOut.clear();
            out.failedCollection.clear();out.failedId=-1;
            out.constraintFailure=false;out.rigidLock=false;
            std::optional<NativeStateSnapshot> localSnap;
            const NativeStateSnapshot& snap = preCapturedSnap
                ? *preCapturedSnap
                : localSnap.emplace(captureNativeStateSnapshot(system, flex, rsdaLinks));
            std::vector<std::pair<const motion::MotionBody*, motion::MotionQuaternion<>>> prevRots;
            if (allowRotRefinement && !sensitiveBodies.empty() && dtStep > std::max(1e-6, frameDt / 8.0) && retriesThisFrame < 12) {
                prevRots.reserve(sensitiveBodies.size());
                for (const auto* sb : sensitiveBodies) {
                    if (sb && !sb->GetBodyFixed())
                        prevRots.emplace_back(sb, sb->GetRot());
                }
            }
            system.inInternalSubstep = !isFinal;
            try {
                QScopedValueRollback<std::function<void(double)>> monitor(system.checkTrial,checkStep);
                system.DoStepDynamics(dtStep);
                if(!(system.GetMotionTime()>snap.time)) throw std::runtime_error("积分器未推进时间，已中止当前子步。");
            } catch (const StagnantStep& stalled) {
                system.inInternalSubstep=false;
                stagnation=true;
                restoreNativeStateSnapshot(system,flex,snap);
                errOut=QStringLiteral("内部积分在 t=%1 s 附近持续缩步，无法推进到下一输出帧。请检查初始接触、驱动约束、载荷突变和材料刚度。")
                    .arg(stalled.time,0,'g',12);
                return false;
            } catch (const UserInterruptedStep&) {
                system.inInternalSubstep=false;
                out.stopped=true;
                restoreNativeStateSnapshot(system,flex,snap);
                return false;
            } catch (const NativeGeometryBoundary&) {
                system.inInternalSubstep = false;
                restoreNativeStateSnapshot(system, flex, snap);
                throw;
            } catch (const NativeFlexDivergence& rej) {
                system.inInternalSubstep = false;
                restoreNativeStateSnapshot(system, flex, snap);
                lastFlexDiv = rej;
                errOut = rej.reason;
                return false;
            } catch (const std::exception& e) {
                system.inInternalSubstep = false;
                restoreNativeStateSnapshot(system, flex, snap);
                if (const auto* fault=dynamic_cast<const NativeEvaluationError*>(&e)) {
                    out.failedCollection=fault->collection;out.failedId=fault->id;
                    if(const auto* constraint=dynamic_cast<const NativeConstraintError*>(fault)) {
                        out.constraintFailure=true;out.rigidLock=constraint->locked;
                    }
                }
                errOut = measurementDiagnostic(e);
                if (errOut.isEmpty()) errOut = QStringLiteral("底层积分器异常");
                return false;
            } catch (...) {
                system.inInternalSubstep = false;
                restoreNativeStateSnapshot(system, flex, snap);
                errOut = QStringLiteral("底层积分器未知异常");
                return false;
            }
            system.inInternalSubstep = false;
            // 隐式欧拉在达到迭代上限后也会推进时钟。此时从未检验最后一次校正后的残差，
            // 必须按失败子步回滚、缩步，不能让不收敛的线缆场进入下一帧或导出结果。
            if (system.hasNativeFlexibleCables) {
                auto stepper=std::dynamic_pointer_cast<motion::MotionTimestepperEulerImplicit>(system.GetTimestepper());
                if (stepper && stepper->GetNumIterations()>=stepper->GetMaxiters()) {
                    errOut=QStringLiteral("线缆在 t=%1 s 的隐式积分达到 %2 次迭代上限，未确认收敛。请检查线缆初始形状、接触和驱动。")
                           .arg(snap.time+dtStep,0,'g',12).arg(stepper->GetNumIterations());
                    restoreNativeStateSnapshot(system,flex,snap);
                    return false;
                }
            }
            QString finiteErr;
            if (!isSystemStateFinite(system, input, finiteErr)) {
                restoreNativeStateSnapshot(system, flex, snap);
                errOut = finiteErr;
                return false;
            }
            // 单子步防隧穿跳变细化（仅在大步长层自动细分至最多 frameDt/8，不阻断局部桥接或正常高速车轮/转子有限旋转）：
            // 接触或闭环敏感刚体在单个粗子步内若突变转角超过 45°（|dot(q0,q1)| < cos(22.5°) = 0.92388），回滚折半细化步长。
            for (const auto& pr : prevRots) {
                const auto q1 = pr.first->GetRot();
                const double cHalf = std::abs(pr.second.e0() * q1.e0() + pr.second.e1() * q1.e1() +
                                              pr.second.e2() * q1.e2() + pr.second.e3() * q1.e3());
                if (cHalf < 0.9238795) {
                    restoreNativeStateSnapshot(system, flex, snap);
                    refinedForLargeRotThisFrame = true;
                    errOut = QStringLiteral("单子步刚体转角跳变过大，触发步长细化防穿透");
                    return false;
                }
            }
            return true;
        };

        auto attemptLocalBridge = [&](double bridgeEnd, bool reachesFrameTarget, QString& bridgeErrOut) -> bool {
            const NativeStateSnapshot bridgeSnap = captureNativeStateSnapshot(system, flex, rsdaLinks);
            const auto origStepper = system.GetTimestepper();
            const auto origSolver = system.GetSolver();
            auto qrSolver = makeNativeEquilibratedQr(&system);

            auto runPass = [&](bool linearized, QString& passErr) -> bool {
                restoreNativeStateSnapshot(system, flex, bridgeSnap);
                system.SetSolver(qrSolver);
                if (!linearized) {
                    auto imp = std::make_shared<motion::MotionTimestepperEulerImplicit>(&system);
                    imp->SetMaxiters(25);
                    imp->SetRelTolerance(1e-3);
                    imp->SetAbsTolerances(1e-6);
                    imp->SetTime(bridgeSnap.time);
                    system.SetTimestepper(imp);
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
                    guardImpulsePrediction(system);
#endif
                } else {
                    auto lin = std::make_shared<motion::MotionTimestepperEulerImplicitLinearized>(&system);
                    lin->SetTime(bridgeSnap.time);
                    system.SetTimestepper(lin);
                }
                constexpr int microCount = 8;
                const double span = bridgeEnd - bridgeSnap.time;
                for (int m = 0; m < microCount; ++m) {
                    if (callbacks.stopRequested && callbacks.stopRequested()) {
                        out.stopped = true;
                        return false;
                    }
                    const bool isLastMicro = (m == microCount - 1);
                    const double dtMicro = isLastMicro
                        ? (bridgeEnd - system.GetMotionTime())
                        : (span / static_cast<double>(microCount));
                    if (dtMicro <= 1e-13) continue;
                    if (!attemptSingleSubstep(dtMicro, isLastMicro && reachesFrameTarget, nullptr, passErr, false))
                        return false;
                }
                return true;
            };

            QString err1;
            const bool origIsEulerImp = origStepper &&
                origStepper->GetType() == motion::MotionTimestepper::Type::EULER_IMPLICIT;
            // 共旋大转动柔性线缆与滑轮拉索不可退化为单步线性化近似，禁用 linearized bridge 回退
            const bool allowLinearizedBridge = !system.hasNativeFlexibleCables;
            bool usedLinearizedBridge = false;
            bool ok = (origIsEulerImp && allowLinearizedBridge) ? false : runPass(false, err1);
            if (!ok && !out.stopped && !stagnation && allowLinearizedBridge) {
                QString err2;
                ok = runPass(true, err2);
                if (ok) usedLinearizedBridge = true;
                else bridgeErrOut = err1.isEmpty() ? err2 : err1;
            } else if (!ok) {
                bridgeErrOut = err1;
            }
            if (out.stopped) {
                system.SetSolver(origSolver);
                system.SetTimestepper(origStepper);
                restoreNativeStateSnapshot(system, flex, bridgeSnap);
                return false;
            }
            if (ok) {
                out.bridgeRecoveries++;
                if (out.bridgeRecoveries >= 6 && !out.permanentlyDowngraded) {
                    system.SetSolver(qrSolver);
                    if (usedLinearizedBridge) {
                        auto linStepper = std::make_shared<motion::MotionTimestepperEulerImplicitLinearized>(&system);
                        linStepper->SetTime(system.GetMotionTime());
                        system.SetTimestepper(linStepper);
                    } else {
                        auto steadyStepper = std::make_shared<motion::MotionTimestepperEulerImplicit>(&system);
                        steadyStepper->SetMaxiters(25);
                        steadyStepper->SetRelTolerance(1e-3);
                        steadyStepper->SetAbsTolerances(1e-6);
                        steadyStepper->SetTime(system.GetMotionTime());
                        system.SetTimestepper(steadyStepper);
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
                        guardImpulsePrediction(system);
#endif
                    }
                    out.permanentlyDowngraded = true;
                } else {
                    system.SetSolver(origSolver);
                    if (origStepper) origStepper->SetTime(system.GetMotionTime());
                    system.SetTimestepper(origStepper);
                }
                return true;
            }
            system.SetSolver(origSolver);
            system.SetTimestepper(origStepper);
            restoreNativeStateSnapshot(system, flex, bridgeSnap);
            return false;
        };

        bool frameFailed = false;
        QString lastStepErr;

        while (tFrameTarget - tCur > subTimeTol) {
            if (callbacks.stopRequested && callbacks.stopRequested()) {
                out.stopped = true;
                restoreNativeStateSnapshot(system, flex, frameStartSnap);
                return out;
            }
            const double remaining = tFrameTarget - tCur;
            const bool isFinal = (remaining <= h + subTimeTol);
            const double dtTry = isFinal ? remaining : h;

            QString stepErr;
            const NativeStateSnapshot* reusableSnap = (tCur == tFrameStart) ? &frameStartSnap : nullptr;
            if (attemptSingleSubstep(dtTry, isFinal, reusableSnap, stepErr, true)) {
                largestStep=std::max(largestStep,dtTry);
                ++acceptedSteps;
                tCur = system.GetMotionTime();
                if (isFinal) break;
                if (!refinedForLargeRotThisFrame)
                    h = std::min(maxHThisFrame, h * 1.5);
                continue;
            }

            if(out.stopped) {
                restoreNativeStateSnapshot(system,flex,frameStartSnap);
                return out;
            }
            lastStepErr = stepErr;
            if(stagnation || out.rigidLock) {frameFailed=true;break;}
            ++retriesThisFrame;

            if (dtTry * 0.5 >= minH && retriesThisFrame <= maxRetriesPerFrame) {
                h = dtTry * 0.5;
                out.halvingRecoveries++;
                continue;
            }

            // Tier 3: 步长折半触底或重试达上限，使用稳健隐式欧拉 + 平衡稀疏 QR 局部桥接越过奇异/冲击子区间
            const double bridgeSpan=std::max(dtTry,frameDt/4.);
            const double bridgeTarget=std::min(tFrameTarget,tCur+(cap>0.?std::min(bridgeSpan,cap):bridgeSpan));
            const bool bridgeReachesEnd = (tFrameTarget - bridgeTarget) <= subTimeTol;
            const double actualBridgeEnd = bridgeReachesEnd ? tFrameTarget : bridgeTarget;
            QString bridgeErr;
            if (attemptLocalBridge(actualBridgeEnd, bridgeReachesEnd, bridgeErr)) {
                largestStep=std::max(largestStep,actualBridgeEnd-tCur);
                ++acceptedSteps;
                tCur = system.GetMotionTime();
                if (bridgeReachesEnd) break;
                h=std::max(minH,std::min(cap>0.?maxHThisFrame:frameDt,h*1.25));
                continue;
            }
            if (out.stopped) {
                restoreNativeStateSnapshot(system, flex, frameStartSnap);
                return out;
            }
            if (!bridgeErr.isEmpty()) lastStepErr = bridgeErr;
            else if(stagnation) lastStepErr=QStringLiteral("局部求解时内部步长过小，无法推进至下一输出帧。");
            frameFailed = true;
            break;
        }

        if (frameFailed) {
            restoreNativeStateSnapshot(system, flex, frameStartSnap);
            if (lastFlexDiv.has_value())
                throw *lastFlexDiv;
            out.numericalTerminated = true;
            out.failedTime = tFrameTarget;
            out.rawError = lastStepErr;
            out.diagnosis = (stagnation || out.constraintFailure) ? lastStepErr : translateNumericalFailureToChinese(lastStepErr, tFrameTarget);
            break;
        }

        if (std::abs(tFrameTarget - system.GetMotionTime()) <= endTol)
            system.SetMotionTime(tFrameTarget);
        if (!onAcceptedFrame(std::clamp(system.GetMotionTime() / std::max(1e-12, totalTime), 0.0, 1.0))) break;
        if(!acceptActionFrame(sequence,system)) break;
    }

    if (segmented) out.diagnostics.append(QStringLiteral("分段输出采用连续状态和全局时间，共 %1 段。").arg(schedule.segments));
    if (cap>0.) out.diagnostics.append(QStringLiteral("动力学步长上限 %1 s，完成 %2 个积分区间，最大实际间隔 %3 s。")
        .arg(cap,0,'g',12).arg(acceptedSteps).arg(largestStep,0,'g',12));
    if (out.proactiveSubstepFrames > 0) {
        out.diagnostics.append(
            QStringLiteral("自适应转角步长保护：共在 %1 个输出帧内自动细分内部子步（最大 %2 子步/帧），避免大转角引起机构构型翻转。")
                .arg(out.proactiveSubstepFrames).arg(out.maxProactiveSubsteps));
    }
    if (out.halvingRecoveries > 0 || out.bridgeRecoveries > 0) {
        out.diagnostics.append(
            QStringLiteral("数值自愈保护已生效：步长折半恢复 %1 次，稳健算法局部桥接 %2 次%3。")
                .arg(out.halvingRecoveries)
                .arg(out.bridgeRecoveries)
                .arg(out.permanentlyDowngraded ? QStringLiteral("（因频繁触发已自动切换为稳态隐式欧拉 + 稀疏 QR 完赛）") : QString()));
    }
    return out;
}

} // namespace

namespace {

// 安全载荷容器封装：接管 MotionLoadContainer::IntLoadResidual_Mv，
// 跳过无加速度惯性耦合项（M=0，如六自由度衬套、单向软止挡、场单元）的无意义矩阵乘法，
// 并对含非零质量块 M 的自定义载荷严格零初始化未激活固定体子块，根除 motionengine.dll 中
// 固定体子块未写入导致脏堆内存 0.0 * NaN = NaN 污染线性方程组右端项。
class SafeMotionLoadContainer final : public motion::MotionLoadContainer {
public:
    SafeMotionLoadContainer() = default;
    SafeMotionLoadContainer(const SafeMotionLoadContainer& other) = default;

    SafeMotionLoadContainer* Clone() const override
    {
        return new SafeMotionLoadContainer(*this);
    }

    void IntLoadResidual_Mv(const unsigned int /*off*/,
                            motion::MotionVectorDynamic<>& R,
                            const motion::MotionVectorDynamic<>& w,
                            const double c) override
    {
        for (const auto& ld : GetLoadList()) {
            if (!ld)
                continue;
            auto* jac = ld->GetJacobians();
            if (auto* multi = dynamic_cast<motion::MotionLoadCustomMultiple*>(ld.get())) {
                if (!jac || jac->M.size() == 0 || jac->M.isZero(0.0))
                    continue;
                const int ndofW = multi->LoadGet_ndof_w();
                if (ndofW <= 0 || jac->M.rows() != ndofW || jac->M.cols() != ndofW)
                    continue;
                motion::MotionVectorDynamic<> groupedW = motion::MotionVectorDynamic<>::Zero(ndofW);
                unsigned int qOff = 0;
                for (const auto& lb : multi->loadables) {
                    if (!lb) continue;
                    for (int sb = 0; sb < lb->GetSubBlocks(); ++sb) {
                        const unsigned int sbSize = lb->GetSubBlockSize(sb);
                        if (lb->IsSubBlockActive(sb)) {
                            const unsigned int wOff = lb->GetSubBlockOffset(sb);
                            for (unsigned int row = 0; row < sbSize; ++row)
                                groupedW(qOff + row) = w(wOff + row);
                        }
                        qOff += sbSize;
                    }
                }
                const motion::MotionVectorDynamic<> groupedMv = jac->M * groupedW;
                qOff = 0;
                for (const auto& lb : multi->loadables) {
                    if (!lb) continue;
                    for (int sb = 0; sb < lb->GetSubBlocks(); ++sb) {
                        const unsigned int sbSize = lb->GetSubBlockSize(sb);
                        if (lb->IsSubBlockActive(sb)) {
                            const unsigned int wOff = lb->GetSubBlockOffset(sb);
                            for (unsigned int row = 0; row < sbSize; ++row)
                                R(wOff + row) += c * groupedMv(qOff + row);
                        }
                        qOff += sbSize;
                    }
                }
                continue;
            }
            if (auto* single = dynamic_cast<motion::MotionLoadCustom*>(ld.get())) {
                if (!jac || jac->M.size() == 0 || jac->M.isZero(0.0))
                    continue;
                const int ndofW = single->LoadGet_ndof_w();
                if (ndofW <= 0 || !single->loadable || jac->M.rows() != ndofW || jac->M.cols() != ndofW)
                    continue;
                motion::MotionVectorDynamic<> groupedW = motion::MotionVectorDynamic<>::Zero(ndofW);
                unsigned int qOff = 0;
                for (int sb = 0; sb < single->loadable->GetSubBlocks(); ++sb) {
                    const unsigned int sbSize = single->loadable->GetSubBlockSize(sb);
                    if (single->loadable->IsSubBlockActive(sb)) {
                        const unsigned int wOff = single->loadable->GetSubBlockOffset(sb);
                        for (unsigned int row = 0; row < sbSize; ++row)
                            groupedW(qOff + row) = w(wOff + row);
                    }
                    qOff += sbSize;
                }
                const motion::MotionVectorDynamic<> groupedMv = jac->M * groupedW;
                qOff = 0;
                for (int sb = 0; sb < single->loadable->GetSubBlocks(); ++sb) {
                    const unsigned int sbSize = single->loadable->GetSubBlockSize(sb);
                    if (single->loadable->IsSubBlockActive(sb)) {
                        const unsigned int wOff = single->loadable->GetSubBlockOffset(sb);
                        for (unsigned int row = 0; row < sbSize; ++row)
                            R(wOff + row) += c * groupedMv(qOff + row);
                    }
                    qOff += sbSize;
                }
                continue;
            }
            ld->LoadIntLoadResidual_Mv(R, w, c);
        }
    }
};

void installSafeLoadContainers(motion::MotionSystem& system)
{
    std::vector<std::shared_ptr<motion::MotionLoadContainer>> rawContainers;
    for (const auto& item : system.Get_otherphysicslist()) {
        if (auto lc = std::dynamic_pointer_cast<motion::MotionLoadContainer>(item)) {
            if (!std::dynamic_pointer_cast<SafeMotionLoadContainer>(item))
                rawContainers.push_back(std::move(lc));
        }
    }
    for (const auto& oldLc : rawContainers) {
        auto safeLc = std::make_shared<SafeMotionLoadContainer>();
        safeLc->SetNameString(oldLc->GetNameString());
        for (const auto& ld : oldLc->GetLoadList())
            safeLc->Add(ld);
        system.RemoveOtherPhysicsItem(oldLc);
        system.AddOtherPhysicsItem(safeLc);
    }
}

class NativeSafeEquilibratedQr final : public motion::MotionSolverEquilibratedQR {
public:
    explicit NativeSafeEquilibratedQr(const NativeMotionSystem* sys, bool enableSchur)
        : motion::MotionSolverEquilibratedQR(sys, enableSchur), m_owner(sys), m_allowSchur(enableSchur) {}

protected:
    bool FactorizeMatrix() override
    {
        m_smallDenseActive = false;
        if (A().rows() > 0 && A().rows() == A().cols() && A().rows() < 64) {
            const Eigen::Index n = A().rows();
            m_smallDense = Eigen::MatrixXd(A());
            m_smallScale.setOnes(n);
            m_smallFactors.resize(n);
            for (int pass = 0; pass < 12; ++pass) {
                for (Eigen::Index r = 0; r < n; ++r) {
                    double largest = 0.0;
                    for (Eigen::Index c = 0; c < n; ++c) {
                        const double v = m_smallDense(r, c);
                        if (!std::isfinite(v))
                            return false;
                        largest = std::max(largest, std::abs(v));
                    }
                    m_smallFactors[r] = largest > 0.0 ? 1.0 / std::sqrt(largest) : 1.0;
                }
                for (Eigen::Index c = 0; c < n; ++c) {
                    const double fc = m_smallFactors[c];
                    for (Eigen::Index r = 0; r < n; ++r)
                        m_smallDense(r, c) *= m_smallFactors[r] * fc;
                }
                m_smallScale.array() *= m_smallFactors.array();
                if (!m_smallScale.allFinite() || (m_smallScale.array() <= 0.0).any())
                    return false;
            }
            // 采用机器精度默认秩揭示阈值配合残差迭代精化，消除大广义力右端项在 Ruiz 缩放反变换下放大的舍入残差
            m_smallCod.setThreshold(Eigen::Default);
            m_smallCod.compute(m_smallDense);
            m_smallDenseActive = true;
            return true;
        }
        // 初加速度含长力臂和不同量纲的约束。直接平衡完整方程，避免消元放大反力和约束残差。
        m_initial=m_owner && m_owner->GetInitialAccelerationStatus()==motion::MotionSystem::InitialAccelerationStatus::COMPUTING;
        SetEnableSchur(m_allowSchur && !m_initial);
        return motion::MotionSolverEquilibratedQR::FactorizeMatrix();
    }

    bool SolveSystem() override
    {
        if (m_smallDenseActive) {
            if (b().size() != m_smallScale.size())
                throw std::runtime_error("平衡缩放稠密 QR 的方程尺寸不匹配。");
            if (!b().allFinite())
                throw std::runtime_error("平衡缩放稠密 QR 的右端项包含非有限数值。");
            auto solveScaled = [&](const Eigen::VectorXd& vec) -> Eigen::VectorXd {
                const Eigen::VectorXd sRhs = m_smallScale.array() * vec.array();
                const Eigen::VectorXd sSol = m_smallCod.solve(sRhs);
                return (m_smallScale.array() * sSol.array()).matrix();
            };
            Eigen::VectorXd bestX = solveScaled(b());
            if (!bestX.allFinite())
                throw std::runtime_error("平衡缩放稠密 QR 未得到有限解。");
            double bestRes = (b() - A() * bestX).norm();
            for (int iter = 0; iter < 2 && bestRes > 0.0; ++iter) {
                const Eigen::VectorXd r = b() - A() * bestX;
                if (!r.allFinite())
                    break;
                const Eigen::VectorXd dx = solveScaled(r);
                if (!dx.allFinite())
                    break;
                const Eigen::VectorXd candX = bestX + dx;
                const double candRes = (b() - A() * candX).norm();
                if (std::isfinite(candRes) && candRes < bestRes) {
                    bestX = candX;
                    bestRes = candRes;
                } else {
                    break;
                }
            }
            x() = bestX;
            return true;
        }
        if (!motion::MotionSolverEquilibratedQR::SolveSystem())
            return false;
        // 受力行的量级可能远大于约束行。初始化时也按绝对残差触发精化，最终仍由引擎逐行复核平衡。
        // 对大维稀疏或舒尔补解执行一步轻量残差精化，消除跨多个数量级刚柔耦合项相消噪声
        if (A().rows() == b().size() && x().size() == b().size() && x().allFinite()) {
            const Eigen::VectorXd origB = b();
            const double res0 = (origB - A() * x()).norm();
            const double bNorm = std::max(1.0, origB.norm());
            if (std::isfinite(res0) && (res0 > 1e-11 * bNorm || (m_initial && res0 > 1e-10))) {
                const Eigen::VectorXd savedX = x();
                b() = origB - A() * savedX;
                if (b().allFinite() && motion::MotionSolverEquilibratedQR::SolveSystem() && x().allFinite()) {
                    const Eigen::VectorXd candX = savedX + x();
                    b() = origB;
                    const double res1 = (origB - A() * candX).norm();
                    x() = (std::isfinite(res1) && res1 < res0) ? candX : savedX;
                } else {
                    b() = origB;
                    x() = savedX;
                }
            }
        }
        return true;
    }

private:
    const NativeMotionSystem* m_owner = nullptr;
    const bool m_allowSchur;
    bool m_initial = false;
    bool m_smallDenseActive = false;
    Eigen::VectorXd m_smallScale;
    Eigen::VectorXd m_smallFactors;
    Eigen::MatrixXd m_smallDense;
    Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> m_smallCod;
};

} // namespace

std::shared_ptr<motion::MotionSolver> makeNativeEquilibratedQr(const NativeMotionSystem* sys)
{
    const bool enableSchur = !sys || sys->importedMnfBodyIds.empty();
    return std::make_shared<NativeSafeEquilibratedQr>(sys, enableSchur);
}

void rejectNativeGeometryBoundary(const NativeMotionSystem& system)
{
    for(const auto& item:system.nativeJoints){
        double distance=0;QString kind;
        if(const auto joint=std::dynamic_pointer_cast<motion::MotionLinkPointOnSurface>(item.second)){
            if(joint->IsOutOfFace()){distance=joint->GetOutOfFaceDistance();kind=QStringLiteral("点在面上");}
        }else if(const auto joint=std::dynamic_pointer_cast<motion::MotionLinkPointSpline>(item.second)){
            if(joint->IsOutOfCurve()){distance=joint->GetOutOfCurveDistance();kind=QStringLiteral("点在线上");}
        }
        if(!kind.isEmpty())throw NativeGeometryBoundary{QString::fromStdString(item.first),kind,system.GetMotionTime(),distance};
    }
}

SolveStatus solveNativeMotion(const NativeMotionInput& source,RigidResult& result,QString& error,const SolverCallbacks& callbacks)
{
    try{
        if(!source.geometry)fail("原生模型尚未准备几何输入。");
        NativeMotionInput reduced;
        if (!prepareReducedAutoFlexInput(source, reduced, callbacks)) { error.clear(); return SolveStatus::Stopped; }
        const auto& input = reduced.geometry ? reduced : source;
        if(callbacks.stopRequested&&callbacks.stopRequested()){error.clear();return SolveStatus::Stopped;}
        NativeMnfSystem system;
        system.sourceInput=&input;
        const auto scenario=input.document.entity("scenarios",input.scenario.id);
        QStringList routeDiagnostics;
        QString requestedPreset;
        auto config=configuration(scenario, routeDiagnostics, requestedPreset);
        Assembly assembly(system,input,config);
        auto importedFlex=assembly.build();
        const bool hasMnf=!importedFlex.empty();
        const bool hasAutoFlex=!input.geometry->flexBodies.empty();
        bool hasAnyHydraulicsDoc = false;
        for (const auto* cat : {"hydraulicCylinders", "hydraulicMotors", "hydraulicNodes", "hydraulicComponents",
                                "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"}) {
            for (const auto& v : input.document.collection(QLatin1String(cat))) {
                if (active(v.toObject())) { hasAnyHydraulicsDoc = true; break; }
            }
            if (hasAnyHydraulicsDoc) break;
        }
        bool hasExplicitAnalyticContactsPre = false;
        for (const auto& cv : input.document.collection("contacts")) {
            const auto co = cv.toObject();
            if (active(co) && !isFlexContact(input.document,co) && co.contains("analyticContact")) { hasExplicitAnalyticContactsPre = true; break; }
        }
        const bool hasAnalytic3DContactPre = !assembly.upgradedContactIds().empty() || hasExplicitAnalyticContactsPre;
        const bool hasFlexibleContact = hasFlexContact(input.document);
        const bool hasAny3DContactPre = !system.contacts_map.empty() || hasAnalytic3DContactPre || hasFlexibleContact;
        bool hasCurveOnCurvePre = false;
        for (const auto& kv : system.joints_map) {
            if (kv.second && kv.second->type == "CURVEONCURVE") { hasCurveOnCurvePre = true; break; }
        }
        const bool hasFlexibleCablesPre = hasEnabledInput(input,"flexibleCables");
        const bool hasPulleyCablesPre = hasEnabledInput(input,"pulleyCables");
        const bool hasNativeCablesPre = hasFlexibleCablesPre || hasPulleyCablesPre;
        const bool hasStiffForcePre = !system.tension_cables_map.empty() || !system.soft_stops_map.empty()
            || hasNativeCablesPre
            || hasEnabledInput(input,"threePointForces")
            || hasEnabledInput(input,"threePointTorques")
            || hasEnabledInput(input,"vectorForces")
            || hasEnabledInput(input,"bushings");
        auto isLinearSolverType = [](motion::MotionSolver::Type t) {
            return t == motion::MotionSolver::Type::SPARSE_LU
                || t == motion::MotionSolver::Type::SPARSE_QR
                || t == motion::MotionSolver::Type::GMRES
                || t == motion::MotionSolver::Type::MINRES
                || t == motion::MotionSolver::Type::BICGSTAB;
        };
        const bool requiresLinearSolver = hasMnf || hasAutoFlex || hasAnyHydraulicsDoc || hasAny3DContactPre || hasCurveOnCurvePre || hasStiffForcePre;
        bool willUseLinearSolver = requiresLinearSolver;
        if (!willUseLinearSolver) {
            if (config.use_preset) {
                willUseLinearSolver = (requestedPreset == QLatin1String("AUTO")
                                    || requestedPreset == QLatin1String("ROBUST")
                                    || requestedPreset == QLatin1String("HIGH_PRECISION"));
            } else {
                willUseLinearSolver = isLinearSolverType(config.solver.type);
            }
        }
        if (requiresLinearSolver && !config.use_preset && !isLinearSolverType(config.solver.type)) {
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
            routeDiagnostics.append(QStringLiteral("当前模型包含接触、柔性体、机电液、强刚度力元或曲线约束，已自动将迭代投影求解器升级为平衡缩放稀疏 QR 直接求解器。"));
        }
        if (hasCurveOnCurvePre && config.use_preset && requestedPreset == QLatin1String("CONTACT")) {
            config.use_preset = false;
            config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
            config.integrator.max_iters = 20;
            config.integrator.tol = 1e-4;
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
            routeDiagnostics.append(QStringLiteral("模型包含线在线上副，已自动从接触迭代预设切换为隐式欧拉 + 平衡缩放稀疏 QR。"));
        }
        if (willUseLinearSolver) {
            std::set<int> flexBodyIdSet = system.importedMnfBodyIds;
            if (input.geometry) {
                for (const auto& fb : input.geometry->flexBodies)
                    flexBodyIdSet.insert(fb.bodyId);
            }
            std::map<int, const PreparedBody*> bodyLookup;
            for (const auto& b : input.bodies)
                bodyLookup[b.body.id] = &b;
            const double dtEff = std::clamp(config.step_size, 1e-4, 0.005);

            QStringList convertedLimitJoints;
            for (auto& kv : system.joints_map) {
                if (!kv.second) continue;
                auto& j = *kv.second;
                bool touched = false;
                if (j.has_limit && !j.limit_penalty_only && (j.lower_limit_enabled || j.upper_limit_enabled)) {
                    j.limit_penalty_only = true;
                    const bool isRev = (j.type == "REVOLUTE");
                    // 按关联运动体的有效质量/转动惯量与步长自适应计算稳定刚度与阻尼：
                    // 满足 k*dt^2/m <= 0.20、c*dt/m <= 0.25，确保无切线块罚力在刚体与柔体接口上均绝对稳定。
                    const int jid = QString::fromStdString(kv.first).toInt();
                    const auto jObj = input.document.entity("joints", jid);
                    const int idA = jObj.value("actionBodyId").toInt(-1);
                    const int idB = jObj.value("baseBodyId").toInt(-1);
                    const bool touchesFlex = flexBodyIdSet.count(idA) > 0 || flexBodyIdSet.count(idB) > 0;
                    auto bodyMass = [&](int bid) -> double {
                        auto it = bodyLookup.find(bid);
                        if (it == bodyLookup.end() || it->second->body.fixed) return -1.0;
                        const double m = it->second->properties.massKg > 0.0 ? it->second->properties.massKg : it->second->body.massKg;
                        return std::max(1e-6, m);
                    };
                    auto bodyInertia = [&](int bid) -> double {
                        auto it = bodyLookup.find(bid);
                        if (it == bodyLookup.end() || it->second->body.fixed) return -1.0;
                        const auto& t = it->second->properties.inertiaKgM2;
                        double minPos = 1e300;
                        for (int k = 0; k < 3; ++k) {
                            if (t[k] > 0.0) minPos = std::min(minPos, t[k] * 1e6);
                        }
                        const double avgKgMm2 = ((t[0] + t[1] + t[2]) / 3.0) * 1e6;
                        const double refKgMm2 = (minPos < 1e299) ? std::max(minPos, 0.25 * avgKgMm2) : avgKgMm2;
                        return std::max(1e-4, refKgMm2);
                    };
                    auto combineEff = [](double a, double b, double fallback) -> double {
                        if (a > 0.0 && b > 0.0) return (a * b) / (a + b);
                        if (a > 0.0) return a;
                        if (b > 0.0) return b;
                        return fallback;
                    };
                    // 刚体限位已由 MotionLinkLock::SetStiffLimits 注入对称半正定隐式切线块（K/R），可采用更高物理保真刚度与近临界阻尼；
                    // 关联柔性体接口时保持无模态切线安全裕度（k*dt^2/m <= 0.04）。
                    const double stiffScale = touchesFlex ? 0.04 : 2.0;
                    const double dampRatio = touchesFlex ? 0.4 : 1.0;
                    const double defCushion = isRev ? (0.5 * d2r) : 0.5;
                    double defStiff = 0.0;
                    double defDamp = 0.0;
                    if (!isRev) {
                        const double mEff = std::clamp(combineEff(bodyMass(idA), bodyMass(idB), 1.0), 1e-6, 1e6);
                        defStiff = std::clamp(stiffScale * mEff / (dtEff * dtEff), 1.0, 2e8);
                        defDamp = dampRatio * std::sqrt(defStiff * mEff);
                        if (touchesFlex) defDamp = std::min(defDamp, 0.05 * mEff / dtEff);
                    } else {
                        const double iEff = std::clamp(combineEff(bodyInertia(idA), bodyInertia(idB), 1000.0), 1e-4, 1e10);
                        defStiff = std::clamp(stiffScale * iEff / (dtEff * dtEff), 10.0, 5e10);
                        defDamp = dampRatio * std::sqrt(defStiff * iEff);
                        if (touchesFlex) defDamp = std::min(defDamp, 0.05 * iEff / dtEff);
                    }
                    if (j.lower_limit_enabled) {
                        if (j.lower_limit_cushion <= 0.0) j.lower_limit_cushion = defCushion;
                        if (j.lower_limit_stiffness <= 0.0) j.lower_limit_stiffness = defStiff;
                        if (j.lower_limit_damping <= 0.0) j.lower_limit_damping = defDamp;
                    }
                    if (j.upper_limit_enabled) {
                        if (j.upper_limit_cushion <= 0.0) j.upper_limit_cushion = defCushion;
                        if (j.upper_limit_stiffness <= 0.0) j.upper_limit_stiffness = defStiff;
                        if (j.upper_limit_damping <= 0.0) j.upper_limit_damping = defDamp;
                    }
                    touched = true;
                }
                if (j.use_stiction_constraint) {
                    j.use_stiction_constraint = false;
                    touched = true;
                }
                if (touched)
                    convertedLimitJoints.append(QString::fromStdString(kv.first));
            }
            if (!convertedLimitJoints.isEmpty()) {
                routeDiagnostics.append(
                    QStringLiteral("运动副 %1 的硬单边限位/静摩擦已自动转换为高刚度光滑罚函数限位与连续摩擦模型，以兼容稀疏直接求解器并提升稳定性。")
                        .arg(convertedLimitJoints.join(QStringLiteral("、"))));
            }
        }
        const QString mnfIntPref = scenario.value("mnfIntegratorType").toString();
        const QString explicitInt = scenario.value("usePreset").toBool(true)
            ? QString()
            : scenario.value("integratorType").toString();
        const QString effMnfInt = !mnfIntPref.isEmpty() ? mnfIntPref : explicitInt;
        const bool radauMnf = effMnfInt == QLatin1String("RADAU_IIA5") && (hasMnf || hasAutoFlex);
        bool hasNonSmoothMnfConstraint = false;
        if (hasMnf && effMnfInt.isEmpty()) {
            for (const auto& jv : input.document.collection("joints")) {
                const QString jt = jv.toObject().value("jointType").toString();
                if (jt == QLatin1String("CurveOnCurve") || jt == QLatin1String("PointOnCurve") || jt == QLatin1String("PointOnSurface")) {
                    hasNonSmoothMnfConstraint = true;
                    break;
                }
            }
            if (!hasNonSmoothMnfConstraint) {
                for (const auto& cv : input.document.collection("contacts")) {
                    if (active(cv.toObject())) {
                        hasNonSmoothMnfConstraint = true;
                        break;
                    }
                }
            }
            if (!hasNonSmoothMnfConstraint) {
                for (const auto& dv : input.document.collection("drives")) {
                    const auto dobj = dv.toObject();
                    if (!active(dobj)) continue;
                    const QString cm = dobj.value("controlMode").toString();
                    if (cm == QLatin1String("Force") || cm == QLatin1String("Torque")) continue;
                    if (dobj.value("driveTableX").toArray().size() >= 2) {
                        hasNonSmoothMnfConstraint = true;
                        break;
                    }
                }
            }
            if (!hasNonSmoothMnfConstraint) {
                for (const auto& bdv : input.document.collection("bodyDrives")) {
                    const auto bdobj = bdv.toObject();
                    if (!active(bdobj)) continue;
                    const auto chObj = bdobj.value("channels").toObject();
                    for (auto it = chObj.begin(); it != chObj.end(); ++it) {
                        if (it.value().toObject().value("driveTableX").toArray().size() >= 2) {
                            hasNonSmoothMnfConstraint = true;
                            break;
                        }
                    }
                    if (hasNonSmoothMnfConstraint) break;
                }
            }
        }
        const bool hasOrigAutoFlex = !source.geometry->flexBodies.empty() || hasAutoFlex;
        system.linearizedMnf = hasMnf && (hasOrigAutoFlex ? (effMnfInt != QLatin1String("HHT"))
                                                          : (effMnfInt == QLatin1String("EULER_IMPLICIT_LINEARIZED") || hasNonSmoothMnfConstraint));
        const auto analysisType=scenario.value("analysisType").toString("Dynamic");
        // 双边刚体上的两点力与力矩按平均加速度推进，避免速度正确而行程带有一阶步长偏差。
        const auto smoothPointLoads=[&] {
            if (analysisType!="Dynamic" || !input.document.root.contains("modelMigration") ||
                (!hasEnabledInput(input,"scalarForces") && !hasEnabledInput(input,"scalarTorques"))) return false;
            static const QSet<QString> allowed{"bodies","markers","joints","drives","scalarForces","scalarTorques",
                                               "scenarios","plantOutputs","splineTables"};
            const auto data=input.document.root.value("motionData").toObject();
            for (auto it=data.constBegin();it!=data.constEnd();++it)
                if (!allowed.contains(it.key()) && !it.value().toArray().isEmpty()) return false;
            for (const auto& item:system.joints_map)
                if (item.second && (item.second->has_friction || item.second->has_limit)) return false;
            return true;
        };
        bool hasAxialFeedback=false;
        bool hasMarkerFeedback=false;
        for (const auto& value:input.document.collection("markerLoads")) {
            const auto row=value.toObject();
            if (!row["enabled"].toBool(true)) continue;
            for (const auto& c:row["components"].toArray()) hasMarkerFeedback|=!c.toObject()["inputs"].toArray().isEmpty() || c.toObject().contains("tableFunction");
        }
        for (const auto& value:input.document.collection("springs")) {
            const auto row=value.toObject();
            if (!row["enabled"].toBool(true)) continue;
            hasMarkerFeedback|=row.contains("tableFunction");
            if (!row.contains("axialState")) continue;
            hasAxialFeedback=true;
            if (analysisType!="Dynamic")
                fail("带独立反馈状态的拉压弹簧需要动力学分析，请核对初值和分析类型。");
        }
        if (radauMnf && analysisType != "Static" &&
            (!hasMnf || hasAutoFlex || analysisType != "Dynamic" || !supportsModalTangentReuse(input, system)))
            fail(QStringLiteral("Radau IIA 五阶适用于独立接口降阶柔体或导入 MNF 的光滑双边约束动力学。请为当前模型选择其他柔体积分器。"));
        MxMotionExt::prepareVelocityCurveSystemBeforeParse(system, input);
        motion::utils::MotionParserAdams parser;parser.SetVisualizationType(motion::utils::MotionParserAdams::NONE);
#if defined(MX_HAS_BODY_DRIVES)
        parser.Parse(system, bodyDriveDefinitions(input.document, assembly.bodyDriveTargetOverrides(), assembly.bodyDriveRefOverrides()));
        bindBodyDriveInputs(system,input.document);
#else
        for (const auto& value : input.document.collection("bodyDrives")) {
            if (active(value.toObject())) fail(QStringLiteral("当前 MotionEngine 版本不支持运动体驱动。"));
        }
        parser.Parse(system);
#endif
        int algebraicBodies=0;
        const auto supportError=MxMotionExt::checkAlgebraicInertia(input.document.collection("bodies"),
            input.document.collection("joints"),input.document.collection("drives"),&algebraicBodies);
        if (!supportError.isEmpty()) fail(supportError);
        if (algebraicBodies) {
            if (analysisType!="Dynamic") fail(QStringLiteral("无惯量导向部件暂限于动力学分析，请检查求解方案"));
            // 引擎的常规刚体装配会为省略的属性设置默认值。明确恢复原质量矩阵的零块，
            // 交给完整的鞍点系统求解。零转动惯量不调用矩阵求逆。
            for (const auto& model:input.document.collection("bodies")) {
                const auto source=model.toObject();
                if (!active(source) || !MxMotionExt::hasAlgebraicInertia(source)) continue;
                const auto b=std::dynamic_pointer_cast<motion::MotionBody>(
                    system.SearchBody(bodyKey(source.value("id").toInt(-1)).c_str()));
                if (!b) fail(QStringLiteral("无惯量运动体未在当前装配中找到"));
                if (source.value("mass").toDouble()==0.) b->SetMass(0.);
                auto& variables=static_cast<motion::MotionVariablesBodyOwnMass&>(b->Variables());
                variables.GetBodyInertia().setZero();
                variables.GetBodyInvInertia().setZero();
            }
        }
        installDistanceConstraints(system,input.document);
        installSafeLoadContainers(system);
        // 自动（推荐）与多零件凸包接触碰撞体构建（委托 motionengine::collision::BuildSmartContactCollisionShapes）
        auto buildSmartContactCollisionShapes = [&](QStringList* diagLog) {
            if (!input.geometry) return;
            std::map<int, QString> bodyMode;
            for (const auto& value : input.document.collection("contacts")) {
                const auto o = value.toObject();
                if (!active(o) || o.contains("analyticContact")) continue;
                if (!system.contacts_map.count(key(o.value("id").toInt()))) continue;
                const QString gm = resolveContactGeometryMode(o);
                const int ids[2] = {o.value("actionBodyId").toInt(-1), o.value("baseBodyId").toInt(-1)};
                for (int bid : ids) {
                    if (bid < 0) continue;
                    auto it = bodyMode.find(bid);
                    if (it == bodyMode.end()) bodyMode[bid] = gm;
                    else if (it->second == QLatin1String("ConvexHull") && gm != QLatin1String("ConvexHull"))
                        it->second = gm;
                }
            }

            for (const auto& [bid, gm] : bodyMode) {
                if (gm == QLatin1String("ExactMesh")) continue;
                const auto meshIt = input.geometry->bodyMeshes.find(bid);
                if (meshIt == input.geometry->bodyMeshes.end()) continue;
                const auto body = std::dynamic_pointer_cast<motion::MotionBody>(system.SearchBody(bodyKey(bid).c_str()));
                if (!body || !body->GetCollisionModel()) continue;
                auto model = body->GetCollisionModel();
                if (model->GetNumShapes() < 1) continue;
                const auto material = model->GetShape(0)->GetMaterial();
                if (!material) continue;

                const auto& bm = meshIt->second;
                std::vector<motion::collision::SmartContactSubMeshView> subs;
                if (bm.subPartMeshes.size() > 1) {
                    subs.reserve(bm.subPartMeshes.size());
                    for (const auto& sp : bm.subPartMeshes)
                        if (!sp.nodes.empty() && !sp.triangles.empty())
                            subs.push_back({&sp.nodes, &sp.triangles});
                } else if (!bm.nodes.empty() && !bm.triangles.empty()) {
                    subs.push_back({&bm.nodes, &bm.triangles});
                }
                if (subs.empty()) continue;

                const auto modeEnum = (gm == QLatin1String("ConvexHull"))
                    ? motion::collision::ContactGeometryMode::ConvexHull
                    : motion::collision::ContactGeometryMode::Auto;
                motion::collision::SmartContactBuildStats stats;
                if (motion::collision::BuildSmartContactCollisionShapes(
                        body, material, subs, modeEnum, body->GetBodyFixed(), &stats) && diagLog) {
                    if (modeEnum == motion::collision::ContactGeometryMode::ConvexHull) {
                        diagLog->append(QStringLiteral("多零件接触刚体（运动体 %1）已按 %2 个独立零件分别构建凸包。")
                                            .arg(bid).arg(stats.convexParts));
                    } else {
                        QStringList partsDesc;
                        if (stats.convexParts > 0) partsDesc << QStringLiteral("%1 凸件直建实心凸包").arg(stats.convexParts);
                        if (stats.steppedZParts > 0) partsDesc << QStringLiteral("%1 凹件分层棱柱(%2块)").arg(stats.steppedZParts).arg(stats.steppedZCells);
                        if (stats.hacdParts > 0) partsDesc << QStringLiteral("%1 凹件HACDv2(%2凸块%3)").arg(stats.hacdParts).arg(stats.hacdHulls)
                                                            .arg(stats.cacheHits > 0 ? QStringLiteral(",缓存命中") : QString());
                        QStringList ratioDetails;
                        for (const auto& nr : stats.nonSteppedRatios)
                            ratioDetails << QStringLiteral("T=%1,r=%2").arg(nr.first).arg(nr.second, 0, 'f', 3);
                        diagLog->append(QStringLiteral("自动接触几何（运动体 %1，耗时 %2 ms）：%3%4。")
                                            .arg(bid)
                                            .arg(stats.elapsedMs)
                                            .arg(partsDesc.join(QStringLiteral("，")))
                                            .arg(ratioDetails.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(ratioDetails.join(QStringLiteral("; ")))));
                    }
                }
            }
        };
        QStringList contactHullDiagnostics;
        buildSmartContactCollisionShapes(&contactHullDiagnostics);

        if (callbacks.cosimHooks && callbacks.cosimHooks->preBuildActuators)
            callbacks.cosimHooks->preBuildActuators(system, input);

        // 电气或液压元件初始化时就可能求指令值，先建立引擎的只读运动体映射。
        for(const auto& body:input.bodies){
            const auto name=key(body.body.id);
            const auto native=system.importedMnfBodyIds.count(body.body.id)?system.SearchFlex(name.c_str()):system.SearchBody(name.c_str());
            if(!native)fail("引擎未创建声明的运动体。");system.nativeBodies.emplace(body.body.id,native);
        }
        createNativeEffortMotors(system,input);
        createNativeHydraulicCylinders(system,input);
        createNativeHydraulicMotors(system,input);
        createNativeHydraulicCircuit(system,input);
        createNativeElectricAndIntegratedActuators(system,input);
        for(const auto& joint:system.joints_map){
            bool created=false;for(const auto& link:system.Get_linklist())if(!std::dynamic_pointer_cast<motion::MotionLinkMotor>(link)&&link->GetNameString()==joint.first){created=true;system.nativeJoints.emplace(joint.first,link);break;}
            if(!created)fail(QStringLiteral("引擎没有创建运动副 %1 (%2)，已中止，避免约束被静默丢弃。").arg(QString::fromStdString(joint.first),QString::fromStdString(joint.second->type)));
        }
        for(const auto& item:system.nativeJoints){
            // Match result acceptance to the geometry's 0.02 mm sampling budget
            // plus numerical margin. The engine's default 0.5 mm would retain
            // several visibly out-of-domain frames at small output steps.
            if(const auto link=std::dynamic_pointer_cast<motion::MotionLinkPointOnSurface>(item.second))
                link->SetOutOfFaceTolerance(NativeGeometryBoundaryToleranceMm);
            if(const auto link=std::dynamic_pointer_cast<motion::MotionLinkPointSpline>(item.second))
                link->SetOutOfCurveTolerance(NativeGeometryBoundaryToleranceMm);
        }
        assembly.configureRuntimeDirections();
        MxMotionExt::installNativeVelocityCurveForces(system, input);
        installNativeBodyLoads(system,input.document);
        installJointFrictionMeasurements(system,input.document);
        installSafeLoadContainers(system);
        registerNativeMeasurements(system, input.document);
        installNativePhysicalInputs(system, input.document);
        for(const auto& link:system.Get_linklist())if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotor>(link)){
            bool numeric=false;const int id=QString::fromStdString(motor->GetNameString()).toInt(&numeric);
            if(numeric)system.nativeMotors.emplace(id,motor);
        }
        system.Set_G_acc(Vec(input.scenario.gravityMS2[0]*1000,input.scenario.gravityMS2[1]*1000,input.scenario.gravityMS2[2]*1000));
        bool hasExplicitAnalyticContacts = false;
        for (const auto& cv : input.document.collection("contacts")) {
            const auto co = cv.toObject();
            if (active(co) && !isFlexContact(input.document,co) && co.contains("analyticContact")) { hasExplicitAnalyticContacts = true; break; }
        }
        const bool hasAnalytic3DContact = !assembly.upgradedContactIds().empty()
                                       || hasExplicitAnalyticContacts;
        bool hasCable3DContact = false;
        for (const auto& fcv : input.document.collection("flexibleCables")) {
            const auto fco = fcv.toObject();
            if (active(fco) && fco.value("contactEnabled").toBool(false)) { hasCable3DContact = true; break; }
        }
        const bool hasAny3DContact = !system.contacts_map.empty()
                                  || hasAnalytic3DContact
                                  || hasFlexibleContact || hasCable3DContact;

        const bool hasIndependentFlex = hasAutoFlex &&
            std::any_of(input.geometry->flexBodies.begin(), input.geometry->flexBodies.end(),
                        [](const NativeFlexGeometry& body) { return body.independentInterfaces; });
        if (hasAutoFlex) {
            const QString projMode = scenario.value("independentPositionProjection").toString();
            system.weightIndependentFlexProjectionWithStiffness = hasIndependentFlex &&
                (projMode.isEmpty() || projMode == QStringLiteral("MASS_STIFFNESS"));
        }

        if ((willUseLinearSolver || hasMnf || hasAutoFlex) && hasAny3DContact) {
            // 线性求解器或柔体与三维冲击接触共存时必须保留刚性接触切线块（12x12 稀疏 K/R），
            // 防止 use_preset=false 绕过 InitSolver 自动开启 SetStiffContact 而导致接触力退化为显式发散尖峰。
            system.SetStiffContact(true);
        }

        if (hasMnf) {
            // 旧工程继续使用 HHT；当同场混含自动柔性体或方案显式选用时自动切换至线性化隐式欧拉 + 平衡缩放稀疏 QR。
            // 若同时存在三维接触且用户未显式强制线性化欧拉，采用隐式欧拉牛顿迭代 + 刚性接触切线，避免单步无迭代大穿透过冲。
            const bool wasPreset = config.use_preset;
            const bool useIterativeContactEuler = hasAny3DContact
                && system.linearizedMnf
                && effMnfInt != QLatin1String("EULER_IMPLICIT_LINEARIZED");
            config.use_preset=false;
            if (useIterativeContactEuler) {
                system.linearizedMnf = false;
                system.forceAnalyticalMnfTangent = true;
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                if (wasPreset) {
                    config.integrator.max_iters = (requestedPreset == QLatin1String("HIGH_PRECISION")) ? 25 : 18;
                    config.integrator.tol = (requestedPreset == QLatin1String("HIGH_PRECISION")) ? 1e-5 : 1e-4;
                } else {
                    config.integrator.max_iters = std::max(20, config.integrator.max_iters);
                    if (config.integrator.tol <= 0.0)
                        config.integrator.tol = 1e-4;
                }
            } else {
                config.integrator.type=system.linearizedMnf ? motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED
                                                           : motion::MotionTimestepper::Type::HHT;
            }
            config.solver.type=motion::MotionSolver::Type::SPARSE_QR;
            if (wasPreset && !system.linearizedMnf && !useIterativeContactEuler) {
                config.integrator.tol = (config.preset == motion::SimulationConfig::Preset::HIGH_PRECISION) ? 1e-5 : 1e-4;
                config.integrator.max_iters = std::max(30, config.integrator.max_iters);
            }
            if (hasAutoFlex) config.solver.max_iters=std::max(500,config.solver.max_iters);
        } else if(hasAutoFlex){
            const bool wasPreset = config.use_preset;
            config.use_preset=false;
            if (hasAny3DContact || hasNativeCablesPre) {
                // 自动柔性体 + 三维接触：与刚体接触预设对齐，采用 EULER_IMPLICIT + 解析模态块/刚性接触切线 + SPARSE_QR；
                // 预设模式下显式设定合理容差与迭代上限，避免继承 1e-8/50 引起无谓重复稀疏分解。
                system.forceAnalyticalMnfTangent = true;
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                if (wasPreset) {
                    config.integrator.max_iters = (requestedPreset == QLatin1String("HIGH_PRECISION")) ? 25 : 18;
                    config.integrator.tol = (requestedPreset == QLatin1String("HIGH_PRECISION")) ? 1e-5 : 1e-4;
                } else {
                    config.integrator.max_iters = std::max(20, config.integrator.max_iters);
                    if (config.integrator.tol <= 0.0)
                        config.integrator.tol = 1e-4;
                }
                config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
            } else {
                // 保留原有预设选型，手动方案尊重支持的积分器与直接求解器。
                using Integrator = motion::MotionTimestepper::Type;
                using Solver = motion::MotionSolver::Type;
                if (wasPreset || (config.integrator.type != Integrator::EULER_IMPLICIT_LINEARIZED &&
                                  config.integrator.type != Integrator::EULER_IMPLICIT &&
                                  config.integrator.type != Integrator::HHT))
                    config.integrator.type = Integrator::EULER_IMPLICIT_LINEARIZED;
                if (wasPreset)
                    config.solver.type = hasIndependentFlex ? Solver::SPARSE_QR : Solver::MINRES;
                else if (config.solver.type != Solver::SPARSE_QR && config.solver.type != Solver::SPARSE_LU)
                    config.solver.type = Solver::SPARSE_QR;
            }
            config.solver.max_iters=std::max(500,config.solver.max_iters);system.SetPositionAssemblyPerStep(true);
        } else if (system.hasNativeHydraulics() && hasNativeCablesPre && config.use_preset
                   && requestedPreset==QLatin1String("AUTO")) {
            // 混合系统保留线缆大刚度与单边接触路线，按机电液精度迭代。只影响自动选择。
            if(hasAny3DContact) system.SetStiffContact(true);
            config.use_preset=false;
            config.integrator.type=motion::MotionTimestepper::Type::EULER_IMPLICIT;
            config.integrator.max_iters=50;
            config.integrator.tol=1.e-4;
            config.solver.type=motion::MotionSolver::Type::SPARSE_QR;
            routeDiagnostics.append(QStringLiteral("机电液与线缆联合模型自动选用隐式欧拉牛顿迭代和稀疏 QR 求解。"));
        } else if (system.hasNativeHydraulics()) {
            if (config.use_preset) {
                config.use_preset = false;
                config.integrator.type = motion::MotionTimestepper::Type::HHT;
                config.integrator.alpha = -0.05;
                config.integrator.max_iters = 50;
                config.integrator.tol = 1e-4;
                config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
            } else {
                if (config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED
                    || config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT_PROJECTED)
                    config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                if (config.solver.type != motion::MotionSolver::Type::SPARSE_QR
                    && config.solver.type != motion::MotionSolver::Type::SPARSE_LU
                    && config.solver.type != motion::MotionSolver::Type::GMRES)
                    config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
            }
        } else if (hasNativeCablesPre && config.use_preset && requestedPreset != QLatin1String("HIGH_PRECISION")) {
            config.use_preset = false;
            if (hasFlexibleCablesPre && !hasAny3DContact) {
                config.integrator.type = motion::MotionTimestepper::Type::HHT;
                config.integrator.alpha = -0.05;
                config.integrator.max_iters = 25;
                config.integrator.tol = 1e-4;
                config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
                routeDiagnostics.append(QStringLiteral("线缆耦合求解策略：检测到连续抗弯扭柔性线缆，已选用二阶 HHT(α=-0.05) 隐式积分 + 平衡缩放稀疏 QR。"));
            } else {
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                config.integrator.max_iters = 20;
                config.integrator.tol = hasAny3DContact ? 1e-4 : 1e-3;
                config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
                if (hasAny3DContact) system.SetStiffContact(true);
                routeDiagnostics.append(QStringLiteral("线缆耦合求解策略：已选用隐式欧拉牛顿迭代 + 平衡缩放稀疏 QR。"));
            }
        } else if (hasNativeCablesPre && !config.use_preset) {
            const bool singleUpdate = config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED
                || config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT_PROJECTED;
            if (singleUpdate) {
                if (hasFlexibleCablesPre && !hasAny3DContact) {
                    config.integrator.type = motion::MotionTimestepper::Type::HHT;
                    config.integrator.alpha = -0.05;
                    config.integrator.max_iters = std::max(25, config.integrator.max_iters);
                    routeDiagnostics.append(QStringLiteral("柔性线缆需要非线性迭代，已切换到二阶 HHT(α=-0.05) 和稀疏 QR。"));
                } else {
                    config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                    config.integrator.max_iters = std::max(20, config.integrator.max_iters);
                    routeDiagnostics.append(QStringLiteral("线缆接触或滑轮拉索需要非线性迭代，已切换到隐式欧拉牛顿迭代和稀疏 QR。"));
                }
                const double defaultTolerance = hasFlexibleCablesPre || hasAny3DContact ? 1e-4 : 1e-3;
                if (!(config.integrator.tol > 0.0 && config.integrator.tol <= defaultTolerance))
                    config.integrator.tol = defaultTolerance;
            } else if (config.solver.type != motion::MotionSolver::Type::SPARSE_QR) {
                routeDiagnostics.append(QStringLiteral("线缆耦合求解已选用稀疏 QR，保留指定的积分方法。"));
            }
            if (hasAny3DContact) system.SetStiffContact(true);
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        } else if (hasAnalytic3DContact && config.use_preset) {
            // 解析球/盒三维冲击接触默认采用二阶低数值耗散 Newmark(γ=0.52, β=0.27) + 刚性接触切线块 + 稀疏 QR，避免一阶隐式欧拉抹平反弹能量及自适应 HHT 在单边折点处缩步卡死
            system.SetStiffContact(true);
            config.use_preset = false;
            config.integrator.type = motion::MotionTimestepper::Type::NEWMARK;
            config.integrator.gamma = 0.52;
            config.integrator.beta = 0.27;
            config.integrator.max_iters = 15;
            config.integrator.tol = 1e-2;
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        } else if (config.use_preset && requestedPreset == QLatin1String("AUTO")) {
            // 智能推荐模式（AUTO）：根据模型非线性程度分档路由，兼顾单步极速与三级自愈稳健性
            config.use_preset = false;
            bool hasActiveJointLimit = false;
            for (const auto& kv : system.joints_map) {
                if (kv.second && kv.second->has_limit && (kv.second->lower_limit_enabled || kv.second->upper_limit_enabled)) {
                    hasActiveJointLimit = true;
                    break;
                }
            }
            if (hasAny3DContact) {
                system.SetStiffContact(true);
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                config.integrator.max_iters = 20;
                config.integrator.tol = 1e-4;
                routeDiagnostics.append(QStringLiteral("自动推荐策略：检测到三维接触，已选用刚性接触切线 + 隐式欧拉迭代 + 平衡缩放稀疏 QR。"));
            } else if ((hasAxialFeedback || hasMarkerFeedback || smoothPointLoads()) && !hasActiveJointLimit && !hasCurveOnCurvePre && !hasMnf && !hasAutoFlex) {
                // 平滑的一阶状态与刚体一起迭代，避免单次线性化的相位误差污染反馈力和功率。
                config.integrator.type=motion::MotionTimestepper::Type::NEWMARK;
                config.integrator.gamma=.5;
                config.integrator.beta=.25;
                config.integrator.max_iters=30;
                config.integrator.tol=1.e-7;
                routeDiagnostics.append(hasAxialFeedback || hasMarkerFeedback?
                    QStringLiteral("反馈力元与刚体采用 Newmark 平均加速度法同步积分。"):
                    QStringLiteral("两点载荷与刚体采用 Newmark 平均加速度法同步积分。"));
            } else if (hasStiffForcePre && !hasActiveJointLimit && !hasCurveOnCurvePre &&
                       !hasMnf && !hasAutoFlex && analysisType=="Dynamic" &&
                       isRigidPositionDriven(input,system,true)) {
                // 一阶速度近似落后于当前帧的姿态，力臂变化时会影响瞬时功率和外力功。
                // 对仅含普通矢量载荷的位置驱动刚体，采用平均加速度格式同步计算。
                config.integrator.type = motion::MotionTimestepper::Type::NEWMARK;
                config.integrator.gamma = 0.5;
                config.integrator.beta = 0.25;
                config.integrator.max_iters = 30;
                config.integrator.tol = 1e-6;
                routeDiagnostics.append(QStringLiteral("位置驱动与矢量载荷采用 Newmark 平均加速度法，按输出时刻计算速度和载荷功率。"));
            } else if (hasStiffForcePre || hasCurveOnCurvePre || hasActiveJointLimit) {
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT;
                config.integrator.max_iters = 12;
                config.integrator.tol = 1e-3;
                routeDiagnostics.append(QStringLiteral("自动推荐策略：检测到限位、曲线副或非线性力元，已选用隐式欧拉牛顿迭代 + 平衡缩放稀疏 QR，并开启自适应转角子步与数值自愈保护。"));
            } else {
                config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED;
                routeDiagnostics.append(QStringLiteral("自动推荐策略：已选用线性化隐式欧拉 + 平衡缩放稀疏 QR，并开启自适应转角子步与数值自愈保护。"));
            }
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        } else if (config.use_preset && requestedPreset == QLatin1String("HIGH_PRECISION")) {
            // 高精度模式：二阶 HHT + 平衡缩放稀疏 QR，配合 5°/子步 精细控制与自愈兜底
            config.use_preset = false;
            config.integrator.type = motion::MotionTimestepper::Type::HHT;
            config.integrator.alpha = -0.05;
            config.integrator.max_iters = 30;
            config.integrator.tol = 1e-6;
            if (hasAny3DContact) system.SetStiffContact(true);
            config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        }
        if (algebraicBodies) {
            config.use_preset=false;
            config.solver.type=motion::MotionSolver::Type::SPARSE_QR;
            using Step=motion::MotionTimestepper::Type;
            if (config.integrator.type!=Step::EULER_IMPLICIT_LINEARIZED && config.integrator.type!=Step::EULER_IMPLICIT &&
                config.integrator.type!=Step::HHT && config.integrator.type!=Step::NEWMARK)
                config.integrator.type=Step::EULER_IMPLICIT_LINEARIZED;
            routeDiagnostics<<QStringLiteral("已复核 %1 个无转动惯量部件的定位约束，保留原质量，使用稀疏 QR 联立求解。").arg(algebraicBodies);
        }
        system.InitSolver(config);
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
        guardImpulsePrediction(system);
#endif
        if(analysisType=="Dynamic" &&
           system.GetTimestepper()->GetType()==motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED) {
            for(const auto& value:input.document.collection("vectorForces")) {
                const auto row=value.toObject();
                if(active(row) && (row.value("magnitudeMode")=="Expression" || row.value("loadType")=="Aerodynamic")) {
                    routeDiagnostics.append(QStringLiteral("线性化隐式欧拉按步中点载荷推进，反力取该步冲量除以步长，载荷读数取当前帧。核对时变载荷的瞬时平衡时建议使用隐式欧拉迭代并减小步长。"));
                    break;
                }
            }
        }
        const auto contactHistory=std::make_shared<AnalyticContactHistory>();
        const bool analyticContacts=contactHistory->install(system, input, assembly.upgradedContactIds());
        const bool recordContacts = contactHistory->hasRecordedPairs();
        if (recordContacts) contactHistory->registerReadings(contactHistory,system);
        if (analyticContacts || contactHistory->hasRecordedPairs()) system.GetCollisionSystem()->RegisterBroadphaseCallback(contactHistory);
        const bool hasContactCurves = MxMotionExt::installNativeContactCurveLaws(system, input);
        if(system.GetSolver()->GetType()!=system.config.solver.type||system.GetTimestepper()->GetType()!=system.config.integrator.type)
            fail("底层引擎没有安装方案指定的求解器或积分器，已中止；不能用默认类型代替所请求的算法。");
        system.syncNestedInterfaceLinks = hasAutoFlex || hasMnf;
        const bool equilibratedQr = (analysisType == "Dynamic" || analysisType == "Kinematic" || analysisType == "PreloadedDynamics" || analysisType == "Static" || analysisType == "QuasiStatic") &&
            (system.linearizedMnf || assembly.hasMnfHubs()
                || (hasMnf && !supportsModalTangentReuse(input, system))
                || (!hasMnf && (useEquilibratedMotionQr(input, system, config)
                || system.config.solver.type == motion::MotionSolver::Type::SPARSE_QR)));
        if (equilibratedQr) {
            auto solver = makeNativeEquilibratedQr(&system);
            solver->SetVerbose(config.solver.verbose);
            system.SetSolver(solver);
        }
        const double mnfMaxStep = scenario.value("mnfMaxInternalStep").toDouble(
            radauMnf ? NativeModalRadauDefaultStep : ImportedMnfTimestepper::defaultMaxStep);
        if (radauMnf && analysisType == "Dynamic") {
            system.SetTimestepper(std::make_shared<NativeModalRadau>(system, mnfMaxStep));
        } else if (hasMnf && !system.linearizedMnf && config.integrator.type == motion::MotionTimestepper::Type::HHT) {
            if (!std::isfinite(mnfMaxStep) || mnfMaxStep <= 0)
                fail(QStringLiteral("MNF 最大内部步长必须为正的有限秒数。"));
            const auto hht = std::dynamic_pointer_cast<motion::MotionTimestepperHHT>(system.GetTimestepper());
            if (!hht) fail("MNF 动力学需要 HHT 积分器。");
            std::map<int, QString> flexNames;
            for (const auto& b : input.bodies) {
                if (system.importedMnfBodyIds.count(b.body.id))
                    flexNames[b.body.id] = b.body.name.trimmed();
            }
            for (const auto& iv : input.document.collection("importedMnfBodies")) {
                const auto io = iv.toObject();
                const int bid = io.value("targetBodyId").toInt(-1);
                const QString nm = io.value("name").toString().trimmed();
                if (bid >= 0 && !nm.isEmpty()) {
                    QString& cur = flexNames[bid];
                    cur = cur.isEmpty() ? nm : QStringLiteral("%1 / %2").arg(cur, nm);
                }
            }
            system.SetTimestepper(std::make_shared<ImportedMnfTimestepper>(system, *hht, mnfMaxStep, std::move(flexNames)));
            if (!equilibratedQr && !hasAutoFlex && analysisType == "Dynamic" &&
                supportsModalTangentReuse(input, system))
                system.enableModalTangentReuse(config.solver.verbose);
        } else if (hasAnalytic3DContact && !hasMnf) {
            if (const auto nm = std::dynamic_pointer_cast<motion::MotionTimestepperNewmark>(system.GetTimestepper())) {
                const auto histHook = analyticContacts ? contactHistory : nullptr;
                system.SetTimestepper(std::make_shared<motion::MotionTimestepperContactAdaptive>(
                    &system, *nm, assembly.minContactHalfThickness(), analyticContacts,
                    [&system]() { system.prepareStaticDescriptor(); },
                    [&system, histHook, hasContactCurves]() {
                        if (histHook && system.GetNcontacts() > 0)
                            histHook->sampleSubstep(histHook, system);
                        if (hasContactCurves)
                            MxMotionExt::notifyAcceptedStepForContactCurves(system);
                    }));
            }
        }
        const auto chosen=system.config.solver.type;
        const bool linearSolver=chosen==motion::MotionSolver::Type::SPARSE_LU||chosen==motion::MotionSolver::Type::SPARSE_QR||chosen==motion::MotionSolver::Type::GMRES||chosen==motion::MotionSolver::Type::MINRES||chosen==motion::MotionSolver::Type::BICGSTAB;
        // 线性直接/Krylov 求解器下为所有拉压弹簧、扭转弹簧及运动副软限位启用隐式切线刚度与阻尼块（K/R），
        // 防止高刚度力元或微惯量机构在牛顿迭代及柔体解析切线路径下发生不动点迭代反号发散。
        for (const auto& link : system.Get_linklist()) {
            if (auto tsda = std::dynamic_pointer_cast<motion::MotionLinkTSDA>(link)) {
                tsda->IsStiff(linearSolver);
            } else if (auto rsda = std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link)) {
                rsda->IsStiff(linearSolver);
            } else if (auto lock = std::dynamic_pointer_cast<motion::MotionLinkLock>(link)) {
                lock->SetStiffLimits(linearSolver);
            }
        }
        auto flex=buildNativeFlex(system,input,callbacks);
        for (auto& imported : importedFlex) flex.push_back(std::move(imported));
        buildFlexContacts(system,input,flex);
        buildNativeCables(system, input, assembly.cableBodyOverrides(), callbacks.stopRequested);
        installSafeLoadContainers(system);
        for (const auto& body : flex) {
            if (body.reducedDynamics && body.result.assembly) {
                system.linearizedDamping.include(body.result.assembly);
                if (body.result.interface_bodies.size()==1) system.rigidInterfaceFlex.push_back(body.result.assembly.get());
            }
        }
        if(callbacks.stopRequested&&callbacks.stopRequested()){error.clear();return SolveStatus::Stopped;}
        system.SetMaxiter(50);
        const bool staticOnly = analysisType == "Static";
        const bool quasiStatic = analysisType == "QuasiStatic";
        const bool kinematicOnly = analysisType == "Kinematic";
        const bool preload = staticOnly || analysisType == "PreloadedDynamics";
        if (staticOnly) for (const auto& value : input.document.collection("controllers"))
            if (value.toObject().value("enabled").toBool(true)) fail("静力方案不能运行离散 PID 反馈，请选择预载后动力学或准静态分析。");
        applyInitialPose(system,input);
        auto sequence=installActionSequence(system,input);
        assembleInitialState(system);
        checkNativeCableStarts(system);
        for (const auto& rt:system.cables.flexibleCables) {
            if (rt.equilibriumStart)
                routeDiagnostics.append(QStringLiteral("%1 按工况重力完成线缆初始平衡，安装中心线长 %2 mm。")
                                        .arg(rt.name).arg(rt.installedLengthMm,0,'g',9));
        }
        std::optional<NativeStaticReport> staticReport;
        if (preload) staticReport = equilibrateNativeMotion(system, scenario, callbacks);
        const QString hydraulicSteadyReport = kinematicOnly ? QString() : initializeSteadyNativeHydraulics(system, scenario);
        if (!staticOnly) {
            system.configureControllers(input);
            if (!quasiStatic && !kinematicOnly && (!system.controllers.empty() || preload || !hydraulicSteadyReport.isEmpty()))
                assembleInitialState(system);
        }
        // 整机预载有权继续调整支承，其他初态需与局部平衡相容。
        if (!preload && (!system.controllers.empty() || !hydraulicSteadyReport.isEmpty()))
            checkNativeCableStarts(system);
        if(scenario.contains("initialPose")) routeDiagnostics.append(checkInitialPose(system,scenario));
        const bool projectPositions = scenario.value("positionAssemblyPerStep").toBool(!system.joints_map.empty()) || !flex.empty() || system.hasNativeFlexibleCables;
        // The engine's fixed-count assembly cannot detect whether a closed
        // mechanism has converged. The adapter performs the same mass-weighted
        // correction before PID/recording, stopping early on actual residuals.
        system.SetPositionAssemblyPerStep(false);
        system.projectPositions = projectPositions;
        system.allowFullRankPositionProjection = projectPositions && analysisType == "Dynamic" &&
            flex.empty() &&
            !hasEnabledInput(input,"bodyDrives") && isRigidPositionDriven(input, system);
        system.positionIterations = std::clamp(scenario.value("positionAssemblyIterations").toInt(50), 1, 50);

        std::optional<NativeQuasiStaticReport> quasiStaticReport;
        std::optional<NativeKinematicReport> kinematicReport;
        std::optional<NativeGeometryBoundary> boundary;
        std::optional<NativeFlexDivergence> divergence;
        GuardedDynamicsOutcome guardedOutcome;
        bool stopped = false;
        NativeMeasurementRecorder recorder(input.document);
        MarkerRelationHistory relationHistory(system,input.document);
        const NativeJointReference jointReference(system);
        QString sampleFailure,sampleSource;
        int sampleId=-1;
        double sampleFailureTime=0.;
        auto recordAccepted=[&]() {
            const double t=system.GetMotionTime();
            try {
                // 首帧在通道采样前完成初始加速度计算。它会按实际装配状态建立接触，
                // 否则在 RecordStepResults 内才检测碰撞，已有压入量会被记录为零。
                if (recordContacts && !recorder.size() &&
                    system.GetInitialAccelerationStatus()==motion::MotionSystem::InitialAccelerationStatus::PENDING)
                    system.InitializeInitialAcceleration();
                if (recordContacts) contactHistory->sample(contactHistory,system);
                system.RecordStepResults();
                jointReference.update(system);
                recordNestedBodies(system);
                relationHistory.sample();
                recorder.append(system);
            } catch(const std::bad_alloc&) {throw;}
              catch(const std::exception& e) {
                sampleFailureTime=t;
                if (const auto* fault=dynamic_cast<const NativeEvaluationError*>(&e)) {
                    sampleSource=fault->collection;sampleId=fault->id;
                }
                sampleFailure=QString("t=%1 s 的输出未提交。%2").arg(t,0,'g',12).arg(measurementDiagnostic(e));
                if (!recorder.size()) fail(sampleFailure);
                return false;
            }
            if (hasContactCurves) MxMotionExt::notifyAcceptedStepForContactCurves(system);
            if (callbacks.measurements && !recorder.channels.empty()) callbacks.measurements(t,recorder.channels);
            if(callbacks.measurementFrame && (!callbacks.requestMeasurementFrame || callbacks.requestMeasurementFrame()))
                callbacks.measurementFrame(recorder.snapshot(input,system,t));
            return true;
        };

        // 逐帧求解没有动力学缩步循环。只提取已完整提交的帧，不能丢掉中止前的历史。
        double attemptedFrame=0.;
        auto preserveSolvedFrames=[&](const std::exception& ex, double attempted) {
            if (!recorder.size()) throw;
            guardedOutcome.numericalTerminated=true;
            guardedOutcome.failedTime=attempted;
            guardedOutcome.diagnosis=QString("%1在 t=%2 s 未完成。%3")
                .arg(kinematicOnly?"运动学":"准静态").arg(attempted,0,'g',12).arg(measurementDiagnostic(ex));
            if(const auto* source=dynamic_cast<const NativeEvaluationError*>(&ex)) {
                guardedOutcome.failedCollection=source->collection;
                guardedOutcome.failedId=source->id;
                guardedOutcome.constraintFailure=dynamic_cast<const NativeConstraintError*>(source)!=nullptr;
            }
        };
        if (kinematicOnly) {
            try {
                if (callbacks.cosimHooks) {
                    if (callbacks.cosimHooks->onAcceptedStep)
                        system.onAcceptedStepCosim = callbacks.cosimHooks->onAcceptedStep;
                    if (callbacks.cosimHooks->postAssembleInitial)
                        callbacks.cosimHooks->postAssembleInitial(system, input);
                }
                kinematicReport = solveScheduledKinematicNativeMotion(
                    system, scenario, config.total_time, config.step_size, callbacks,
                    [&](double time, int stepIdx) {
                        validateNativeAcceptedConstraints(system);
                        rejectNativeGeometryBoundary(system);
                        captureNativeFlex(flex, time);
                        if (stepIdx > 0 && system.onAcceptedStepCosim)
                            system.onAcceptedStepCosim(system, time);
                        if (!recordAccepted()) throw SequenceEnd{};
                        if(!acceptActionFrame(sequence,system)) throw SequenceEnd{};
                    },
                    [&](double now, double target) {
                        attemptedFrame=nextActionStep(sequence, system, now, target);
                        return attemptedFrame;
                    });
            } catch (const SequenceEnd&) {
                // 事件停止在完整记录的时刻，后面统一提取结果。
            } catch (const NativeStaticCancelled&) {
                stopped=true;
            } catch (const NativeGeometryBoundary& reached) {
                if (system.body_results.empty() || system.body_results.begin()->second.data.empty())
                    fail(QStringLiteral("%1副 %2 的初始运动学构型已在有限几何之外（%3 mm）。")
                        .arg(reached.kind, reached.jointId).arg(reached.distanceMm, 0, 'g', 10));
                boundary = reached;
            } catch (const NativeFlexDivergence& rejected) {
                if (system.body_results.empty() || system.body_results.begin()->second.data.empty())
                    fail(QStringLiteral("柔性体 %1 的初始运动学状态无效：%2。").arg(rejected.flexId).arg(rejected.reason));
                divergence = rejected;
            } catch (const std::bad_alloc&) {throw;}
              catch (const std::exception& ex) {
                preserveSolvedFrames(ex,attemptedFrame);
            }
        } else if (quasiStatic) {
            try {
                quasiStaticReport = solveQuasiStaticNativeMotion(
                    system, scenario, config.total_time, config.step_size, callbacks,
                    [&](double time, int stepIdx) {
                        validateNativeAcceptedConstraints(system);
                        rejectNativeGeometryBoundary(system);
                        captureNativeFlex(flex, time);
                        if (!recordAccepted()) throw SequenceEnd{};
                        if(!acceptActionFrame(sequence,system)) throw SequenceEnd{};
                        (void)stepIdx;
                    });
            } catch (const SequenceEnd&) {
                // 事件停止在完整记录的时刻，后面统一提取结果。
            } catch (const NativeStaticCancelled&) {
                stopped=true;
            } catch (const NativeGeometryBoundary& reached) {
                if (system.body_results.empty() || system.body_results.begin()->second.data.empty())
                    fail(QStringLiteral("%1副 %2 的初始准静态状态已在有限几何之外（%3 mm）。")
                        .arg(reached.kind, reached.jointId).arg(reached.distanceMm, 0, 'g', 10));
                boundary = reached;
            } catch (const NativeFlexDivergence& rejected) {
                if (system.body_results.empty() || system.body_results.begin()->second.data.empty())
                    fail(QStringLiteral("柔性体 %1 的初始准静态状态无效：%2。").arg(rejected.flexId).arg(rejected.reason));
                divergence = rejected;
            } catch (const std::bad_alloc&) {throw;}
              catch (const std::exception& ex) {
                preserveSolvedFrames(ex,std::min(config.total_time,recorder.size()*config.step_size));
            }
        } else {
            validateNativeAcceptedConstraints(system);
            try { rejectNativeGeometryBoundary(system); }
            catch (const NativeGeometryBoundary& initial) {
                fail(QStringLiteral("%1副 %2 的初始装配状态已在有限几何之外（%3 mm）；没有可保存的有效初始帧，请核对作用点和约束几何。")
                    .arg(initial.kind, initial.jointId).arg(initial.distanceMm, 0, 'g', 10));
            }
            try { captureNativeFlex(flex, 0.0); }
            catch (const NativeFlexDivergence& initial) {
                fail(QStringLiteral("柔性体 %1 的初始状态无效：%2；没有可保存的有效初始帧。")
                    .arg(initial.flexId).arg(initial.reason));
            }
            if (callbacks.cosimHooks) {
                if (callbacks.cosimHooks->onAcceptedStep)
                    system.onAcceptedStepCosim = callbacks.cosimHooks->onAcceptedStep;
                if (callbacks.cosimHooks->postAssembleInitial)
                    callbacks.cosimHooks->postAssembleInitial(system, input);
            }
            recordAccepted();
            system.acceptedStepSize = config.step_size;
            system.acceptedEndTime = config.total_time;
            system.validateFlexState = [&](double time) { validateNativeFlex(flex, time); };
            system.captureFlexState = [&](double time) { captureNativeFlex(flex, time); };
            const bool continueSequence=acceptActionFrame(sequence,system);
            if (!staticOnly && continueSequence) {
                const bool hasSpecializedWrapper =
                    (radauMnf && analysisType == "Dynamic") ||
                    (hasMnf && !system.linearizedMnf && config.integrator.type == motion::MotionTimestepper::Type::HHT) ||
                    (hasAnalytic3DContact && !hasMnf);
                const double maxAngleDegPerSubstep =
                    (requestedPreset == QLatin1String("HIGH_PRECISION")) ? 5.0 :
                    (requestedPreset == QLatin1String("FAST")) ? 20.0 : 10.0;
                try {
                    guardedOutcome = runGuardedDynamicsLoop(
                        system, input, flex, config, maxAngleDegPerSubstep, !hasSpecializedWrapper, sequence, callbacks,
                        [&](double progress) {
                            if (!recordAccepted()) return false;
                            if (callbacks.progress) callbacks.progress(progress);
                            return true;
                        });
                    if (guardedOutcome.stopped) stopped = true;
                }
                catch (const NativeGeometryBoundary& reached) { boundary = reached; }
                catch (const NativeFlexDivergence& rejected) { divergence = rejected; }
            }
        }
        stopped=stopped || (callbacks.stopRequested && callbacks.stopRequested());
        if(stopped && (system.body_results.empty() || system.body_results.begin()->second.data.empty())) {
            error.clear();return SolveStatus::Stopped;
        }
        recorder.channels.insert(recorder.channels.end(),std::make_move_iterator(recorder.rulers.begin()),
                                 std::make_move_iterator(recorder.rulers.end()));
        RigidResult next;extractNativeResults(input,system,flex,next,recorder.size(),recorder.channels);
        relationHistory.finish(next);
        next.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (recordContacts) contactHistory->transfer(next,!sampleFailure.isEmpty());
        if (hasFlexibleContact) appendFlexContactResults(system,input,next);
        if (callbacks.cosimHooks && callbacks.cosimHooks->appendResultChannels)
            callbacks.cosimHooks->appendResultChannels(next);
        appendPlantOutputs(system,input.document,next);
        next.diagnostics=input.geometry->diagnostics;
        next.diagnostics.append(routeDiagnostics);
        next.diagnostics.append(contactHullDiagnostics);
        next.diagnostics.append(guardedOutcome.diagnostics);
        if (equilibratedQr) next.diagnostics.append(QStringLiteral("动力学方程使用平衡缩放稀疏 QR。"));
        if (system.usedFullRankPositionProjection)
            next.diagnostics.append(QStringLiteral("全约束刚体使用稀疏雅可比位置投影，按全部原约束验收。"));
        if(system.usedBilateralProjectionSolver)
            next.diagnostics.append(QStringLiteral("双边约束的位置投影使用平衡缩放稀疏 QR，动力学沿用方案指定算法。"));
        if (system.linearizedMnf) next.diagnostics.append(QStringLiteral("MNF 动力学使用线性化隐式欧拉、模态刚度加权位置投影和平衡缩放稀疏 QR。"));
        else if ((hasMnf || hasAutoFlex) && hasAny3DContact && config.integrator.type == motion::MotionTimestepper::Type::EULER_IMPLICIT && !staticOnly)
            next.diagnostics.append(QStringLiteral("柔体三维接触动力学使用刚性接触切线、隐式欧拉迭代（最多 %1 步）和平衡缩放稀疏 QR。").arg(config.integrator.max_iters));
        else if (radauMnf && !staticOnly) next.diagnostics.append(QStringLiteral("降阶柔体动力学使用 Radau IIA 五阶配点积分。内部步长上限 %1 ms，结果输出间隔 %2 ms。")
            .arg(1000 * mnfMaxStep, 0, 'g', 12).arg(1000 * config.step_size, 0, 'g', 12));
        else if (hasMnf && !staticOnly) next.diagnostics.append(QStringLiteral("MNF 动力学使用 HHT 自适应积分和稀疏 QR 求解。内部步长上限 %1 ms，结果输出间隔 %2 ms。")
            .arg(1000 * mnfMaxStep, 0, 'g', 12).arg(1000 * config.step_size, 0, 'g', 12));
        if(staticReport)next.diagnostics.append(staticReport->description());
        if(quasiStaticReport)next.diagnostics.append(quasiStaticReport->description());
        if(kinematicReport)next.diagnostics.append(kinematicReport->description());
        if(!hydraulicSteadyReport.isEmpty())next.diagnostics.append(hydraulicSteadyReport);
        if(staticOnly){next.termination=ResultTermination::StaticEquilibrium;if(callbacks.progress)callbacks.progress(1);}
        if(next.frames.empty())fail("引擎未生成任何有效结果帧。");
        if(stopped && !staticOnly && next.frames.back().seconds+1.e-12<input.scenario.duration) {
            next.termination=ResultTermination::UserStopped;
            next.diagnostics.append(QStringLiteral("用户已停止计算，保留截至 t=%1 s 的 %2 帧有效结果。")
                .arg(next.frames.back().seconds,0,'g',12).arg(next.frames.size()));
        }
        if(boundary){
            next.attemptedTime=boundary->attemptedTime;
            next.termination=ResultTermination::GeometryBoundary;
            next.diagnostics.append(QStringLiteral("%1副 %2 在试算 t=%3 s 时越过几何边界 %4 mm，该步未被接受；已保留截至 t=%5 s 的 %6 帧真实结果，可继续查看动画和曲线。")
                .arg(boundary->kind,boundary->jointId).arg(boundary->attemptedTime,0,'g',12).arg(boundary->distanceMm,0,'g',10)
                .arg(next.frames.back().seconds,0,'g',12).arg(next.frames.size()));
        }
        if(divergence){
            next.attemptedTime=divergence->attemptedTime;
            next.termination=ResultTermination::FlexDivergence;
            next.diagnostics.append(QStringLiteral("柔性体 %1 在试算 t=%2 s 时出现异常：%3；该步未被接受，已保留截至 t=%4 s 的 %5 帧有效结果，动画、曲线与模态数据保持同步。")
                .arg(divergence->flexId).arg(divergence->attemptedTime,0,'g',12).arg(divergence->reason)
                .arg(next.frames.back().seconds,0,'g',12).arg(next.frames.size()));
        }
        if(guardedOutcome.numericalTerminated){
            next.attemptedTime=guardedOutcome.failedTime;
            next.termination=guardedOutcome.constraintFailure?ResultTermination::ConstraintConflict:ResultTermination::NumericalTermination;
            next.diagnostics.append(QStringLiteral("%1 已保留截至 t=%2 s 的 %3 帧有效结果，可回放动画与曲线以定位异常时刻。")
                .arg(guardedOutcome.diagnosis)
                .arg(next.frames.back().seconds,0,'g',12)
                .arg(next.frames.size()));
        }
        if (!sampleFailure.isEmpty()) {
            next.termination=ResultTermination::NumericalTermination;
            next.attemptedTime=sampleFailureTime;
            next.diagnostics.append(sampleFailure+QString(" 保留至 t=%1 s，共 %2 帧。")
                .arg(next.frames.back().seconds,0,'g',12).arg(next.frames.size()));
        }
        appendActionResults(sequence,next);
        // 仅记录能确定归属的异常目标。通用收敛错误没有对象时不猜测原因。
        auto sourceEvent=[&](QString key,int id,QString label) {
            if (id<0 || key.isEmpty()) return;
            const auto item=input.document.entity(key,id);
            if (item.isEmpty()) return;
            next.events.append(QJsonObject{{"sourceType",key},{"sourceId",id},{"name",item.value("name").toString()},
                {"time",next.attemptedTime},{"event",label}});
        };
        if (!sampleFailure.isEmpty()) sourceEvent(sampleSource,sampleId,"测量或函数中止");
        else if (guardedOutcome.numericalTerminated)
            sourceEvent(guardedOutcome.failedCollection,guardedOutcome.failedId,
                        guardedOutcome.constraintFailure?"约束不相容":"载荷或驱动函数中止");
        else if (boundary) {
            bool ok=false;const auto id=boundary->jointId.toInt(&ok);
            if (ok) sourceEvent("joints",id,"几何越界");
        } else if (divergence) {
            const auto key=input.document.entity("autoFlexBodies",divergence->flexId).isEmpty()?"importedMnfBodies":"autoFlexBodies";
            sourceEvent(key,divergence->flexId,"柔性体状态异常");
        }
        const double endTolerance=256*std::numeric_limits<double>::epsilon()*std::max(1.0,input.scenario.duration);
        if(next.termination==ResultTermination::EndTime&&std::abs(next.frames.back().seconds-input.scenario.duration)>endTolerance)
            fail(QStringLiteral("求解在 t=%1 s 提前结束，尚未达到方案终时 %2 s，且没有几何边界终止原因；未将不完整结果标为正常完成。")
                .arg(next.frames.back().seconds,0,'g',12).arg(input.scenario.duration,0,'g',12));
        result=std::move(next);error.clear();if(callbacks.progress)callbacks.progress(1);return SolveStatus::Completed;
    }catch(const NativeStaticCancelled&){error.clear();return SolveStatus::Stopped;}
     catch(const std::exception& e){error=measurementDiagnostic(e);if(error.isEmpty())error=QStringLiteral("引擎标准异常：%1").arg(QString::fromLatin1(typeid(e).name()));}
     catch(...){error=QStringLiteral("原生运动求解失败：未知引擎异常。");}
    return SolveStatus::Failed;
}

bool evaluateNativeConstraintSystem(const NativeMotionInput& source,
                                    NativeConstraintSummary& summary,
                                    QString& error)
{
    summary = {};
    try {
        if (!source.geometry) fail(QStringLiteral("原生模型尚未准备几何输入。"));
        NativeMotionInput reduced;
        if (!prepareReducedAutoFlexInput(source, reduced, {})) return false;
        const auto& input = reduced.geometry ? reduced : source;
        NativeMnfSystem system;
        system.sourceInput = &input;
        const auto scenario = input.document.entity("scenarios", input.scenario.id);
        auto config = configuration(scenario);
        Assembly assembly(system, input, config);
        auto importedFlex=assembly.build();
        motion::utils::MotionParserAdams parser;
        parser.SetVisualizationType(motion::utils::MotionParserAdams::NONE);
#if defined(MX_HAS_BODY_DRIVES)
        parser.Parse(system, bodyDriveDefinitions(input.document, assembly.bodyDriveTargetOverrides(), assembly.bodyDriveRefOverrides()));
        bindBodyDriveInputs(system,input.document);
#else
        parser.Parse(system);
#endif
        for (const auto& item:input.document.collection("bodies"))
            if (active(item.toObject()) && MxMotionExt::hasAlgebraicInertia(item.toObject()))
                fail(QStringLiteral("当前求解方式不支持无转动惯量部件，请选择动力学分析"));
        installDistanceConstraints(system,input.document);
        installSafeLoadContainers(system);
        createNativeEffortMotors(system, input);
        for (const auto& joint : system.joints_map) {
            for (const auto& link : system.Get_linklist()) {
                if (!std::dynamic_pointer_cast<motion::MotionLinkMotor>(link) && link->GetNameString() == joint.first) {
                    system.nativeJoints.emplace(joint.first, link);
                    break;
                }
            }
        }
        SolverCallbacks silent;
        auto flex=buildNativeFlex(system,input,silent,true);
        for (auto& imported:importedFlex) flex.push_back(std::move(imported));
        for (const auto& body : input.bodies) {
            const auto name = key(body.body.id);
            if (const auto native = system.importedMnfBodyIds.count(body.body.id) ? system.SearchFlex(name.c_str()) : system.SearchBody(name.c_str()))
                system.nativeBodies.emplace(body.body.id, native);
        }
        // 约束检查与实际求解必须使用相同工况重力初始化线缆。
        system.Set_G_acc(Vec(input.scenario.gravityMS2[0]*1000,input.scenario.gravityMS2[1]*1000,input.scenario.gravityMS2[2]*1000));
        buildFlexContacts(system,input,flex);
        buildNativeCables(system, input, assembly.cableBodyOverrides());
        installSafeLoadContainers(system);
        system.InitSolver(config);
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
        guardImpulsePrediction(system);
#endif
        if (!system.Get_flexlist().empty() || !system.cables.flexibleCables.empty()) {
            system.SetSolverType(motion::MotionSolver::Type::SPARSE_QR);
        }
        system.Setup();
        system.Update(0.0, false);
        system.prepareStaticDescriptor();
        system.ConstraintsLoadJacobians();

        summary.velocityDofs = system.GetNcoords_v();
        const int m = system.GetNconstr();
        summary.constraintEquations = m;

        motion::MotionVectorDynamic<> c0(m);
        c0.setZero();
        if (m > 0) {
            system.LoadConstraint_C(c0, 1.0, false);
            if (c0.allFinite()) summary.maxPositionViolation = c0.cwiseAbs().maxCoeff();
        }

        motion::MotionSparseMatrix jacobian;
        system.GetSystemDescriptor()->ConvertToMatrixForm(&jacobian, nullptr, nullptr, nullptr, nullptr, nullptr);
        if (jacobian.rows() > 0 && jacobian.cols() > 0 && jacobian.nonZeros() > 0) {
            Eigen::MatrixXd dense(jacobian);
            Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr(dense);
            qr.setThreshold(1e-9);
            summary.jacobianRank = static_cast<int>(qr.rank());
        } else {
            summary.jacobianRank = 0;
        }
        summary.redundantEquations = std::max(0, summary.constraintEquations - summary.jacobianRank);

        for (const auto& item : system.nativeJoints) {
            bool ok = false;
            const int jid = QString::fromStdString(item.first).toInt(&ok);
            if (!ok || !item.second || !item.second->IsActive()) continue;
            const auto cv = item.second->GetConstraintViolation();
            if (cv.size() > 0 && cv.allFinite()) {
                summary.jointViolations.push_back({jid, cv.cwiseAbs().maxCoeff()});
            }
        }
        error.clear();
        return true;
    } catch (const std::exception& e) {
        error = measurementDiagnostic(e);
    } catch (...) {
        error = QStringLiteral("约束雅可比分析发生未知异常。");
    }
    return false;
}

bool instantiateNativeMotionRuntime(const NativeMotionInput& source,
                                    PreparedNativeRuntime& outRuntime,
                                    QString& error,
                                    const SolverCallbacks& callbacks)
{
    outRuntime = {};
    try {
        if (!source.geometry) fail(QStringLiteral("原生模型尚未准备几何输入。"));
        NativeMotionInput reduced;
        if (!prepareReducedAutoFlexInput(source, reduced, callbacks)) {
            error.clear();
            return false;
        }
        outRuntime.effectiveInput = std::make_shared<NativeMotionInput>(reduced.geometry ? std::move(reduced) : source);
        const auto& input = *outRuntime.effectiveInput;

        auto sys = std::make_shared<NativeMnfSystem>();
        NativeMnfSystem& system = *sys;
        system.sourceInput = &input;

        const auto scenario = input.document.entity("scenarios", input.scenario.id);
        auto config = configuration(scenario);
        Assembly assembly(system, input, config);
        auto importedFlex = assembly.build();

        MxMotionExt::prepareVelocityCurveSystemBeforeParse(system, input);
        motion::utils::MotionParserAdams parser;
        parser.SetVisualizationType(motion::utils::MotionParserAdams::NONE);
#if defined(MX_HAS_BODY_DRIVES)
        parser.Parse(system, bodyDriveDefinitions(input.document, assembly.bodyDriveTargetOverrides(), assembly.bodyDriveRefOverrides()));
        bindBodyDriveInputs(system,input.document);
#else
        parser.Parse(system);
#endif
        for (const auto& item:input.document.collection("bodies"))
            if (active(item.toObject()) && MxMotionExt::hasAlgebraicInertia(item.toObject()))
                fail(QStringLiteral("当前求解方式不支持无转动惯量部件，请选择动力学分析"));
        installDistanceConstraints(system,input.document);
        installSafeLoadContainers(system);
        // 电气或液压元件初始化时就可能求指令值，先建立引擎的只读运动体映射。
        for (const auto& body : input.bodies) {
            const auto name = key(body.body.id);
            const auto native = system.importedMnfBodyIds.count(body.body.id)
                                    ? system.SearchFlex(name.c_str())
                                    : system.SearchBody(name.c_str());
            if (!native) fail(QStringLiteral("引擎未创建声明的运动体。"));
            system.nativeBodies.emplace(body.body.id, native);
        }
        createNativeEffortMotors(system, input);
        createNativeHydraulicCylinders(system, input);
        createNativeHydraulicMotors(system, input);
        createNativeHydraulicCircuit(system, input);
        createNativeElectricAndIntegratedActuators(system, input);

        for (const auto& joint : system.joints_map) {
            for (const auto& link : system.Get_linklist()) {
                if (!std::dynamic_pointer_cast<motion::MotionLinkMotor>(link) && link->GetNameString() == joint.first) {
                    system.nativeJoints.emplace(joint.first, link);
                    break;
                }
            }
        }
        assembly.configureRuntimeDirections();
        MxMotionExt::installNativeVelocityCurveForces(system, input);
        installNativeBodyLoads(system,input.document);
        installJointFrictionMeasurements(system,input.document);
        installSafeLoadContainers(system);
        registerNativeMeasurements(system, input.document);
        installNativePhysicalInputs(system, input.document);
        for (const auto& link : system.Get_linklist()) {
            if (const auto motor = std::dynamic_pointer_cast<motion::MotionLinkMotor>(link)) {
                bool numeric = false;
                const int id = QString::fromStdString(motor->GetNameString()).toInt(&numeric);
                if (numeric) system.nativeMotors.emplace(id, motor);
            }
        }
        system.Set_G_acc(Vec(input.scenario.gravityMS2[0] * 1000.0,
                             input.scenario.gravityMS2[1] * 1000.0,
                             input.scenario.gravityMS2[2] * 1000.0));

        const auto contactHistory = std::make_shared<AnalyticContactHistory>();
        const bool analyticContacts = contactHistory->install(system, input, assembly.upgradedContactIds());
        if (analyticContacts || contactHistory->hasRecordedPairs()) system.GetCollisionSystem()->RegisterBroadphaseCallback(contactHistory);
        MxMotionExt::installNativeContactCurveLaws(system, input);

        config.use_preset = false;
        config.solver.type = motion::MotionSolver::Type::SPARSE_QR;
        config.integrator.type = motion::MotionTimestepper::Type::EULER_IMPLICIT_LINEARIZED;
        system.InitSolver(config);
#ifdef MX_COMPENSATE_IMPLICIT_LINK_DAMPING
        guardImpulsePrediction(system);
#endif
        system.SetSolver(makeNativeEquilibratedQr(&system));

        auto flexVec = std::make_shared<std::vector<NativeFlexRuntime>>(buildNativeFlex(system, input, callbacks));
        for (auto& imp : importedFlex) flexVec->push_back(std::move(imp));
        for (const auto& fb : *flexVec) {
            if (fb.reducedDynamics && fb.result.assembly && fb.result.interface_bodies.size() == 1)
                system.rigidInterfaceFlex.push_back(fb.result.assembly.get());
        }
        buildFlexContacts(system,input,*flexVec);
        buildNativeCables(system, input, assembly.cableBodyOverrides(), callbacks.stopRequested);
        installSafeLoadContainers(system);

        system.SetPositionAssemblyPerStep(false);
        system.projectPositions = !system.joints_map.empty() || !flexVec->empty() || system.hasNativeFlexibleCables;
        system.positionIterations = std::clamp(scenario.value("positionAssemblyIterations").toInt(50), 1, 50);

        assembleInitialState(system);
        checkNativeCableStarts(system);
        initializeSteadyNativeHydraulics(system, scenario);
        system.configureControllers(input);

        outRuntime.system = sys;
        outRuntime.flex = flexVec;
        error.clear();
        return true;
    } catch (const NativeStaticCancelled&) {
        error = QStringLiteral("已停止线缆初始平衡。");
        return false;
    } catch (const std::exception& e) {
        error = measurementDiagnostic(e);
    } catch (...) {
        error = QStringLiteral("初始化线性化多体系统时发生未知异常。");
    }
    return false;
}

} // namespace MotionOcc
