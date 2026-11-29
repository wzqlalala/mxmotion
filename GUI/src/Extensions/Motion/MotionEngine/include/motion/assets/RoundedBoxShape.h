#ifndef MOTION_ROUNDEDBOXSHAPE_H
#define MOTION_ROUNDEDBOXSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/RoundedBox.h"

namespace motion {

/// 类： referencing a rounded box shape that can be visualized in some way.
class MotionApi MotionRoundedBoxShape : public MotionVisualShape {
  public:
    MotionRoundedBoxShape();
    MotionRoundedBoxShape(const geometry::MotionRoundedBox& box);

    ~MotionRoundedBoxShape() {}

    // Access the rounded box geometry
    geometry::MotionRoundedBox& GetRoundedBoxGeometry() { return groundedbox; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionRoundedBox groundedbox;
};

MOTION_CLASS_VERSION(MotionRoundedBoxShape, 0)

}  // end namespace motion

#endif
