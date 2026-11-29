#ifndef MOTION_OBJSBOXSHAPE_H
#define MOTION_OBJSBOXSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Box.h"

namespace motion {

/// 类： a box shape that can be visualized in some way.
class MotionApi MotionBoxShape : public MotionVisualShape {
  public:
    MotionBoxShape();
    MotionBoxShape(const geometry::MotionBox& box);

    ~MotionBoxShape() {}

    /// Access the box geometry.
    geometry::MotionBox& GetBoxGeometry() { return gbox; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionBox gbox;
};

MOTION_CLASS_VERSION(MotionBoxShape, 0)

}  // end namespace motion

#endif
