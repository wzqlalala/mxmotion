#ifndef MOTION_C_CAPSULE_H
#define MOTION_C_CAPSULE_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A capsule geometric object for collision and 可视化.
class MotionApi MotionCapsule : public MotionGeometry {
  public:
    MotionCapsule() : rad(0), hlen(0) {}
    MotionCapsule(const MotionVector<>& mcenter, double mrad, double mhlen) : rad(mrad), hlen(mhlen) {}
    MotionCapsule(const MotionCapsule& source);
    ~MotionCapsule() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionCapsule* Clone() const override { return new MotionCapsule(*this); }

    virtual GeometryType GetClassType() const override { return CAPSULE; }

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

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    double rad;   ///< capsule radius
    double hlen;  ///< capsule halflength
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionCapsule, 0)

}  // end namespace motion

#endif
