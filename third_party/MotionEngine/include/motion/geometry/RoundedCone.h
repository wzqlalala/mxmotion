#ifndef MOTION_C_ROUNDEDCONE_H
#define MOTION_C_ROUNDEDCONE_H

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A rounded cone (sphere-swept cone) geometric object for collisions and 可视化.
class MotionApi MotionRoundedCone : public MotionGeometry {
  public:
    MotionRoundedCone() : center(VNULL), rad(0), radsphere(0) {}
    MotionRoundedCone(const MotionVector<>& mc, const MotionVector<>& mrad, double mradsphere)
        : center(mc), rad(mrad), radsphere(mradsphere) {}
    MotionRoundedCone(const MotionRoundedCone& source);
    ~MotionRoundedCone() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionRoundedCone* Clone() const override { return new MotionRoundedCone(*this); }

    virtual GeometryType GetClassType() const override { return ROUNDED_CONE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    /// TODO
    ////virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    virtual MotionVector<> Baricenter() const override { return center; }

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    MotionVector<> center;  ///< base center
    MotionVector<> rad;     ///< cone radius
    double radsphere;   ///< radius of sweeping sphere

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionRoundedCone, 0)

}  // end namespace motion

#endif
