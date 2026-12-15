#ifndef MOTION_ROUNDEDCYLINDERSHAPE_H
#define MOTION_ROUNDEDCYLINDERSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/RoundedCylinder.h"

namespace motion {

/// 类： referencing a rounded cylinder shape that can be visualized in some way.
class MotionApi MotionRoundedCylinderShape : public MotionVisualShape {
  public:
    MotionRoundedCylinderShape();
    MotionRoundedCylinderShape(const geometry::MotionRoundedCylinder& cyl);

    ~MotionRoundedCylinderShape() {}

    // Access the rounded cylinder geometry.
    geometry::MotionRoundedCylinder& GetRoundedCylinderGeometry() { return groundedcyl; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionRoundedCylinder groundedcyl;
};

MOTION_CLASS_VERSION(MotionRoundedCylinderShape, 0)

}  // end namespace motion

#endif
