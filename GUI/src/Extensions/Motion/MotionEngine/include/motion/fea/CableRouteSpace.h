#pragma once

#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "motion/fea/CableMeshClearance.h"
#include <exception>
#include <map>
#include <unordered_map>

namespace motion {
namespace fea {
namespace CableRoute {
using CableClearance::Vec;
struct Hit {
    double distance = CableClearance::infinity;
    int part = -1;
    Vec onRoute{}, onPart{};
};

// 世界坐标，单位 mm。按零件 add 后一次 build，之后可并发只读查询。
// 装载失败后应丢弃整个实例，避免误用局部障碍集。未就绪或非法查询一律按受阻处理。
class Space {
    using Face = CableMeshClearance::detail::Face;
    using Branch = CableMeshClearance::detail::Branch;
    using Box = CableClearance::detail::Box;
    struct Shells {
        Box box{};
        std::vector<int> triangles;
    };
    enum class Phase { Loading, Ready, Failed };
    Phase phase = Phase::Loading;
    std::vector<Face> faces; // index 存原始零件 ID
    std::vector<Branch> tree;
    std::map<int, Shells> parts;
    static constexpr std::size_t capacity = 2000000;
    static constexpr double roundoff = 32. * std::numeric_limits<double>::epsilon();

    bool fail() { phase = Phase::Failed; return false; }
    static bool valid(double x) { return std::isfinite(x) && std::abs(x) <= 1.e12; }
    static bool validPoint(const Vec& p) { return valid(p[0]) && valid(p[1]) && valid(p[2]); }
    static double scale(const Vec& p) {
        return std::max({1., std::abs(p[0]), std::abs(p[1]), std::abs(p[2])});
    }

    std::size_t split(std::size_t first, std::size_t end) {
        using namespace CableClearance::detail;
        const auto idx = tree.size();
        const auto& p = faces[first].v[0];
        Branch node{{p,p}, first, end};
        for (auto i = first; i < end; ++i)
            for (const auto& q : faces[i].v) node.box.include(q);
        tree.emplace_back();
        if (end - first > 4) {
            const auto extent = sub(node.box.hi, node.box.lo);
            const int k = int(std::max_element(extent.begin(), extent.end()) - extent.begin());
            const auto middle = first + (end - first) / 2;
            const auto center = [k](const Face& f) { return f.v[0][k] + f.v[1][k] + f.v[2][k]; };
            std::nth_element(faces.begin()+first, faces.begin()+middle, faces.begin()+end,
                [&](const Face& a, const Face& b) { return center(a) < center(b); });
            node.left = split(first, middle);
            node.right = split(middle, end);
        }
        tree[idx] = node;
        return idx;
    }

    // 三角化后同一条 CAD 棱的两侧可能使用不同顶点编号。仅对拓扑判别合并
    // 同一舍入格的顶点，距离计算始终用原坐标。逐连通片排除开口和非流形边。
    struct VertexHash {
        std::size_t operator()(const Vec& v) const {
            std::size_t h = 0;
            for (double x : v) h ^= std::hash<double>{}(x) + 0x9e3779b9u + (h<<6) + (h>>2);
            return h;
        }
    };
    void selectClosed(Shells& s) const {
        struct Edge { int a, b, face; };
        const double grid = roundoff * std::max(scale(s.box.lo), scale(s.box.hi));
        std::unordered_map<Vec,int,VertexHash> vertices;
        std::vector<Edge> edges;
        auto& ids = s.triangles;
        const int n = int(ids.size());
        edges.reserve(3 * ids.size());
        std::vector<int> parent(n);
        std::iota(parent.begin(), parent.end(), 0);
        std::vector<char> open(n);
        for (int i = 0; i < n; ++i) {
            int v[3];
            for (int j = 0; j < 3; ++j) {
                Vec p = faces[ids[i]].v[j];
                for (auto& x : p) x = std::round(x/grid);
                v[j] = vertices.emplace(p, int(vertices.size())).first->second;
            }
            if (v[0]==v[1] || v[1]==v[2] || v[2]==v[0]) { open[i] = 1; continue; }
            for (int j = 0; j < 3; ++j) {
                int a = v[j], b = v[(j+1)%3];
                if (a > b) std::swap(a,b);
                edges.push_back({a,b,i});
            }
        }
        std::sort(edges.begin(), edges.end(), [](Edge x, Edge y) {
            return x.a != y.a ? x.a < y.a : x.b < y.b;
        });
        const auto root = [&](int i) {
            while (parent[i] != i) i = parent[i] = parent[parent[i]];
            return i;
        };
        for (std::size_t i = 0, j; i < edges.size(); i = j) {
            j = i + 1;
            while (j < edges.size() && edges[j].a == edges[i].a && edges[j].b == edges[i].b) ++j;
            if (j-i == 2) {
                parent[root(edges[i].face)] = root(edges[i+1].face);
            } else {
                for (auto k = i; k < j; ++k) open[edges[k].face] = 1;
            }
        }
        for (int i = 0; i < n; ++i) if (open[i]) open[root(i)] = 1;
        int count = 0;
        for (int i = 0; i < n; ++i) if (!open[root(i)]) ids[count++] = ids[i];
        ids.resize(count);
    }

