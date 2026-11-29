#ifndef MOTION_C_ELLIPSOID_H
#define MOTION_C_ELLIPSOID_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// An ellipsoid geometric object for collisions and such.
class MotionApi MotionEllipsoid : public MotionGeometry {
  public:
    MotionEllipsoid() : rad(0) {}
    MotionEllipsoid(const MotionVector<>& mc, const MotionVector<>& mrad) : rad(mrad) {}
    MotionEllipsoid(const MotionEllipsoid& source);
    ~MotionEllipsoid() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionEllipsoid* Clone() const override { return new MotionEllipsoid(*this); }

    virtual GeometryType GetClassType() const override { return SPHERE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    /// Note: 'rot' currently ignored.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    /// 返回 radius of a bounding sphere for this geometry.
    virtual double GetBoundingSphereRadius() const override;

    virtual MotionVector<> Baricenter() const override { return MotionVector<>(0); }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    MotionVector<> rad;  ///< ellipsoid semi-axes
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionEllipsoid, 0)

}  // end namespace motion

#endif
