#ifndef MOTION_COLLISION_UTILS_H
#define MOTION_COLLISION_UTILS_H

#include "motion/core/ApiCE.h"
#include "motion/physics/Body.h"

namespace motion {
namespace collision {

/// @addtogroup motion_collision
/// @{

/// Collision detection utility functions
namespace utils {

/// Calculate the line segment PaPb that is the shortest route between
/// two lines P1P2 and P3P4. Calculate also the values of mua and mub where
///    Pa = P1 + mua (P2 - P1)
///    Pb = P3 + mub (P4 - P3)
/// Return false if no solution exists.
MotionApi bool LineLineIntersect(const MotionVector<>& p1,
                             const MotionVector<>& p2,
                             const MotionVector<>& p3,
                             const MotionVector<>& p4,
                             MotionVector<>* pa,
                             MotionVector<>* pb,
                             double* mua,
                             double* mub);

/// Calculate distance between a point p and a line identified
/// with segment dA,dB. Returns distance. Also, the mu value reference
/// tells if the nearest projection of point on line falls into segment (for mu 0...1)
MotionApi double PointLineDistance(const MotionVector<>& p,
                               const MotionVector<>& dA,
                               const MotionVector<>& dB,
                               double& mu,
                               bool& is_insegment);

/// Calculate distance of a point from a triangle surface.
/// Also computes if projection is inside the triangle.
/// If is_into = true, Bprojected is also computed.
/// Returns distance (positive if 'out' side, out is where points A1 A2 A3 can be read in clockwise fashion)
MotionApi double PointTriangleDistance(const MotionVector<>& B,
                                   const MotionVector<>& A1,
                                   const MotionVector<>& A2,
                                   const MotionVector<>& A3,
                                   double& mu,
                                   double& mv,
                                   bool& is_into,
                                   MotionVector<>& Bprojected);

/// Check if the triangle defined by the two given vectors is degenerate.
MotionApi bool DegenerateTriangle(const MotionVector<>& Dx, const MotionVector<>& Dy);

/// Check if the triangle defined by the three given vertices is degenerate.
MotionApi bool DegenerateTriangle(const MotionVector<>& v1, const MotionVector<>& v2, const MotionVector<>& v3);

}  // end namespace utils

/// @} motion_collision

}  // end namespace collision
}  // end namespace motion

#endif
