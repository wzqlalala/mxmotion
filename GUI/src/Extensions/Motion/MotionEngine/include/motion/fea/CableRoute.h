#pragma once
#include "motion/fea/CablePath.h"
#include "motion/fea/CableRouteSpace.h"

namespace motion {
namespace fea {
namespace CableRoute {
using CableClearance::detail::sub;
using CableClearance::detail::dot;
using CableClearance::detail::norm;
using CableClearance::detail::cross;
using CableClearance::detail::mix;
using Points=std::vector<Vec>;
using V3=motion::MotionVector<>;
inline Vec plus(const Vec& a,const Vec& b) {return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
inline Vec scale(const Vec& a,double f) {return {a[0]*f,a[1]*f,a[2]*f};}
inline Vec normalized(const Vec& v) {const double r=norm(v);return r>1.e-12 ? scale(v,1./r):Vec{};}
inline double gap(const Vec& a,const Vec& b) {return norm(sub(a,b));}
inline Vec pack(const V3& p) {return {p.x(),p.y(),p.z()};}
inline bool finite(const Vec& p) {
    for (double v:p) if (!std::isfinite(v) || std::abs(v)>1.e12) return false;
    return true;
}

// 路径、截面外接圆、净距和弯曲半径均使用 mm。
struct Definition {
    CablePath path;
    int elements=10;
    double radiusMm=0.;
};
enum class Check { Ok, Nearest, WorkLimit, NoDistance, InvalidShape, Nonfinite, Obstacles, Section, SelfGap };
struct Limits {
    double gapMm=0.;
    double minRadiusMm=0.;
    bool keepVia=false;
    bool smooth=false;
    double maximumLengthMm=0.; // 安装中心线长上限，0 表示不限制
};
inline bool limitsValid(const Limits& l) {
    return std::isfinite(l.gapMm) && l.gapMm>=0. && std::isfinite(l.minRadiusMm) && l.minRadiusMm>=0. &&
           std::isfinite(l.maximumLengthMm) && l.maximumLengthMm>=0.;
}
struct Review {
    Check status=Check::Ok;
    CableBend bend;
    Points nodes;
    Hit closest;
    double radiusMm=0., lowerGapMm=CableClearance::infinity;
    bool outside=true,selfHit=false;
    double bendRadius() const {return bend.curved()?1./bend.maxCurvature:CableClearance::infinity;}
    bool legalShape() const {return status==Check::Ok && nodes.size()>=2 && bend.lengthMm>0.;}
    bool withinLength(const Limits& l) const {
        return l.maximumLengthMm==0. || bend.lengthMm<=l.maximumLengthMm;
    }
    bool passes(const Limits& l) const {
        return legalShape() && limitsValid(l) && withinLength(l) && outside && !selfHit &&
               !bend.violates(l.minRadiusMm) && lowerGapMm>=l.gapMm;
    }
};

// 三次 Hermite 转成贝塞尔。对它与同参数直弦的差再用凸包界，给出整段净距下界。
// 另查每一条实际单元弦，避免光滑预览合格、离散后中间段仍切入零件。
class ClearanceProbe {
    const Space& m_space;
    Review& m_result;
    int m_work=0;
    void chord(const Vec& a,const Vec& b,double tolerance) {
        const double bound=m_result.lowerGapMm+m_result.radiusMm+tolerance;
        if (bound<=0.) return;
        const auto h=m_space.nearest(a,b,bound);
        if (h.part<0) {
            if (h.distance<bound) m_result.status=Check::Nearest;
            return;
        }
        const auto lower=h.distance-m_result.radiusMm-tolerance;
        if (lower<m_result.lowerGapMm) {
            m_result.lowerGapMm=lower;m_result.closest=h;
        }
    }
    void arc(const Vec& a,const Vec& b,const Vec& c,const Vec& d,int depth) {
        if (m_result.status!=Check::Ok) return;
        const double err=std::max(gap(b,mix(a,d,1./3.)),gap(c,mix(a,d,2./3.)));
        if (!std::isfinite(err) || ++m_work>32768) {
            m_result.status=Check::WorkLimit;return;
        }
        if (err<=.01 || depth>=12) {chord(a,d,err);return;}
        const auto e=mix(a,b,.5),f=mix(b,c,.5),g=mix(c,d,.5);
        const auto h=mix(e,f,.5),j=mix(f,g,.5),mid=mix(h,j,.5);
        arc(a,e,h,mid,depth+1);arc(mid,j,g,d,depth+1);
    }
public:
    ClearanceProbe(const Space& s,Review& r):m_space(s),m_result(r) {}
    void run(const std::vector<V3>& tangents) {
        const auto& p=m_result.nodes;
        if (m_space.empty()) return;
        for (size_t i=1;i<p.size() && m_result.status==Check::Ok;++i) {
            const auto& a=p[i-1];const auto& d=p[i];
            chord(a,d,0.);
            const double f=gap(a,d)/3.;
            arc(a,plus(a,scale(pack(tangents[i-1]),f)),sub(d,scale(pack(tangents[i]),f)),d,0);
        }
        if (m_result.closest.part<0 || !std::isfinite(m_result.lowerGapMm))
            m_result.status=Check::NoDistance;
    }
};

// 平衡与安装复用同一套弦段、曲线和自身净距检查。
inline Review inspectGeometry(const std::vector<V3>& nodes,const std::vector<V3>& tangents,
                              double radiusMm,const Space* space,bool knownOutside) {
    Review r;
    if (nodes.size()<2 || nodes.size()!=tangents.size()) {r.status=Check::InvalidShape;return r;}
    r.bend=measureCableBend(nodes,tangents);
    if (nodes.size()<2 || nodes.size()!=tangents.size() || !std::isfinite(r.bend.lengthMm) ||
        r.bend.lengthMm<=1.e-3 || !std::isfinite(r.bend.maxCurvature)) {
        r.status=Check::InvalidShape;return r;
    }
    for (const auto& p:nodes) {
        const auto v=pack(p);
        if (!finite(v)) {r.status=Check::Nonfinite;return r;}
        r.nodes.push_back(v);
    }
    r.radiusMm=radiusMm;
    if (space && !space->ready()) {r.status=Check::Obstacles;return r;}
    if (space && !space->empty()) {
        if (!(r.radiusMm>0.) || !std::isfinite(r.radiusMm)) {
            r.status=Check::Section;return r;
        }
        if (!knownOutside && space->inside(r.nodes.front())) r.outside=false;
        ClearanceProbe(*space,r).run(tangents);
    }
    if (r.radiusMm>0. && std::isfinite(r.radiusMm) && r.nodes.size()>2) {
        const auto self=CableClearance::checkSelfByStation({{0.,r.nodes,r.radiusMm}});
        r.selfHit=self.status==CableClearance::Status::Hit;
        if (self.status!=CableClearance::Status::NoPairs && self.status!=CableClearance::Status::Clear && !r.selfHit)
            r.status=Check::SelfGap;
    }
    return r;
}

// 平衡时截面方向由梁转角给出。不得再次用穿点路径拟合转角。
inline Review inspectState(const std::vector<V3>& nodes,const std::vector<MotionQuaternion<>>& rotations,
                           double radiusMm,const Space* space=nullptr) {
    Review r;
    r.status=Check::InvalidShape;
    if (nodes.size()<2 || nodes.size()!=rotations.size()) return r;
    std::vector<V3> tangents;
    tangents.reserve(nodes.size());
    for (size_t i=0;i<nodes.size();++i) {
        if (!finite(pack(nodes[i])) || !(std::abs(rotations[i].Length2()-1.)<1.e-6) ||
            (i && (nodes[i]-nodes[i-1]).Length2()<=1.e-12)) return r;
        tangents.push_back(rotations[i].Rotate(V3(1.,0.,0.)));
    }
    return inspectGeometry(nodes,tangents,radiusMm,space,false);
}

// 起点内外可在同一安装工况的搜索中复用。只要路径连续，穿过实体边界必被整段距离复核截获。
inline Review inspect(const Definition& line,const Space* space=nullptr,bool knownOutside=false) {
    Review r;
    if (line.elements<1 || line.elements>=std::numeric_limits<int>::max()/32) {
        r.status=Check::InvalidShape;
        return r;
    }
    std::vector<std::pair<int,int>> anchors;
    const auto nodes=sampleCablePath(line.path,line.elements+1,nullptr,&anchors);
    if (nodes.size()!=std::size_t(line.elements)+1) {
        r.status=Check::InvalidShape;
        return r;
    }
    for (std::size_t i=1;i<nodes.size();++i) {
        if ((nodes[i]-nodes[i-1]).Length2()<=1.e-12) {
            r.status=Check::InvalidShape;
            return r;
        }
    }
    std::vector<V3> tangents;
    cableSectionFrames(nodes,&tangents,line.path.frame);
    return inspectGeometry(nodes,tangents,line.radiusMm,space,knownOutside);
}
} // namespace CableRoute
} // namespace fea
} // namespace motion
