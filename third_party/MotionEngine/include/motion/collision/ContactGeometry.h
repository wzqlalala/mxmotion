#ifndef MOTION_CONTACT_GEOMETRY_H
#define MOTION_CONTACT_GEOMETRY_H

#include "motion/core/Coordsys.h"
#include "motion/core/ApiCE.h"

namespace motion {
namespace collision {
class MotionCollisionModel;

struct MotionContactGeometryResult {
    bool supported = false;
    bool active = false;
    MotionVector<> normal, pointA, pointB;
    double distance = 0;
};

/// Immutable narrow-phase geometry for an already discovered physical witness.
/// Frames are the collision REF frames, supplied explicitly for the trial
/// state. Model identities determine orientation, including swapped callers.
/// active=false means no force-bearing witness in this candidate group; its
/// normal/points are unspecified diagnostics and must not generate force/Jacobians.
/// The evaluator does not discover new broad-phase pairs or read mutable poses.
class MotionContactGeometry {
  public:
    virtual ~MotionContactGeometry() {}
    virtual MotionContactGeometryResult Evaluate(
        const MotionCollisionModel* modelA, const MotionCoordsys<>& frameA,
        const MotionCollisionModel* modelB, const MotionCoordsys<>& frameB,
        const MotionVector<>& reference_world) const = 0;
};

/// Internal scheduling eligibility for the native, closed immutable snapshots.
/// Unknown user implementations (including native subclasses with overrides)
/// keep eager tangents. This adds no virtual member to the geometry contract.
MotionApi bool CanDeferContactGeometry(const MotionContactGeometry* geometry);
}  // namespace collision
}  // namespace motion
#endif
