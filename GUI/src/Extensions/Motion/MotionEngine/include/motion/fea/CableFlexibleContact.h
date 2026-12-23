#pragma once
#include "motion/fea/CableLine.h"
#include "motion/physics/FlexibleContact.h"
#include <set>

namespace motion {
namespace fea {

// 线缆与变形支承直接共用装配后的节点变量。沿线段按安装弦积分，节点球不含安装约束节点。
class CableFlexibleContact {
    std::vector<flex_contact::Pair> pairs;
  public:
    using Targets = std::vector<flex_contact::SurfacePtr>;

    bool empty() const { return pairs.empty(); }

    void attach(MotionSystem& system,const std::string& cableId,const MotionCableLine& line,
                const std::vector<MotionVector<>>& installation,const CableContactParameters& p,
                const Targets& targets,size_t rigidTargets=0) {
        if (targets.empty()) return;
        if (!empty() || cableId.empty() || !line.Mesh() ||
            line.Mesh()->GetNnodes()!=installation.size() || installation.size()<2)
            throw std::invalid_argument("线缆与柔性接触的安装节点不匹配。");
        if (p.maxSpacingMm<0. || !std::isfinite(p.maxSpacingMm))
            throw std::invalid_argument("线缆接触间距无效。");
        const bool distributed=p.maxSpacingMm>0.;
        std::set<int> constrained;
        for (const auto& mount:line.Mounts()) constrained.insert(mount.nodeIndex);
        std::vector<std::shared_ptr<MotionLoadable>> nodes;
        for (auto& n:line.Mesh()->GetNodes()) {
            auto entry=std::dynamic_pointer_cast<MotionLoadable>(n);
            if (!entry) throw std::invalid_argument("线缆节点不能承受接触力。");
            nodes.push_back(entry);
        }
        flex_contact::Parameters material;
        material.stiffness_mN_mm_n=p.stiffness_mN_mm;
        material.damping_mNs_mm=p.damping_mNs_mm;
        material.fullDepth_mm=p.rampMm;
        material.muStatic=material.muDynamic=p.mu;
        material.transition_mm_s=material.sliding_mm_s=p.transitionMmS;
        material.sampling=flex_contact::Sampling::Action;
        size_t remaining=CableContactParameters::maxSamples/(targets.size()+rigidTargets);
        std::vector<flex_contact::CableSpan> spans;
        const size_t count=nodes.size()-(distributed?1:0);
        for (size_t i=0;i<count;++i) {
            if (!distributed && constrained.count(int(i))) continue;
            flex_contact::CableSpan span;
            span.radius_mm=p.radiusMm;
            span.first=nodes[i];
            if (distributed) {
                span.second=nodes[i+1];
                span.installation_mm=(installation[i+1]-installation[i]).Length();
                span.intervals=p.intervals(span.installation_mm);
            }
            if (size_t(span.intervals)>remaining)
                throw std::invalid_argument("线缆采样与接触面组合超过 65536，请增大间距或减少接触表面。");
            remaining-=size_t(span.intervals);
            spans.push_back(std::move(span));
        }
        if (spans.empty()) throw std::invalid_argument("没有可参与接触的自由节点，请增加单元数。");
        for (const auto& target:targets) for (const auto& span:spans)
            pairs.push_back(flex_contact::addCableContact(system,
                "Cable."+cableId+".Surface."+std::to_string(pairs.size()),span,target,material));
    }

    // 汇入已有线缆读数，避免把柔性支承再作为刚体壳计算一次。
    void accumulate(CableContactReading& out) const {
        for (const auto& pair:pairs) {
            auto v=pair.read();
            for (int j=0;j<3;++j) out.resultantN[j]+=v.force_mN[j]*.001;
            out.normalN+=v.normal_mN*.001;
            out.tangentialN+=v.friction_mN*.001;
            out.totalDepthMm+=v.totalDepth_mm;
            out.depthMm=std::max(out.depthMm,v.depth_mm);
            out.lossW+=v.loss_mNmm_s*1.e-6;
            out.count+=v.count;
        }
    }
};

} // namespace fea
} // namespace motion
