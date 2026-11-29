#ifndef MOTION_OBJSPHERESHAPE_H
#define MOTION_OBJSPHERESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Sphere.h"

namespace motion {

/// 类： referencing a sphere shape that can be visualized in some way.
class MotionApi MotionSphereShape : public MotionVisualShape {
  public:
    MotionSphereShape();
    MotionSphereShape(const geometry::MotionSphere& sphere);

    ~MotionSphereShape() {}

    // Access the sphere geometry.
    geometry::MotionSphere& GetSphereGeometry() { return gsphere; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionSphere gsphere;
};

MOTION_CLASS_VERSION(MotionSphereShape, 0)

}  // end namespace motion

#endif
