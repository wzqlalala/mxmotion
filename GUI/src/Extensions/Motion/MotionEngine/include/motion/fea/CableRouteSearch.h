#pragma once
#include "motion/fea/CableRoute.h"
#include <atomic>
#include <functional>
#include <queue>
#include <utility>

namespace motion {
namespace fea {
namespace CableRoute {

// 以 mm 为单位搜索。source 是输入的路径点下标，与夹具编号分离；自动新增点没有来源。
struct Knot {
    Vec p{};
    int source=-1;
    bool fixed=false;
    bool attached() const {return fixed;}
};
using Knots=std::vector<Knot>;
inline Knot freePoint(const Vec& p) {return {p,-1,false};}
inline Knots controls(const CablePath& path) {
    Knots c{freePoint(pack(path.startMm))};
    if (path.frame.arch) {
        const auto nodes=sampleCablePath(path,5);
        for (std::size_t i=1;i+1<nodes.size();++i) c.push_back(freePoint(pack(nodes[i])));
    } else {
        for (std::size_t i=0;i<path.waypoints.size();++i) {
            const auto& wp=path.waypoints[i];
            c.push_back({pack(wp.positionMm),int(i),wp.attached});
        }
    }
    c.push_back(freePoint(pack(path.endMm)));
    return c;
}
inline bool validKnots(const Knots& k) {
    if (k.size()<2 || k.size()>258) return false;
    for (std::size_t i=0;i<k.size();++i)
        if (!finite(k[i].p) || (i && gap(k[i-1].p,k[i].p)<=1.e-6)) return false;
    return true;
}

enum class Outcome { Improved, Same, Blocked, Coincident, NoPath, Cancelled, Limits, Obstacles, Points, Section, Length };
struct Proposal {
    Outcome outcome=Outcome::NoPath;
    Review initial,result;
    Knots points;
    CablePath path;
    double requiredLengthMm=0.; // 按必经点顺序连弦，给出几何下界
    int blocked=-1;
    int visited=0,checked=0;
    bool available() const {return outcome==Outcome::Improved;}
};

// 可选附加约束供工程层核对既有材料站、预紧量等，只在几何上更优时调用。
using Accept=std::function<bool(const Knots&)>;
namespace Planning {
struct Basis {
    Vec forward,side,up;
    explicit Basis(const Vec& delta) {
        forward=normalized(delta);
        side=normalized(cross(std::abs(forward[2])<.8 ? Vec{0.,0.,1.}:Vec{0.,1.,0.},forward));
        up=cross(forward,side);
    }
    Vec offset(double along,double y,double z) const {
        return plus(scale(forward,along),plus(scale(side,y),scale(up,z)));
    }
};
struct QueueItem {
    double f,g;
    int id;
    bool operator<(const QueueItem& other) const {
        if (f!=other.f) return f>other.f;
        if (g!=other.g) return g<other.g;
        return id>other.id;
    }
};
struct Planner {
    const Definition& base;
    const Space& world;
    Limits limits;
    const std::atomic_bool* stop;
    const Accept& accept;
    Proposal out;
    bool unchanged=false;
    Knots required;
    double radius=0.,requiredLength=0.,best=CableClearance::infinity;
    int queries=0;
    bool stopped() const {return stop && stop->load(std::memory_order_relaxed);}
    bool exhausted() const {return stopped() || queries>=1800000 || out.checked>=640;}
    bool open(const Vec& a,const Vec& b,double d) {
        ++queries;
        return !world.blocked(a,b,d);
    }
    // 每段建立以两锚点为轴的三维搜索格，起终点均为精确格点。
    // 邻接边按整个线段检查，斜向穿过薄板或跨角都不允许。
    Points path(const Vec& start,const Vec& goal,double d,int divisions,int margin) {
        const double length=gap(start,goal);
        if (length<=1.e-6) return {};
        if (open(start,goal,d)) return {start,goal};
        const Basis basis(sub(goal,start));
        const double h=length/divisions;
        const int width=2*margin+1,plane=width*width,total=(divisions+2*margin+1)*plane;
        const int first=margin*plane+margin*width+margin,last=first+divisions*plane;
        auto at=[&](int id) {
            if (id==first) return start;
            if (id==last) return goal;
            return plus(start,basis.offset((id/plane-margin)*h,(id/width%width-margin)*h,(id%width-margin)*h));
        };
        struct Node {double cost=CableClearance::infinity;int parent=-1;bool closed=false;};
        std::vector<Node> cells(size_t(total),Node{});
        std::priority_queue<QueueItem> queue;
        cells[first].cost=0.;
        queue.push({length,0.,first});
        const int budget=queries+235000;
        int found=-1;
        while (!queue.empty() && !exhausted() && queries<budget) {
            const auto top=queue.top();queue.pop();
            auto& c=cells[top.id];
            if (c.closed || top.g!=c.cost) continue;
            c.closed=true;++out.visited;
            const Vec p=at(top.id);
            if (top.id==last || open(p,goal,d)) {found=top.id;break;}
            const Vec tangent=c.parent<0?Vec{}:normalized(sub(p,at(c.parent)));
            const int x=top.id/plane,y=top.id/width%width,z=top.id%width;
            for (int dx=-1;dx<=1;++dx) for (int dy=-1;dy<=1;++dy) for (int dz=-1;dz<=1;++dz) {
                if (x+dx<0 || x+dx>=total/plane || y+dy<0 || y+dy>=width || z+dz<0 || z+dz>=width) continue;
                const int next=top.id+dx*plane+dy*width+dz;
                auto& n=cells[next];
                if (n.closed) continue;
                const Vec q=at(next);
                const double step=gap(p,q);
                const double turn=c.parent<0?0.:1.-CablePathDetail::bound(dot(tangent,normalized(sub(q,p))),-1.,1.);
                const double g=top.g+step+turn*h*(limits.smooth?1.8:.35);
                if (g>=n.cost || !open(p,q,d)) continue;
                n.cost=g;n.parent=top.id;
                queue.push({g+gap(q,goal),g,next});
            }
        }
        if (found<0) return {};
        Points path;
        if (found!=last) path.push_back(goal);
        for (int i=found;i!=-1;i=cells[i].parent) path.push_back(at(i));
        std::reverse(path.begin(),path.end());
        // 双向直视简化中的正向一遍。只在有足够整段净距时跨过中间点。
        Points result{start};
        for (size_t i=0;i+1<path.size();) {
            size_t j=path.size()-1;
            while (j>i+1 && !open(path[i],path[j],d)) --j;
            result.push_back(path[j]);i=j;
        }
        return result;
    }

