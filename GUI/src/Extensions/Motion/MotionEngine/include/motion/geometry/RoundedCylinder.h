#ifndef MOTION_C_ROUNDEDCYLINDER_H
#define MOTION_C_ROUNDEDCYLINDER_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A rounded cylinder (sphere-swept cylinder) geometric object for collision and 可视化.
class MotionApi MotionRoundedCylinder : public MotionGeometry {
  public:
    MotionRoundedCylinder() : rad(0), hlen(0), radsphere(0) {}
    MotionRoundedCylinder(double mrad, double mhlen, double mradsphere) : rad(mrad), hlen(mhlen), radsphere(mradsphere) {}
    MotionRoundedCylinder(const MotionRoundedCylinder& source);
    ~MotionRoundedCylinder() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionRoundedCylinder* Clone() const override { return new MotionRoundedCylinder(*this); }

    virtual GeometryType GetClassType() const override { return ROUNDED_CYLINDER; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    /// TODO
    ////virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    virtual MotionVector<> Baricenter() const override { return MotionVector<>(0); }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    double rad;        ///< cylinder radius
    double hlen;       ///< cylinder halflength
    double radsphere;  ///< Radius of sweeping sphere
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionRoundedCylinder, 0)

}  // end namespace motion

#endif
