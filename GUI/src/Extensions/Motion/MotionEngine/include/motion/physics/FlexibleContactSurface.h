#pragma once

#include "motion/physics/FlexibleContact.h"
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

namespace motion {
namespace flex_contact {
namespace detail {

using Vec = Eigen::Vector3d;
using Tri = std::array<int,3>;

// 查询特征记录材料权重。最近特征可以是顶点、棱或面内点。
struct Weights {
    Tri row = {{0,0,0}};
    Vec w = Vec(1.,0.,0.);
    int size = 1;
    static Weights vertex(int i) {
        Weights p;
        p.row[0]=i;
        return p;
    }
    static Weights face(const Tri& t,double v,double w) {
        Weights p;
        p.size=3; p.row=t; p.w=Vec(1.-v-w,v,w);
        return p;
    }
    static Weights edge(int i,int j,double v) {
        Weights p;
        p.size=2; p.row={{i,j,0}}; p.w=Vec(1.-v,v,0.);
        return p;
    }
    Vec point(const std::vector<Vec>& x) const {
        Vec v=Vec::Zero();
        for (int k=0;k<size;++k) v+=w[k]*x[row[k]];
        return v;
    }
};

struct Hit {
    Weights material;
    Vec normal = Vec::Zero(); // 外法向，目标局部系
    double distance_mm = 0.;  // 内部为负
};

struct Box {
    Vec lo=Vec::Constant(std::numeric_limits<double>::max());
    Vec hi=-lo;
    void fit(const Vec& p) { lo=lo.cwiseMin(p); hi=hi.cwiseMax(p); }
    double distance2(const Vec& p) const {
        return (lo-p).cwiseMax(p-hi).cwiseMax(0.).squaredNorm();
    }
    bool crosses(const Vec& p,const Vec& inv) const {
        const Vec a=(lo-p).cwiseProduct(inv), b=(hi-p).cwiseProduct(inv);
        return std::max(0.,a.cwiseMin(b).maxCoeff())<=a.cwiseMax(b).minCoeff();
    }
};

// 固定拓扑，形变时仅重算包围盒。几何全部在目标体局部系中，刚性运动不重建树。
class Tree {
    struct Cell {
        Box box;
        int begin=0,end=0,left=-1,right=-1;
    };
    struct Closest {
        double d2=std::numeric_limits<double>::max();
        int triangle=-1;
        Weights where;
    };
    std::vector<int> order;
    std::vector<Cell> cells;
    double eps_mm=0.;
    int shells=0;

    Vec faceNormal(int i) const {
        const Tri& t=faces[i];
        return (x[t[1]]-x[t[0]]).cross(x[t[2]]-x[t[0]]);
    }

    // 面来自四面体外皮或三角化实体。先校验边的邻接数，再按相邻面统一绕向。
    void orient() {
        using Edge=std::pair<int,int>;
        std::map<Edge,std::vector<Edge>> edges;
        for (int i=0;i<int(faces.size());++i) {
            for (int k=0;k<3;++k) {
                const int a=faces[i][k], b=faces[i][(k+1)%3];
                if (a==b || a<0 || a>=int(x.size()))
                    throw std::invalid_argument("接触面有重复或无效节点，请检查外表面编号。");
                edges[std::minmax(a,b)].emplace_back(i,a<b?1:-1);
            }
        }
        std::vector<std::vector<Edge>> adjacent(faces.size());
        for (auto& item:edges) {
            auto& e=item.second;
            if (e.size()!=2)
                throw std::invalid_argument("接触面存在开口或非流形边，请提供闭合实体的外表面。");
            int rel=-e[0].second*e[1].second;
            adjacent[e[0].first].emplace_back(e[1].first,rel);
            adjacent[e[1].first].emplace_back(e[0].first,rel);
        }
        std::vector<int> sign(faces.size(),0);
        for (int i=0;i<int(faces.size());++i) if (!sign[i]) {
            ++shells;
            std::vector<int> stack(1,i);
            sign[i]=1;
            double volume6=0.;
            const Vec origin=x[faces[i][0]];
            for (size_t j=0;j<stack.size();++j) {
                const int u=stack[j];
                volume6+=sign[u]*(x[faces[u][0]]-origin).dot(faceNormal(u));
                for (const auto& e:adjacent[u]) {
                    int v=e.first, d=sign[u]*e.second;
                    if (!sign[v]) { sign[v]=d; stack.push_back(v); }
                    else if (sign[v]!=d) throw std::invalid_argument("接触外表面的面方向不一致。");
                }
            }
            if (!std::isfinite(volume6) || std::abs(volume6)<=eps_mm*eps_mm*eps_mm)
                throw std::invalid_argument("接触外表面没有有效体积。");
            for (int j:stack) if ((sign[j]<0)!=(volume6<0.)) std::swap(faces[j][1],faces[j][2]);
        }
    }

