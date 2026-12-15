#ifndef MOTION_LINESHAPE_H
#define MOTION_LINESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Line.h"
#include "motion/geometry/LineSegment.h"

namespace motion {

/// 类： referencing a MotionLine that can be visualized in some way.
class MotionApi MotionLineShape : public MotionVisualShape {
  public:
    MotionLineShape();
    MotionLineShape(std::shared_ptr<geometry::MotionLine>& mline);
    virtual ~MotionLineShape() {}

    /// Access the line geometry.
    std::shared_ptr<geometry::MotionLine> GetLineGeometry() { return gline; }

    /// 设置 line geometry.
    void SetLineGeometry(std::shared_ptr<geometry::MotionLine> mline) { gline = mline; }

    const std::string& GetName() const { return name; }
    void SetName(const std::string& mname) { name = mname; }

    unsigned int GetNumRenderPoints() const { return npoints; }
    void SetNumRenderPoints(unsigned int n) { npoints = n; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    std::shared_ptr<geometry::MotionLine> gline;  ///< underlying line geometry
    std::string name;                         ///< asset name
    unsigned int npoints;                     ///< number of points evaluated when rendering
};

MOTION_CLASS_VERSION(MotionLineShape, 0)

}  // end namespace motion

#endif
