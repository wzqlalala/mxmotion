#ifndef MOTION_LINKPOINTSPLINE_H
#define MOTION_LINKPOINTSPLINE_H

#include "motion/geometry/Line.h"
#include "motion/physics/LinkLock.h"

namespace motion {

/// MotionLinkPointSpline class.
/// This class implements the 'point on a spline curve' constraint.
/// It can be used also to simulate curvilinear glyphs, etc.

class MotionApi MotionLinkPointSpline : public MotionLinkLockLock {
  public:
    MotionLinkPointSpline();
    MotionLinkPointSpline(const MotionLinkPointSpline& other);
    ~MotionLinkPointSpline() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointSpline* Clone() const override { return new MotionLinkPointSpline(*this); }

    /// 获取 address of the trajectory line
    std::shared_ptr<geometry::MotionLine> Get_trajectory_line() const { return trajectory_line; }

    /// 设置 trajectory line (take ownership - does not copy line)
    void Set_trajectory_line(std::shared_ptr<geometry::MotionLine> mline);

    /// 设置 tolerance controlling the accuracy of nearest point search (default: 1e-6)
    void SetTolerance(double tol) { tolerance = tol; }

    //@{
    /// 越界终止判定（同点在面上副的 out-of-face 语义）：约束把点锁在锚点切线
    /// 上，光滑曲线切线≈曲线、偏差为曲率弓高量级；尖角拐弯/滑出曲线端点时点
    /// 会沿切线延长线离开曲线，偏差持续增大。求解主循环检测到超容差后优雅
    /// 停机、保留已算结果（UG Point on Curve 滑出曲线即停的同款行为）。
    void SetOutOfCurveTolerance(double tol) { m_outOfCurveTol = tol; }
    double GetOutOfCurveTolerance() const { return m_outOfCurveTol; }
    bool IsOutOfCurve() const { return m_outDist > m_outOfCurveTol; }
    double GetOutOfCurveDistance() const { return m_outDist; }
    //@}

    /// Update link at current configuration (moves the constraint main marker tangent to the line).
    virtual void UpdateTime(double mytime) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::shared_ptr<geometry::MotionLine> trajectory_line;  ///< line for the trajectory
    double tolerance;                                   ///< tolerance for nearest point search
    double m_outDist = 0;                               ///< 作用点到最近曲线点的偏差（每步更新）
    double m_outOfCurveTol = 0.5;                       ///< 越界容差（超出即请求停机）
};

MOTION_CLASS_VERSION(MotionLinkPointSpline, 0)

}  // end namespace motion

#endif
