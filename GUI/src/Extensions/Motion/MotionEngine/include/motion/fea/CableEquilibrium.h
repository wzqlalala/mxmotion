#pragma once

#include "motion/fea/CableLine.h"
#include "motion/physics/SystemSMC.h"
#include "motion/timestepper/StaticAnalysis.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace motion {
namespace fea {

constexpr int DefaultCableEquilibriumIterations=60;

enum class CableEquilibriumStatus { Converged, Invalid, Unsupported, Unrestrained, NotConverged, Cancelled };

// 夹具制造或安装偏差作用于夹持体，不改变名义路径或夹持处参考方向。
struct CableSupportOffset {
    int nodeIndex=-1;
    MotionVector<> translationMm{0.,0.,0.};
};

struct CableSupportLoad {
    int nodeIndex=-1;
    bool clamped=false;
    // 线缆作用于夹持体的全局力，以及关于夹持点的全局力矩。
    std::array<double,3> forceN{},torqueNmm{};
};

struct CableEquilibriumResult {
    CableEquilibriumStatus status=CableEquilibriumStatus::Invalid;
    CableLineState state;
    std::vector<CableSupportLoad> reactions;
    double maximumDisplacementMm=0.;
    double loadErrorN=std::numeric_limits<double>::infinity();
    double forceResidualN=std::numeric_limits<double>::infinity();
    double momentResidualNmm=std::numeric_limits<double>::infinity();
    double constraintError=std::numeric_limits<double>::infinity();
    int iterations=0;
};

namespace CableEquilibriumDetail {
// 固定支承的单根共旋梁没有运动刚体，每个节点恰有 3 平移和 3 转动自由度。
// 利用原有单元切线和约束解带乘子的牛顿修正。直接检查最终受力，不以位移修正小代替平衡。
class StaticSolve final : public MotionStaticAnalysis {
    CableEquilibriumResult& result;
    const std::function<bool()>& stop;
    const int limit;
    const double spanMm;
    const size_t nodes;

