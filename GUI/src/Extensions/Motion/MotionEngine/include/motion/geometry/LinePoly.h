#ifndef MOTION_C_LINEPOLY_H
#define MOTION_C_LINEPOLY_H

#include <cmath>

#include "motion/geometry/Line.h"

namespace motion {
namespace geometry {

/// Geometric object representing a polygonal line in 3D space, controlled by control points.
class MotionApi MotionLinePoly : public MotionLine {
  private:
    std::vector<MotionVector<> > points;  ///< control points
    int degree;                       ///< polynomial degree

  public:
    MotionLinePoly(int mnumpoints = 1);
    MotionLinePoly(const MotionLinePoly& source);
    ~MotionLinePoly() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinePoly* Clone() const override { return new MotionLinePoly(*this); }

    virtual GeometryType GetClassType() const override { return LINE_POLY; }

    virtual int Get_complexity() const override { return (int)points.size(); }
    virtual void Set_complexity(int mc) override{};

    /// Curve evaluation (only parU is used, in 0..1 range)
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// Returns curve length. sampling does not matter
    virtual double Length(int sampling) const override;

    /// Draw into the current graph viewport of a MotionFile_ps file
    virtual bool DrawPostscript(MotionFile_ps* mfle, int markpoints, int bezier_interpolate) override;

    /// 获取 number of control points
    size_t Get_numpoints() const;

    /// 获取 degree of the curve (1= linear,
    /// 2= quadric, 3= cubic, etc.)
    int Get_degree() const;

    /// 获取 n-th control point
    MotionVector<> Get_point(size_t mnum) const;

    /// 设置 n-th control point
    bool Set_point(int mnum, MotionVector<> mpoint);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLinePoly, 0)

}  // end namespace motion

#endif