    // 同一零件的内外壳共同取奇偶，保留通孔和空腔。射线擦边、共面则换方向。
    int parity(const Shells& s, const Vec& p, const Vec& d) const {
        using namespace CableClearance::detail;
        int odd = 0;
        for (int id : s.triangles) {
            const auto& f = faces[id];
            const auto w = sub(p,f.v[0]);
            const double det = -dot(d,f.n), t = dot(w,f.n);
            const double eps = roundoff * std::sqrt(f.nn);
            if (std::abs(det) <= eps) {
                if (std::abs(t) <= eps * scale(w)) return -1;
                continue;
            }
            if ((det < 0. && t > 0.) || (det > 0. && t < 0.)) continue;
            const auto q = cross(w,d);
            const double u = dot(q,sub(f.v[2],f.v[0])) / det;
            const double v = -dot(q,sub(f.v[1],f.v[0])) / det;
            const double m = std::min({u,v,1.-u-v});
            if (m < -1.e-10) continue;
            if (m <= 1.e-10 || t == 0.) return -1;
            odd ^= 1;
        }
        return odd;
    }

    struct Segment {
        Vec a, b;
        Box bounds;
        Vec delta;
        double eps;
        explicit Segment(const Vec& start, const Vec& end)
            : a(start), b(end), bounds{a,a}, delta(CableClearance::detail::sub(b,a)),
              eps(roundoff * std::max(scale(a),scale(b))) { bounds.include(b); }

        // 线段包围盒对斜长线段较松，补充线段与按净距扩大的节点盒的相交测试。
        bool overlaps(const Box& box, double r) const {
            double lo = 0., hi = 1.;
            for (int k = 0; k < 3; ++k) {
                if (bounds.lo[k] > box.hi[k]+r || bounds.hi[k] < box.lo[k]-r) return false;
                if (std::abs(delta[k]) <= r) continue;
                double l = (box.lo[k]-r-a[k])/delta[k];
                double h = (box.hi[k]+r-a[k])/delta[k];
                if (l > h) std::swap(l,h);
                lo = std::max(lo,l);
                hi = std::min(hi,h);
                if (lo > hi) return false;
            }
            return true;
        }
    };

    // 离平面最近的线段点若落在三角形投影内，直接沿法线求见证。
    // 这也避免大面片重心坐标重构的小误差将穿面误报为正间隙。
    static Hit distanceToFace(const Segment& seg, const Face& f) {
        using namespace CableMeshClearance::detail;
        const auto& a = seg.a;
        const auto& b = seg.b;
        if (f.nn > 0.) {
            const double x = dot(sub(a,f.v[0]),f.n), y = dot(sub(b,f.v[0]),f.n);
            const bool crosses = (x<0. && y>0.) || (x>0. && y<0.);
            const bool first = std::abs(x) <= std::abs(y);
            const Vec p = crosses ? mix(a,b,x/(x-y)) : (first ? a : b);
            const auto w = sub(p,f.v[0]);
            const double u = dot(cross(w,sub(f.v[2],f.v[0])),f.n);
            const double v = dot(cross(sub(f.v[1],f.v[0]),w),f.n);
            if (u>=0. && v>=0. && u+v<=f.nn) {
                const double height = crosses ? 0. : (first ? x : y);
                return {std::abs(height)/std::sqrt(f.nn),int(f.index),p,
                        sub(p,mul(f.n,height/f.nn))};
            }
        }
        // 投影在面外时，极小值必能在某条边上取得（含平行及退化情形）。
        Hit best;
        for (int k = 0; k < 3; ++k) {
            const auto z = CableClearance::detail::nearest({a,b,f.v[k],f.v[(k+1)%3],0.,0.,0.});
            if (z.gapMm < best.distance) best = {z.gapMm,int(f.index),z.pointA,z.pointB};
        }
        return best;
    }

