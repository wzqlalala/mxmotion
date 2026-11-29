#ifndef MOTION_OBJCONESHAPE_H
#define MOTION_OBJCONESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Cone.h"

namespace motion {

/// 类： referencing a cone shape that can be visualized in some way.
class MotionApi MotionConeShape : public MotionVisualShape {
  public:
    MotionConeShape();
    MotionConeShape(const geometry::MotionCone& cone);

    ~MotionConeShape(){};

    // Access the cone geometry.
    geometry::MotionCone& GetConeGeometry() { return gcone; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionCone gcone;
};

MOTION_CLASS_VERSION(MotionConeShape, 0)

}  // end namespace motion

#endif
