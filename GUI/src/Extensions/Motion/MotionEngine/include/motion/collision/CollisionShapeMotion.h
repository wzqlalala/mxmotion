#ifndef MOTION_COLLISION_SHAPE_MOTION
#define MOTION_COLLISION_SHAPE_MOTION

#include "motion/collision/CollisionShape.h"

#include "motion/math/real3.h"
#include "motion/math/real4.h"

namespace motion {
namespace collision {

/// @addtogroup collision_mc
/// @{

/// Collision shape for the custom multicore Motion 碰撞系统.
class MotionCollisionShapeMotion : public MotionCollisionShape {
  public:
    MotionCollisionShapeMotion(Type t, std::shared_ptr<MotionMaterialSurface> material)
        : MotionCollisionShape(t, material), convex(nullptr) {}

    real3 A;        ///< location
    real3 B;        ///< dimensions
    real3 C;        ///< extra
    quaternion R;   ///< rotation
    real3* convex;  ///< pointer to convex data;
};

/// @} collision_mc

}  // end namespace collision
}  // end namespace motion

#endif