    double metric(const Review& r) const {
        // 两种偏好均先检查硬约束。平缓优先使用相同无量纲权重，缩放模型不改变排序。
        const double baseLength=std::max(requiredLength,1.e-9);
        return r.bend.lengthMm/baseLength+
               (limits.smooth?.18*baseLength*r.bend.maxCurvature:0.);
    }
    bool consider(const Knots& k) {
        if (exhausted() || !validKnots(k)) return false;
        ++out.checked;
        Definition test=base;
        auto& path=test.path;
        path.frame.arch=false;
        path.waypoints.clear();
        for (std::size_t j=1;j+1<k.size();++j) {
            const auto& node=k[j];
            const auto& p=node.p;
            const int id=node.source<0?-1:base.path.waypoints[node.source].id;
            path.waypoints.push_back({V3{p[0],p[1],p[2]},node.fixed,id});
        }
        const auto review=inspect(test,&world,true);
        if (!review.passes(limits)) return false;
        const double score=metric(review);
        if (score>=best-1.e-8 || (accept && !accept(k))) return false;
        out.result=review;
        out.points=k;
        out.path=std::move(path);
        best=score;
        unchanged=false;
        return true;
    }
    void addVariations(const Knots& raw) {
        if (exhausted()) return;
        consider(raw);
        if (raw.size()<=2) return;
        for (double q:{.12,.25,.42}) {
            Knots rounded{raw.front()},relaxed{raw.front()};
            for (size_t j=1;j+1<raw.size();++j) {
                const auto& v=raw[j];
                if (pinned(v)) {
                    rounded.push_back(v);relaxed.push_back(v);continue;
                }
                const Vec& a=raw[j-1].p;const Vec& b=raw[j+1].p;
                const double s=std::min(gap(v.p,a),gap(v.p,b))*q;
                const Vec left=mix(v.p,a,s/gap(v.p,a)),right=mix(v.p,b,s/gap(v.p,b));
                rounded.push_back(freePoint(left));rounded.push_back(freePoint(right));
                relaxed.push_back(freePoint(mix(left,right,.5)));
            }
            rounded.push_back(raw.back());relaxed.push_back(raw.back());
            consider(rounded);consider(relaxed);
        }
    }
    bool pinned(const Knot& k) const {
        if (k.attached()) return true;
        if (limits.keepVia)
            for (const auto& n:required) if (k.p==n.p) return true;
        return false;
    }
    // 对单跨增加可复核的宽弧候选。厚障碍、狭槽和折线路径再交给三维格搜索。
    void arcs() {
        if (required.size()!=2 || world.empty()) return;
        const auto& a=required.front();const auto& b=required.back();
        const Basis frame(sub(b.p,a.p));
        for (int j=0;j<12 && !exhausted();++j) {
            const double angle=6.283185307179586*double(j)/12.;
            const Vec lift=frame.offset(0.,std::cos(angle),std::sin(angle));
            for (const double portion:{.33,.20,.5}) {
                auto raised=[&](double u,double h){return plus(mix(a.p,b.p,u),scale(lift,h));};
                auto clear=[&](double h) {
                    const auto p=raised(portion,h),q=raised(1.-portion,h);
                    return open(a.p,p,radius+limits.gapMm) && open(q,b.p,radius+limits.gapMm) &&
                           (portion==.5 || open(p,q,radius+limits.gapMm));
                };
                double lo=0.,hi=std::max({requiredLength*.025, radius*.5,1.e-4});
                while (hi<requiredLength*1.6 && !clear(hi) && !stopped()) {lo=hi;hi*=1.45;}
                if (hi>requiredLength*1.6 || !clear(hi)) continue;
                for (int k=0;k<9;++k) {
                    const auto mid=(lo+hi)*.5;
                    if (clear(mid)) hi=mid;
                    else lo=mid;
                }
                for (double extra:{.002,.027,.07}) {
                    if (stopped()) return;
                    const double height=hi+extra*requiredLength;
                    Knots v{a,freePoint(raised(portion,height))};
                    if (portion!=.5) v.push_back(freePoint(raised(1.-portion,height)));
                    v.push_back(b);consider(v);
                }
            }
        }
    }

