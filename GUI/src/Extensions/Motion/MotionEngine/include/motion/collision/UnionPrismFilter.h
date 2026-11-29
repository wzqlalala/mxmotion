#ifndef MOTION_UNION_PRISM_FILTER_H
#define MOTION_UNION_PRISM_FILTER_H

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#include "motion/core/Vector.h"

namespace motion {
namespace collision {

/// 分层凸棱柱并集的外表面判定（Codex 移植文档 §5.3 的网格路由版）。
///
/// 几何被拆成凸棱柱后，棱柱之间存在原材料没有的人工内面；碰撞库可能在这些
/// 面上生成候选接触（错误法向/摩擦/抖动）。判据（两侧各自检查）：
///   Contains(p − εn) 为真 且 Contains(p + εn) 为假
/// 向内探测进入材料、向外探测离开整个并集 → 真实外表面；两侧都在材料中 →
/// 人工内接缝，拒绝。过滤器只取舍接触，不修改接触点/法向/间隙/速度/姿态。
///
/// Contains（棱柱并集）：先 XYZ AABB 排除，再检查 Z 在上下端盖之间、XY 满足
/// 逆时针凸多边形的全部外法向半空间；点落入任一棱柱即落入并集。
/// 本实现中过滤器与碰撞棱柱是同一几何（无解析圆柱/弦差偏差），ε 只需盖过
/// GJK 接触点噪声，并按最薄棱柱厚度钳制，避免跨过薄壁误拒真实外表面接触。
class MotionUnionPrismFilter {
  public:
    /// 追加一组棱柱（顶点：下端盖逆时针 + 同序上端盖，模型局部坐标）。
    /// 数据非法（非成对端盖/零厚度/非凸/非逆时针）返回 false，调用方回退。
    bool AddCells(const std::vector<std::vector<MotionVector<>>>& cells);

    bool Empty() const { return cells_.empty(); }

    /// 点是否在棱柱并集内（模型局部坐标）。
    bool Contains(const MotionVector<>& p) const;

    /// 接触点 p（模型局部坐标、物理表面）与外法向 n（模型局部坐标）是否
    /// 位于材料并集的外表面。
    bool Exterior(const MotionVector<>& p, const MotionVector<>& n) const;

    /// 最薄棱柱厚度（诊断用）。
    double MinThickness() const { return min_thickness_; }
    std::size_t CellCount() const { return cells_.size(); }
    const std::vector<MotionVector<>>& CellVertices(std::size_t index) const { return cells_.at(index).vertices; }

  private:
    struct Side {
        double nx, ny, d;  ///< 外法向半空间：nx*x + ny*y + d <= tol 为内侧
    };
    struct Cell {
        double minx, miny, minz, maxx, maxy, maxz;
        std::vector<Side> sides;
        std::vector<MotionVector<>> vertices;
    };

    struct Node {
        double minx, miny, minz, maxx, maxy, maxz;
        std::size_t first, count;
        int left, right;
    };
    static bool CellContains(const Cell& c, const MotionVector<>& p);
    bool NodeContains(int index, const MotionVector<>& p) const;
    int BuildNode(std::size_t first, std::size_t count);
    void BuildIndex();
    static constexpr double kTol = 1e-7;      // 半空间包含容差（0.1nm，mm 单位）
    static constexpr double kEpsMax = 0.005;  // 探测距离上限（5um，mm 单位）

