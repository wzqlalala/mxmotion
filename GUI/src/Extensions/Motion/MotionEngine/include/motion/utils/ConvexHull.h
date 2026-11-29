#ifndef MOTION_CONVEX_HULL_H
#define MOTION_CONVEX_HULL_H

#include <vector>
#include <unordered_map>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector2.h"

namespace motion {
namespace utils {

/// @addtogroup motion_utils
/// @{

/// Simple 2D convex hull class.
class MotionApi MotionConvexHull2D {
  public:
    enum Method {
        JARVIS,  ///< Jarvis algorithm (wrapping)
        GRAHAM   ///< Graham scan algorithm
    };

    /// Construct the convex hull of the specified points, using the given method.
    MotionConvexHull2D(std::vector<MotionVector2<>>& points, Method method = JARVIS);

    ~MotionConvexHull2D() {}

    /// 返回 points in the convex hull.
    const std::vector<MotionVector2<>>& GetHull() const { return m_hull; }

    /// 返回 perimeter of the convex hull.
    double GetPerimeter() const { return m_perimeter; }

    /// 返回一个rea enclosed by convex hull.
    double GetArea() const { return m_area; }

  private:
    /// Convex hull by wrapping (Jarvis algorithm).
    /// The current implementation returns all points on the convex hull, including any points
    /// that fall on the edges of the convex hull.  However, only vertices of the convex hull
    /// are guaranteed to be in order (as moving counter clock wise from bottom-left point).
    void ComputeJarvis(const std::vector<MotionVector2<>>& points, size_t n);

    /// Convex hull by Graham scan.
    /// Note that this algorithm will modify (permute) the input points.
    void ComputeGraham(std::vector<MotionVector2<>>& points, size_t n);

    std::vector<MotionVector2<>> m_hull;  ///< points in convex hull
    double m_perimeter;               ///< perimeter of convex hull
    double m_area;                    ///< area enclosed by convex hull
};

/// @} motion_utils

}  // end namespace utils
}  // end namespace motion

#endif
