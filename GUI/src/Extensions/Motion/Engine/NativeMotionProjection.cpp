#include "NativeMotionRuntime.h"
#include "motion/modal/ModalAssembly.h"
#include "motion/physics/FlexBodyAuxRef.h"
#include "motion/physics/LinkLock.h"
#include "motion/physics/LinkMotorRotation.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace MotionOcc {

namespace {

using Vec=motion::MotionVector<>;
constexpr double radToDeg=57.2957795130823208768;
constexpr double positionTolerance = 1e-6;

Vec vector(const QJsonValue& value,Vec fallback=motion::VECT_Z)
{
    if(value.isUndefined()||value.isNull())return fallback;
    if(value.isArray()){const auto a=value.toArray();return {a[0].toDouble(),a[1].toDouble(),a[2].toDouble()};}
    const auto o=value.toObject();return {o.value("x").toDouble(),o.value("y").toDouble(),o.value("z").toDouble()};
}

} // namespace

motion::MotionConstraintProjectionOptions NativeMotionSystem::buildConstraintProjectionOptions() const
{
    motion::MotionConstraintProjectionOptions opts;
    auto* mutSelf = const_cast<NativeMotionSystem*>(this);
    for (int bid : importedMnfBodyIds) {
        if (const auto flex = mutSelf->SearchFlex(std::to_string(bid).c_str())) {
            const int off = static_cast<int>(flex->GetOffset_w()) + 6;
            const int nm = flex->GetDOC_q();
            if (nm > 0) opts.elasticDofRanges.emplace_back(off, nm);
        }
    }
    for (const auto& item : mutSelf->Get_otherphysicslist()) {
        if (const auto modalAsm = std::dynamic_pointer_cast<motion::modal::MotionModalAssembly>(item)) {
            const int off = static_cast<int>(modalAsm->GetOffset_w() + modalAsm->GetN_boundary_coords_w());
            const int nm = modalAsm->Get_n_modes_coords_w();
            if (nm > 0) opts.elasticDofRanges.emplace_back(off, nm);
        }
    }
    for (auto* assembly : rigidInterfaceFlex) {
        if (!assembly) continue;
        const int off = static_cast<int>(assembly->GetOffset_w() + assembly->GetN_boundary_coords_w());
        const int nm = static_cast<int>(assembly->Get_n_modes_coords_w());
        if (nm > 0) opts.rigidInterfaceModalRanges.emplace_back(off, nm);
    }
    opts.weightFlexWithStiffness = weightIndependentFlexProjectionWithStiffness || hasNativeFlexibleCables;
    opts.allowFullRankPositionProjection = allowFullRankPositionProjection;
    opts.enableSchurForBilateralQr = importedMnfBodyIds.empty();
    opts.acceptedStepSize = acceptedStepSize;
    opts.positionIterations = positionIterations;
    opts.positionTolerance = positionTolerance;
    opts.prepareDescriptor = [mutSelf]() {
        mutSelf->prepareStaticDescriptor();
    };
    return opts;
}

void NativeMotionSystem::projectConstraintVelocity(motion::MotionState& position,
                                                    motion::MotionStateDelta& velocity, double& time)
{
    const auto opts = buildConstraintProjectionOptions();
    m_constraintProjection.ProjectConstraintVelocity(*this, position, velocity, time, opts);
}

void NativeMotionSystem::projectAcceptedPositions(bool timeAdjusted)
{
    const auto opts = buildConstraintProjectionOptions();
    m_constraintProjection.ProjectAcceptedPositions(*this, timeAdjusted, opts);
    usedFullRankPositionProjection = usedFullRankPositionProjection || m_constraintProjection.UsedFullRankPositionProjection();
    usedBilateralProjectionSolver = usedBilateralProjectionSolver || m_constraintProjection.UsedBilateralProjectionSolver();
}

struct NativeMotionSystem::AcceptedConstraintValidation {
    enum class LinearCheck { None, Distance, Transverse, Normal };
    enum class AngularCheck { None, Axis, Pins, Orientation };

