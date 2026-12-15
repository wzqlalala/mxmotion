#ifndef MOTION_COLLISION_SHAPE_BULLET
#define MOTION_COLLISION_SHAPE_BULLET

#include "motion/collision/CollisionShape.h"
#include "motion/collision/bullet/BulletCollision/CollisionShapes/cbtCollisionShape.h"

namespace motion {
namespace collision {

/// @addtogroup collision_bullet
/// @{

/// Collision shape for Bullet 碰撞检测 system.
class MotionCollisionShapeBullet : public MotionCollisionShape {
  public:
    MotionCollisionShapeBullet(Type type, std::shared_ptr<MotionMaterialSurface> material)
        : MotionCollisionShape(type, material), m_bt_shape(nullptr) {}

    ~MotionCollisionShapeBullet() { delete m_bt_shape; }

  private:
    cbtCollisionShape* m_bt_shape;

    friend class MotionCollisionModelBullet;
};

/// @} collision_bullet

}  // end namespace collision
}  // end namespace motion

#endif
