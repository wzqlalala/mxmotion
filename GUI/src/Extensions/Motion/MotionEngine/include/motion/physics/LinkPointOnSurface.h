#ifndef MOTION_LINK_POINT_ON_SURFACE_H
#define MOTION_LINK_POINT_ON_SURFACE_H

#include <vector>
#include <set>

#include "motion/physics/LinkLock.h"
#include "motion/physics/Marker.h"
#include "motion/physics/Body.h"

namespace motion {

/// 点在面上副（UG Point on Surface）：动作体上的点被双边约束在
/// 基本体离散曲面（三角网）上滑动。
///
/// 实现方式：复用点面锁约束（POINTPLANE 的 z_rel=0 方程组），但每个
/// 状态更新步把 marker_J 的 B 体局部坐标系重新锚定到"点在网格上的
/// 最近三角形"：位置取点在三角形平面上的投影，Z 轴取三角形法向。
/// 点滑过折面时活动三角形切换，约束平面随之转动，宏观效果即
/// 点贴合曲面滑动。
///
/// 限制（v1）：三角形内不约束（点可在切平面内自由滑动，包括越过
/// 网格边界时仍贴着延展平面），适合封闭/大工作面场景。
class MotionApi MotionLinkPointOnSurface : public MotionLinkLockPointPlane {
  public:
    MotionLinkPointOnSurface();
    MotionLinkPointOnSurface(const MotionLinkPointOnSurface& other);
    ~MotionLinkPointOnSurface();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointOnSurface* Clone() const override { return new MotionLinkPointOnSurface(*this); }

    /// 设置曲面三角网（节点/单元均随调用方转移）。
    /// 节点为 N*3 连续坐标（x,y,z,...），单元为 M*3 三角形顶点索引，
    /// 全部表达在 marker_J 宿主体的局部坐标系下（与接触网格同一约定）。
    void SetSurfaceMesh(std::vector<double> nodes, std::vector<int> elems);
    bool HasSurface() const { return !m_elems.empty(); }
    size_t GetSurfaceTriangleCount() const { return m_elems.size() / 3; }

    //@{
    /// 越界终止判定（UG 语义：点滑出面物理边界即终止计算、保留已算结果，
    /// 而不是用边界墙弹回继续算）。最近点落到网格边界边/顶点、且点带切向
    /// 外偏超过容差时视为滑出面；求解主循环检测到后请求优雅停机。
    void SetOutOfFaceTolerance(double tol) { m_outTol = tol; }
    double GetOutOfFaceTolerance() const { return m_outTol; }
    bool IsOutOfFace() const { return m_outDist > m_outTol; }
    double GetOutOfFaceDistance() const { return m_outDist; }
    //@}

  protected:
    /// 每步把 marker_J 锚到最近三角形平面后再走基类约束状态更新
    virtual void UpdateState() override;



  protected:
    /// 点到三角形的最近点与法向（p 为查询点，返回投影 q 与单位法向 n）
    static void closestPointOnTriangle(const MotionVector<>& p,
                                       const MotionVector<>& a,
                                       const MotionVector<>& b,
                                       const MotionVector<>& c,
                                       MotionVector<>& q);

    std::vector<double> m_nodes;  ///< 曲面节点（B 体局部，N*3）
    std::vector<int> m_elems;     ///< 三角形索引（M*3）
    bool m_anchored = false;      ///< 是否已锚定参考平面
    MotionVector<> m_anchorN;     ///< 已锚定平面法向（B 体局部）
    MotionVector<> m_anchorP;     ///< 已锚定平面过点（B 体局部）
    MotionVector<> m_lastP;       ///< 最近一步动作点世界坐标（边界力施加点）
    double m_outDist = 0;         ///< 越界深度（切向，世界系；0=在面内）
    MotionVector<> m_outDir;      ///< 越界方向（世界系，指向面外）
    std::set<long long> m_boundaryEdges; ///< 边界边集合（只被一个三角形共享的边）
    int m_bestTri = -1;          ///< 最近一步最近三角形索引（越界判定用）
    double m_outTol = 0.5;       ///< 越界容差（切向外偏超过此值判定滑出面）
};

} // namespace motion

#endif
