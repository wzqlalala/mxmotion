#include "NativeMotionRuntime.h"
#include "NativeActionSequence.h"
#include "NativeMotionKinematics.h"
#include "NativeDriveRestraints.h"
#include "NativeEvaluationError.h"
#include <limits>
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

double orientationErrorDeg(const motion::MotionQuaternion<>& a, const motion::MotionQuaternion<>& b)
{
    // 相对四元数的向量部保留微小转角，避免点积接近 1 时 acos 放大舍入误差。
    // 标量部取绝对值使 q 和 -q 等价，两部分的公共尺度在 atan2 中抵消。
    const auto relative = a.GetConjugate() * b;
    const double sine = relative.GetVector().Length();
    const double cosine = std::abs(relative.e0());
    if (!std::isfinite(sine) || !std::isfinite(cosine) || (sine == 0.0 && cosine == 0.0))
        return std::numeric_limits<double>::infinity();
    return 2.0 * std::atan2(sine, cosine) * radToDeg;
}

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
    const bool sequenced = sourceInput && sourceInput->document.entity("scenarios",sourceInput->scenario.id).value("sequenceEnabled").toBool();
    const bool rigidSequence = sequenced && importedMnfBodyIds.empty() && rigidInterfaceFlex.empty() && !hasNativeFlexibleCables;
    // 普通条件采样也可能触发下一段。到位帧保留更严的投影要求，不移动阈值。
    opts.positionTolerance = atScheduledActionEnd(*this) ? 1.e-12 :
                             rigidSequence ? sequencePositionTolerance : positionTolerance;
    const bool useModalMass=!opts.elasticDofRanges.empty() || !opts.rigidInterfaceModalRanges.empty();
    opts.prepareDescriptor = [mutSelf,useModalMass]() {
        mutSelf->prepareStaticDescriptor();
        if(useModalMass) {
            // 速度投影用质量矩阵对独立接口作加权。首次装配时模态块尚未赋值，
            // 积分过程中则可能残留刚度或阻尼项，须先按当前位姿重新装入纯质量。
            mutSelf->KRMmatricesLoad(0.,0.,1.);
            mutSelf->GetSystemDescriptor()->SetMassFactor(1.);
        }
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
        DriveRestraint restraint;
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
        // 位置投影按约束分量验收。三维合量最多为单分量阈值的 √3 倍，
        // 四元数约束为半角正弦。绝对坐标偏移只影响浮点舍入，不能按质心距放宽验收。
        const bool projected=system.projectPositions && system.importedMnfBodyIds.empty() &&
            system.rigidInterfaceFlex.empty() && !system.hasNativeFlexibleCables;
        const auto scenario=input->document.entity("scenarios",input->scenario.id);
        const bool sequenced=scenario.value("sequenceEnabled").toBool();
        const bool hht=system.config.integrator.type==motion::MotionTimestepper::Type::HHT;
        const double rowTolerance=projected && (!hht || sequenced)?(sequenced?sequencePositionTolerance:positionTolerance):1.e-3;
        const double components=std::sqrt(3.)*rowTolerance;
        const double rounding=64.*std::numeric_limits<double>::epsilon()*scale;
        linearTolerance=components+rounding;
        angularToleranceDeg=2.*std::asin(components)*radToDeg;
        motorLinearTolerance=rowTolerance+rounding;
        motorAngularTolerance=2.*std::asin(rowTolerance)*radToDeg;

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
            if(!definition.value("enabled").toBool(true)) continue;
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
                              dynamic_cast<motion::MotionLinkMotorRotation*>(item.second.get()) != nullptr,
                              driveRestraint(input->document,item.first)});
        }
    }

    const NativeMotionInput* input;
    double linearTolerance,angularToleranceDeg,motorLinearTolerance,motorAngularTolerance;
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
    const double angularToleranceDeg=validation.angularToleranceDeg;
    // 对已知刚性连接，非零相对位置或速度指令不可能在减小步长后变为相容。
    // 保持和力控制仍然有效。这里也覆盖未使用时序的普通驱动以及首帧装配。
    for(const auto& m:validation.motors) {
        if(m.effort || !m.restraint.locked()) continue;
        const auto fn=m.link->GetMotorFunction();
        if(!fn) continue;
        const double time=system.GetMotionTime();
        const double command=fn->Get_y(time)*(m.angular?radToDeg:1.);
        if(std::isfinite(command) && std::abs(command)<=1.e-10) continue;
        const auto drive=input.document.entity("drives",m.id);
        QString unit=m.angular?"°":"mm";
        if(drive.value("controlMode")=="Velocity") unit+="/s";
        const int fixed=m.restraint.jointId;
        throw NativeConstraintError(fixed>=0?"joints":"drives",fixed>=0?fixed:m.id,
            m.restraint.description+QString("在 t=%1 s 的指令为 %2 %3，无法执行。请检查锁止连接或驱动。")
                .arg(time,0,'g',12).arg(command,0,'g',12).arg(unit),true);
    }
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
        const QString message=QStringLiteral("运动副「%1」#%2 在 t=%3 s 的%4误差为 %5 %6，超过 %7 %6。请检查锁止、闭环和驱动是否相容，或调整步长与位置投影设置。")
            .arg(joint.name).arg(joint.id).arg(system.GetMotionTime(),0,'g',12)
            .arg(kind).arg(error,0,'g',12).arg(unit).arg(tolerance,0,'g',12);
        throw NativeConstraintError("joints",joint.id,message);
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
                    angErr = orientationErrorDeg(first.rot, second.rot);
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
            angularError=orientationErrorDeg(rotation(a),rotation(b));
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
        const double tolerance=angular?validation.motorAngularTolerance:validation.motorLinearTolerance;
        if(std::isfinite(residual[0])&&std::isfinite(error)&&error<=tolerance)continue;
        const auto drive=input.document.entity("drives",motor.id);
        throw NativeConstraintError("drives",motor.id,
            QStringLiteral("驱动「%1」#%2 作用于运动副 #%3，在 t=%4 s 的约束误差为 %5 %6，超过 %7 %6。请检查驱动、锁止与其他约束是否相容。")
                .arg(drive.value("name").toString()).arg(motor.id).arg(drive.value("targetJointId").toInt(-1))
                .arg(system.GetMotionTime(),0,'g',12).arg(error,0,'g',12).arg(angular?"°":"mm").arg(tolerance,0,'g',12));
    }
}

} // namespace MotionOcc
