#ifndef MOTION_C_LINE_BEZIER_H
#define MOTION_C_LINE_BEZIER_H

#include <cmath>

#include "motion/core/BezierCurve.h"
#include "motion/geometry/Line.h"

namespace motion {
namespace geometry {

/// Geometric object representing a piecewise cubic Bezier curve in 3D.
class MotionApi MotionLineBezier : public MotionLine {
  public:
    MotionLineBezier() {}
    MotionLineBezier(std::shared_ptr<MotionBezierCurve> path);
    MotionLineBezier(const std::string& filename);
    MotionLineBezier(const MotionLineBezier& source);
    ~MotionLineBezier() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLineBezier* Clone() const override { return new MotionLineBezier(*this); }

    virtual GeometryType GetClassType() const override { return LINE_BEZIER; }

    virtual void Set_closed(bool mc) override {}
    virtual void Set_complexity(int mc) override {}

    /// Curve evaluation (only parU is used, in 0..1 range)
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::shared_ptr<MotionBezierCurve> m_path;  ///< handle to a Bezier curve
};

}  // end of namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLineBezier, 0)

}  // end of namespace motion

#endif
