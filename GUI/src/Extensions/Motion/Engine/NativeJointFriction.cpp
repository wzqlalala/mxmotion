#include "NativeJointFriction.h"
#include "NativeMotionRuntime.h"
#include "NativeJointSlip.h"

namespace MotionOcc {

JointDamping jointDamping(const QJsonObject& joint) {
    const auto f=joint.value("friction").toObject();
    // 旧求解文件 viscousCoefficient 用 mN。旧面板只写工程单位的 viscousDamping，
    // 柱面副旧面板明示转动单位，不将该值无条件复制给平移自由度。
    const auto type=joint.value("jointType").toString();
    const bool common=f.contains("viscousCoefficient");
    const double old=common?f.value("viscousCoefficient").toDouble()*.001:
        f.value("viscousDamping").toDouble(joint.value("viscousDamping").toDouble());
    return {f.value("translationDamping").toDouble(common || type=="Translational"?old:0.),
            f.value("rotationDamping").toDouble(common || type!="Translational"?old:0.)};
}

QString jointFrictionIssue(const QJsonObject& joint,const QString& variable) {
    const auto type=joint.value("jointType").toString();
    const auto f=joint.value("friction").toObject();
    const bool linear=type=="Translational" || type=="Cylindrical";
    const bool rotational=type=="Revolute" || type=="Cylindrical";
    if (variable.isEmpty() && !f.value("enabled").toBool()) return {};
    if (!linear && !rotational) return "该运动副没有可独立读取的轴向摩擦分量。请选择移动副、旋转副或柱面副。";
    if (!joint.value("enabled").toBool(true) || !f.value("enabled").toBool())
        return "该运动副未启用摩擦，请先在运动副中启用。";
    if (variable=="FrictionForceZ" && !linear) return "旋转副只能读取摩擦力矩和径向载荷。";
    if (variable=="FrictionTorqueZ" && !rotational) return "移动副只能读取轴向摩擦力和径向载荷。";
    if (rotational && (f.value("staticCoefficient").toDouble()>0 || f.value("kineticCoefficient").toDouble()>0)
        && !(f.value("effectiveRadius").toDouble()>0))
        return "计算旋转摩擦力矩需要正的摩擦半径。";
    return {};
}

QVector<NativeSignal> jointFrictionSignals(const NativeMotionDocument& doc) {
    QVector<NativeSignal> fields;
    for (const auto& v:doc.collection("joints")) {
        const auto row=v.toObject();
        if (!row.value("enabled").toBool(true) || !row.value("friction").toObject().value("enabled").toBool()) continue;
        const auto id=row.value("id").toInt(-1);
        auto add=[&](const QString& var,const QString& label,const QString& unit) {
            if (jointFrictionIssue(row,var).isEmpty())
                fields.push_back({"joints",id,"J"+QString::number(id)+"_"+var,row.value("name").toString(),
                                  label,var,unit,"运动副",false});
        };
        add("FrictionForceZ","动作体轴向摩擦力 · J+Z","N");
        add("FrictionTorqueZ","动作体摩擦力矩 · J+Z","N·mm");
        add("RadialLoad","径向载荷 · J XY","N");
    }
    return fields;
}

void installJointFrictionMeasurements(NativeMotionSystem& sys,const NativeMotionDocument& doc) {
    for (const auto& v:doc.collection("joints")) {
        const auto row=v.toObject();
        if (!row.value("enabled").toBool(true) || !row.value("friction").toObject().value("enabled").toBool()) continue;
        const auto id=std::to_string(row.value("id").toInt(-1));
        const auto it=sys.nativeJoints.find(id);
        const auto link=it==sys.nativeJoints.end()?nullptr:std::dynamic_pointer_cast<motion::MotionLinkLock>(it->second);
        if (!link || !link->GetFriction().enabled)
            throw std::runtime_error("无法在运动副 "+id+" 上安装指定的摩擦模型。");
        motion::measure::CylindricalDamping damping;
        if (row.value("jointType")=="Cylindrical") {
            const auto c=jointDamping(row);
            damping={1000.*c.translation,1000.*c.rotation};
        }
        JointSlip::install(sys,link,"joints."+id,damping,row["friction"].toObject().value("transitionSpeed").toDouble(1.));
    }
}
}
