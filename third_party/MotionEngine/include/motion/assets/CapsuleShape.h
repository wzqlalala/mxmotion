#ifndef MOTION_CAPSULESHAPE_H
#define MOTION_CAPSULESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Capsule.h"

namespace motion {

/// 类： referencing a capsule shape that can be visualized in some way.
class MotionApi MotionCapsuleShape : public MotionVisualShape {
  public:
    MotionCapsuleShape();
    MotionCapsuleShape(const geometry::MotionCapsule& cap);

    ~MotionCapsuleShape() {}

    // Access the capsule geometry.
    geometry::MotionCapsule& GetCapsuleGeometry() { return gcapsule; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionCapsule gcapsule;
};

MOTION_CLASS_VERSION(MotionCapsuleShape, 0)

}  // end namespace motion

#endif