    int split(int begin,int end) {
        const int index=int(cells.size());
        cells.emplace_back();
        cells[index].begin=begin; cells[index].end=end;
        if (end-begin>6) {
            Box b;
            auto center=[this](int i)->Vec {
                const Tri& t=faces[i];
                return (x[t[0]]+x[t[1]]+x[t[2]])/3.;
            };
            for (int k=begin;k<end;++k) b.fit(center(order[k]));
            int axis=0;
            (b.hi-b.lo).maxCoeff(&axis);
            const int mid=(begin+end)/2;
            std::nth_element(order.begin()+begin,order.begin()+mid,order.begin()+end,
                [&](int a,int b){return center(a)[axis]<center(b)[axis];});
            const int left=split(begin,mid), right=split(mid,end);
            cells[index].left=left; cells[index].right=right;
        }
        return index;
    }

    // 先投影至三角形内，落在外部时再比较三条有限边，避免把相邻面重复计力。
    Weights project(const Vec& p,const Tri& t) const {
        const Vec &a=x[t[0]], &b=x[t[1]], &c=x[t[2]];
        const Vec u=b-a, v=c-a, n=u.cross(v);
        const double n2=n.squaredNorm();
        double r=(p-a).cross(v).dot(n)/n2, s=u.cross(p-a).dot(n)/n2;
        if (r>0. && s>0. && r+s<1.) return Weights::face(t,r,s);
        Weights result;
        double best=std::numeric_limits<double>::max();
        for (int k=0;k<3;++k) {
            int i=t[k], j=t[(k+1)%3];
            const Vec edge=x[j]-x[i];
            double z=std::min(1.,std::max(0.,(p-x[i]).dot(edge)/edge.squaredNorm()));
            const double d=(p-x[i]-z*edge).squaredNorm();
            if (d<best) {
                result=z<=0.?Weights::vertex(i):(z>=1.?Weights::vertex(j):Weights::edge(i,j,z));
                best=d;
            }
        }
        return result;
    }

    void nearest(int index,const Vec& p,Closest& best) const {
        const Cell& cell=cells[index];
        if (cell.box.distance2(p)>best.d2) return;
        if (cell.left<0) {
            for (int j=cell.begin;j<cell.end;++j) {
                const int i=order[j];
                const auto w=project(p,faces[i]);
                const double d=(w.point(x)-p).squaredNorm();
                if (d<best.d2 || (d==best.d2 && i<best.triangle)) {
                    best.triangle=i; best.d2=d; best.where=w;
                }
            }
        } else {
            int a=cell.left,b=cell.right;
            if (cells[b].box.distance2(p)<cells[a].box.distance2(p)) std::swap(a,b);
            nearest(a,p,best);
            nearest(b,p,best);
        }
    }

