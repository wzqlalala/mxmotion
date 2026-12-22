#pragma once

#include "motion/physics/LinkLock.h"
#include "motion/physics/System.h"
#include <stdexcept>

namespace motion {
namespace measure {

// 分量作用于动作体，按基本体标记系 +Z 有符号。力系中的总约束反力不用于反推摩擦。
struct JointFriction {
    bool linear = false;
    bool angular = false;
    bool stiction = false;
    double force_mN = 0;
    double torque_mNmm = 0;
    double radialLoad_mN = 0;
};

namespace detail {
// 借助派生类合法取得基类的常量成员函数指针。在原副上调用同一条力学定律。
// 不向下转型、不复制运动副、不触发 UpdateForces，也不混入限位和其他内力。
struct JointFrictionLaw : private MotionLinkLock {
    using Law = double (MotionLinkLock::*)(double, double) const;
    static Law force() { return &JointFrictionLaw::ComputeFrictionForce; }
    static Law torque() { return &JointFrictionLaw::ComputeFrictionTorque; }
};
}  // namespace detail

// 柱面副两自由度的黏性系数量纲不同。使用已有的轴向阻尼槽分别装配，不覆盖其他载荷。
struct CylindricalDamping {
    double axial_mNs_mm = 0;
    double torsion_mNmms_rad = 0;

    void install(MotionLinkLock& joint) const {
        if (!std::isfinite(axial_mNs_mm) || !std::isfinite(torsion_mNmms_rad) ||
            axial_mNs_mm < 0 || torsion_mNmms_rad < 0)
            throw std::invalid_argument("invalid axial damping");
        if (axial_mNs_mm == 0 && torsion_mNmms_rad == 0) return;
        if (!dynamic_cast<MotionLinkLockCylindrical*>(&joint) || !joint.GetFriction().enabled ||
            joint.GetFriction().viscous != 0)
            throw std::invalid_argument("separate damping requires a cylinder without common damping");
        if ((axial_mNs_mm && joint.GetForce_Z().IsActive()) ||
            (torsion_mNmms_rad && joint.GetForce_Rz().IsActive()))
            throw std::invalid_argument("cylindrical damping would overwrite a link force");
        if (axial_mNs_mm) {
            joint.GetForce_Z().SetR(axial_mNs_mm);
            joint.GetForce_Z().SetActive(true);
        }
        if (torsion_mNmms_rad) {
            joint.GetForce_Rz().SetR(torsion_mNmms_rad);
            joint.GetForce_Rz().SetActive(true);
        }
    }
};

inline JointFriction jointFriction(MotionLinkLock& joint, const CylindricalDamping& damping = {}) {
    const auto& fp = joint.GetFriction();
    if (!fp.enabled)
        throw std::invalid_argument("joint friction is disabled");
    JointFriction out;
    const bool cylinder = dynamic_cast<const MotionLinkLockCylindrical*>(&joint) != nullptr;
    out.linear = cylinder || dynamic_cast<const MotionLinkLockPrismatic*>(&joint);
    out.angular = cylinder || dynamic_cast<const MotionLinkLockRevolute*>(&joint);
    if (!out.linear && !out.angular)
        throw std::invalid_argument("joint has no supported axial friction component");
    out.stiction = fp.use_stiction_constraint;
    if (joint.IsDisabled() || joint.IsBroken())
        throw std::runtime_error("inactive joint has no valid friction sample");
    out.radialLoad_mN = fp.cached_normal_force;
    if (out.linear) {
        const double v = joint.GetRelM_dt().pos.z();
        out.force_mN = out.stiction ? joint.GetStictionForce() - fp.viscous * v
                                    : (joint.*detail::JointFrictionLaw::force())(v, out.radialLoad_mN);
        out.force_mN -= damping.axial_mNs_mm * v;
    }
    if (out.angular) {
        const double w = joint.GetRelWvel().z();
        out.torque_mNmm = out.stiction ? joint.GetStictionTorque() - fp.viscous * w
                                      : (joint.*detail::JointFrictionLaw::torque())(w, out.radialLoad_mN);
        out.torque_mNmm -= damping.torsion_mNmms_rad * w;
    }
    return out;
}

// 原始量为 mN、mN·mm。标准结果通道与测量/函数接口共用工程单位 N、N·mm。
inline void registerJointFriction(MotionSystem& system, const std::shared_ptr<MotionLinkLock>& joint,
                                  const std::string& prefix, CylindricalDamping damping = {}) {
    if (!joint || prefix.empty()) throw std::invalid_argument("missing joint or friction channel name");
    const auto model = jointFriction(*joint);
    damping.install(*joint);
    if (model.linear)
        system.RegisterOutputChannel(prefix + ".FrictionForceZ", "N",
            [joint, damping](const MotionSystem&, double) { return .001 * jointFriction(*joint,damping).force_mN; },
            "I · J+Z 轴向摩擦力");
    if (model.angular)
        system.RegisterOutputChannel(prefix + ".FrictionTorqueZ", "N·mm",
            [joint, damping](const MotionSystem&, double) { return .001 * jointFriction(*joint,damping).torque_mNmm; },
            "I · J+Z 轴向摩擦力矩");
    system.RegisterOutputChannel(prefix + ".RadialLoad", "N",
        [joint, damping](const MotionSystem&, double) { return .001 * jointFriction(*joint,damping).radialLoad_mN; },
        "J · XY 径向载荷");
}
}  // namespace measure
}  // namespace motion
