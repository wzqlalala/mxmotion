#ifndef MOTION_COLLISION_UTILS_BULLET_H
#define MOTION_COLLISION_UTILS_BULLET_H

#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"
#include "motion/geometry/TriangleMeshConnected.h"
#include "motion/collision/bullet/LinearMath/cbtVector3.h"
#include "motion/collision/bullet/LinearMath/cbtMinMax.h"

namespace motion {
namespace collision {

/// @addtogroup collision_bullet
/// @{

/// Utilities for Bullet-based 碰撞检测
namespace bt_utils {

/// Project point onto line.
MotionApi cbtVector3 ProjectPointOnLine(const cbtVector3& lP,  ///< point on line
                                    const cbtVector3& lD,  ///< line direction (unit vector)
                                    const cbtVector3& P    ///< point
);

/// Calculate distance from point to line
MotionApi cbtScalar DistancePointToLine(const cbtVector3& lP,  ///< point on line
                                    const cbtVector3& lD,  ///< line direction (unit vector)
                                    const cbtVector3& P    ///< point
);

/// Snap the specified location to a point on a box with given half-dimensions.
/// The in/out location is assumed to be specified in the frame of the box (which is therefore assumed to be an AABB
/// centered at the origin).  The return code indicates the box axes that caused snapping:
///   - first bit (least significant) corresponds to x-axis
///   - second bit corresponds to y-axis
///   - third bit corresponds to z-axis
///
/// Therefore:
///   code = 0 indicates an interior point
///   code = 1 or code = 2 or code = 4  indicates snapping to a face
///   code = 3 or code = 5 or code = 6  indicates snapping to an edge
///   code = 7 indicates snapping to a corner
MotionApi int SnapPointToBox(const cbtVector3& hdims,  ///< box half-dimensions
                         cbtVector3& loc           ///< point (in/out)
);

/// Check if given point is inside box (point expressed in box frame).
MotionApi bool PointInsideBox(const cbtVector3& hdims,  ///< box half-dimensions
                          const cbtVector3& loc     ///< point

);

/// Find the closest box face to the given point (expressed in box frame).
/// Returns +1, +2, +3 (for a "positive" face in x, y, z, respectively) or -1, -2, -3 (for a "negative" face).
MotionApi int FindClosestBoxFace(const cbtVector3& hdims,  ///< box half-dimensions
                             const cbtVector3& loc     ///< point
);

// 工具函数 function for intersecting a box with a line segment.
// It is assumed that the box is centered at the origin and the segment is expressed in the box frame.
// The function returns false if the segment does not intersect the box.
MotionApi bool IntersectSegmentBox(const cbtVector3& hdims,  ///< box half-dimensions
                               const cbtVector3& c,      ///< segment center point
                               const cbtVector3& a,      ///< segment direction (unit vector)
                               const cbtScalar hlen,     ///< segment half-length
                               const cbtScalar tol,      ///< tolerance for parallelism test
                               cbtScalar& tMin,          ///< segment parameter of first intersection point
                               cbtScalar& tMax           ///< segment parameter of second intersection point
);

/// 工具函数 function to intersect a line with a plane
/// Plane equation: pN.X = pN.pP
/// Line equation:  X = lP + t * lD
/// Solution:       t = pN.(pP-lP) / pN.lD
MotionApi bool IntersectLinePlane(const cbtVector3& lP,  ///< point on line
                              const cbtVector3& lD,  ///< line direction (unit vector)
                              const cbtVector3& pP,  ///< point on plane
                              const cbtVector3& pN,  ///< plane normal (unit vector)
                              const cbtScalar tol,   ///< tolerance for orthogonality test
                              cbtScalar& t           ///< line parameter of intersection point
);

/// 工具函数 function to intersect a segment with a cylinder.
/// Segment assumed to be parameterized as sP = sC + t * sD, with -sH <= t <= sH.
/// Cylinder given by its center cC, axis direction cD, halh-lengh cH, and radius cR.
/// Assume |sD| = |cD| = 1.
/// (1) Find tMin and tMax where the segment supporting line intersects cylindrical surface by finding
///     points on segment at a distance cR from the cylinder axis line.
/// (2) Clamp result to cylinder end-caps.
/// (3) Clamp result to segment length.
MotionApi bool IntersectSegmentCylinder(const cbtVector3& sC,  ///< segment center point
                                    const cbtVector3& sD,  ///< segment direction (unit vector)
                                    const cbtScalar sH,    ///< segment half-length
                                    const cbtVector3& cC,  ///< cylinder axis center
                                    const cbtVector3& cD,  ///< cylinder axis direction (unit vector)
                                    const cbtScalar cH,    ///< cylinder axis half-length (cylinder halh-height)
                                    const cbtScalar cR,    ///< cylinder radius
                                    const cbtScalar tol,   ///< tolerance for parallelism test
                                    cbtScalar& tMin,       ///< segment parameter of first intersection point
                                    cbtScalar& tMax        ///< segment parameter of second intersection point
);

/// Wrapper for using and exporting the Bullet implementation of the convex hull library.
class MotionApi MotionConvexHullLibraryWrapper {
  public:
    MotionConvexHullLibraryWrapper();
    void ComputeHull(const std::vector<MotionVector<> >& points, geometry::MotionTriangleMeshConnected& vshape);
};

}  // namespace bt_utils

/// @} collision_bullet

}  // namespace collision
}  // namespace motion

#endif
