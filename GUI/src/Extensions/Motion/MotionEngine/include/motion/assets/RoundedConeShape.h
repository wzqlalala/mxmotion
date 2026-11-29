#ifndef MOTION_ROUNDEDCONESHAPE_H
#define MOTION_ROUNDEDCONESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/RoundedCone.h"

namespace motion {

/// 类： referencing a rounded cone shape that can be visualized in some way.
class MotionApi MotionRoundedConeShape : public MotionVisualShape {
  public:
    MotionRoundedConeShape();
    MotionRoundedConeShape(const geometry::MotionRoundedCone& cone);

    ~MotionRoundedConeShape() {}

    // Access the rounded cone geometry.
    geometry::MotionRoundedCone& GetRoundedConeGeometry() { return groundedcone; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionRoundedCone groundedcone;
};

MOTION_CLASS_VERSION(MotionRoundedConeShape, 0)

}  // end namespace motion

#endif
