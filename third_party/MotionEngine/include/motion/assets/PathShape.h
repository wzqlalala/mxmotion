#ifndef MOTION_PATHSHAPE_H
#define MOTION_PATHSHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/LineArc.h"
#include "motion/geometry/LinePath.h"
#include "motion/geometry/LineSegment.h"

namespace motion {

/// 类： referencing a MotionLinePath that can be visualized in some way.
class MotionApi MotionPathShape : public MotionVisualShape {
  public:
    MotionPathShape();
    MotionPathShape(std::shared_ptr<geometry::MotionLinePath>& mpath);
    ~MotionPathShape() {}

    /// Access the underlying path geometry.
    std::shared_ptr<geometry::MotionLinePath> GetPathGeometry() { return gpath; }

    unsigned int GetNumRenderPoints() const { return npoints; }
    void SetNumRenderPoints(unsigned int n) { npoints = n; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::shared_ptr<geometry::MotionLinePath> gpath;  ///< underlying path geometry
    unsigned int npoints;                         ///< number of points evaluated when rendering
};

MOTION_CLASS_VERSION(MotionPathShape, 0)

}  // end namespace motion

#endif
