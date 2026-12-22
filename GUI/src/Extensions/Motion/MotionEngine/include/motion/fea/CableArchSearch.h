#pragma once

#include "motion/fea/CableArch.h"
#include "motion/fea/CableOutput.h"
#include "motion/fea/CableMeshClearance.h"
#include <array>
#include <limits>
#include <stdexcept>
#include <vector>

namespace motion {
namespace fea {

enum class CableSearchGoal { Bend, MountForce, Length };

// 同步检查候选线缆与其余线缆。按两端保存位置线性插值，外半径由真实截面或检查直径给出。
// 未能排除阈值以内的区间时，保留弯曲及载荷结果，但该候选不能入选。
struct CableArchClearance {
    double limitMm=0.;
    std::vector<int> neighbors;
    CableClearance::Witness minimum;
    int nearest=-1;
    bool resolved=true;
    void check(int id,const CableClearance::Series& selected,const CableClearance::Series& other) {
        if (id<0 || std::find(neighbors.begin(),neighbors.end(),id)!=neighbors.end())
            throw std::invalid_argument("重复或无效的相邻线缆。");
        neighbors.push_back(id);
        CableClearance::Options opt;
        opt.thresholdMm=limitMm;
        const auto value=CableClearance::check(selected,other,opt);
        if (!value.minimum.valid || (value.status!=CableClearance::Status::Clear &&
                                     value.status!=CableClearance::Status::Hit)) {
            resolved=false;
            return;
        }
        if (!minimum.valid || value.minimum.gapMm<minimum.gapMm) {
            minimum=value.minimum;
            nearest=id;
        }
    }
    bool passes() const {
        return resolved && std::isfinite(limitMm) && limitMm>=0. &&
               (neighbors.empty() || (minimum.valid && minimum.gapMm>limitMm));
    }
};

// 目标由刚体与零件共同标识。目标已选却缺少位姿、三角面或可靠下界时不得放行。
// 仅比较三角面距离，不能由距离为正推断线缆是否在闭合零件外部。
struct CableArchSurface {
    int bodyId=-1,partId=-1;
    double limitMm=0.;
    CableMeshClearance::Result result;

    bool enabled() const {return bodyId!=-1 || partId!=-1;}
    bool configured() const {
        return std::isfinite(limitMm) && limitMm>=0. &&
               (enabled() ? bodyId>=0 && partId>=0 : limitMm==0.);
    }
    bool resolved() const {
        using Status=CableClearance::Status;
        return configured() && enabled() && result.minimum.valid && result.minimumResolved &&
               result.firstResolved && (result.status==Status::Clear || result.status==Status::Hit);
    }
    bool passes() const {
        return configured() && (!enabled() || (resolved() && result.status==CableClearance::Status::Clear &&
                                                 result.minimum.gapMm>limitMm));
    }
    bool sameTarget(const CableArchSurface& rhs) const {
        return bodyId==rhs.bodyId && partId==rhs.partId && limitMm==rhs.limitMm;
    }
};

// 输入是已接受的物理解，不接受预览网格或迭代过程。单元曲率使用 1/mm，两端合力使用 N。
struct CableArchEvaluation {
    CableBendHistory bends;
    CableArchClearance spacing;
    CableArchSurface surface;
    double forceLimitN=0.; // 0 表示不限制；峰值等于上限时合格
    struct Sample {double timeS,bendPercent,mountForceN;int end;};
    std::vector<Sample> samples;
    double lengthMm=0.;
    double forceN=0.;
    double forceTimeS=0.;
    int forceEnd=0;
    bool complete=false;
    explicit CableArchEvaluation(double limitMm=0.) : bends(limitMm) {}
    void add(double s,const double* curvature,std::size_t n,const double* forceI,const double* forceJ) {
        if (!forceI || !forceJ || complete) throw std::invalid_argument("缺少两端夹具反力或工况已结束。");
        const auto norm=[](const double* p) {
            const double f=std::hypot(std::hypot(p[0],p[1]),p[2]);
            if (!std::isfinite(f)) throw std::invalid_argument("夹具力无效。");
            return f;
        };
        const double i=norm(forceI),j=norm(forceJ);
        bends.append(s,curvature,n);
        samples.push_back({s,cableBendPercent(*std::max_element(curvature,curvature+n),bends.limitMm),std::max(i,j),j>i?1:0});
        if (bends.frames==1 || std::max(i,j)>forceN) {
            forceN=std::max(i,j); forceEnd=j>i?1:0;forceTimeS=s;
        }
    }
    // 轴力与夹具三分量不能混用。每个输出时刻比较两端模值，保留最早超限端。
    const Sample* firstOverload() const {
        if (forceLimitN>0.) for (const auto& s:samples) if (s.mountForceN>forceLimitN) return &s;
        return nullptr;
    }
    void checkSurface(int body,int part,double gapMm,const CableClearance::Series& path,
                      const std::vector<double>& nodesMm,const std::vector<int>& triangles,
                      const std::vector<CableMeshClearance::Pose>& poses) {
        if (body<0 || part<0 || !std::isfinite(gapMm) || gapMm<0.)
            throw std::invalid_argument("指定零件或表面净距下限无效。");
        surface={body,part,gapMm,{}};
        if (!complete || path.size()!=samples.size() || path.empty()) {
            surface.result.reason="线缆中心线与求解帧数不一致";
            return;
        }
        for (std::size_t k=0;k<path.size();++k) {
            if (path[k].points.size()!=bends.segments+1 || !(std::abs(path[k].seconds-samples[k].timeS)<1.e-9)) {
                surface.result.reason="线缆中心线的单元数或时刻与求解结果不一致";
                return;
            }
        }
        surface.result=CableMeshClearance::check(path,nodesMm,triangles,poses,
                                                 CableMeshClearance::surfaceOptions(gapMm));
    }
    bool valid() const {
        return std::isfinite(forceLimitN) && forceLimitN>=0. && surface.configured() &&
               complete && samples.size()==bends.frames && bends.frames>1 && bends.hasLimit() && lengthMm>0. &&
               std::isfinite(lengthMm) && std::isfinite(forceN) && forceN>=0.;
    }
    bool withinLimit() const {return valid() && !bends.overFrames && (forceLimitN==0. || forceN<=forceLimitN) &&
                                     spacing.passes() && surface.passes();}
};

struct CableArchChoice {
    CableArch shape;
    CableArchEvaluation response;
    double designLengthMm=0.;
    bool eligible=false;
};

// 有限候选集搜索。每个候选由调用方用同一工况重新进行完整积分，线程、文档和几何由宿主管理。
// 最优仅指已计算且满足限值的候选。若无合格改进，保留原布线。
class CableArchSearch {
  public:
    CableSearchGoal goal;
    double extraLimitMm;
    double baseLengthMm;
    std::vector<CableArchChoice> trials;
    int best=-1;

