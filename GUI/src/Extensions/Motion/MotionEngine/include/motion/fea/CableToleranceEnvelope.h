#pragma once
#include "motion/fea/CableClearance.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <unordered_map>

namespace motion {
namespace fea {
namespace CableToleranceEnvelope {

using Vec=CableClearance::Vec;
using Path=std::vector<Vec>;
using Face=std::array<int,3>;

enum class Status { Invalid, Limit, Cancelled, Precision, Ready };
struct Result {
    Status status=Status::Invalid;
    double cellMm=0.,nominalMm3=0.,volumeMm3=0.;
    std::vector<Vec> pointsMm;
    std::vector<Face> triangles;
    bool complete() const {return status==Status::Ready;}
};

namespace detail {
using namespace CableClearance::detail;
using Index=std::array<int,3>;
constexpr int cells=8;
constexpr int width=cells+1;
constexpr int fieldSize=width*width*width;
using Field=std::array<double,fieldSize>;
struct Span {
    Vec a,delta;
    double inverseSquare;
    bool nominal;
    double squared(const Vec& p) const {
        const Vec r=sub(p,a);
        const double u=fraction(dot(r,delta)*inverseSquare);
        Vec q{};
        for (int i=0;i<3;++i) q[i]=r[i]-u*delta[i];
        return dot(q,q);
    }
};
struct Corner {
    Vec point;
    double value;
    int mask;
};

// 折线按近邻分块。跨块的同一格点仍以原线段求距，不用分块截断后的端点。
struct Grid {
    std::map<Index,std::vector<int>> blocks;
    std::vector<Span> spans;
    std::size_t visits=0;
    bool add(const Vec& a,const Vec& b,double pad,bool nominal) {
        const auto d=sub(b,a);
        const auto length2=dot(d,d);
        if (!(length2>1.e-20)) return false;
        const int id=int(spans.size());
        spans.push_back({a,d,1./length2,nominal});
        const double extent=std::max({std::abs(d[0]),std::abs(d[1]),std::abs(d[2])});
        const int pieces=std::max(1,int(std::ceil(extent/cells)));
        if (pieces>16384) return false;
        auto first=a;
        for (int j=1;j<=pieces;++j) {
            const auto last=mix(a,b,double(j)/pieces);
            Index lo{},hi{};
            for (int i=0;i<3;++i) {
                lo[i]=int(std::floor((std::min(first[i],last[i])-pad)/cells));
                hi[i]=int(std::floor((std::max(first[i],last[i])+pad)/cells));
            }
            for (int z=lo[2];z<=hi[2];++z)
                for (int y=lo[1];y<=hi[1];++y)
                    for (int x=lo[0];x<=hi[0];++x) {
                        auto& ids=blocks[{x,y,z}];
                        if (ids.empty() || ids.back()!=id) {
                            ids.push_back(id);
                            if (++visits>160000 || blocks.size()>16000) return false;
                        }
                    }
            first=last;
        }
        return true;
    }
};

class Skin {
    using Key=std::uint64_t;
    struct Hit {Vec p; Key edge;};
    Result& out;
    std::unordered_map<Key,int> vertices;
    double volume6=0.;
    bool store;
    // 六个四面体共用正向体对角线。每条边由下端格点和增量掩码唯一标识。
    static Hit cut(const Corner& a,const Corner& b) {
        const bool ascending=a.mask<b.mask;
        const Corner& from=ascending?a:b;
        const Corner& to=ascending?b:a;
        const auto& p=from.point;
        const Key address=(Key(p[0])<<40)|(Key(p[1])<<20)|Key(p[2]);
        return {mix(p,to.point,from.value/(from.value-to.value)),
                (address<<3)|Key(from.mask^to.mask)};
    }
    int index(const Hit& a) {
        const auto v=vertices.emplace(a.edge,int(out.pointsMm.size()));
        if (v.second) out.pointsMm.push_back(a.p);
        return v.first->second;
    }
    bool emitTriangle(const Hit& a,const Hit& b,const Hit& c,const Vec& outward) {
        const auto n=cross(sub(b.p,a.p),sub(c.p,a.p));
        const auto sense=dot(n,outward);
        if (sense==0.) return false;
        volume6+=(sense>0.?1.:-1.)*dot(a.p,n);
        if (store) {
            const int i=index(a),j=index(b),k=index(c);
            out.triangles.push_back(sense>0.?Face{i,j,k}:Face{i,k,j});
        }
        return true;
    }
    bool tetra(const Corner* corner,const int* order) {
        const Corner* inside[4];const Corner* outside[4];
        int n=0,m=0;
        for (int i=0;i<4;++i) {
            const auto* v=corner+order[i];
            if (v->value<0.) inside[n++]=v;else outside[m++]=v;
        }
        if (!n || !m) return true;
        const auto direction=sub(outside[0]->point,inside[0]->point);
        const auto first=cut(*inside[0],*outside[0]);
        if (n==1) return emitTriangle(first,cut(*inside[0],*outside[1]),cut(*inside[0],*outside[2]),direction);
        if (m==1) return emitTriangle(first,cut(*inside[1],*outside[0]),cut(*inside[2],*outside[0]),direction);
        const auto b=cut(*inside[0],*outside[1]),c=cut(*inside[1],*outside[0]);
        return emitTriangle(first,b,c,direction) &&
               emitTriangle(b,cut(*inside[1],*outside[1]),c,direction);
    }
public:
    Skin(Result& output,bool keep):out(output),store(keep) {}
    double volume(double h) const {return volume6*(h*h*h/6.);}
    bool block(const Index& origin,const Field& f) {
        const int order[6][4]={{0,1,3,7},{0,1,5,7},{0,2,3,7},{0,2,6,7},{0,4,5,7},{0,4,6,7}};
        const int offset[8]={0,1,width,width+1,width*width,width*width+1,width*(width+1),width*(width+1)+1};
        for (int z=0;z<cells;++z)
            for (int y=0;y<cells;++y)
                for (int x=0;x<cells;++x) {
                    const auto start=x+width*(y+width*z);
                    int mask=0;
                    for (int i=0;i<8;++i) if (f[start+offset[i]]<0.) mask|=1<<i;
                    if (!mask || mask==255) continue;
                    Corner corners[8];
                    for (int i=0;i<8;++i) {
                        const Vec p={{double(origin[0]+x+(i&1)), double(origin[1]+y+((i>>1)&1)),
                                      double(origin[2]+z+((i>>2)&1))}};
                        corners[i]={p,f[start+offset[i]],i};
                    }
                    for (const auto& ids:order) if (!tetra(corners,ids)) return false;
                }
        return true;
    }
};
} // namespace detail

// 第一条路径是标称静平衡形状，其余是同一设计的独立偏差样本。均为 mm。
// 仅在同一条折线的相邻节点之间求距，偏差组合之间没有运动或插值。
inline Result build(const std::vector<Path>& states,double radiusMm,double cellMm=0.,
                    const std::atomic_bool* stop=nullptr) {
    using namespace detail;
    const auto failed=[](Status s) {Result r;r.status=s;return r;};
    const auto cancelled=[&] {return stop && stop->load(std::memory_order_relaxed);};
    if (cancelled()) return failed(Status::Cancelled);
    if (states.empty() || states.size()>9 || !(radiusMm>1.e-9) || radiusMm>1.e9 ||
        !std::isfinite(radiusMm) || !std::isfinite(cellMm)) return {};
    if (cellMm==0.) cellMm=radiusMm/5.;
    if (!(cellMm>0.) || cellMm>radiusMm*.5) return {};
    const double radius=radiusMm/cellMm;
    if (radius>32.) return failed(Status::Limit);
    Vec low={{1.e12,1.e12,1.e12}},high={{-1.e12,-1.e12,-1.e12}};
    for (const auto& path:states) {
        if (path.size()<2 || path.size()>65 || path.size()!=states.front().size()) return {};
        for (const auto& p:path) for (int j=0;j<3;++j) {
            if (!std::isfinite(p[j]) || std::abs(p[j])>1.e12) return {};
            low[j]=std::min(low[j],p[j]);
            high[j]=std::max(high[j],p[j]);
        }
    }
    // 以标称形状为网格基准，偏差只能扩展整格。避免只改公差就改变标称体积。
    Vec reference=states.front().front(),anchor{};
    for (const auto& p:states.front())
        for (int i=0;i<3;++i) reference[i]=std::min(reference[i],p[i]);
    for (int i=0;i<3;++i) {
        const double extend=std::ceil((reference[i]-low[i])/cellMm);
        anchor[i]=reference[i]-(extend+std::ceil(radius)+4.)*cellMm;
        if ((high[i]-low[i])/cellMm>1000000.) return failed(Status::Limit);
        if (std::max(std::abs(high[i]),std::abs(low[i]))>1.e10*cellMm) return failed(Status::Precision);
    }
    Grid grid;
    for (size_t j=0;j<states.size();++j) {
        Vec prev{};
        for (size_t k=0;k<states[j].size();++k) {
            if (cancelled()) return failed(Status::Cancelled);
            Vec p=sub(states[j][k],anchor);
            for (double& v:p) v/=cellMm;
            if (k>0) {
                if (norm(sub(prev,p))<=1.e-10) return {};
                if (!grid.add(prev,p,radius+3.,j==0)) return failed(Status::Limit);
            }
            prev=p;
        }
    }
    Result r;
    Skin nominal(r,false),all(r,true);
    // 归一化后格边为 1。固定单元内任一点的最近线点，四面体顶点对该点的
    // 平方距离线性插值比真值至多多出三轴坐标方差之和 3/4。外移等值面
    // 补偿该项。门限附近统一归到内部，避免截面穿过格点造成退化面。
    const double iso=radius*radius+.75;
    const double band=.002*radius;
    const auto field=[&](double d) {return std::abs(d-iso)<=band?-band:d-iso;};
    for (const auto& entry:grid.blocks) {
        if (cancelled()) return failed(Status::Cancelled);
        const auto& block=entry.first;
        Index origin{{block[0]*cells,block[1]*cells,block[2]*cells}};
        Field baseline,total;
        int n=0;
        for (int z=0;z<width;++z) for (int y=0;y<width;++y) for (int x=0;x<width;++x) {
            const Vec point{{double(origin[0]+x),double(origin[1]+y),double(origin[2]+z)}};
            double base=1.e24,closest=1.e24;
            for (const int id:entry.second) {
                const auto& s=grid.spans[id];
                const double square=s.squared(point);
                if (s.nominal) base=std::min(base,square);
                closest=std::min(closest,square);
            }
            baseline[n]=field(base);total[n]=field(closest);
            ++n;
        }
        if (states.size()>1 && !nominal.block(origin,baseline)) return failed(Status::Precision);
        if (!all.block(origin,total)) return failed(Status::Precision);
        if (r.triangles.size()>480000) return failed(Status::Limit);
    }
    if (cancelled()) return failed(Status::Cancelled);
    r.cellMm=cellMm;
    r.volumeMm3=all.volume(cellMm);
    r.nominalMm3=states.size()==1?r.volumeMm3:nominal.volume(cellMm);
    if (!(r.nominalMm3>0.) || !(r.volumeMm3>=r.nominalMm3*(1.-1.e-10)) || r.triangles.empty())
        return failed(Status::Precision);
    for (auto& p:r.pointsMm) for (int i=0;i<3;++i) p[i]=anchor[i]+p[i]*cellMm;
    r.status=Status::Ready;
    return r;
}
} // namespace CableToleranceEnvelope
} // namespace fea
} // namespace motion
