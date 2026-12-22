#pragma once

#include "motion/fea/CableEquilibrium.h"
#include "motion/fea/CableRoute.h"
#include <set>

namespace motion {
namespace fea {

// 改动名义夹点会重新形成设计路径。制造偏差则在夹持完成后施加，二者不能互换。
struct CableFitModel {
    CableLineDefinition line;
    CableRoute::Definition route;
    std::set<int> fixedStations;  // 指定了材料位置的路径点标识
};

enum class CableFitGoal { Force, Bend, Shortest };
struct CableFitOptions {
    CableFitGoal goal=CableFitGoal::Force;
    MotionVector<> gravityMmS2{0.,0.,-9806.65};
    CableRoute::Limits limits;
    int supportIndex=-1;         // line.mounts 中的下标
    int axis=0;                  // 全局 X、Y、Z
    double lengthRangeMm=0.,lengthToleranceMm=0.;
    double positionRangeMm=0.,positionToleranceMm=0.;
    double forceLimitN=0.;
};

struct CableFitSample {
    enum class Stage { Shape, Material, Equilibrium, Inspection, Evaluated };
    Stage stage=Stage::Shape;
    double lengthErrorMm=0.,positionErrorMm=0.;
    double forceN=0.;
    int criticalNode=-1;
    CableEquilibriumResult equilibrium;
    CableRoute::Review loaded;
    bool installationOk=false,loadedOk=false,forceOk=false;
    bool evaluated() const {return stage==Stage::Evaluated;}
    bool passes() const {return evaluated() && installationOk && loadedOk && forceOk;}
};

struct CableFitDesign {
    double lengthMm=0.,shiftMm=0.;
    CableRoute::Review installed;
    std::vector<CableFitSample> samples;
    int passed=0;
    double worstForceN=0.,worstCurvature=0.,smallestGapMm=std::numeric_limits<double>::infinity();
    bool feasible() const {return !samples.empty() && int(samples.size())==passed;}
};

struct CableFitReport {
    enum class Status { Invalid, Unsupported, InvalidRange, UnknownMount, Cancelled, Complete };
    Status status=Status::Invalid;
    int recommended=-1;
    std::vector<CableFitDesign> designs;
    bool complete() const {return status==Status::Complete;}
};

namespace CableFitDetail {
using V3=MotionVector<>;
using Status=CableFitReport::Status;
inline std::vector<double> values(double span,bool design) {
    if (span==0.) return {0.};
    if (design) return {0.,-span,-.5*span,.5*span,span};
    return {0.,-span,span};
}
inline V3 step(int axis,double mm) {return {axis==0?mm:0.,axis==1?mm:0.,axis==2?mm:0.};}

inline Status validate(const CableFitModel& m,const CableFitOptions& p) {
    const auto& d=m.line;
    if (d.contact || d.useAncf ||
        std::none_of(d.mounts.begin(),d.mounts.end(),[](const CableMount& c){return c.clamped;}))
        return Status::Unsupported;
    if (m.route.elements<2 || m.route.elements>64 || d.nodesMm.size()!=std::size_t(m.route.elements+1) ||
        !std::isfinite(p.gravityMmS2.Length2()) || !CableRoute::limitsValid(p.limits) ||
        !std::isfinite(d.restLengthMm) || !(d.restLengthMm>0.) ||
        (p.goal!=CableFitGoal::Force && p.goal!=CableFitGoal::Bend && p.goal!=CableFitGoal::Shortest))
        return Status::Invalid;
    for (double value:{p.lengthRangeMm,p.positionRangeMm,p.lengthToleranceMm,p.positionToleranceMm,p.forceLimitN})
        if (!std::isfinite(value) || value<0.) return Status::InvalidRange;
    if (!(d.restLengthMm>p.lengthRangeMm+p.lengthToleranceMm) ||
        !std::isfinite(d.restLengthMm+p.lengthRangeMm+p.lengthToleranceMm) ||
        !std::isfinite(p.positionRangeMm+p.positionToleranceMm)) return Status::InvalidRange;
    if (p.axis<0 || p.axis>2 || p.supportIndex < -1 || p.supportIndex>=int(d.mounts.size()) ||
        (p.supportIndex<0 && (p.positionToleranceMm>0. || p.positionRangeMm>0.))) return Status::UnknownMount;

    std::vector<std::pair<int,int>> via;
    const auto nodes=sampleCablePath(m.route.path,m.route.elements+1,nullptr,&via);
    if (nodes.size()!=d.nodesMm.size()) return Status::Invalid;
    for (std::size_t i=0;i<nodes.size();++i)
        if (!((nodes[i]-d.nodesMm[i]).Length()<=1.e-8)) return Status::Invalid;
    std::set<int> used,ids;
    for (const auto& c:d.mounts) {
        if (!used.insert(c.nodeIndex).second) return Status::UnknownMount;
        if (c.waypoint<0) {
            if (c.nodeIndex!=0 && c.nodeIndex!=m.route.elements) return Status::UnknownMount;
        } else if (!ids.insert(c.waypoint).second ||
                   std::find(via.begin(),via.end(),std::make_pair(c.waypoint,c.nodeIndex))==via.end())
            return Status::UnknownMount;
    }
    if (ids.size()!=via.size() || (!d.elementScale.empty() && m.fixedStations.empty()))
        return Status::UnknownMount;
    for (const int id:m.fixedStations) if (!ids.count(id)) return Status::UnknownMount;
    return Status::Complete;
}

inline CableRoute::Definition shifted(const CableFitModel& m,const CableFitOptions& p,double amount) {
    auto route=m.route;
    if (amount==0.) return route;
    const auto& mount=m.line.mounts[p.supportIndex];
    const auto delta=step(p.axis,amount);
    if (mount.waypoint<0) {
        if (mount.nodeIndex==0) route.path.startMm+=delta;
        else route.path.endMm+=delta;
    } else {
        for (auto& w:route.path.waypoints) if (w.attached && w.id==mount.waypoint) w.positionMm+=delta;
    }
    return route;
}

// 设计位置变化后再离散，不能照搬原单元下标。显式材料站保持原值，未指定的区间按弦长分配。
struct Installation {
    CableLineDefinition d;
    std::vector<CableMaterialClamp> anchors;
    std::vector<int> indices;
    double baseMm=0.;
    bool prepare(const CableFitModel& m,const CableRoute::Definition& route) {
        d=m.line;
        d.frame=route.path.frame;
        double arc=0.;
        std::vector<std::pair<int,int>> map;
        d.nodesMm=sampleCablePath(route.path,route.elements+1,&arc,&map);
        if (d.nodesMm.size()!=std::size_t(route.elements+1)) return false;
        baseMm=d.straightReference?arc:CablePathDetail::polylineLength(d.nodesMm);
        for (const auto& a:map) {
            auto it=std::find_if(d.mounts.begin(),d.mounts.end(),[&](const CableMount& c){return c.waypoint==a.first;});
            if (it==d.mounts.end()) return false;
            it->nodeIndex=a.second;
            indices.push_back(int(it-d.mounts.begin()));
            anchors.push_back({a.second,m.fixedStations.count(a.first)!=0,it->materialStationMm});
        }
        return indices.size()==std::size_t(std::count_if(d.mounts.begin(),d.mounts.end(),
            [](const CableMount& c){return c.waypoint>=0;}));
    }
    bool assign(double lengthMm) {
        if (!(lengthMm>.05*baseMm) || !std::isfinite(lengthMm)) return false;
        auto layout=cableMaterialLayout(d.nodesMm,anchors,lengthMm);
        if (layout.issue!=CableMaterialLayout::Issue::None || layout.materialStationsMm.size()!=indices.size()) return false;
        d.restLengthMm=lengthMm;
        d.elementScale=std::move(layout.elementScale);
        for (std::size_t i=0;i<indices.size();++i) d.mounts[indices[i]].materialStationMm=layout.materialStationsMm[i];
        for (auto& mount:d.mounts) if (mount.waypoint<0) mount.materialStationMm=mount.nodeIndex?lengthMm:0.;
        return true;
    }
};

inline bool better(const CableFitDesign& a,const CableFitDesign& b,CableFitGoal goal,double base) {
    const auto score=[goal](const CableFitDesign& d) {
        return goal==CableFitGoal::Force?d.worstForceN:goal==CableFitGoal::Bend?d.worstCurvature:d.lengthMm;
    };
    const double x=score(a),y=score(b);
    if (std::abs(x-y)>1.e-12*std::max(1.,std::max(std::abs(x),std::abs(y)))) return x<y;
    return std::abs(a.lengthMm-base)+std::abs(a.shiftMm)<std::abs(b.lengthMm-base)+std::abs(b.shiftMm);
}
} // namespace CableFitDetail

inline int cableFitSampleCount(const CableFitOptions& p) {
    return (p.lengthRangeMm>0.?5:1)*(p.positionRangeMm>0.?5:1)*
           (p.lengthToleranceMm>0.?3:1)*(p.positionToleranceMm>0.?3:1);
}

// 确定性离散搜索。未通过仍保留可解的样本与原因；取消不发布不完整的候选表。
inline CableFitReport studyCableFit(const CableFitModel& m,const CableFitOptions& p,
                                    const CableRoute::Space* space=nullptr,const std::atomic_bool* stop=nullptr,
                                    std::atomic<int>* finished=nullptr) {
    namespace detail=CableFitDetail;
    using Status=CableFitReport::Status;
    using Stage=CableFitSample::Stage;
    CableFitReport result;
    if (finished) finished->store(0);
    result.status=detail::validate(m,p);
    if (result.status!=Status::Complete) return result;
    const auto cancelled=[] { CableFitReport r;r.status=Status::Cancelled;return r; };
    const auto requested=[&] {return stop && stop->load();};
    if (requested()) return cancelled();
    auto loadedLimits=p.limits;
    loadedLimits.maximumLengthMm=0.;
    const auto sizes=detail::values(p.lengthRangeMm,true),moves=detail::values(p.positionRangeMm,true);
    const auto lengths=detail::values(p.lengthToleranceMm,false),offsets=detail::values(p.positionToleranceMm,false);
    result.designs.reserve(sizes.size()*moves.size());
    for (const double move:moves) {
        const auto route=detail::shifted(m,p,move);
        const auto initial=CableRoute::inspect(route,space);
        detail::Installation current;
        const bool prepared=initial.legalShape() && current.prepare(m,route);
        for (const double size:sizes) {
            if (requested()) return cancelled();
            CableFitDesign design;
            design.lengthMm=m.line.restLengthMm+size;
            design.shiftMm=move;
            design.installed=initial;
            design.samples.reserve(lengths.size()*offsets.size());
            for (const double h:lengths) for (const double e:offsets) {
                if (requested()) return cancelled();
                CableFitSample sample;
                sample.lengthErrorMm=h;
                sample.positionErrorMm=e;
                sample.installationOk=initial.passes(p.limits);
                if (prepared && current.assign(design.lengthMm+h)) {
                    const int node=p.supportIndex<0?-1:current.d.mounts[p.supportIndex].nodeIndex;
                    auto& eq=sample.equilibrium;
                    sample.stage=Stage::Equilibrium;
                    eq=solveCableEquilibrium(current.d,p.gravityMmS2,stop,60,{node,detail::step(p.axis,e)});
                    if (eq.status==CableEquilibriumStatus::Cancelled || requested()) return cancelled();
                    if (eq.status==CableEquilibriumStatus::Converged) {
                        sample.stage=Stage::Inspection;
                        sample.loaded=CableRoute::inspectState(eq.state.positionsMm,eq.state.rotations,route.radiusMm,space);
                        if (sample.loaded.legalShape()) {
                            sample.stage=Stage::Evaluated;
                            sample.loadedOk=sample.loaded.passes(loadedLimits);
                            for (const auto& r:eq.reactions) {
                                const auto norm=CableRoute::norm(r.forceN);
                                if (sample.criticalNode<0 || norm>sample.forceN) {
                                    sample.forceN=norm;sample.criticalNode=r.nodeIndex;
                                }
                            }
                            sample.forceOk=p.forceLimitN==0. || sample.forceN<=p.forceLimitN;
                            design.worstForceN=std::max(design.worstForceN,sample.forceN);
                            design.worstCurvature=std::max(design.worstCurvature,sample.loaded.bend.maxCurvature);
                            design.smallestGapMm=std::min(design.smallestGapMm,sample.loaded.lowerGapMm);
                        }
                    }
                } else if (prepared) sample.stage=Stage::Material;
                if (sample.passes()) ++design.passed;
                design.samples.push_back(std::move(sample));
                if (finished) ++(*finished);
            }
            if (design.feasible() && (result.recommended<0 ||
                detail::better(design,result.designs[result.recommended],p.goal,m.line.restLengthMm)))
                result.recommended=int(result.designs.size());
            result.designs.push_back(std::move(design));
        }
    }
    return requested()?cancelled():result;
}
} // namespace fea
} // namespace motion
