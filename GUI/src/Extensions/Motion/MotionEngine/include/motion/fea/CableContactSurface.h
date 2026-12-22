#pragma once

#include "motion/core/Vector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace motion {
namespace fea {

// 在刚体质心坐标系中查询自由节点球与表面的接触。局部包围盒树由同一运动体的线缆共享。
// 每个局部距离极小值产生一个接触。三角形公共边、公共顶点不能让平板反力加倍。
class CableContactSurface {
    using V = motion::MotionVector<>;
    struct Face {
        std::array<int, 3> v;
        V normal;
    };
    struct Box {
        V lo, hi;
        int begin = 0, end = 0;
        int left = -1, right = -1;

        double distance2(const V& p) const {
            double s = 0.;
            for (int k = 0; k < 3; ++k) {
                const double d = p[k] - std::max(lo[k], std::min(p[k], hi[k]));
                s += d*d;
            }
            return s;
        }
    };
    std::vector<V> points;
    std::vector<Face> faces;
    std::vector<Box> tree;

    int build(int begin, int end)
    {
        const int here = static_cast<int>(tree.size());
        const auto& first = points[faces[begin].v[0]];
        Box box{first, first, begin, end};
        for (int i = begin; i < end; ++i)
            for (auto j : faces[i].v)
                for (int k = 0; k < 3; ++k) {
                    box.lo[k] = std::min(box.lo[k], points[j][k]);
                    box.hi[k] = std::max(box.hi[k], points[j][k]);
                }
        tree.emplace_back();
        if (end - begin > 8) {
            const auto span = box.hi - box.lo;
            int axis = span[0] > span[1] ? 0 : 1;
            if (span[2] > span[axis]) axis = 2;
            const int mid = begin + (end - begin)/2;
            auto center = [&](const Face& f) {
                return points[f.v[0]][axis] + points[f.v[1]][axis] + points[f.v[2]][axis];
            };
            std::nth_element(faces.begin()+begin, faces.begin()+mid, faces.begin()+end,
                             [&](const Face& a, const Face& b){ return center(a) < center(b); });
            box.left = build(begin, mid);
            box.right = build(mid, end);
        }
        tree[here] = box;
        return here;
    }

    V closest(const V& p, const Face& f) const
    {
        const auto& a = points[f.v[0]];
        const auto onPlane = p - f.normal * f.normal.Dot(p-a);
        V best = a;
        double minD2 = (p - a).Length2();
        bool inside = true;
        for (int k = 0; k < 3; ++k) {
            const V& start = points[f.v[k]];
            const auto edge = points[f.v[(k+1)%3]] - start;
            if (Vcross(edge, onPlane-start).Dot(f.normal) < 0.) inside = false;
            const auto q = start + edge * std::max(0., std::min(1., (p-start).Dot(edge)/edge.Length2()));
            const double d2 = (p - q).Length2();
            if (d2 < minD2) { best = q; minD2 = d2; }
        }
        return inside ? onPlane : best;
    }

public:
    struct Point {
        V position;
        V normal;       // 由表面指向节点球心
        double depth;
        int face;
    };

    explicit CableContactSurface(const std::vector<double>& nodesMm, const std::vector<int>& triangles)
    {
        if (nodesMm.size()%3 || triangles.size()%3)
            throw std::invalid_argument("线缆接触面的坐标或三角形不完整。");
        points.reserve(nodesMm.size()/3);
        for (size_t i = 0; i < nodesMm.size(); i += 3) {
            const V p(nodesMm[i], nodesMm[i+1], nodesMm[i+2]);
            if (!std::isfinite(p.Length2())) throw std::invalid_argument("线缆接触面的坐标无效。");
            points.push_back(p);
        }
        faces.reserve(triangles.size()/3);
        for (size_t i = 0; i < triangles.size(); i += 3) {
            const std::array<int, 3> idx{triangles[i], triangles[i+1], triangles[i+2]};
            for (auto j : idx)
                if (j < 0 || size_t(j) >= points.size()) throw std::invalid_argument("线缆接触面包含无效顶点编号。");
            const V u = points[idx[1]] - points[idx[0]];
            const V v = points[idx[2]] - points[idx[0]];
            const V n = Vcross(u, v);
            if (n.Length2() <= 1.e-24 * u.Length2() * v.Length2()) continue;
            faces.push_back({idx, n / n.Length()});
        }
        if (faces.empty()) throw std::invalid_argument("线缆接触面缺少有效三角形。");
        build(0, static_cast<int>(faces.size()));
    }

