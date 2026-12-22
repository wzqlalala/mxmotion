#pragma once

#include "motion/fea/CableEquilibrium.h"
#include <stdexcept>

namespace motion {
namespace fea {

// 由静止夹具下的单线平衡生成动力学初态。只传递当前构形，不改动材料参考或整机载荷。
struct CableDynamicStart {
    std::shared_ptr<MotionCableLine> line;
    CableEquilibriumResult equilibrium;
    double installedLengthMm=0.;
};

namespace CableStartDetail {
inline std::shared_ptr<MotionNodeFEAxyzrot> beamNode(const MotionCableLine& line,unsigned i) {
    auto node=std::dynamic_pointer_cast<MotionNodeFEAxyzrot>(line.Mesh()->GetNode(i));
    if (!node) throw std::invalid_argument("平衡起算要求共旋梁节点。");
    return node;
}

inline void requireStationaryMounts(const std::vector<CableMount>& mounts) {
    for (const auto& m:mounts) {
        if (!m.body) throw std::invalid_argument("平衡起算缺少夹持体。");
        if (!(m.body->GetPos_dt().Length2()<=1.e-14) || !(m.body->GetWvel_loc().Length2()<=1.e-16))
            throw std::invalid_argument("平衡起算要求夹持体初速度为零。请检查驱动或改用安装姿态。");
    }
}
} // namespace CableStartDetail

inline CableDynamicStart installCableAtEquilibrium(MotionSystem& system, const CableLineDefinition& data,
                                                   const std::atomic_bool* stop=nullptr, int maxSteps=DefaultCableEquilibriumIterations,
                                                   const std::function<bool()>& stopRequested={}) {
    CableDynamicStart start;
    CableStartDetail::requireStationaryMounts(data.mounts);
    auto& e=start.equilibrium;
    e=solveCableEquilibrium(data,system.Get_G_acc(),stop,maxSteps,{},stopRequested);
    if (e.status!=CableEquilibriumStatus::Converged) return start;
    if ((stop && stop->load()) || (stopRequested && stopRequested())) {
        e=CableEquilibriumResult{};
        e.status=CableEquilibriumStatus::Cancelled;
        return start;
    }
    if (e.state.positionsMm.size()!=data.nodesMm.size() || e.state.rotations.size()!=data.nodesMm.size())
        throw std::logic_error("平衡结果与安装节点不匹配。");
    // 先按安装态生成各单元 X0、参考截面和夹具局部坐标，再更新活动节点。
    // 若直接以平衡坐标重新安装，初弯矩和轴向应变将丢失。
    start.line=MotionCableLine::Install(system,data);
    start.installedLengthMm=start.line->Bend().lengthMm;
    for (unsigned i=0;i<data.nodesMm.size();++i) {
        auto node=CableStartDetail::beamNode(*start.line,i);
        node->Frame().SetPos(e.state.positionsMm[i]);
        node->Frame().SetRot(e.state.rotations[i]);
    }
    return start;
}

// 位置和速度投影有可能移动夹点，需在接受 t=0 之前核对。姿态比较对 q 和 −q 等价。
inline void checkCableDynamicStart(const MotionCableLine& line,const CableLineState& state) {
    if (!line.Mesh() || line.IsAncf() || state.positionsMm.size()!=line.Mesh()->GetNnodes() ||
        state.rotations.size()!=state.positionsMm.size())
        throw std::invalid_argument("平衡初态与当前线缆不匹配。");
    CableStartDetail::requireStationaryMounts(line.Mounts());
    for (unsigned i=0;i<state.positionsMm.size();++i) {
        auto node=CableStartDetail::beamNode(line,i);
        const auto& frame=node->Frame();
        const auto relative=frame.GetRot().GetConjugate()%state.rotations[i];
        if (!((frame.GetPos()-state.positionsMm[i]).Length2()<=1.e-12) ||
            !(std::abs(relative.Length2()-1.)<=1.e-8) || !(relative.GetVector().Length2()<=2.5e-15))
            throw std::invalid_argument("整机装配改变了线缆平衡位置或朝向。请检查初始姿态和夹具位置。");
        if (!(frame.GetPos_dt().Length2()<=1.e-14) || !(frame.GetWvel_loc().Length2()<=1.e-16))
            throw std::invalid_argument("整机装配后线缆初速度不为零。请检查驱动或改用安装姿态。");
    }
}

} // namespace fea
} // namespace motion
