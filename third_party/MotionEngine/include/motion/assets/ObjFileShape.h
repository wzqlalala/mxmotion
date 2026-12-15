#ifndef MOTION_OBJFILE_SHAPE_H
#define MOTION_OBJFILE_SHAPE_H

#include "motion/assets/VisualShape.h"

namespace motion {

/// 类： referencing a Wavefront OBJ file containing a shape that can be visualized in some way.
/// The file is not loaded into this object; this is simply a reference to the resource on disk.
class MotionApi MotionObjFileShape : public MotionVisualShape {
  public:
    MotionObjFileShape();
    MotionObjFileShape(const std::string& fname);

    ~MotionObjFileShape() {}

    std::string GetFilename() const { return filename; }
    void SetFilename(const std::string& fname) { filename = fname; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::string filename;
};

MOTION_CLASS_VERSION(MotionObjFileShape, 0)

}  // end namespace motion

#endif
