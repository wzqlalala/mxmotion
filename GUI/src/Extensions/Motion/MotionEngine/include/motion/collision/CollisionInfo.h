#ifndef MOTION_COLLISION_INFO_H
#define MOTION_COLLISION_INFO_H

#include <memory>

#include "motion/collision/CollisionModel.h"
#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"

namespace motion {
namespace collision {
class MotionContactGeometry;

/// @addtogroup motion_collision
/// @{

/// Class defining basic geometric information for collision pairs.
class MotionApi MotionCollisionInfo {
  public:
    MotionCollisionModel* modelA;  ///< model A
    MotionCollisionModel* modelB;  ///< model B
    MotionCollisionShape* shapeA;  ///< 碰撞形状 in model A
    MotionCollisionShape* shapeB;  ///< 碰撞形状 in model B
    MotionVector<> vpA;            ///< coll.point on A, in abs coords
    MotionVector<> vpB;            ///< coll.point on B, in abs coords
    MotionVector<> vN;             ///< coll.normal, respect to A, in abs coords
    double distance;           ///< distance (negative for penetration)
    double eff_radius;         ///< effective radius of curvature at contact (SMC only)
    float* reaction_cache;     ///< pointer to some persistent user cache of reactions
    std::shared_ptr<const MotionContactGeometry> geometry; ///< optional immutable trial-state narrow-phase evaluator

    /// Basic default constructor.
    MotionCollisionInfo();

    /// Copy from other.
    MotionCollisionInfo(const MotionCollisionInfo& other, const bool swap = false);

    /// Swap models, that is modelA becomes modelB and viceversa.
    void SwapModels();

    /// 设置 default effective radius of curvature (for SMC contact).
    /// <pre>
    /// A 碰撞系统 should evaluate this value for each collision using
    ///     1/r_eff = 1/rA + 1/rB
    /// where rA and rB are the radii of curvature of the two surfaces at the contact point.
    /// </pre>
    /// If a 碰撞系统 does not set this quantity, all collisions use this default value.
    static void SetDefaultEffectiveCurvatureRadius(double eff_radius);

    /// 返回 current value of the default effective radius of curvature.
    static double GetDefaultEffectiveCurvatureRadius();
};

/// @} motion_collision

}  // end namespace collision
}  // end namespace motion

#endif
