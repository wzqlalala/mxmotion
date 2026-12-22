#pragma once

#include "motion/physics/System.h"
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>

namespace MotionOcc {

// 兼容记录原始约束乘子的求解库。由当前约束重新构造 J 端载荷，
// 不在已记录的力矩上叠加，避免换用已含力臂的新库后重复计算。
class NativeJointReference {
public:
    explicit NativeJointReference(motion::MotionSystem& system) {
        for (const auto& link : system.Get_linklist()) {
            const auto type = system.GetJointType(link);
            if (type == "POINTLINE" || type == "PLANAR" || type == "PARALLEL")
                links_.push_back({link, type != "POINTLINE"});
        }
    }

    void update(motion::MotionSystem& system) const {
        for (const auto& item : links_) {
            const auto& link = item.link;
            const auto found = system.joint_results.find(link->GetNameString());
            if (found == system.joint_results.end() || found->second.data.empty())
                continue;
            auto& row = found->second.data.back();
            if (row.time != system.GetMotionTime())
                continue;
            const auto& a = row.node_I.pos;
            const auto& b = row.node_J.pos;
            const auto& f = row.reaction_force;
            using V = motion::MotionVector<>;
            const V arm_mm(a.x - b.x, a.y - b.y, a.z - b.z);
            const V force_mN(f.x, f.y, f.z);
            V moment_mNmm = Vcross(arm_mm, force_mN);
            if (item.tilt) {
                // 平面副和平行副约束相对四元数的两个分量。用旋转雅可比的转置
                // 把原始半乘子还原为物理偶矩。四元数符号与求解状态保持一致。
                const auto& reference = row.node_J.rpos;
                const auto relative = reference.GetConjugate() * row.node_I.rpos;
                const auto half_mNmm = link->Get_react_torque();
                const V couple_mNmm = half_mNmm * relative.e0() + Vcross(relative.GetVector(), half_mNmm);
                moment_mNmm += reference.Rotate(couple_mNmm);
            }
            if (!std::isfinite(moment_mNmm.x()) || !std::isfinite(moment_mNmm.y()) ||
                !std::isfinite(moment_mNmm.z()))
                throw std::runtime_error("运动副 " + link->GetNameString() + " 的反力矩无效。");
            row.reaction_torque = {moment_mNmm.x(), moment_mNmm.y(), moment_mNmm.z()};
        }
    }

private:
    struct Item {
        std::shared_ptr<motion::MotionLinkBase> link;
        bool tilt;
    };
    std::vector<Item> links_;
};

} // namespace MotionOcc
