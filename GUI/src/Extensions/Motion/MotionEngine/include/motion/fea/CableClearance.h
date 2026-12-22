#pragma once
// 同步线性帧间的圆截面胶囊净距。单位为毫米和秒。无 GUI、求解器或第三方依赖。
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace motion {
namespace fea {
namespace CableClearance {
using Vec = std::array<double,3>;
struct Frame {
    double seconds = 0.;
    std::vector<Vec> points;
    double radiusMm = 0.;
};
using Series = std::vector<Frame>;
struct Options {
    double thresholdMm = 0.;
    double gapToleranceMm = 1.e-5;
    double timeToleranceS = 1.e-6;
    // 首帧中心线弧长，按两段最近边界计。负一默认排除半圆弧长，半径为最大半径加半个阈值。
    double selfExclusionMm = -1.;
    std::size_t maxWork = 2000000; // 包围盒和时间区间访问次数之和
};
enum class Status { Invalid, NoPairs, Unresolved, Clear, Hit };
constexpr double infinity = std::numeric_limits<double>::infinity();
struct Witness {
    bool valid = false;
    double seconds = 0., gapMm = infinity;
    std::size_t frame = 0, segmentA = 0, segmentB = 0; // 从零开始，帧取所在区间的左端
    double u = 0., v = 0.;
    Vec pointA{}, pointB{}; // 中心线最近点
    double radiusA = 0., radiusB = 0.;
};
struct Result {
    Status status = Status::Invalid;
    const char* reason = "";
    Witness minimum, first; // first 为已实际取样且达到阈值的最早见证
    double lowerMm = -infinity, firstLowerS = infinity;
    double excludedMm = 0.;
    bool budgetExhausted = false, minimumResolved = false, firstResolved = false;
    std::size_t work = 0, evaluations = 0;
};

// 整段极值和逐帧结果分开保存。逐帧数据为空时不允许用帧间极值补点。
template<class Point>
struct SavedClearances {
    std::vector<Point> frames;
    const char* reason="";
    std::size_t work=0;
};

namespace detail {
template<class Query,class Point>
inline void sampleFrames(Query& q,std::size_t size,SavedClearances<Point>& samples) {
    samples={};
    // 查询已完成输入校验和连续搜索。保留初始材料站位、剔除距离及空间索引。
    if(!q.out.minimum.valid || q.out.budgetExhausted) {
        samples.reason="缺少完整的检查数据，无法生成逐帧净距。";
        return;
    }
    q.out.work=0;
    for(std::size_t j=0;j<size;++j) {
        q.out.minimum={};q.out.first={};
        q.interval(j,j);
        samples.work=q.out.work;
        if(q.out.budgetExhausted || !q.out.minimum.valid) {
            samples.frames.clear();
            samples.reason=q.out.budgetExhausted?"逐帧查询超过计算预算，仍可查阅帧间结果。":
                                                  "部分帧没有可比较的位置，未生成时程。";
            return;
        }
        samples.frames.push_back(q.out.minimum);
    }
}
inline double fraction(double u) {return u<0. ? 0. : u>1. ? 1. : u;}
inline Vec sub(const Vec& a,const Vec& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
inline double dot(const Vec& a,const Vec& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
inline Vec cross(const Vec& a,const Vec& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
inline Vec mix(const Vec& a,const Vec& b,double t) {
    if(t==0.) return a;
    if(t==1.) return b;
    return {a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])};
}
inline double norm(const Vec& v) {return std::sqrt(dot(v,v));}
// 接近阈值时平方和的舍入可能吞掉切向小量。先消去最大分量，保留微小正余量。
// 仅复核当前浮点见证，不能替代原始坐标和运动模型误差界。
inline bool reaches(const Vec& a,const Vec& b,double radius,double gap,double limit) {
    const double r=radius+limit;
    const double band=8.*std::numeric_limits<double>::epsilon()*r;
    if(gap<limit-band)return true;
    if(gap>limit+band)return false;
    Vec q=sub(a,b);
    for(double& d:q)d=std::abs(d);
    if(q[0]<q[1])std::swap(q[0],q[1]);
    if(q[0]<q[2])std::swap(q[0],q[2]);
    if(q[0]>=r)return q[0]==r && q[1]==0. && q[2]==0.;
    if(q[1]<q[2])std::swap(q[1],q[2]);
    const double diff=q[0]-r;
    return std::fma(q[1],q[1],diff*(q[0]+r))+q[2]*q[2]<=0.;
}
struct Pair {
    Vec a,b,c,d;
    double ra,rb,time;
};
// 两参数盒内的二次极小值。枚举四条边和内点，近平行时避免两大数相减计算行列式。
inline Witness nearest(const Pair& p) {
    const Vec x=sub(p.b,p.a), y=sub(p.d,p.c), w=sub(p.c,p.a);
    const double xx=dot(x,x), yy=dot(y,y);
    Witness z;
    double best=infinity;
    const auto add=[&](double s,double t) {
        const Vec a=mix(p.a,p.b,s), b=mix(p.c,p.d,t);
        const Vec q=sub(a,b);
        const double d=dot(q,q);
        if(d<best) { best=d; z.pointA=a; z.pointB=b; z.u=s; z.v=t; }
    };
    const auto clamp=[](double d,double l) { return l>0. ? fraction(d/l) : 0.; };
    add(0.,clamp(-dot(w,y),yy));
    add(1.,clamp(dot(sub(p.b,p.c),y),yy));
    add(clamp(dot(w,x),xx),0.);
    add(clamp(dot(sub(p.d,p.a),x),xx),1.);
    const Vec n=cross(x,y);
    const double nn=dot(n,n);
    if(nn>0.) {
        const double s=dot(cross(w,y),n)/nn, t=dot(cross(w,x),n)/nn;
        if(s>=0. && s<=1. && t>=0. && t<=1.) {
            add(s,t);
            // 近平行时两个内点参数的误差沿长轴放大。固定一侧后再投影一次，仍为可行见证。
            if(nn<1.e-6*xx*yy) {
                add(s,clamp(dot(sub(mix(p.a,p.b,s),p.c),y),yy));
                add(clamp(dot(sub(mix(p.c,p.d,t),p.a),x),xx),t);
            }
        }
    }
    z.valid=true; z.seconds=p.time; z.radiusA=p.ra; z.radiusB=p.rb;
    z.gapMm=std::sqrt(best)-(p.ra+p.rb);
    return z;
}
struct Box {
    Vec lo{},hi{};
    void include(const Vec& p) {
        for(int k=0;k<3;++k) {
            lo[k]=std::min(lo[k],p[k]);
            hi[k]=std::max(hi[k],p[k]);
        }
    }
    double distance(const Box& b) const {
        double sum=0.;
        for(int k=0;k<3;++k) {
            const double d=std::max({0.,lo[k]-b.hi[k],b.lo[k]-hi[k]});
            sum+=d*d;
        }
        return std::sqrt(sum);
    }
};
struct Node { Box box; std::size_t start,end,l=0,r=0; };
struct Tree {
    std::vector<Node> nodes;
    std::size_t build(const Frame& a,const Frame& b,std::size_t i,std::size_t j) {
        const auto index=nodes.size();
        nodes.push_back(Node{{a.points[i],a.points[i]},i,j});
        if(j-i==1) {
            auto& box=nodes[index].box;
            box.include(b.points[i]); box.include(a.points[j]); box.include(b.points[j]);
        } else {
            const auto m=i+(j-i)/2;
            const auto l=build(a,b,i,m),r=build(a,b,m,j);
            auto& cur=nodes[index];
            cur.l=l; cur.r=r; cur.box=nodes[l].box;
            cur.box.include(nodes[r].box.lo); cur.box.include(nodes[r].box.hi);
        }
        return index;
    }
    void reset(const Frame& a,const Frame& b) {
        nodes.clear(); nodes.reserve(2*a.points.size());
        build(a,b,0,a.points.size()-1);
    }
};
// 同缆按材料站位裁剪。保留 S_B(v)-S_A(u)>=阈值 的参数多边形，
// 避免相邻短跨使两根很长的折返段被整对排除。
struct StationClip {
    double a=0.,b=0.,margin=0.;
    double u0=0.,v0=0.,u1=0.,v1=0.;
    bool partial=false;
    void set(double la,double lb,double m) {
        a=la;b=lb;margin=m;
        partial=m<a;
        if(!partial)return;
        u0=fraction(m/a);
        v0=fraction(-m/b);
        u1=fraction((m+b)/a);
        v1=fraction((a-m)/b);
    }
    Vec delta(const Pair& p,double u,double v) const {
        return sub(mix(p.c,p.d,v),mix(p.a,p.b,u));
    }
    void constrain(const Pair& p,Witness& w) const {
        if(!partial || margin+b*w.v>=a*w.u)return;
        // 目标是凸二次函数。无约束最小点被裁掉时，受限最小值在新增边上。
        const auto x=delta(p,u0,v0),d=sub(delta(p,u1,v1),x);
        const double d2=dot(d,d);
        const double t=d2>0.?fraction(-dot(x,d)/d2):0.;
        w.u=u0+(u1-u0)*t; w.v=v0+(v1-v0)*t;
        w.pointA=mix(p.a,p.b,w.u);w.pointB=mix(p.c,p.d,w.v);
        w.gapMm=norm(sub(w.pointA,w.pointB))-(p.ra+p.rb);
    }
    double projection(const Pair& p,const Vec& axis) const {
        double d=std::min({dot(axis,delta(p,u0,v0)),dot(axis,delta(p,u1,v1)),dot(axis,sub(p.d,p.a))});
        if(margin>=0.)d=std::min(d,dot(axis,sub(p.c,p.a)));
        if(margin+b>=a)d=std::min(d,dot(axis,sub(p.d,p.b)));
        return d-p.ra-p.rb;
    }
};
struct Search {
    const Series& a;
    const Series& b;
    const Options& opt;
    bool self;
    bool clipStation=false;
    StationClip clip;
    Result out;
    std::vector<double> station;
    Tree ta,tb;
    std::size_t f=0,h=0,i=0,j=0;
    double maxRadiusSum=0.,eps=0.,bound=infinity,possible=infinity;
    Search(const Series& aa,const Series& bb,const Options& o,bool same):a(aa),b(bb),opt(o),self(same){}
    bool step() {
        if(out.work>=opt.maxWork) {out.budgetExhausted=true; return false;}
        ++out.work; return true;
    }
    Pair pair(double t) const {
        const auto at=[&](const Series& s,std::size_t k){return mix(s[f].points[k],s[h].points[k],t);};
        const auto r=[&](const Series& s){return (1.-t)*s[f].radiusMm+t*s[h].radiusMm;};
        return {at(a,i),at(a,i+1),at(b,j),at(b,j+1),r(a),r(b),(1.-t)*a[f].seconds+t*a[h].seconds};
    }
    Witness sample(const Pair& p) {
        ++out.evaluations;
        Witness z=nearest(p);
        if(clipStation)clip.constrain(p,z);
        z.frame=f; z.segmentA=i; z.segmentB=j;
        if(z.gapMm<out.minimum.gapMm || (z.gapMm==out.minimum.gapMm && z.seconds<out.minimum.seconds))
            out.minimum=z;
        if((!out.first.valid || z.seconds<out.first.seconds ||
            (z.seconds==out.first.seconds && z.gapMm<out.first.gapMm)) &&
           reaches(z.pointA,z.pointB,z.radiusA+z.radiusB,z.gapMm,opt.thresholdMm))
            out.first=z;
        return z;
    }
    // 对任一固定单位方向，两个线段在此方向的最小投影差减半径和是净距下界。
    // 端点和半径随时间仿射，四个投影差在时间区间两端取最小即可。
    double lower(const Pair& l,const Pair& r,const Witness& z) const {
        const auto q=sub(z.pointB,z.pointA);
        const auto d=norm(q);
        if(!(d>eps)) return -std::max(l.ra+l.rb,r.ra+r.rb)-eps;
        const auto along=[&](const Vec& n) {
            const auto proj=[&](const Pair& p) {
                if(clip.partial)return clip.projection(p,n);
                return std::min(dot(n,p.c),dot(n,p.d))-std::max(dot(n,p.a),dot(n,p.b))-p.ra-p.rb;
            };
            return std::min(proj(l),proj(r));
        };
        double lb=std::max(-std::max(l.ra+l.rb,r.ra+r.rb),along({q[0]/d,q[1]/d,q[2]/d}));
        if(lb<z.gapMm-opt.gapToleranceMm) {
            // 长段的微小沿线分量会削弱投影界。补充公法线，始终取更紧的有效界。
            const Vec x=mix(sub(l.b,l.a),sub(r.b,r.a),.5);
            const Vec y=mix(sub(l.d,l.c),sub(r.d,r.c),.5);
            const auto extra=[&](Vec axis) {
                double length=norm(axis);
                if(!(length>0.) || !std::isfinite(length))return;
                if(dot(axis,q)<0.)length=-length;
                for(auto& v:axis)v/=length;
                lb=std::max(lb,along(axis));
            };
            extra(cross(x,y));
            if(lb<z.gapMm-opt.gapToleranceMm) {
                extra(cross(x,cross(q,x)));
                extra(cross(y,cross(q,y)));
            }
        }
        return lb-eps;
    }
    bool discard(double lb,double t) {
        if(f==h) return lb>out.minimum.gapMm; // 单帧查询只筛去不可能改进当前最小值的节点
        if(lb>opt.thresholdMm || (out.first.valid && t>=out.first.seconds)) {
            if(lb>=out.minimum.gapMm-opt.gapToleranceMm) {
                bound=std::min(bound,lb);
                return true;
            }
        }
        return false;
    }
    void refine(double t0,double t1,const Pair& l,const Pair& r,int depth) {
        if(!step()) return;
        const auto mid=(t0+t1)*.5;
        const auto p=pair(mid);
        const auto z=sample(p);
        const double lb=lower(l,r,z);
        if(discard(lb,l.time)) return;
        // 无命中见证时继续细分浅角掠入，防止把多个疑似小区间合成过宽的首碰时间界。
        const bool bracket=out.first.valid && out.first.seconds-l.time<=opt.timeToleranceS;
        const bool shortEnough=bracket || r.time-l.time<=opt.timeToleranceS/2048.;
        const bool closeEnough=lb>=out.minimum.gapMm-opt.gapToleranceMm;
        if((shortEnough && closeEnough) || depth>=52 || p.time<=l.time || p.time>=r.time) {
            bound=std::min(bound,lb);
            if(lb<=opt.thresholdMm) possible=std::min(possible,l.time);
            return;
        }
        refine(t0,mid,l,p,depth+1);
        if(!out.budgetExhausted) refine(mid,t1,p,r,depth+1);
    }
    void visit(std::size_t x,std::size_t y) {
        if(!step()) return;
        const auto& u=ta.nodes[x];
        const auto& v=(self?ta:tb).nodes[y];
        if(self) {
            if(x==y) {
                if(u.end-u.start==1) return;
                visit(u.l,u.l); visit(u.l,u.r); visit(u.r,u.r);
                return;
            }
            // 仅当子树中最远的候选也在排除区内时才整块跳过。
            if(clipStation) {
                if(station[v.end]-station[u.start]<out.excludedMm)return;
            } else if(v.end<=u.start+2 || station[v.end-1]-station[u.start+1]<=out.excludedMm) return;
        }
        const double lb=u.box.distance(v.box)-maxRadiusSum-eps;
        if(discard(lb,a[f].seconds)) return;
        if(u.end-u.start>1 || v.end-v.start>1) {
            if(u.end-u.start>=v.end-v.start) {visit(u.l,y);visit(u.r,y);}
            else {visit(x,v.l);visit(x,v.r);}
            return;
        }
        i=u.start; j=v.start;
        if(clipStation)clip.set(station[i+1]-station[i],station[j+1]-station[j],station[j]-station[i]-out.excludedMm);
        const Pair l=pair(0.);
        const Witness start=sample(l);
        const auto r=pair(1.);
        if(f==h || (l.a==r.a && l.b==r.b && l.c==r.c && l.d==r.d && l.ra==r.ra && l.rb==r.rb)) {
            const auto low=lower(l,l,start);
            bound=std::min(bound,low);
            if(low<=opt.thresholdMm) possible=std::min(possible,l.time);
            return;
        }
        sample(r);
        refine(0.,1.,l,r,0);
    }
    void interval(std::size_t begin,std::size_t end) {
        f=begin;h=end;
        ta.reset(a[f],a[h]);
        if(!self) tb.reset(b[f],b[h]);
        maxRadiusSum=std::max(a[f].radiusMm+b[f].radiusMm,a[h].radiusMm+b[h].radiusMm);
        visit(0,0);
    }
    Result run() {
        const auto invalid=[&](const char* reason){out.reason=reason;return out;};
        if(!std::isfinite(opt.thresholdMm) || opt.thresholdMm<0. ||
           !std::isfinite(opt.gapToleranceMm) || opt.gapToleranceMm<=0. ||
           !std::isfinite(opt.timeToleranceS) || opt.timeToleranceS<=0. ||
           !std::isfinite(opt.selfExclusionMm) || (opt.selfExclusionMm<0. && opt.selfExclusionMm!=-1.))
            return invalid("阈值或精度参数无效");
        if(a.empty() || b.size()!=a.size()) return invalid("缺帧或帧数不一致");
        double scale=1.,maxSum=0.;
        for(std::size_t k=0;k<a.size();++k) {
            if(!std::isfinite(a[k].seconds) || a[k].seconds!=b[k].seconds ||
               std::abs(a[k].seconds)>1.e15 || (k && a[k-1].seconds>=a[k].seconds))
                return invalid("时间不同步或未严格递增");
            for(const auto* s:{&a,&b}) {
                const auto& frame=(*s)[k];
                if(frame.points.size()<2 || frame.points.size()!=s->front().points.size())
                    return invalid("中心线缺失或拓扑改变");
                if(!std::isfinite(frame.radiusMm) || frame.radiusMm<=0. || frame.radiusMm>1.e12)
                    return invalid("外半径缺失或无效");
                scale=std::max(scale,frame.radiusMm);
                for(const auto& p:frame.points) for(double d:p) {
                    if(!std::isfinite(d) || std::abs(d)>1.e12) return invalid("坐标无效或超出计算范围");
                    scale=std::max(scale,std::abs(d));
                }
            }
            maxSum=std::max(maxSum,a[k].radiusMm+b[k].radiusMm);
        }
        eps=128.*std::numeric_limits<double>::epsilon()*scale;
        if(eps>opt.gapToleranceMm || (a.size()>1 &&
           8.*std::numeric_limits<double>::epsilon()*std::max(std::abs(a.front().seconds),std::abs(a.back().seconds))>opt.timeToleranceS)) {
            out.status=Status::Unresolved; out.reason="坐标或时间量级超出指定精度，请平移原点或放宽容差";
            out.lowerMm=-maxSum-eps; out.firstLowerS=a.front().seconds;
            return out;
        }
        if(self) {
            out.excludedMm=opt.selfExclusionMm<0.?1.5707963267948966*(maxSum+opt.thresholdMm):opt.selfExclusionMm;
            const auto& pts=a.front().points;
            station.resize(pts.size());
            if(clipStation && out.excludedMm<=0.)return invalid("按材料站位检查须提供正的局部排除长度");
            for(std::size_t k=1;k<pts.size();++k) {
                station[k]=station[k-1]+norm(sub(pts[k],pts[k-1]));
                if(clipStation && station[k]<=station[k-1])return invalid("首帧材料站位不递增");
            }
        }
        for(std::size_t next=1;next<std::max<std::size_t>(2,a.size()) && !out.budgetExhausted;++next)
            interval(next-1,std::min(next,a.size()-1));
        if(out.budgetExhausted) {
            out.status=Status::Unresolved; out.reason="超过工作预算，仍有区间未查";
            out.lowerMm=-maxSum-eps; out.firstLowerS=a.front().seconds;
            return out;
        }
        if(!out.minimum.valid) {
            out.status=Status::NoPairs; out.reason="没有满足筛选条件的线段对";
            return out;
        }
        out.lowerMm=std::min(bound,out.minimum.gapMm);
        out.minimumResolved=out.minimum.gapMm-out.lowerMm<=opt.gapToleranceMm;
        out.firstLowerS=out.first.valid?std::min(possible,out.first.seconds):possible;
        out.firstResolved=out.first.valid?out.first.seconds-out.firstLowerS<=opt.timeToleranceS:possible==infinity;
        if(!out.minimumResolved || !out.firstResolved) {
            out.status=Status::Unresolved; out.reason="存在未能按给定精度排除的区间";
        } else out.status=out.first.valid?Status::Hit:Status::Clear;
        return out;
    }
};
} // namespace detail

inline Result check(const Series& a,const Series& b,const Options& options={}) {
    return detail::Search(a,b,options,false).run();
}
inline Result checkSelf(const Series& a,const Options& options={}) {
    return detail::Search(a,a,options,true).run();
}
// 同一开链，首帧弧长作为固定站位。参与比较的两点必须来自不同单元。
inline Result checkSelfByStation(const Series& a,const Options& options={}) {
    detail::Search q(a,a,options,true);
    q.clipStation=true;
    return q.run();
}
inline Result checkAndSample(const Series& a,const Series& b,SavedClearances<Witness>& samples,
                             const Options& options={}) {
    detail::Search query(a,b,options,false);
    const auto result=query.run();
    detail::sampleFrames(query,a.size(),samples);
    return result;
}
inline Result checkSelfAndSampleByStation(const Series& a,SavedClearances<Witness>& samples,
                                          const Options& options={}) {
    detail::Search query(a,a,options,true);
    query.clipStation=true;
    const auto result=query.run();
    detail::sampleFrames(query,a.size(),samples);
    return result;
}
} // namespace CableClearance
} // namespace fea
} // namespace motion