    std::vector<Cell> cells_;
    std::vector<std::size_t> cell_order_;
    std::vector<Node> nodes_;
    double min_thickness_ = std::numeric_limits<double>::max();
};

inline bool MotionUnionPrismFilter::AddCells(const std::vector<std::vector<MotionVector<>>>& cells) {
    // A failed direct AddCells call can retain earlier valid cells, as before.
    // Leave the linear query available in that case; the collision wrapper
    // publishes only a wholly successful copy of this filter.
    nodes_.clear();
    cell_order_.clear();
    for (const auto& vertices : cells) {
        if (vertices.size() < 6 || vertices.size() % 2) return false;
        const std::size_t n = vertices.size() / 2;
        const double lo = vertices[0].z();
        const double hi = vertices[n].z();
        if (!(hi > lo)) return false;
        const double inf = std::numeric_limits<double>::infinity();
        Cell cell{inf, inf, lo, -inf, -inf, hi, {}, vertices};
        cell.sides.reserve(n);
        double twiceArea = 0;
        const MotionVector<>& reference = vertices[0];
        for (std::size_t i = 0; i < n; ++i) {
            const MotionVector<>& a = vertices[i];
            const MotionVector<>& b = vertices[(i + 1) % n];
            const MotionVector<>& top = vertices[i + n];
            if (!std::isfinite(a.x()) || !std::isfinite(a.y()) || !std::isfinite(a.z()) ||
                !std::isfinite(top.z()) || std::abs(a.z() - lo) > 1e-12 ||
                std::abs(top.z() - hi) > 1e-12 || std::abs(a.x() - top.x()) > 1e-12 ||
                std::abs(a.y() - top.y()) > 1e-12)
                return false;  // 上下端盖必须同序同形
            const double dx = b.x() - a.x();
            const double dy = b.y() - a.y();
            const double length = std::hypot(dx, dy);
            if (!(length > 1e-12)) return false;  // 退化棱
            // 逆时针多边形的外法向半空间（对齐文档 D 参考）；非凸在合并阶段已排除，
            // 这里再以三连顶点叉积复核。
            const auto& c = vertices[(i + 2) % n];
            const double cx = c.x() - a.x(), cy = c.y() - a.y();
            const double cross = dx * cy - dy * cx;
            // The input may contain collinear section midpoints. Translating
            // CAD vertices between mesh/COM/REF frames perturbs a zero cross
            // product by floating-point roundoff. An absolute 1e-16 threshold
            // rejected valid complete meshes and sent them to approximate HACD.
            // Bound arithmetic uncertainty by coordinate and edge scale;
            // genuine concavity beyond that uncertainty still fails.
            const double coordinate_scale = std::max(std::max(std::abs(a.x()), std::abs(a.y())),
                std::max(std::max(std::abs(b.x()), std::abs(b.y())), std::max(std::abs(c.x()), std::abs(c.y()))));
            const double roundoff = 32 * std::numeric_limits<double>::epsilon() * coordinate_scale *
                                    (std::abs(dx) + std::abs(dy) + std::abs(cx) + std::abs(cy));
            if (cross < -std::max(1e-16, roundoff))
                return false;
            cell.sides.push_back({dy / length, -dx / length, (-dy * a.x() + dx * a.y()) / length});
            const double arx = a.x() - reference.x();
            const double ary = a.y() - reference.y();
            const double brx = b.x() - reference.x();
            const double bry = b.y() - reference.y();
            twiceArea += arx * bry - ary * brx;
            cell.minx = std::min(cell.minx, a.x());
            cell.maxx = std::max(cell.maxx, a.x());
            cell.miny = std::min(cell.miny, a.y());
            cell.maxy = std::max(cell.maxy, a.y());
        }
        if (!(twiceArea > 0)) return false;  // 非逆时针
        min_thickness_ = std::min(min_thickness_, hi - lo);
        cells_.push_back(std::move(cell));
    }
    BuildIndex();
    return true;
}

inline bool MotionUnionPrismFilter::CellContains(const Cell& c, const MotionVector<>& p) {
        if (p.x() < c.minx - kTol || p.x() > c.maxx + kTol ||  //
            p.y() < c.miny - kTol || p.y() > c.maxy + kTol ||  //
            p.z() < c.minz - kTol || p.z() > c.maxz + kTol)
            return false;
        for (const auto& side : c.sides)
            if (side.nx * p.x() + side.ny * p.y() + side.d > kTol)
                return false;
        return true;
}

inline int MotionUnionPrismFilter::BuildNode(std::size_t first, std::size_t count) {
    const double inf=std::numeric_limits<double>::infinity();
    Node node{inf,inf,inf,-inf,-inf,-inf,first,count,-1,-1};
    for(std::size_t i=first;i<first+count;++i) {
        const auto& c=cells_[cell_order_[i]];
        node.minx=std::min(node.minx,c.minx);node.maxx=std::max(node.maxx,c.maxx);
        node.miny=std::min(node.miny,c.miny);node.maxy=std::max(node.maxy,c.maxy);
        node.minz=std::min(node.minz,c.minz);node.maxz=std::max(node.maxz,c.maxz);
    }
    const int index=static_cast<int>(nodes_.size());
    nodes_.push_back(node);
    if(count>8) {
        int axis=0;double span=node.maxx-node.minx;
        if(node.maxy-node.miny>span){axis=1;span=node.maxy-node.miny;}
        if(node.maxz-node.minz>span)axis=2;
        const std::size_t middle=first+count/2;
        auto center=[&](std::size_t id) {
            const auto& c=cells_[id];
            return axis==0 ? .5*c.minx+.5*c.maxx : axis==1 ? .5*c.miny+.5*c.maxy : .5*c.minz+.5*c.maxz;
        };
        std::nth_element(cell_order_.begin()+first,cell_order_.begin()+middle,cell_order_.begin()+first+count,
            [&](std::size_t a,std::size_t b){return center(a)<center(b);});
        const int left=BuildNode(first,middle-first);
        const int right=BuildNode(middle,first+count-middle);
        nodes_[index].left=left;nodes_[index].right=right;
        nodes_[index].count=0;
    }
    return index;
}

inline void MotionUnionPrismFilter::BuildIndex() {
    cell_order_.resize(cells_.size());std::iota(cell_order_.begin(),cell_order_.end(),std::size_t(0));
    nodes_.clear();nodes_.reserve(cells_.size()*2);
    if(!cells_.empty())BuildNode(0,cells_.size());
}

inline bool MotionUnionPrismFilter::NodeContains(int index,const MotionVector<>& p) const {
    const auto& n=nodes_[index];
    // Use exactly the existing cell AABB tolerance, without changing geometry.
    if(p.x()<n.minx-kTol||p.x()>n.maxx+kTol||p.y()<n.miny-kTol||p.y()>n.maxy+kTol||p.z()<n.minz-kTol||p.z()>n.maxz+kTol)
        return false;
    if(n.count) {
        for(std::size_t i=n.first;i<n.first+n.count;++i)
            if(CellContains(cells_[cell_order_[i]],p))return true;
        return false;
    }
    return NodeContains(n.left,p)||NodeContains(n.right,p);
}

inline bool MotionUnionPrismFilter::Contains(const MotionVector<>& p) const {
    if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z())) return false;
    if(!nodes_.empty())return NodeContains(0,p);
    for(const auto& c:cells_)if(CellContains(c,p))return true;
    return false;
}

inline bool MotionUnionPrismFilter::Exterior(const MotionVector<>& p, const MotionVector<>& n) const {
    const double len = n.Length();
    if (!(len > 0)) return false;
    const double eps = std::min(kEpsMax, 0.25 * min_thickness_);
    const MotionVector<> u = n * (eps / len);
    return Contains(p - u) && !Contains(p + u);
}

}  // end namespace collision
}  // end namespace motion

#endif
