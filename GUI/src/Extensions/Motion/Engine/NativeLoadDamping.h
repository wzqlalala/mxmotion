#pragma once
#include "motion/physics/LoadContainer.h"
#include "motion/physics/System.h"
#include "motion/solver/Kblock.h"
#include "motion/solver/SystemDescriptor.h"

namespace MotionOcc {

// 仅用于尚未在积分器中处理载荷容器速度历史的版本。
// 以 v(n+1) 为未知量时，将同一速度切线对 v(n) 的作用加回右端。
inline void addLoadVelocityHistory(const motion::MotionSystem& system,
                                   const motion::MotionVectorDynamic<>& residual,
                                   const motion::MotionStateDelta& velocity, double step,
                                   motion::MotionVectorDynamic<>& adjusted) {
    motion::MotionSystemDescriptor blocks;
    for (const auto& item : system.Get_otherphysicslist()) {
        auto* loads=dynamic_cast<motion::MotionLoadContainer*>(item.get());
        if (!loads || !loads->IsActive()) continue;
        const auto before = blocks.GetKblocksList().size();
        loads->InjectKRMmatrices(blocks);
        if (blocks.GetKblocksList().size()!=before) loads->KRMmatricesLoad(0.,step,0.);
    }
    if (blocks.GetKblocksList().empty()) return;
    if (adjusted.size()==0) adjusted=residual;
    for (const auto* block : blocks.GetKblocksList()) block->MultiplyAndAdd(adjusted,velocity);
}

} // namespace MotionOcc