    // 同一最近几何特征内的法向增量。面内为零，棱上去掉沿棱滑移，顶点仅去掉径向分量。
    V normalIncrement(const Point& hit, const V& center, const V& dp) const {
        const auto& f=faces.at(hit.face);
        const auto n=hit.normal;
        const double distance=(center-hit.position).Length();
        if (distance<=1.e-12 || std::abs(n.Dot(f.normal))>=1.-1.e-12) return V(0.,0.,0.);
        auto tangent=dp-n.Dot(dp)*n;
        for (int j=0;j<3;++j) {
            const auto a=points[f.v[j]], d=points[f.v[(j+1)%3]]-a;
            const double t=(hit.position-a).Dot(d)/d.Length2();
            if (t<=1.e-10 || t>=1.-1.e-10) continue;
            if ((hit.position-a-d*t).Length2()>1.e-20*std::max(1.,d.Length2())) continue;
            tangent-=d*(d.Dot(dp)/d.Length2());
            break;
        }
        return tangent/distance;
    }

    // 复用同一查询的缓冲，避免按节点反复分配内存。
    void contacts(const V& center, double radius, std::vector<Point>& candidates, std::vector<Point>& out) const
    {
        candidates.clear();
        out.clear();
        const double eps = 1.e-8 * std::max(1., radius);
        const double r2 = radius*radius;
        if (tree.front().distance2(center) >= r2) return;
        const auto visit = [&](const auto& self, int id) -> void {
            const auto& box = tree[id];
            if (box.distance2(center) >= r2) return;
            if (box.left >= 0) {
                self(self, box.left);
                self(self, box.right);
                return;
            }
            for (int i = box.begin; i < box.end; ++i) {
                const V q = closest(center, faces[i]);
                const auto dp = center-q;
                const double d2 = dp.Length2();
                if (d2 >= r2) continue;
                if (d2 <= eps*eps)
                    throw std::runtime_error("线缆节点中心已落在接触面上，请检查初始间隙并减小步长。");
                const double d = std::sqrt(d2);
                candidates.push_back({q, dp/d, radius-d, i});
            }
        };
        visit(visit, 0);
        std::sort(candidates.begin(), candidates.end(), [](const Point& a, const Point& b) {
            return a.depth > b.depth;
        });
        for (const auto& c : candidates) {
            bool keep = true;
            for (const auto& hit : out) {
                if ((hit.position - c.position).Length2() <= eps*eps) { keep = false; break; }
            }
            if (!keep) continue;
            for (const auto& other : candidates) {
                if (other.depth + eps < c.depth) break;
                if (c.face == other.face) continue;
                const auto& f = faces[other.face];
                // 公共边上，若朝邻面内移动仍能接近球心，则该点不是局部最短距离点。
                if ((other.position - c.position).Length2() > eps*eps &&
                    (closest(c.position, f)-c.position).Length2() <= eps*eps) {
                    for (int k : f.v) {
                        const V t = points[k] - c.position;
                        if (t.Dot(c.normal) > 1.e-11 * t.Length()) { keep = false; break; }
                    }
                    if (!keep) break;
                }
                // 从球心到该点的线段被另一三角面遮住，不能再沿同一方向计背面反力。
                const auto ray = c.position-center;
                const double denom = ray.Dot(f.normal);
                if (std::abs(denom) <= eps) continue;
                const double u = (points[f.v[0]]-center).Dot(f.normal)/denom;
                if (u <= 0. || u >= 1.-eps/radius) continue;
                const auto p = center + ray*u;
                if ((closest(p, f)-p).Length2() <= eps*eps) { keep = false; break; }
            }
            if (keep) out.push_back(c);
        }
    }
};

} // namespace fea
} // namespace motion