    struct Endpoint {
        int id = -1;
        const motion::MotionBody* body = nullptr;
        const Vec* center = nullptr;
    };

    struct Joint {
        int id;
        QString name;
        QString type;
        Endpoint action, base;
        LinearCheck linear = LinearCheck::None;
        AngularCheck angular = AngularCheck::None;
        Vec origin, axis, actionPin, basePin;
        bool usesModalMarkers = false;
        motion::MotionLink* modalLink = nullptr;
    };

    struct Motor {
        int id;
        motion::MotionLinkMotor* link;
        bool effort, angular;
    };

    explicit AcceptedConstraintValidation(const NativeMotionSystem& system)
        : input(system.sourceInput)
    {
        double scale = 1;
        for (const auto& body : input->bodies) {
            const Vec center(body.properties.centerMm[0], body.properties.centerMm[1], body.properties.centerMm[2]);
            centers.emplace(body.body.id, center);
            scale = std::max(scale, center.Length());
        }
        linearTolerance = std::max(5.0, scale * 1e-2);

        const auto endpoint = [&](int id) {
            const auto body = system.nativeBodies.find(id);
            const auto center = centers.find(id);
            return Endpoint{id, body == system.nativeBodies.end() ? nullptr : body->second.get(),
                            center == centers.end() ? nullptr : &center->second};
        };
        const auto definitions = input->document.collection("joints");
        joints.reserve(definitions.size());
        for (const auto& value : definitions) {
            const auto definition = value.toObject();
            const auto type = definition.value("jointType").toString();
            Joint joint{definition.value("id").toInt(), definition.value("name").toString(), type,
                        endpoint(definition.value("actionBodyId").toInt(-1)),
                        endpoint(definition.value("baseBodyId").toInt(-1))};
            joint.usesModalMarkers = system.importedMnfBodyIds.count(joint.action.id) ||
                                     system.importedMnfBodyIds.count(joint.base.id);
            if (joint.usesModalMarkers) {
                const auto found = system.nativeJoints.find(std::to_string(joint.id));
                if (found != system.nativeJoints.end())
                    joint.modalLink = dynamic_cast<motion::MotionLink*>(found->second.get());
            }
            joint.origin = vector(definition.value("origin"), motion::VNULL);
            if (type == "Revolute" || type == "Spherical" || type == "Fixed" || type == "Universal" || type == "Hooke")
                joint.linear = LinearCheck::Distance;
            else if (type == "Translational" || type == "Cylindrical" || type == "PointLine")
                joint.linear = LinearCheck::Transverse;
            else if (type == "Planar" || type == "PointPlane")
                joint.linear = LinearCheck::Normal;
            if (type == "Revolute" || type == "Cylindrical" || type == "Planar")
                joint.angular = AngularCheck::Axis;
            else if (type == "Universal" || type == "Hooke")
                joint.angular = AngularCheck::Pins;
            else if (type == "Fixed" || type == "Translational" || type == "Direction")
                joint.angular = AngularCheck::Orientation;

            if (joint.linear == LinearCheck::Transverse || joint.linear == LinearCheck::Normal ||
                joint.angular == AngularCheck::Axis) {
                joint.axis = vector(definition.value("axis"));
                joint.axis.Normalize();
            }
            if (joint.angular == AngularCheck::Pins) {
                joint.actionPin = vector(definition.value("actionPin"), motion::VECT_X);
                joint.basePin = vector(definition.value("basePin"), motion::VECT_Y);
                joint.actionPin.Normalize();
                joint.basePin.Normalize();
            }
            joints.push_back(std::move(joint));
        }

        motors.reserve(system.nativeMotors.size());
        for (const auto& item : system.nativeMotors) {
            motors.push_back({item.first, item.second.get(), system.effortMotors.count(item.first) != 0,
                              dynamic_cast<motion::MotionLinkMotorRotation*>(item.second.get()) != nullptr});
        }
    }

    const NativeMotionInput* input;
    double linearTolerance;
    std::map<int, Vec> centers;
    std::vector<Joint> joints;
    std::vector<Motor> motors;
};

