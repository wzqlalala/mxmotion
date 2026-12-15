#ifndef MOTION_MATHEMATICS_H
#define MOTION_MATHEMATICS_H

#include <cmath>
#include <cfloat>
#include <cassert>

#include "motion/core/ApiCE.h"

namespace motion {
// CONSTANTS

static const double MOTION_PI = 3.141592653589793238462643383279;
static const double MOTION_PI_2 = 1.570796326794896619231321691639;
static const double MOTION_PI_4 = 0.785398163397448309615660845819;
static const double MOTION_1_PI = 0.318309886183790671537767526745;
static const double MOTION_2PI = 6.283185307179586476925286766559;
static const double MOTION_RAD_TO_DEG = 180.0 / 3.1415926535897932384626433832795;
static const double MOTION_DEG_TO_RAD = 3.1415926535897932384626433832795 / 180.0;
static const double MOTION_RPM_TO_RPS = MOTION_PI / 30.0;

static const double MOTION_SQRT_2 = 1.41421356237309504880;
static const double MOTION_SQRT_1_2 = 0.70710678118654752440;

static const double MOTION_E = 2.71828182845904523536;
static const double MOTION_LOG2E = 1.44269504088896340736;
static const double MOTION_LOG10E = 0.43429448190325182765;
static const double MOTION_LN2 = 0.69314718055994530941;
static const double MOTION_LN10 = 2.30258509299404568402;

static const double BDF_STEP_HIGH = 1e-4;
static const double BDF_STEP_LOW = 1e-7;

// ANGLE CONVERSIONS

/// Computes the atan2, returning angle given cosine and sine.
MotionApi double MotionAtan2(double mcos, double msin);

// OTHER

/// Returns random value in (0..1) interval with Park-Miller method
MotionApi double MotionRandom();

/// 设置 seed of the MotionRandom function 	(Park-Miller method)
MotionApi void MotionSetRandomSeed(long newseed);

/// Computes a 1D harmonic multi-octave noise
MotionApi double MotionNoise(double x, double amp, double freq, int octaves, double amp_ratio);

/// Maximum between two values
inline int MotionMax(int a, int b) {
    if (a > b)
        return a;
    return b;
}
/// Maximum between two values
inline double MotionMax(double a, double b) {
    if (a > b)
        return a;
    return b;
}
/// Minimum between two values
inline int MotionMin(int a, int b) {
    if (a < b)
        return a;
    return b;
}
/// Minimum between two values
inline double MotionMin(double a, double b) {
    if (a < b)
        return a;
    return b;
}

/// Clamp and modify the specified value to lie within the given limits.
template <typename T>
void MotionClampValue(T& value, T limitMin, T limitMax) {
    if (value < limitMin)
        value = limitMin;
    else if (value > limitMax)
        value = limitMax;
}

/// Clamp the specified value to lie within the given limits.
template <typename T>
T MotionClamp(T value, T limitMin, T limitMax) {
    if (value < limitMin)
        return limitMin;
    if (value > limitMax)
        return limitMax;

    return value;
}

/// Signum function.
template <typename T>
int MotionSignum(T x) {
    return (x > T(0)) - (x < T(0));
}

/// Smooth (sinusoidal) ramp between y1 and y2.
/// Note: must have x1 < x2 (no check).
MotionApi double MotionSineStep(double x, double x1, double y1, double x2, double y2);

/// Parameter make periodic in 0..1
/// (using 0..1 modulus if closed, otherwise clamping in 0..1 range)
MotionApi void MotionPeriodicPar(double& u, int closed);

}  // end namespace motion

#endif
