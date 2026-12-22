#pragma once
#include "motion/fea/CableClearance.h"
#include <numeric>

// 线缆对单个刚体表面。局部网格单位 mm，姿态绕局部原点旋转后平移至世界质心。
namespace motion {
namespace fea {
namespace CableMeshClearance {
using CableClearance::Vec;
using CableClearance::Series;
using CableClearance::Options;
using CableClearance::Status;
using CableClearance::infinity;
using Quat=std::array<double,4>;
// 运动零件复核与路径批量筛选共用一组表面精度和预算。
inline Options surfaceOptions(double gapMm) {
    Options opt;
    opt.thresholdMm=gapMm;
    opt.gapToleranceMm=1.e-4;
    opt.timeToleranceS=1.e-6;
    opt.maxWork=8000000;
    return opt;
}
struct Pose {
    double seconds=0.;
    Vec positionMm{};
    Quat rotation{1.,0.,0.,0.}; // wxyz
};
// 外部几何内核已确认的初始状态。只有闭合、完整、与判定对象相同的边界才可传入已知状态。
enum class InitialSide { Unknown, Outside, Inside };
struct Witness {
    bool valid=false;
    double seconds=0.,gapMm=infinity,radiusMm=0.,u=0.;
    std::size_t frame=0,segment=0,triangle=0;
    Vec pointA{},pointB{},barycentric{}; // 世界中心线点、世界面点、按三角索引顺序的权重
};
struct Result {
    Status status=Status::Invalid;       // 三角形表面
    Status solidStatus=Status::Invalid;  // 实体是否曾达阈值，不推断内部穿深
    const char* reason="";
    Witness minimum,first;
    double lowerMm=-infinity,firstLowerS=infinity;
    bool minimumResolved=false,firstResolved=false,budgetExhausted=false;
    std::size_t work=0,evaluations=0,degenerateCount=0;
};

namespace detail {
using namespace CableClearance::detail;
inline Vec plus(const Vec& a,const Vec& b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
inline Vec mul(const Vec& a,double f) {return {a[0]*f,a[1]*f,a[2]*f};}
inline double qdot(const Quat& a,const Quat& b) {return std::inner_product(a.begin(),a.end(),b.begin(),0.);}
inline Quat unit(Quat q) {
    const double d=std::sqrt(qdot(q,q));
    for(auto& x:q)x/=d;
    return q;
}
inline Vec rotate(const Quat& q,const Vec& p,bool inverse=false) {
    const Vec v{q[1],q[2],q[3]};
    const auto s=cross(v,p);
    return plus(p,mul(plus(mul(s,inverse?-q[0]:q[0]),cross(v,s)),2.));
}
struct Arc {
    Quat q0{},q1{};
    double angle=0.;
    bool set(const Pose& a,const Pose& b) {
        q0=unit(a.rotation);q1=unit(b.rotation);
        if(qdot(q0,q1)<0.) for(auto& x:q1)x=-x;
        if(qdot(q0,q1)<1.e-12) return false; // 半周两个等长方向不能由端点确定
        double d2=0.;
        for(int k=0;k<4;++k)d2+=(q0[k]-q1[k])*(q0[k]-q1[k]);
        angle=4.*std::asin(.5*std::sqrt(d2));
        return true;
    }
    Quat at(double t) const {
        if(t==0. || angle==0.)return q0;
        if(t==1.)return q1;
        Quat q{};
        const double a=std::sin(.5*angle*(1.-t)),b=std::sin(.5*angle*t);
        for(int k=0;k<4;++k)q[k]=a*q0[k]+b*q1[k];
        return unit(q);
    }
};
struct Face {
    std::array<Vec,3> v;
    Vec n;
    double nn;
    std::size_t index;
};
struct State {
    Vec a,b,center;
    Quat q;
    double radius,time;
};
inline Witness closest(const State& s,const Face& f) {
    const auto& v=f.v;
    Witness z;
    z.seconds=s.time;z.radiusMm=s.radius;z.triangle=f.index;
    const auto candidate=[&](double t,const Vec& w) {
        const Vec p=mix(s.a,s.b,t);
        const auto hit=plus(v[0],plus(mul(sub(v[1],v[0]),w[1]),mul(sub(v[2],v[0]),w[2])));
        const double gap=norm(sub(hit,p))-s.radius;
        if(gap<z.gapMm) {
            z.valid=true;z.gapMm=gap;z.u=t;z.pointA=p;z.pointB=hit;z.barycentric=w;
        }
    };
    if(f.nn>0.) {
        const auto project=[&](double t) {
            const auto p=sub(mix(s.a,s.b,t),v[0]);
            const double b=dot(cross(p,sub(v[2],v[0])),f.n)/f.nn;
            const double c=dot(cross(sub(v[1],v[0]),p),f.n)/f.nn;
            if(b>=0. && c>=0. && b+c<=1.)candidate(t,{1.-b-c,b,c});
        };
        project(0.);project(1.);
        // 跨过平面且交点位于三角形内部，只有端点投影和三边不足以覆盖该情形。
        const double x=dot(sub(s.a,v[0]),f.n),y=dot(sub(s.b,v[0]),f.n);
        if((x<0. && y>0.) || (x>0. && y<0.))project(x/(x-y));
    }
    for(int k=0;k<3;++k) {
        const int next=(k+1)%3;
        const auto edge=CableClearance::detail::nearest({s.a,s.b,v[k],v[next],0.,0.,0.});
        Vec w{};w[k]=1.-edge.v;w[next]=edge.v;
        candidate(edge.u,w);
    }
    return z;
}
struct Branch {
    Box box;
    std::size_t begin=0,end=0,left=0,right=0;
};
struct Query {
    const Series& cable;
    const std::vector<Pose>& poses;
    const Options& opt;
    InitialSide side;
    Result out;
    std::vector<Face> faces;
    std::vector<Branch> tree;
    Arc arc;
    std::size_t i=0,h=0,k=0;
    Vec a0{},a1{},b0{},b1{};
    double eps=0.,curvature=0.,lower=infinity,possible=infinity,maxRadius=0.;
    Query(const Series& c,const std::vector<Pose>& p,const Options& op,InitialSide origin)
        :cable(c),poses(p),opt(op),side(origin){}
    std::size_t build(std::size_t first,std::size_t end) {
        const auto idx=tree.size();
        const auto& p=faces[first].v[0];
        Branch u{{p,p},first,end};
        for(auto f=first;f<end;++f)for(auto& x:faces[f].v)u.box.include(x);
        tree.emplace_back();
        if(end-first>4) {
            const auto delta=sub(u.box.hi,u.box.lo);
            const auto axis=std::max_element(delta.begin(),delta.end())-delta.begin();
            const auto midpoint=first+(end-first)/2;
            const auto coord=[&](const Face& f){return f.v[0][axis]+f.v[1][axis]+f.v[2][axis];};
            std::nth_element(faces.begin()+first,faces.begin()+midpoint,faces.begin()+end,
                [&](const Face& a,const Face& b){return coord(a)<coord(b);});
            u.left=build(first,midpoint);u.right=build(midpoint,end);
        }
        tree[idx]=u;
        return idx;
    }
    bool step() {
        if(out.work>=opt.maxWork){out.budgetExhausted=true;return false;}
        ++out.work;return true;
    }
    State at(double t) const {
        const auto q=arc.at(t);
        return {rotate(q,mix(a0,a1,t),true),rotate(q,mix(b0,b1,t),true),
                mix(poses[i].positionMm,poses[h].positionMm,t),q,
                (1.-t)*cable[i].radiusMm+t*cable[h].radiusMm,
                (1.-t)*cable[i].seconds+t*cable[h].seconds};
    }
    Witness sample(const State& s,const Face& face) {
        ++out.evaluations;
        auto z=closest(s,face);
        z.frame=i;z.segment=k;
        const auto world=[&] {
            auto w=z;
            w.pointA=plus(s.center,rotate(s.q,z.pointA));
            w.pointB=plus(s.center,rotate(s.q,z.pointB));
            return w;
        };
        if(z.gapMm<out.minimum.gapMm || (z.gapMm==out.minimum.gapMm && z.seconds<out.minimum.seconds))
            out.minimum=world();
        if((!out.first.valid || z.seconds<out.first.seconds ||
            (z.seconds==out.first.seconds && z.gapMm<out.first.gapMm)) &&
           reaches(z.pointA,z.pointB,z.radiusMm,z.gapMm,opt.thresholdMm))out.first=world();
        return z;
    }
    // 固定方向的分离投影给出净距下界。局部端点在转动坐标系中的弦偏差另扣曲率上界。
    double support(const Face& face,const State& l,const State& r,const Witness& z,double sag) const {
        const auto q=sub(z.pointB,z.pointA);
        const double d=norm(q);
        double limit=-std::max(l.radius,r.radius);
        if(d>eps) {
            const auto along=[&](const Vec& n) {
                const double v=std::min({dot(n,face.v[0]),dot(n,face.v[1]),dot(n,face.v[2])});
                const auto proj=[&](const State& s){return v-std::max(dot(n,s.a),dot(n,s.b))-s.radius;};
                return std::min(proj(l),proj(r))-sag;
            };
            limit=std::max(limit,along(mul(q,1./d)));
            // 极细长三角形的重心坐标误差可能放大面内分量，增补面法向，不依赖三角形朝向。
            if(limit<z.gapMm-opt.gapToleranceMm && face.nn>0.) {
                const double sign=dot(q,face.n)<0.?-1.:1.;
                limit=std::max(limit,along(mul(face.n,sign/std::sqrt(face.nn))));
            }
        }
        return limit-eps;
    }
    bool discard(double limit,double time) {
        if(i==h) return limit>out.minimum.gapMm;
        if(limit>=out.minimum.gapMm-opt.gapToleranceMm &&
           (limit>opt.thresholdMm || (out.first.valid && time>=out.first.seconds))) {
            lower=std::min(lower,limit);return true;
        }
        return false;
    }
    void refine(const Face& face,double t0,double t1,const State& l,const State& r,int depth) {
        if(!step())return;
        const auto t=.5*(t0+t1);
        const auto s=at(t);
        const auto z=sample(s,face);
        const double limit=support(face,l,r,z,curvature*(t1-t0)*(t1-t0));
        if(discard(limit,l.time))return;
        const bool bracket=out.first.valid && out.first.seconds-l.time<=opt.timeToleranceS;
        if(depth>=52 || s.time<=l.time || s.time>=r.time ||
           ((bracket || r.time-l.time<=opt.timeToleranceS/2048.) && limit>=out.minimum.gapMm-opt.gapToleranceMm)) {
            lower=std::min(lower,limit);
            if(limit<=opt.thresholdMm)possible=std::min(possible,l.time);
            return;
        }
        refine(face,t0,t,l,s,depth+1);
        if(!out.budgetExhausted)refine(face,t,t1,s,r,depth+1);
    }
    void visit(std::size_t idx,const Box& box,const State& l,const State& r) {
        if(!step())return;
        const auto& u=tree[idx];
        const auto distance=[&](const Branch& v){return box.distance(v.box);};
        if(discard(distance(u)-std::max(l.radius,r.radius)-curvature-eps,l.time))return;
        if(u.left!=0) {
            auto a=u.left,b=u.right;
            if(distance(tree[a])>distance(tree[b]))std::swap(a,b);
            visit(a,box,l,r);visit(b,box,l,r);
            return;
        }
        for(auto f=u.begin;f<u.end && !out.budgetExhausted;++f) {
            if(!step())return;
            const auto& face=faces[f];
            const auto z=sample(l,face);
            const auto lb=support(face,l,r,z,curvature);
            if(discard(lb,l.time))continue;
            if(i==h || (arc.angle==0. && a0==a1 && b0==b1 && l.radius==r.radius)) {
                lower=std::min(lower,lb);
                if(lb<=opt.thresholdMm)possible=std::min(possible,l.time);
            } else {
                sample(r,face);
                refine(face,0.,1.,l,r,0);
            }
        }
    }
    void interval(std::size_t begin,std::size_t end) {
        i=begin;h=end;
        arc.set(poses[i],poses[h]);
        for(k=0;k+1<cable[i].points.size() && !out.budgetExhausted;++k) {
            const auto rel=[&](std::size_t j,std::size_t index){
                return sub(cable[j].points[index],poses[j].positionMm);
            };
            a0=rel(i,k);a1=rel(h,k);b0=rel(i,k+1);b1=rel(h,k+1);
            const double dist=std::max({norm(a0),norm(a1),norm(b0),norm(b1)});
            const double speed=std::max(norm(sub(a1,a0)),norm(sub(b1,b0)));
            curvature=arc.angle*(arc.angle*dist+2.*speed)/8.;
            const auto l=at(0.),r=at(1.);
            Box box{l.a,l.a}; box.include(l.b);box.include(r.a);box.include(r.b);
            visit(0,box,l,r);
        }
    }
    Result run(const std::vector<double>& nodes,const std::vector<int>& triangles) {
        auto invalid=[&](const char* s){out.reason=s;return out;};
        if(cable.empty() || cable.size()!=poses.size() || nodes.empty() || nodes.size()%3 ||
           triangles.empty() || triangles.size()%3) return invalid("缺少同步帧、顶点或三角面");
        if(!std::isfinite(opt.thresholdMm) || opt.thresholdMm<0. ||
           !std::isfinite(opt.timeToleranceS) || !(opt.timeToleranceS>0.) ||
           !std::isfinite(opt.gapToleranceMm) || !(opt.gapToleranceMm>0.))return invalid("精度或阈值无效");
        double scale=1.;
        auto valid=[&](double x){
            if(!std::isfinite(x) || std::abs(x)>1.e12)return false;
            scale=std::max(scale,std::abs(x));return true;
        };
        bool halfTurn=false;
        for(auto x:nodes)if(!valid(x))return invalid("网格顶点无效");
        for(std::size_t j=0;j<cable.size();++j) {
            const auto& fr=cable[j];
            const auto& pose=poses[j];
            if(!std::isfinite(fr.seconds) || std::abs(fr.seconds)>1.e15 || pose.seconds!=fr.seconds ||
               (j && fr.seconds<=cable[j-1].seconds))return invalid("时间不同步或未递增");
            if(fr.points.size()<2 || fr.points.size()!=cable[0].points.size() ||
               !valid(fr.radiusMm) || fr.radiusMm<=0.)return invalid("半径或线缆拓扑无效");
            maxRadius=std::max(maxRadius,fr.radiusMm);
            for(const auto& p:fr.points) for(auto x:p)if(!valid(x))return invalid("线缆坐标无效");
            for(auto x:pose.positionMm)if(!valid(x))return invalid("质心位置无效");
            const double n=qdot(pose.rotation,pose.rotation);
            if(!std::isfinite(n) || std::abs(n-1.)>1.e-5)return invalid("旋转四元数无效");
            if(j && !arc.set(poses[j-1],pose))halfTurn=true;
        }
        eps=512.*std::numeric_limits<double>::epsilon()*scale;
        faces.reserve(triangles.size()/3);
        for(std::size_t t=0;t<triangles.size();t+=3) {
            Face f{};f.index=t/3;
            for(int m=0;m<3;++m) {
                const int index=triangles[t+m];
                if(index<0 || std::size_t(index)>=nodes.size()/3)return invalid("三角索引越界");
                const auto offset=3*std::size_t(index);
                f.v[m]={nodes[offset],nodes[offset+1],nodes[offset+2]};
            }
            f.n=cross(sub(f.v[1],f.v[0]),sub(f.v[2],f.v[0]));
            f.nn=dot(f.n,f.n);
            if(f.nn==0.)++out.degenerateCount;
            faces.push_back(f);
        }
        if(eps>opt.gapToleranceMm || (cable.size()>1 && 8.*std::numeric_limits<double>::epsilon()*
           std::max(std::abs(cable.front().seconds),std::abs(cable.back().seconds))>opt.timeToleranceS)) {
            out.status=out.solidStatus=Status::Unresolved;
            out.reason="坐标或时间量级超出指定精度，请平移原点或放宽容差";
            out.lowerMm=-maxRadius-eps;out.firstLowerS=cable.front().seconds;
            return out;
        }
        if(halfTurn) {
            out.status=out.solidStatus=Status::Unresolved;
            out.reason="相邻姿态达到半周，缺少旋转方向或中间帧";
            out.lowerMm=-maxRadius-eps;out.firstLowerS=cable[0].seconds;
            return out;
        }
        build(0,faces.size());
        for(std::size_t next=1;next<std::max<std::size_t>(2,cable.size()) && !out.budgetExhausted;++next)
            interval(next-1,std::min(next,cable.size()-1));
        if(out.budgetExhausted) {
            out.status=Status::Unresolved;
            out.lowerMm=-maxRadius-eps;out.firstLowerS=cable.front().seconds;
            out.reason="超过计算预算";
        } else {
            out.lowerMm=std::min(lower,out.minimum.gapMm);
            out.minimumResolved=out.minimum.valid && out.minimum.gapMm-out.lowerMm<=opt.gapToleranceMm;
            out.firstLowerS=out.first.valid?std::min(possible,out.first.seconds):possible;
            out.firstResolved=out.first.valid?out.first.seconds-out.firstLowerS<=opt.timeToleranceS:possible==infinity;
            if(!out.minimumResolved || !out.firstResolved) {
                out.status=Status::Unresolved;out.reason="存在未排除的时间区间或数值误差";
            } else out.status=out.first.valid?Status::Hit:Status::Clear;
        }
        // 已有面命中即能报告边界事件；面分离只有在调用方核实初始外部及完整边界后才能推及实体。
        out.solidStatus=Status::Unresolved;
        if(side==InitialSide::Inside) out.solidStatus=Status::Hit;
        else if(side==InitialSide::Outside && !out.degenerateCount) out.solidStatus=out.status;
        return out;
    }
};
} // namespace detail

inline Result check(const Series& cable,const std::vector<double>& nodes,const std::vector<int>& triangles,
                    const std::vector<Pose>& poses,const Options& opt={},InitialSide side=InitialSide::Unknown) {
    return detail::Query(cable,poses,opt,side).run(nodes,triangles);
}
// 只构造一次三角形树。连续检查的返回值不受第二次逐帧查询的计算预算影响。
inline Result checkAndSample(const Series& cable,const std::vector<double>& nodes,const std::vector<int>& triangles,
                             const std::vector<Pose>& poses,CableClearance::SavedClearances<Witness>& samples,
                             const Options& opt={},InitialSide side=InitialSide::Unknown) {
    detail::Query query(cable,poses,opt,side);
    const auto result=query.run(nodes,triangles);
    CableClearance::detail::sampleFrames(query,cable.size(),samples);
    return result;
}
// 可选入口。上界按相邻帧每个时段的积分角路程给出，单位 rad。不能从两端位姿反推该量。
// 只筛除可能的半周以上混叠，不保证真实帧间运动就是匀速最短弧。
inline Result checkWithRotationBounds(const Series& cable,const std::vector<double>& nodes,
                    const std::vector<int>& triangles,const std::vector<Pose>& poses,
                    const std::vector<double>& travelUpperRad,const Options& opt={},
                    InitialSide side=InitialSide::Unknown) {
    Result out;
    if(poses.empty() || poses.size()!=cable.size() || travelUpperRad.size()!=poses.size()-1) {
        out.reason="刚体姿态与逐区间转角上界数量不一致";
        return out;
    }
    bool unsafe=false;
    for(std::size_t i=0;i<travelUpperRad.size();++i) {
        const double cap=travelUpperRad[i];
        if(!std::isfinite(cap) || cap<0.) {
            out.reason="缺少有效转角上界";
            return out;
        }
        detail::Arc arc;
        const double a=detail::qdot(poses[i].rotation,poses[i].rotation);
        const double b=detail::qdot(poses[i+1].rotation,poses[i+1].rotation);
        if(!(std::abs(a-1.)<=1.e-5 && std::abs(b-1.)<=1.e-5)) {
            out.reason="旋转四元数无效";
            return out;
        }
        if(!arc.set(poses[i],poses[i+1]) || cap>=3.141592653589793-1.e-12)unsafe=true;
        else if(arc.angle>cap+1.e-10) {
            out.reason="相邻姿态角大于提供的角路程上界";
            return out;
        }
    }
    if(unsafe) {
        out.status=out.solidStatus=Status::Unresolved;
        out.firstLowerS=cable.front().seconds;
        out.reason="角路程可能达到半周，请提供更密的姿态帧";
        return out;
    }
    return check(cable,nodes,triangles,poses,opt,side);
}
} // namespace CableMeshClearance
} // namespace fea
} // namespace motion
