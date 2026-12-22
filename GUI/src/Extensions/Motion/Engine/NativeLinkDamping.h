#pragma once
#include "motion/physics/LinkLock.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/System.h"
#include "motion/solver/Kblock.h"
#include "motion/solver/SystemDescriptor.h"

namespace MotionOcc {

// 以新速度 v(n+1) 为未知量时，力在 v(n) 处线性化。切线中的 h D 已作用于
// 新速度，右端还需加回 h D v(n)。直接读取参与本步求解的阻尼块，避免重复
// 调用用户函数，也不假设阻尼恒定。速度增量形式及投影校正均不可调用。
// 本端链接库还为扭转弹簧、运动副黏性摩擦和软限位组装相同的隐式切线。
inline void addLinkVelocityHistory(const motion::MotionSystem& system,
                                   const motion::MotionVectorDynamic<>& residual,
                                   const motion::MotionStateDelta& velocity, double step,
                                   motion::MotionVectorDynamic<>& adjusted) {
    motion::MotionSystemDescriptor links;
    for (const auto& link : system.Get_linklist()) {
        if (!link->IsActive()) continue;
        if (!dynamic_cast<motion::MotionLinkTSDA*>(link.get()) &&
            !dynamic_cast<motion::MotionLinkRSDA*>(link.get()) &&
            !dynamic_cast<motion::MotionLinkLock*>(link.get())) continue;
        const auto before = links.GetKblocksList().size();
        link->InjectKRMmatrices(links);
        if (links.GetKblocksList().size() != before)
            link->KRMmatricesLoad(0.0, step, 0.0);
    }
    if (links.GetKblocksList().empty()) return;
    if (adjusted.size() == 0) adjusted = residual;
    for (const auto* block : links.GetKblocksList())
        block->MultiplyAndAdd(adjusted, velocity);
    // 随后的 StateSolveCorrection(..., setup=true) 重新装配完整 KRM 块。
}

} // namespace MotionOcc