    void StaticAnalysis() override {
        auto& model=*m_integrable;
        const auto n=model.GetNcoords_v(),m=model.GetNconstr();
        if (n!=6*nodes || m==0) return;
        double t=0.;
        X.resize(model.GetNcoords_x());
        MotionStateDelta velocity(n,&model),dx(n,&model);
        model.StateGather(X,velocity,t);
        velocity.setZero(n,&model);
        L.setZero(m);
        MotionVectorDynamic<> force(n),balance(n),c(m),trial(m);
        result.status=CableEquilibriumStatus::NotConverged;
        for (int i=0;i<=limit;++i) {
            if (stop()) {result.status=CableEquilibriumStatus::Cancelled;return;}
            result.iterations=i;
            model.StateScatter(X,velocity,t,true);
            force.setZero();
            c.setZero();
            model.LoadResidual_F(force,1.);
            model.LoadConstraint_C(c,1.);
            balance=force;
            model.LoadResidual_CqL(balance,L,1.);
            if (!balance.allFinite() || !c.allFinite() || !force.allFinite()) return;
            // 转动约束以相对四元数的向量部表示，小转角时模长约为转角的一半。
            result.constraintError=2.*c.lpNorm<Eigen::Infinity>();
            result.forceResidualN=result.momentResidualNmm=0.;
            for (int j=0;j<int(n);j+=6) {
                result.forceResidualN=std::max(result.forceResidualN,.001*balance.segment<3>(j).norm());
                result.momentResidualNmm=std::max(result.momentResidualNmm,.001*balance.segment<3>(j+3).norm());
            }
            if (result.forceResidualN<=1.e-7 && result.momentResidualNmm<=1.e-6 &&
                result.constraintError<=1.e-8) {
                model.StateScatterReactions(L);
                result.status=CableEquilibriumStatus::Converged;
                return;
            }
            if (i==limit) return;
            dx.setZero(n,&model);
            trial.setZero();
            if (!model.StateSolveCorrection(dx,trial,force,c,0.,0.,-1.,X,velocity,t,false,false,true) ||
                !dx.allFinite() || !trial.allFinite()) return;
            // 仅对牛顿步限幅。一起更新乘子，最终判据始终使用全量重力及真实材料。
            double scale=1.;
            for (int j=0;j<int(n);j+=6) {
                const double shift=dx.segment<3>(j).norm(),angle=dx.segment<3>(j+3).norm();
                if (shift>.1*spanMm) scale=std::min(scale,.1*spanMm/shift);
                if (angle>.25) scale=std::min(scale,.25/angle);
            }
            dx*=scale;
            L+=(trial-L)*scale;
            X=X+dx;
            if (!X.allFinite()) return;
        }
    }
  public:
    StaticSolve(CableEquilibriumResult& out,const std::function<bool()>& cancel,int maxSteps,double length,size_t count)
        :result(out),stop(cancel),limit(maxSteps),spanMm(length),nodes(count) {}
};
} // namespace CableEquilibriumDetail

// 只读取原始节点、材料和夹具类型。另建固定支承，不借用、改写或推进装配中的运动系统。
inline CableEquilibriumResult solveCableEquilibrium(const CableLineDefinition& input,
                                                     const MotionVector<>& gravityMmS2,
                                                     const std::atomic_bool* stop=nullptr,int maxSteps=DefaultCableEquilibriumIterations,
                                                     const CableSupportOffset& offset={},
                                                     const std::function<bool()>& stopRequested={}) {
    using Status=CableEquilibriumStatus;
    CableEquilibriumResult result;
    // 预览使用原子标志，整机求解使用同步回调。每轮迭代及交付受载姿态前都要检查。
    const std::function<bool()> cancelled=[&]{
        return (stop && stop->load()) || (stopRequested && stopRequested());
    };
    if (cancelled()) {result.status=Status::Cancelled;return result;}
    if (input.useAncf || input.contact) {result.status=Status::Unsupported;return result;}
    if (maxSteps<=0 || input.nodesMm.size()<2 || !std::isfinite(gravityMmS2.Length2())) return result;
    if (!std::isfinite(offset.translationMm.Length2()) || offset.nodeIndex < -1 ||
        (offset.nodeIndex==-1 && offset.translationMm.Length2()!=0.) ||
        (offset.nodeIndex>=0 && std::none_of(input.mounts.begin(),input.mounts.end(),
            [&](const CableMount& m){return m.nodeIndex==offset.nodeIndex;}))) return result;
    if (std::none_of(input.mounts.begin(),input.mounts.end(),[](const CableMount& m){return m.clamped;})) {
        result.status=Status::Unrestrained;return result;
    }
    try {
        MotionSystemSMC model;
        model.SetNumThreads(1,1,1);
        model.Set_G_acc(gravityMmS2);
        model.SetSolverType(MotionSolver::Type::SPARSE_LU);
        auto support=motion_types::make_shared<MotionBody>();
        support->SetBodyFixed(true);
        model.AddBody(support);
        std::shared_ptr<MotionBody> adjusted;
        if (offset.nodeIndex>=0 && offset.translationMm.Length2()>0.) {
            adjusted=motion_types::make_shared<MotionBody>();
            adjusted->SetBodyFixed(true);
            model.AddBody(adjusted);
        }
        auto d=input;
        for (auto& m:d.mounts) {
            const auto& anchor=adjusted && m.nodeIndex==offset.nodeIndex?adjusted:support;
            m=CableMount{m.nodeIndex,anchor,m.clamped,m.waypoint,m.materialStationMm};
        }
        auto line=MotionCableLine::Install(model,d);
        if (adjusted) adjusted->SetPos(offset.translationMm);
        CableEquilibriumDetail::StaticSolve solve(result,cancelled,maxSteps,line->RestLengthMm(),d.nodesMm.size());
        model.DoStaticAnalysis(solve);
        if (result.status!=Status::Converged) return result;
        result.status=Status::NotConverged;
        CableLineState state;
        line->Sample(0.,&state);
        if (state.positionsMm.size()!=d.nodesMm.size() || state.rotations.size()!=d.nodesMm.size()) return result;
        double maximum=0.;
        for (size_t i=0;i<d.nodesMm.size();++i) {
            const auto delta=(state.positionsMm[i]-d.nodesMm[i]).Length();
            if (!std::isfinite(delta) || !std::isfinite(state.rotations[i].Length2())) return result;
            maximum=std::max(maximum,delta);
        }
        std::vector<CableSupportLoad> loads;
        MotionVector<> total(0.,0.,0.);
        for (const auto& mount:line->Mounts()) {
            CableSupportLoad r{mount.nodeIndex,mount.clamped,
                CableLineDetail::extractMateForceWorldN(mount.mateLink),
                CableLineDetail::extractMateTorqueWorldNmm(mount.mateLink)};
            for (int j=0;j<3;++j)
                if (!std::isfinite(r.forceN[j]) || !std::isfinite(r.torqueNmm[j])) return result;
            total+=MotionVector<>(r.forceN[0],r.forceN[1],r.forceN[2]);
            loads.push_back(r);
        }
        const auto weight=gravityMmS2*(d.section.massPerLengthKgM*line->RestLengthMm()*1.e-6);
        result.loadErrorN=(total-weight).Length();
        if (!(result.loadErrorN<=1.e-6+1.e-7*weight.Length())) return result;
        if (cancelled()) {result.status=Status::Cancelled;return result;}
        result.state=std::move(state);
        result.reactions=std::move(loads);
        result.maximumDisplacementMm=maximum;
        result.status=Status::Converged;
    } catch (const std::invalid_argument&) {
        result.status=Status::Invalid;
    } catch (const std::exception&) {
        result.status=Status::NotConverged;
    }
    return result;
}
} // namespace fea
} // namespace motion