    CableArchSearch(double chordMm,double heightMm,CableArch initial,const CableArchEvaluation& baseline,
                    double extraMm,CableSearchGoal objective) :
        goal(objective),extraLimitMm(extraMm),baseLengthMm(initial.length(chordMm,heightMm)) {
        if (!baseline.valid() || !initial.regular() || !std::isfinite(baseLengthMm) || !std::isfinite(chordMm) ||
            chordMm<=1.e-8 || !std::isfinite(heightMm) || std::abs(heightMm)<=1.e-8 ||
            !std::isfinite(extraMm) || extraMm<=0. || !std::isfinite(baseLengthMm+extraMm))
            throw std::invalid_argument("请检查拱形、半径下限及增加长度，增加长度应大于零。");
        trials.push_back({initial,baseline,baseLengthMm,baseline.withinLimit()});
        if (baseline.withinLimit()) best=0;
        const double sign=heightMm>0.?1.:-1.;
        const auto propose=[&](double fraction,double bias,double center) {
            const double target=baseLengthMm+fraction*extraMm;
            auto shape=[&](double d) {
                return CableArch{initial.quarterMm+sign*d*(1.-bias),initial.middleMm+sign*d*center,
                                 initial.threeQuarterMm+sign*d*(1.+bias)};
            };
            // 长度关于参数 d 为凸函数。目标大于初始长度，正半轴上只有一个向上过零点。
            double lo=0.,hi=baseLengthMm;
            while (shape(hi).length(chordMm,heightMm)<target) {
                hi*=2.;
                if (!std::isfinite(hi)) throw std::runtime_error("未能确定增加长度。");
            }
            for (int k=0;k<48;++k) {
                const double mid=.5*(lo+hi);
                if (shape(mid).length(chordMm,heightMm)<target) lo=mid;
                else hi=mid;
            }
            trials.push_back({shape(lo),CableArchEvaluation(baseline.bends.limitMm),target,false});
        };
        for (double fraction:{.5,.99}) {
            propose(fraction,0.,1.);
            propose(fraction,-.2,.9);
            propose(fraction,.2,.9);
        }
    }

    bool comparable(const CableArchEvaluation& value) const {
        const auto& a=trials.front().response;
        return value.valid() && value.bends.limitMm==a.bends.limitMm &&
               value.spacing.limitMm==a.spacing.limitMm && value.spacing.neighbors==a.spacing.neighbors &&
               value.bends.segments==a.bends.segments && value.bends.frames==a.bends.frames &&
               value.forceLimitN==a.forceLimitN && value.surface.sameTarget(a.surface) &&
               std::equal(a.samples.begin(),a.samples.end(),value.samples.begin(),
                          [](const CableArchEvaluation::Sample& left,const CableArchEvaluation::Sample& right) {
                              return std::abs(left.timeS-right.timeS)<1.e-9;
                          });
    }
    bool better(const CableArchEvaluation& a,const CableArchEvaluation& b) const {
        const auto ranks=[&](const CableArchEvaluation& x) {
            const double k=x.bends.peakPerMm;
            if (goal==CableSearchGoal::Length) return std::array<double,3>{{x.lengthMm,k,x.forceN}};
            if (goal==CableSearchGoal::MountForce) return std::array<double,3>{{x.forceN,k,x.lengthMm}};
            return std::array<double,3>{{k,x.forceN,x.lengthMm}};
        };
        return ranks(a)<ranks(b);
    }
    void submit(std::size_t index,const CableArchEvaluation& value,bool allowed=true) {
        if (!index || index>=trials.size() || trials[index].response.complete)
            throw std::invalid_argument("候选编号无效或已完成。");
        auto& candidate=trials[index];
        candidate.response=value;
        const double extra=value.lengthMm-trials.front().response.lengthMm;
        candidate.eligible=allowed && comparable(value) && value.withinLimit() && extra>=-1.e-7 && extra<=extraLimitMm+1.e-7;
        if (candidate.eligible && (best<0 || better(value,trials[best].response))) best=int(index);
    }
};
} // namespace fea
} // namespace motion