    void shorten() {
        if (out.points.size()<=2 || out.path.frame.arch) return;
        auto k=out.points;
        for (size_t i=1;i+1<k.size() && !exhausted();) {
            if (pinned(k[i])) {++i;continue;}
            auto reduced=k;reduced.erase(reduced.begin()+i);
            if (consider(reduced)) k=std::move(reduced);
            else ++i;
        }
        // 局部收紧时始终从已通过的完整候选出发，每次重新检查离散后弯曲与净距。
        for (double f:{.5,.25,.125,.0625,.03125,.015625,.0078125,.00390625,.001953125}) {
            if (exhausted()) break;
            auto scaled=k;
            for (size_t i=1;i+1<k.size();++i)
                if (!pinned(k[i])) scaled[i].p=mix(k[i].p,mix(k[i-1].p,k[i+1].p,.5),f);
            if (consider(scaled)) k=std::move(scaled);
            for (size_t j=1;j+1<k.size() && !exhausted();++j) {
                if (pinned(k[j])) continue;
                auto next=k;next[j].p=mix(k[j].p,mix(k[j-1].p,k[j+1].p,.5),f);
                if (consider(next)) k=std::move(next);
            }
        }
    }


    Outcome solve() {
        if (!limitsValid(limits)) return Outcome::Limits;
        if (!world.ready()) return Outcome::Obstacles;
        const auto c=controls(base.path);
        if (!validKnots(c)) return Outcome::Points;
        out.initial=inspect(base,&world);
        radius=base.radiusMm;
        if (!std::isfinite(radius) || radius<=0.) return Outcome::Section;
        for (size_t i=0;i<c.size();++i) {
            if (i && i+1<c.size() && !c[i].attached() && !limits.keepVia) continue;
            if (stopped()) return Outcome::Cancelled;
            if (!world.empty()) {
                const auto& p=c[i].p;
                const auto h=world.nearest(p,p);
                if (h.distance<radius+limits.gapMm || world.inside(p)) {
                    out.blocked=int(i);
                    return Outcome::Blocked;
                }
            }
            if (!required.empty()) {
                const double d=gap(c[i].p,required.back().p);
                if (d<=1.e-6) return Outcome::Coincident;
                requiredLength+=d;
            }
            required.push_back(c[i]);
        }
        out.requiredLengthMm=requiredLength;
        if (limits.maximumLengthMm>0. && requiredLength>limits.maximumLengthMm) return Outcome::Length;
        if (out.initial.passes(limits)) {
            best=metric(out.initial);
            unchanged=true;
            out.path=base.path;
            out.points=c;
            out.result=out.initial;
        }
        consider(required);
        if (best>1.+1.e-8 && !stopped()) {
            const double clearance=radius+limits.gapMm;
            if (!world.empty()) {
                // 先寻找可行通道，再改变格距和安全余量。安全余量只用于生成路径，不放宽验收阈值。
                for (int pass=0;pass<5 && !exhausted();++pass) {
                    const int n[]={24,32,18,46,28};
                    const int margin[]={14,17,26,23,30};
                    const double f[]={.025,.008,.05,0.,.018};
                    Knots raw{required.front()};
                    for (size_t i=1;i<required.size();++i) {
                        const auto& a=required[i-1];const auto& b=required[i];
                        double d=clearance+gap(a.p,b.p)*f[pass];
                        d=std::min({d,world.nearest(a.p,a.p).distance-1.e-6,world.nearest(b.p,b.p).distance-1.e-6});
                        auto pathNodes=path(a.p,b.p,std::max(clearance-1.e-9,d),n[pass],margin[pass]);
                        if (pathNodes.size()<2) {raw.clear();break;}
                        for (size_t z=1;z+1<pathNodes.size();++z) raw.push_back(freePoint(pathNodes[z]));
                        raw.push_back(b);
                    }
                    if (!raw.empty()) addVariations(raw);
                }
                arcs();
            }
            shorten();
        }
        if (out.points.empty()) return Outcome::NoPath;
        return unchanged?Outcome::Same:Outcome::Improved;
    }
};
} // namespace Planning

inline Proposal optimize(const Definition& line,const Space& space,const Limits& limits,
                         const std::atomic_bool* stop=nullptr,const Accept& accept={}) {
    Planning::Planner p{line,space,limits,stop,accept};
    p.out.outcome=p.solve();
    if (p.stopped()) p.out.outcome=Outcome::Cancelled;
    if (!p.out.available()) {
        p.out.path=CablePath{};
        p.out.points.clear();
    }
    return std::move(p.out);
}

} // namespace CableRoute
} // namespace fea
} // namespace motion
