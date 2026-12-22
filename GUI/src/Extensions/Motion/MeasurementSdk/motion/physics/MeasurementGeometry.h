// 有限点、折线和面片的最近点查询。长度为 mm，旋转采用归一化四元数。
// 点用三个重复顶点表示，线段重复末点。对于 CAD 曲面，距离对应上游按弦高生成的网格。
#pragma once
#include "motion/core/Quaternion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace motion {
namespace measure {
using Vector = MotionVector<>;
using Orientation = MotionQuaternion<>;
using Triangle = std::array<Vector, 3>;

// 最近点包含修剪边界。退化面片只保留有效棱边，不会将面外投影当成最近点。
inline Vector closestOnTriangle(const Triangle& tri, const Vector& p) {
    const auto n = Vcross(tri[1] - tri[0], tri[2] - tri[0]);
    const double n2 = n.Dot(n);
    Vector best = tri[0];
    bool inside = n2 > 0;
    for (size_t i = 0; i < 3; ++i) {
        const auto delta = p - tri[i];
        const auto e = tri[(i + 1) % 3] - tri[i];
        if (Vcross(e, delta).Dot(n) < 0) inside = false;
        if (e.Dot(e) > 0) {
            const auto foot = tri[i] + e * std::max(0., std::min(1., delta.Dot(e) / e.Dot(e)));
            if ((p - foot).Length2() < (p - best).Length2()) best = foot;
        }
    }
    return inside ? p - n * ((p - tri[0]).Dot(n) / n2) : best;
}

struct NearestPair {
    Vector a_mm{0,0,0}, b_mm{0,0,0};
    double squared_mm2=std::numeric_limits<double>::infinity();
    void visit(const Vector& a,const Vector& b) {
        const double test=(a-b).Length2();
        if (test<squared_mm2) {squared_mm2=test;a_mm=a;b_mm=b;}
    }
    double distance_mm() const {
        if (!std::isfinite(squared_mm2)) throw std::domain_error("invalid nearest features");
        return std::sqrt(squared_mm2);
    }
};

inline NearestPair nearestOnSurface(const std::vector<Triangle>& triangles_mm,const Vector& p_mm) {
    if (triangles_mm.empty()) throw std::invalid_argument("empty measurement surface");
    NearestPair best;
    for(const auto& tri:triangles_mm) best.visit(p_mm,closestOnTriangle(tri,p_mm));
    return best;
}

inline double surfaceDistance(const std::vector<Triangle>& triangles_mm, const Vector& p_mm) {
    return nearestOnSurface(triangles_mm,p_mm).distance_mm();
}

namespace proximity {
inline double clamp01(double t) {return std::max(0.,std::min(1.,t));}
inline void edgePair(const Vector& a,const Vector& b,const Vector& c,const Vector& d,NearestPair& best) {
    const auto u=b-a,v=d-c,w=a-c;
    const double A=u.Dot(u),B=u.Dot(v),C=v.Dot(v),D=u.Dot(w),E=v.Dot(w);
    if(A==0 || C==0) return; // 退化边的端点在顶点对面阶段已检查
    const auto n=Vcross(u,v);
    const double det=n.Length2();
    double s=0;
    if(det>0) s=clamp01(Vcross(v,w).Dot(n)/det);
    double t=(B*s+E)/C;
    if(t<0) {t=0;s=clamp01(-D/A);}
    else if(t>1) {t=1;s=clamp01((B-D)/A);}
    best.visit(a+s*u,c+t*v);
}
// 边可能直接穿过三角形内部而不与任何一条棱相交。
inline bool pierces(const Vector& a,const Vector& b,const Triangle& face,NearestPair& best) {
    const auto n=Vcross(face[1]-face[0],face[2]-face[0]);
    const double x=(a-face[0]).Dot(n),y=(b-face[0]).Dot(n);
    if(x==y || (x>0 && y>0) || (x<0 && y<0)) return false;
    const auto p=a+(b-a)*(x/(x-y));
    for(size_t i=0;i<3;++i)
        if(Vcross(face[(i+1)%3]-face[i],p-face[i]).Dot(n)<0) return false;
    best.visit(p,p);
    return true;
}
inline void compare(const Triangle& a,const Triangle& b,NearestPair& best) {
    for(size_t i=0;i<3;++i) {
        if(pierces(a[i],a[(i+1)%3],b,best) || pierces(b[i],b[(i+1)%3],a,best)) return;
        best.visit(a[i],closestOnTriangle(b,a[i]));
        best.visit(closestOnTriangle(a,b[i]),b[i]);
        for(size_t j=0;j<3;++j) edgePair(a[i],a[(i+1)%3],b[j],b[(j+1)%3],best);
        if(best.squared_mm2==0) return;
    }
}
struct Box {
    std::array<double,3> lo,hi;
    Box() {lo.fill(std::numeric_limits<double>::infinity());hi.fill(-std::numeric_limits<double>::infinity());}
    void add(const Vector& p) {
        for(int i=0;i<3;++i) {
            if(!std::isfinite(p[i])) throw std::invalid_argument("non-finite feature coordinate");
            lo[i]=std::min(lo[i],p[i]);hi[i]=std::max(hi[i],p[i]);
        }
    }
    double distance2(const Box& b) const {
        double d2=0;
        for(int i=0;i<3;++i) {
            const double gap=std::max(0.,std::max(lo[i]-b.hi[i],b.lo[i]-hi[i]));
            d2+=gap*gap;
        }
        return d2;
    }
};
} // namespace proximity

// 构建阶段只在局部坐标中建立包围盒树。查询时只变换被访问的节点，不复制整张网格。
class FeatureGeometry {
  public:
    explicit FeatureGeometry(std::vector<Triangle> triangles_mm) : faces(std::move(triangles_mm)) {
        if(faces.empty()) throw std::invalid_argument("empty finite feature");
        build(0,faces.size());
    }
    // 把本几何从 A 坐标系变换到 B，两个最近点均以 B 表示，方便生成测量辅助线。
    NearestPair nearest(const FeatureGeometry& b,const Vector& offset_mm,const Orientation& rotation) const {
        NearestPair best;
        query(0,b,0,offset_mm,rotation,best);
        return best;
    }
  private:
    struct Node {
        size_t start,end,left=0,right=0;
        proximity::Box box;
        bool leaf() const {return left==0;}
    };
    std::vector<Triangle> faces;
    std::vector<Node> nodes;
    size_t build(size_t start,size_t end) {
        const size_t index=nodes.size();
        Node node{start,end};
        for(size_t i=start;i<end;++i) for(const auto& p:faces[i]) node.box.add(p);
        nodes.push_back(node);
        if(end-start>6) {
            int axis=0;
            for(int i=1;i<3;++i) if(node.box.hi[i]-node.box.lo[i]>node.box.hi[axis]-node.box.lo[axis]) axis=i;
            size_t middle=start+(end-start)/2;
            auto center=[axis](const Triangle& t){return t[0][axis]+t[1][axis]+t[2][axis];};
            std::nth_element(faces.begin()+start,faces.begin()+middle,faces.begin()+end,
                             [&](const Triangle& a,const Triangle& b){return center(a)<center(b);});
            const size_t left=build(start,middle),right=build(middle,end);
            nodes[index].left=left;nodes[index].right=right;
        }
        return index;
    }
    void query(size_t ia,const FeatureGeometry& b,size_t ib,const Vector& t,const Orientation& q,NearestPair& best) const {
        if(best.squared_mm2==0) return;
        const auto& aNode=nodes[ia];
        const auto& bNode=b.nodes[ib];
        if(std::isfinite(best.squared_mm2)) {
            proximity::Box box;
            for(int mask=0;mask<8;++mask) {
                const auto& r=aNode.box;
                Vector corner((mask&1?r.hi:r.lo)[0],(mask&2?r.hi:r.lo)[1],(mask&4?r.hi:r.lo)[2]);
                box.add(q.Rotate(corner)+t);
            }
            if(box.distance2(bNode.box)>best.squared_mm2) return;
        }
        if(aNode.leaf() && bNode.leaf()) {
            for(size_t i=aNode.start;i<aNode.end;++i) {
                auto tri=faces[i];
                for(auto& p:tri) p=q.Rotate(p)+t;
                for(size_t j=bNode.start;j<bNode.end;++j) {
                    proximity::compare(tri,b.faces[j],best);
                    if(best.squared_mm2==0) return;
                }
            }
        } else if(bNode.leaf() || (!aNode.leaf() && aNode.end-aNode.start>=bNode.end-bNode.start)) {
            query(aNode.left,b,ib,t,q,best);query(aNode.right,b,ib,t,q,best);
        } else {
            query(ia,b,bNode.left,t,q,best);query(ia,b,bNode.right,t,q,best);
        }
    }
};
} // namespace measure
} // namespace motion