void validateNativeAcceptedConstraints(const NativeMotionSystem& system)
{
    if(!system.sourceInput)return;
    const auto& input=*system.sourceInput;
    using Validation = NativeMotionSystem::AcceptedConstraintValidation;
    // 装配完成后，验收使用同一份模型参数；每步仍读取当前位姿和约束残差。
    if (!system.m_acceptedConstraintValidation || system.m_acceptedConstraintValidation->input != &input)
        system.m_acceptedConstraintValidation = std::make_shared<Validation>(system);
    const auto& validation = *system.m_acceptedConstraintValidation;
    const double linearTolerance=validation.linearTolerance;
    constexpr double angularToleranceDeg=15.0;
    const auto body=[&](const Validation::Endpoint& end) -> const motion::MotionBody& {
        return end.body ? *end.body : *system.nativeBodies.at(end.id);
    };
    const auto rotation=[&](const Validation::Endpoint& end){
        return end.id<0 ? motion::QUNIT : body(end).GetRot();
    };
    const auto point=[&](const Validation::Endpoint& end,const Vec& original){
        if(end.id<0)return original;
        const auto& referenceCenter = end.center ? *end.center : validation.centers.at(end.id);
        return body(end).GetPos()+rotation(end).Rotate(original-referenceCenter);
    };
    const auto axis=[&](const Validation::Endpoint& end,const Vec& direction){return rotation(end).Rotate(direction);};
    const auto report=[&](const Validation::Joint& joint,double error,double tolerance,const QString& unit,const QString& kind){
        if(std::isfinite(error)&&error<=tolerance)return;
        const QString message=QStringLiteral("求解方案 %1：运动副 %2（%3，%4）在 t=%5 s 的%6误差为 %7 %8，超过 %9 %8。已中止，未输出违反约束的动画。请核对闭环/冗余运动副的原点与轴向；也可减小时间步或增加位置迭代次数。")
            .arg(input.scenario.id).arg(joint.id).arg(joint.name,joint.type)
            .arg(system.GetMotionTime(),0,'g',12).arg(kind).arg(error,0,'g',12).arg(unit).arg(tolerance,0,'g',12);
        throw std::runtime_error(message.toStdString());
    };
    for(const auto& joint:validation.joints){
        const auto& a=joint.action;
        const auto& b=joint.base;
        if (joint.usesModalMarkers) {
            if (!joint.modalLink)
                throw std::runtime_error("MNF 运动副的实际约束对象不存在。");
            if (auto* marked = dynamic_cast<motion::MotionLinkMarkers*>(joint.modalLink)) {
                if (!marked->GetMarker1() || !marked->GetMarker2())
                    throw std::runtime_error("MNF 运动副的实际 Marker 不存在。");
                const auto& first = marked->GetMarker1()->GetAbsCoord();
                const auto& second = marked->GetMarker2()->GetAbsCoord();
                const Vec diff = first.pos - second.pos;
                double linErr = 0.0, angErr = 0.0;
                if (joint.linear == Validation::LinearCheck::Distance)
                    linErr = diff.Length();
                else if (joint.linear == Validation::LinearCheck::Transverse) {
                    const Vec dir = second.rot.Rotate(motion::VECT_Z);
                    linErr = (diff - dir * diff.Dot(dir)).Length();
                } else if (joint.linear == Validation::LinearCheck::Normal)
                    linErr = std::abs(diff.Dot(second.rot.Rotate(motion::VECT_Z)));
                if (joint.angular == Validation::AngularCheck::Axis) {
                    const auto i = first.rot.Rotate(motion::VECT_Z), j = second.rot.Rotate(motion::VECT_Z);
                    angErr = std::atan2(i.Cross(j).Length(), i.Dot(j)) * radToDeg;
                } else if (joint.angular == Validation::AngularCheck::Orientation) {
                    const auto& i = first.rot;
                    const auto& j = second.rot;
                    const double dot = std::abs(i.e0() * j.e0() + i.e1() * j.e1() + i.e2() * j.e2() + i.e3() * j.e3());
                    angErr = 2.0 * std::acos(std::clamp(dot, 0.0, 1.0)) * radToDeg;
                }
                report(joint, linErr, linearTolerance, QStringLiteral("mm"), QStringLiteral("闭合"));
                report(joint, angErr, angularToleranceDeg, QStringLiteral("°"), QStringLiteral("方向"));
            } else {
                const auto cv = joint.modalLink->GetConstraintViolation();
                if (cv.size() > 0)
                    report(joint, cv.cwiseAbs().maxCoeff(), linearTolerance, QStringLiteral("mm"), QStringLiteral("闭合"));
            }
            continue;
        }
        const Vec difference=point(a,joint.origin)-point(b,joint.origin);
        double linearError=0,angularError=0;
        if(joint.linear==Validation::LinearCheck::Distance)
            linearError=difference.Length();
        else if(joint.linear==Validation::LinearCheck::Transverse){
            const auto direction=axis(b,joint.axis);
            linearError=(difference-direction*difference.Dot(direction)).Length();
        }else if(joint.linear==Validation::LinearCheck::Normal)
            linearError=std::abs(difference.Dot(axis(b,joint.axis)));
        if(joint.angular==Validation::AngularCheck::Axis){
            const auto i=axis(a,joint.axis),j=axis(b,joint.axis);
            angularError=std::atan2(i.Cross(j).Length(),i.Dot(j))*radToDeg;
        }else if(joint.angular==Validation::AngularCheck::Pins){
            const auto i=axis(a,joint.actionPin),j=axis(b,joint.basePin);
            angularError=std::asin(std::clamp(std::abs(i.Dot(j)),0.0,1.0))*radToDeg;
        }else if(joint.angular==Validation::AngularCheck::Orientation){
            const auto i=rotation(a),j=rotation(b);
            const double dot=std::abs(i.e0()*j.e0()+i.e1()*j.e1()+i.e2()*j.e2()+i.e3()*j.e3());
            angularError=2*std::acos(std::clamp(dot,0.0,1.0))*radToDeg;
        }
        report(joint,linearError,linearTolerance,QStringLiteral("mm"),QStringLiteral("闭合"));
        report(joint,angularError,angularToleranceDeg,QStringLiteral("°"),QStringLiteral("方向"));
    }
    // ParserAdams creates FREE-guide motors because their passive joint
    // already supplies the other constraints. Their sole residual is mm for
    // translation or sin(angle-error/2) for rotation, including speed motors'
    // integrated target. This detects contradictory drives even when passive
    // joints happen to close after a least-squares solve.
    for(const auto& motor:validation.motors){
        const auto residual=motor.link->GetConstraintViolation();
        if(motor.effort){
            if(residual.size()!=0)throw std::runtime_error("力/力矩执行器意外增加了运动约束，已中止以避免伪伺服。");
            continue;
        }
        if(residual.size()!=1)throw std::runtime_error("驱动的约束维度与原生适配约定不一致。");
        const bool angular=motor.angular;
        const double error=angular?2*std::asin(std::clamp(std::abs(residual[0]),0.0,1.0))*radToDeg:std::abs(residual[0]);
        const double tolerance=angular?angularToleranceDeg:linearTolerance;
        if(std::isfinite(residual[0])&&std::isfinite(error)&&error<=tolerance)continue;
        const auto drive=input.document.entity("drives",motor.id);
        throw std::runtime_error(QStringLiteral("求解方案 %1：驱动 %2（目标运动副 %3）在 t=%4 s 的约束误差为 %5 %6，超过 %7 %6。驱动与其他约束可能冲突，已中止，未输出违反约束的动画。")
            .arg(input.scenario.id).arg(motor.id).arg(drive.value("targetJointId").toInt(-1))
            .arg(system.GetMotionTime(),0,'g',12).arg(error,0,'g',12).arg(angular?QStringLiteral("°"):QStringLiteral("mm")).arg(tolerance,0,'g',12).toStdString());
    }
}

} // namespace MotionOcc
