#ifndef MOTION_C_VOLUME_H
#define MOTION_C_VOLUME_H

#include <cmath>

#include "motion/core/FilePS.h"
#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// 基类 for all geometric objects representing tri-parametric surfaces in 3D space.
/// This is the base for all U,V,W-parametric object, implementing Evaluate() that returns a point as a function of
/// three U,V,W parameters.
class MotionApi MotionVolume : public MotionGeometry {
  public:
    MotionVolume() {}
    MotionVolume(const MotionVolume& source){};
    virtual ~MotionVolume() {}

    /// "Virtual" copy constructor (covariant return type).
    // virtual MotionVolume* Clone() const override { };

    /// Evaluates a point in the volume, given parametric coordinates U,V,W.
    /// Parameters U V W always work in 0..1 range.
    /// Computed value goes into the 'pos' reference.
    /// It must be implemented by inherited classes.
    virtual void Evaluate(MotionVector<>& pos, const double parU, const double parV, const double parW) const = 0;

    /// Tell if the volume is closed (periodic) in parametric coordinate
    virtual bool Get_closed_U() const { return false; }

    /// Tell if the volume is closed (periodic) in parametric coordinate
    virtual bool Get_closed_V() const { return false; }

    /// Tell if the volume is closed (periodic) in parametric coordinate
    virtual bool Get_closed_W() const { return false; }

    /// This is a volume
    virtual int GetManifoldDimension() const override { return 3; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionVolume, 0)

}  // end namespace motion

#endif
