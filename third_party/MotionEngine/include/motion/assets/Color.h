#ifndef MOTION_COLOR_H
#define MOTION_COLOR_H

#include "motion/core/ClassFactory.h"
#include "motion/core/Stream.h"
#include "motion/serialization/Archive.h"

namespace motion {

/// Definition of a visual color.
/// The red (R), green (G), and blue (B) channels take values between 0 and 1.
class MotionApi MotionColor {
  public:
    float R;  ///< red channel [0,1]
    float G;  ///< green channel [0,1]
    float B;  ///< blue channel [0,1]

    MotionColor() : R(255), G(255), B(255) {}
    MotionColor(float red, float green, float blue) : R(red), G(green), B(blue) {}
    MotionColor(const MotionColor& other) : R(other.R), G(other.G), B(other.B) {}

    MotionColor& operator=(const MotionColor& other) {
        if (&other == this)
            return *this;
        R = other.R;
        G = other.G;
        B = other.B;
        return *this;
    }

    /// Compute a false color from a scalar value. Uses a cold-to-hot colormap.
    /// The 'v' scalar value is mapped in the vmin-vmax range.
    /// If out_of_range_as_bw option is true, then return white for v>vmax and black for v<vmin.
    static MotionColor ComputeFalseColor(double v, double vmin, double vmax, bool out_of_range_as_bw = false);

    /// Method to allow serialization of transient data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);
};

MOTION_CLASS_VERSION(MotionColor, 0)

}  // end namespace motion

#endif
