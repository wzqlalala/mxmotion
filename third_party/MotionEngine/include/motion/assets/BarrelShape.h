#ifndef MOTION_BARRELSHAPE_H
#define MOTION_BARRELSHAPE_H

#include "motion/assets/VisualShape.h"

namespace motion {

/// 类： referencing a barrel shape (a lathed arc) that can be visualized in some way.
class MotionApi MotionBarrelShape : public MotionVisualShape {
  public:
    MotionBarrelShape();
    MotionBarrelShape(double mHlow, double mHsup, double mRvert, double mRhor, double mRoffset);

    ~MotionBarrelShape() {}

    double GetHlow() { return Hlow; }
    void SetHlow(double ms) { Hlow = ms; }

    double GetHsup() { return Hsup; }
    void SetHsup(double ms) { Hsup = ms; }

    double GetRvert() { return Rvert; }
    void SetRvert(double ms) { Rvert = ms; }

    double GetRhor() { return Rhor; }
    void SetRhor(double ms) { Rhor = ms; }

    double GetRoffset() { return Roffset; }
    void SetRoffset(double ms) { Roffset = ms; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    // geometry::MotionBarrel gbarrel; // maybe in future the following data can be moved into a MotionGeometry class?
    double Hlow;
    double Hsup;
    double Rvert;
    double Rhor;
    double Roffset;
};

MOTION_CLASS_VERSION(MotionBarrelShape, 0)

}  // end namespace motion

#endif
