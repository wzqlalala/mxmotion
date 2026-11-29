#ifndef MOTION_C_LINESEGMENT_H
#define MOTION_C_LINESEGMENT_H

#include <cmath>

#include "motion/geometry/Line.h"

namespace motion {
namespace geometry {

/// Geometric object representing a segment in 3D space with two end points.
class MotionApi MotionLineSegment : public MotionLine {
  public:
    MotionVector<> pA;  ///< first segment endpoint
    MotionVector<> pB;  ///< second segment endpoint

  public:
    MotionLineSegment(const MotionVector<> mA = VNULL, const MotionVector<> mB = VNULL) : pA(mA), pB(mB) {}
    MotionLineSegment(const MotionLineSegment& source);
    ~MotionLineSegment() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLineSegment* Clone() const override { return new MotionLineSegment(*this); }

    virtual GeometryType GetClassType() const override { return LINE_SEGMENT; }

    virtual int Get_complexity() const override { return 2; }

    /// Curve evaluation (only parU is used, in 0..1 range)
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// Returns curve length. sampling does not matter
    virtual double Length(int sampling) const override { return (pA - pB).Length(); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLineSegment, 0)

}  // end namespace motion

#endif
