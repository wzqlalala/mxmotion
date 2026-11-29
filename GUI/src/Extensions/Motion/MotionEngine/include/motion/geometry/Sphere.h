#ifndef MOTION_C_SPHERE_H
#define MOTION_C_SPHERE_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A spherical geometric object for collisions and 可视化.
class MotionApi MotionSphere : public MotionGeometry {
  public:
    MotionSphere() : rad(0) {}
    MotionSphere(const MotionVector<>& mc, double mrad) : rad(mrad) {}
    MotionSphere(const MotionSphere& source);
    ~MotionSphere() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSphere* Clone() const override { return new MotionSphere(*this); }

    virtual GeometryType GetClassType() const override { return SPHERE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    /// 返回 radius of a bounding sphere for this geometry.
    virtual double GetBoundingSphereRadius() const override;

    virtual MotionVector<> Baricenter() const override { return MotionVector<>(0); }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    double rad;  ///< sphere radius
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionSphere, 0)

}  // end namespace motion

#endif
