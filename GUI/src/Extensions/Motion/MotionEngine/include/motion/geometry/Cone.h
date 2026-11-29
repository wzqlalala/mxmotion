#ifndef MOTION_C_CONE_H
#define MOTION_C_CONE_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A conical geometric object for collisions and 可视化.
class MotionApi MotionCone : public MotionGeometry {
  public:
    MotionVector<> center;  ///< base center
    MotionVector<> rad;     ///< cone radius

  public:
    MotionCone() : center(VNULL), rad(0) {}
    MotionCone(const MotionVector<>& mc, const MotionVector<>& mrad) : center(mc), rad(mrad) {}
    MotionCone(const MotionCone& source);
    ~MotionCone() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionCone* Clone() const override { return new MotionCone(*this); }

    virtual GeometryType GetClassType() const override { return CONE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    /// Note: 'rot' is currently ignored.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    virtual MotionVector<> Baricenter() const override { return center; }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionCone, 0)

}  // end namespace motion

#endif