    // 棱、角或含内腔的多层表面用奇偶性判内外。命中接缝则换一个方向，不能重复计交点。
    bool rays(int index,const Vec& p,const Vec& d,const Vec& inv,int& hits) const {
        const Cell& c=cells[index];
        if (!c.box.crosses(p,inv)) return true;
        if (c.left>=0) return rays(c.left,p,d,inv,hits) && rays(c.right,p,d,inv,hits);
        for (int j=c.begin;j<c.end;++j) {
            const Tri& f=faces[order[j]];
            const Vec e=x[f[1]]-x[f[0]], g=x[f[2]]-x[f[0]], h=d.cross(g);
            const double det=e.dot(h);
            if (std::abs(det)<1e-14*e.norm()*g.norm()) continue;
            const Vec a=p-x[f[0]], b=a.cross(e);
            if (b.dot(g)/det<=0.) continue;
            const double u=a.dot(h)/det,v=b.dot(d)/det;
            const double outside=std::min(std::min(u,v),1.-u-v);
            if (outside< -1e-12) continue;
            if (outside<1e-12) return false;
            ++hits;
        }
        return true;
    }

    bool inside(const Vec& p) const {
        for (int i=0;i<8;++i) {
            const Vec d(1.+.127*i,.537491-.317*i,.273719+.213*i*i);
            int hits=0;
            if (rays(0,p,d,d.cwiseInverse(),hits)) return (hits%2)!=0;
        }
        throw std::domain_error("接触内外侧判定不唯一，请检查重面和网格接缝。");
    }

  public:
    std::vector<Vec> x;
    std::vector<Tri> faces;
    std::vector<int> vertices;

    void build() {
        if (x.empty() || faces.empty()) throw std::invalid_argument("缺少有效的接触外表面。");
        Box b;
        for (const Vec& v:x) {
            if (!v.allFinite()) throw std::invalid_argument("接触节点坐标无效。");
            b.fit(v);
        }
        eps_mm=std::max((b.hi-b.lo).norm(),1.)*1e-12;
        orient();
        std::vector<bool> seen(x.size(),false);
        for (auto& t:faces) for (int k:t) if (!seen[k]) {
            vertices.push_back(k);
            seen[k]=true;
        }
        order.resize(faces.size());
        std::iota(order.begin(),order.end(),0);
        split(0,int(order.size()));
        refit();
    }

    void refit() {
        for (int k=int(cells.size())-1;k>=0;--k) {
            Cell& c=cells[k];
            c.box=Box();
            if (c.left>=0) {
                for (int child:{c.left,c.right}) {
                    c.box.fit(cells[child].box.lo);
                    c.box.fit(cells[child].box.hi);
                }
            } else {
                for (int i=c.begin;i<c.end;++i) {
                    const int j=order[i];
                    for (int r:faces[j]) c.box.fit(x[r]);
                    if (!(faceNormal(j).norm()>eps_mm*eps_mm))
                        throw std::invalid_argument("接触三角形退化，请检查网格质量和变形幅度。");
                }
            }
        }
    }

    const Box& box() const { return cells.front().box; }

    bool query(const Vec& p,double radius_mm,Hit& hit) const {
        if (box().distance2(p)>radius_mm*radius_mm) return false;
        Closest best;
        nearest(0,p,best);
        if (best.triangle<0) throw std::domain_error("接触点坐标或变形无效。");
        const double d=std::sqrt(best.d2);
        hit.material=best.where;
        if (d<eps_mm) {
            if (radius_mm<=0.) return false;
            hit.distance_mm=0.;
            hit.normal=faceNormal(best.triangle).normalized();
            if (shells>1 && inside(p+4.*eps_mm*hit.normal)) hit.normal=-hit.normal;
            return true;
        }
        const Vec gap=p-best.where.point(x);
        const bool inner=shells==1 && best.where.size==3
            ? gap.dot(faceNormal(best.triangle))<0. : inside(p);
        hit.distance_mm=inner?-d:d;
        if (hit.distance_mm>=radius_mm) return false;
        hit.normal=gap/hit.distance_mm;
        return true;
    }
};

} // namespace detail
} // namespace flex_contact
} // namespace motion
