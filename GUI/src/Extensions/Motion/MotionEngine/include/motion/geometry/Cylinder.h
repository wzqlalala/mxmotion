#ifndef MOTION_C_CYLINDER_H
#define MOTION_C_CYLINDER_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A cylindrical geometric object for collisions and 可视化.
class MotionApi MotionCylinder : public MotionGeometry {
  public:
    MotionVector<> p1;  ///< center of first base
    MotionVector<> p2;  ///< center of second base
    double rad;     ///< cylinder radius

  public:
    MotionCylinder() : p1(VNULL), p2(MotionVector<>(0, 1, 0)), rad(0.1) {}
    MotionCylinder(const MotionVector<>& mp1, const MotionVector<>& mp2, double mrad) : p1(mp1), p2(mp2), rad(mrad) {}
    MotionCylinder(const MotionCylinder& source);
    ~MotionCylinder() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionCylinder* Clone() const override { return new MotionCylinder(*this); }

    virtual GeometryType GetClassType() const override { return CYLINDER; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    virtual MotionVector<> Baricenter() const override { return (p1 + p2) * 0.5; }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionCylinder, 0)

}  // end namespace motion

#endif