    template<bool stopAtLimit>
    bool visit(std::size_t idx, const Segment& seg, Hit& best) const {
        const auto& node = tree[idx];
        if (!seg.overlaps(node.box,best.distance + seg.eps)) return false;
        if (node.left) {
            auto l = node.left, r = node.right;
            if (!stopAtLimit) {
                if (seg.bounds.distance(tree[l].box) > seg.bounds.distance(tree[r].box)) std::swap(l,r);
            }
            return visit<stopAtLimit>(l,seg,best) || visit<stopAtLimit>(r,seg,best);
        }
        for (auto i = node.begin; i < node.end; ++i) {
            const auto& face = faces[i];
            Box bounds{face.v[0],face.v[0]};
            bounds.include(face.v[1]);
            bounds.include(face.v[2]);
            if (seg.bounds.distance(bounds) > best.distance + seg.eps) continue;
            const auto z = distanceToFace(seg,face);
            if (!std::isfinite(z.distance)) { best = {0.,-1}; return true; }
            // 边界见证由线段参数重构，实际相交时可能留下数个浮点舍入单位。
            const double eps = std::max(seg.eps,roundoff * std::max(scale(bounds.lo),scale(bounds.hi)));
            const double d = z.distance <= eps ? 0. : z.distance;
            if (stopAtLimit) {
                if (d <= best.distance) return true;
            } else if (d < best.distance) {
                best = {d,z.part,z.onRoute,z.onPart};
                if (d == 0.) return true;
            }
        }
        return false;
    }

public:
    bool add(int partId, const std::vector<double>& coords, const std::vector<int>& indices) {
        using namespace CableClearance::detail;
        if (phase != Phase::Loading || partId < 0 || coords.empty() || coords.size()%3 ||
            indices.empty() || indices.size()%3 || indices.size()/3 > capacity - faces.size()) return fail();
        for (double x : coords) if (!valid(x)) return fail();
        try {
            for (std::size_t i = 0; i < indices.size(); i+=3) {
                Face f{};
                f.index = std::size_t(partId);
                for (int j = 0; j < 3; ++j) {
                    const int id = indices[i+j];
                    if (id < 0 || std::size_t(id) >= coords.size()/3) return fail();
                    const auto k = 3*std::size_t(id);
                    f.v[j] = {coords[k],coords[k+1],coords[k+2]};
                }
                f.n = cross(sub(f.v[1],f.v[0]),sub(f.v[2],f.v[0]));
                f.nn = dot(f.n,f.n);
                faces.push_back(f);
            }
        } catch (const std::exception&) { return fail(); }
        return true;
    }
    bool build() {
        if (phase != Phase::Loading) return ready();
        try {
            if (!faces.empty()) split(0,faces.size());
            for (std::size_t i = 0; i < faces.size(); ++i) {
                const auto& f = faces[i];
                if (f.nn == 0.) continue;
                auto& s = parts[int(f.index)];
                if (s.triangles.empty()) s.box = {f.v[0],f.v[0]};
                for (const auto& p : f.v) s.box.include(p);
                s.triangles.push_back(int(i));
            }
            for (auto& item : parts) selectClosed(item.second);
        } catch (const std::exception&) { return fail(); }
        phase = Phase::Ready;
        return true;
    }
    bool ready() const { return phase == Phase::Ready; }
    bool empty() const { return ready() && faces.empty(); }
    // 已有全线距离上界时跳过不可能更近的零件。未改善时 part 为负。
    Hit nearest(const Vec& a, const Vec& b,double limit=CableClearance::infinity) const {
        if (!ready() || !validPoint(a) || !validPoint(b)) return {0.,-1};
        Hit best{limit};
        if (!empty() && limit>0.) visit<false>(0,Segment(a,b),best);
        return best;
    }
    bool blocked(const Vec& a, const Vec& b, double minDistance) const {
        if (!ready() || !validPoint(a) || !validPoint(b) ||
            !std::isfinite(minDistance) || minDistance < 0.) return true;
        Hit best{minDistance};
        return !empty() && visit<true>(0,Segment(a,b),best);
    }
    // 仅在锚点调用。边界接触由 blocked 检查。若所有方向均退化，保守按内部处理。
    bool inside(const Vec& p) const {
        if (!ready() || !validPoint(p)) return true;
        constexpr Vec directions[] = {{1.,.34721,.59373},{-.41837,1.,-.72311},{.26519,-.38217,1.},
                                      {-.83159,-1.,.17371},{.72913,.19333,-1.}};
        for (const auto& item : parts) {
            const auto& s = item.second;
            if (s.triangles.empty() || s.box.distance({p,p}) > 0.) continue;
            int votes = 0;
            for (const auto& d : directions) {
                const int result = parity(s,p,d);
                if (result < 0) continue;
                votes += result ? 1 : -1;
                if (std::abs(votes) == 2) break;
            }
            if (votes >= 0) return true;
        }
        return false;
    }
};
} // namespace CableRoute
} // namespace fea
} // namespace motion

#pragma pop_macro("max")
#pragma pop_macro("min")

