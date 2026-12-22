#pragma once
#include "motion/modal/ModalAssembly.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/solver/Kblock.h"
#include <memory>
#include <stdexcept>
#include <vector>

namespace motion {
namespace modal {

// 线性化隐式欧拉以新速度为未知量。力残差已经含 -D*v_n，左端又组装 h*D。
// 仅在一次线性化的速度形式中把 h*D*v_n 加回，增量形式的牛顿迭代不可调用。
// 利用已有模态块对平移、旋转的变换，避免在应用侧再实现一次共旋坐标变换。
// 力、长度和质量沿用模型一致单位制，dt_s 单位 s，输出是广义冲量。
class LinearizedModalDamping {
  public:
    void include(const std::shared_ptr<MotionModalAssembly>& assembly) {
        if (!assembly || !assembly->IsModalMode() || assembly->Get_modal_R().isZero(0.0)) return;
        for (const auto& entry : entries)
            if (entry.assembly.lock() == assembly) return;
        MotionSystemDescriptor descriptor;
        assembly->InjectKRMmatrices(descriptor);
        const auto& blocks = descriptor.GetKblocksList();
        if (blocks.size() != 1 || !blocks.front())
            throw std::logic_error("expected one reduced modal block");
        entries.push_back({assembly, blocks.front()});
    }

    bool empty() const { return entries.empty(); }

    void addHistory(MotionVectorDynamic<>& impulse, const MotionVectorDynamic<>& velocity, double dt_s) const {
        if (velocity.size() != impulse.size() || !(dt_s > 0))
            throw std::invalid_argument("invalid modal history size or step");
        for (const auto& entry : entries) {
            const auto assembly = entry.assembly.lock();
            if (!assembly || !assembly->IsModalMode())
                throw std::logic_error("modal topology changed during a linearized step");
            // 与 IntLoadResidual_F 采用相同的连续装配坐标区间。求解修正前必须重新组装完整 KRM。
            const Eigen::Index off = assembly->GetOffset_w();
            const Eigen::Index count = assembly->Get_modal_R().rows();
            if (off < 0 || count < 1 || off + count > impulse.size())
                throw std::logic_error("invalid reduced modal velocity range");
            assembly->KRMmatricesLoad(0, 1, 0);
            const auto block = entry.block->Get_K();
            if (block.rows() != count || block.cols() != count)
                throw std::logic_error("modal damping block dimension mismatch");
            impulse.segment(off, count).noalias() += dt_s * (block * velocity.segment(off, count));
        }
    }
  private:
    struct Entry {
        std::weak_ptr<MotionModalAssembly> assembly;
        MotionKblock* block;  // 由 assembly 持有，不拥有此指针
    };
    std::vector<Entry> entries;
};

} // namespace modal
} // namespace motion
