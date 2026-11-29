#ifndef MOTION_OBJELLIPSOIDSHAPE_H
#define MOTION_OBJELLIPSOIDSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Ellipsoid.h"

namespace motion {

/// 类： referencing an ellipsoid shape that can be visualized in some way.
class MotionApi MotionEllipsoidShape : public MotionVisualShape {
  public:
    MotionEllipsoidShape();
    MotionEllipsoidShape(const geometry::MotionEllipsoid& ellipsoid);

    ~MotionEllipsoidShape(){};

    // Access the ellipsoid geometry.
    geometry::MotionEllipsoid& GetEllipsoidGeometry() { return gellipsoid; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    geometry::MotionEllipsoid gellipsoid;
};

MOTION_CLASS_VERSION(MotionEllipsoidShape, 0)

}  // end namespace motion

#endif
