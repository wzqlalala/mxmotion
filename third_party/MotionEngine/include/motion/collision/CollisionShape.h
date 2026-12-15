#ifndef MOTION_COLLISION_SHAPE
#define MOTION_COLLISION_SHAPE

#include "motion/core/ApiCE.h"
#include "motion/physics/MaterialSurface.h"

namespace motion {
namespace collision {

/// @addtogroup motion_collision
/// @{

/// Class defining a 碰撞形状.
class MotionApi MotionCollisionShape {
  public:
    /// Supported 碰撞形状 types.
    enum Type {
        SPHERE,
        ELLIPSOID,
        BOX,
        CYLINDER,
        CYLSHELL,
        CONVEXHULL,
        TRIANGLEMESH,
        BARREL,
        POINT,
        TRIANGLE,
        CAPSULE,
        CONE,         // Currently implemented in parallel only
        ROUNDEDBOX,   // Currently implemented in parallel only
        ROUNDEDCYL,   // Currently implemented in parallel only
        ROUNDEDCONE,  // Currently implemented in parallel only
        CONVEX,       // Currently implemented in parallel only
        TETRAHEDRON,  // Currently implemented in parallel only
        PATH2D,
        UNKNOWN_SHAPE
    };

    MotionCollisionShape();
    MotionCollisionShape(
        Type type,
        std::shared_ptr<MotionMaterialSurface> material);
    virtual ~MotionCollisionShape() {}

    Type GetType() const { return m_type; }
    std::shared_ptr<MotionMaterialSurface> GetMaterial() const { return m_material; }
    MotionContactMethod GetContactMethod() const { return m_material->GetContactMethod(); }

  protected:
    Type m_type;                                    ///< type of 碰撞形状
    std::shared_ptr<MotionMaterialSurface> m_material;  ///< surface contact material

    friend class MotionCollisionModel;
};

/// @} motion_collision

}  // end namespace collision
}  // end namespace motion

#endif
