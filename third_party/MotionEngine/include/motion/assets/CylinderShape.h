#ifndef MOTION_CYLINDERSHAPE_H
#define MOTION_CYLINDERSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Cylinder.h"

namespace motion {

/// 类： referencing a cylinder shape that can be visualized in some way.
class MotionApi MotionCylinderShape : public MotionVisualShape {
  public:
    MotionCylinderShape();
    MotionCylinderShape(const geometry::MotionCylinder& cyl);

    ~MotionCylinderShape(){};

    // Access the cylinder geometry.
    geometry::MotionCylinder& GetCylinderGeometry() { return gcylinder; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionCylinder gcylinder;
};

MOTION_CLASS_VERSION(MotionCylinderShape, 0)

}  // end namespace motion

#endif
