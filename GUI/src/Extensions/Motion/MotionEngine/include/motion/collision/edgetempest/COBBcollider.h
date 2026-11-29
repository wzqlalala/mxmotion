#ifndef MOTION_C_OBBCOLLIDER
#define MOTION_C_OBBCOLLIDER

#include "motion/collision/CollisionPair.h"

#include "motion/collision/edgetempest/CCompile.h"
#include "motion/collision/edgetempest/COBBTree.h"
#include "motion/collision/edgetempest/CNarrowPhaseCollider.h"

namespace motion {
namespace collision {

///
/// This class specializes the MotionNarrowPhaseCollider base class, in order
/// to 计算 case of collisions between two collision models
/// based on AABB trees.
///

class CHOBBcollider : public MotionNarrowPhaseCollider {
  public:
    CHOBBcollider();
    ~CHOBBcollider();

    /// Perform 碰撞检测 between two OBB-based
    /// 碰撞模型s (each belonging to a different rigid
    /// body, for example), given the absolute orientations and
    /// translations of the two models.
    /// The identified contacts will be inserted in the Contacts vector.
    ///
    eCollSuccess ComputeCollisions(MotionMatrix33<>& R1,
                                   Vector T1,
                                   MotionCollisionTree* oc1,
                                   MotionMatrix33<>& R2,
                                   Vector T2,
                                   MotionCollisionTree* oc2,
                                   eCollMode flag);

  private:
    void CollideRecurse(MotionMatrix33<>& R, Vector& T, CHOBBTree* o1, int b1, CHOBBTree* o2, int b2, eCollMode flag);
};

}  // end namespace collision
}  // end namespace motion

#endif
