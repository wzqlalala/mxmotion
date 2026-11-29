#pragma once

#include "motion/collision/motion/CollisionData.h"
#include "motion/collision/motion/ConvexShape.h"

namespace motion {
namespace collision {

/// @addtogroup collision_mc
/// @{

/// 类： performing ray intersection tests.
class MotionApi MotionRayTest {
  public:
    /// Information on ray intersection test result.
    struct RayHitInfo {
        int shapeID;   ///< identifier of closest hit shape
        real3 point;   ///< hit point in absolute frame
        real3 normal;  ///< normal to shape at hit point
        real t;        ///< ray parameter at hit point (in [0,1])
        real dist;     ///< distance to hit point from ray origin
    };

    MotionRayTest(std::shared_ptr<MotionCollisionData> data);

    /// Check for intersection of the given ray with all 碰撞形状s in the system.
    /// Uses a variant of the 3D Digital Differential Analyser (Akira Fujimoto, "ARTS: Accelerated Ray Tracing Systems",
    /// 1986) to efficiently traverse the broadphase grid and analytical shape-ray intersection tests.
    bool Check(const real3& start,  ///< ray start point
               const real3& end,    ///< ray end point
               RayHitInfo& info     ///< [output] test result info
    );

    /// 返回 number of bins visited by the DDA algorithm during the last ray test.
    uint GetNumBinTests() const { return num_bin_tests; }

    /// 返回 number of ray-shape checks required by the last ray test.
    uint GetNumShapeTests() const { return num_shape_tests; }

  private:
    /// Dispatcher for analytic functions for ray intersection with primitive shapes.
    bool CheckShape(const ConvexBase& shape,  ///< candidate shape
                    const real3& start,       ///< ray start point
                    const real3& end,         ///< ray end point
                    real3& normal,            ///< [output] normal to shape at intersectin point
                    real& mindist2            ///< [output] smallest squared distance to ray origin
    );

    std::shared_ptr<MotionCollisionData> cd_data;  ///< shared 碰撞检测 data
    uint num_bin_tests;                        ///< number of bins visited during last ray test
    uint num_shape_tests;                      ///< number of shape checked during last ray test
};

/// @} collision_mc

}  // end namespace collision
}  // end namespace motion
