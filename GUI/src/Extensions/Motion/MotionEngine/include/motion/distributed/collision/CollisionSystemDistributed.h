#pragma once

#include "motion/multicore/DataManager.h"
#include "motion/multicore/collision/CollisionSystemMotionMulticore.h"

#include "motion/distributed/DistributedDataManager.h"

namespace motion {
namespace collision {

/// @addtogroup distributed_collision
/// @{

/// This class scaffolds on MotionCollisionSystemMotionMulticore in order to manage
/// collision data for the system during MPI exchanges.
/// Maintains a mapping from a body to its shapes.
class MotionCollisionSystemDistributed : public MotionCollisionSystemMotionMulticore {
  public:
    MotionCollisionSystemDistributed(MotionMulticoreDataManager* dm, MotionDistributedDataManager* ddm);
    ~MotionCollisionSystemDistributed();

    /// Add a collision model to the collision engine.
    /// Creates a mapping entry from the associated body to its collision shapes.
    virtual void Add(MotionCollisionModel* model) override;

    /// Remove a collision model from the collision engine.
    /// Deactivates the body in the data manager of Motion::Multicore and marks the space as free.
    virtual void Remove(MotionCollisionModel* model) override;

  private:
    /// Mark bodies whose AABB is contained within the specified box.
    virtual void GetOverlappingAABB(custom_vector<char>& active_id, real3 Amin, real3 Amax) override;

    MotionDistributedDataManager* ddm;
};
/// @} distributed_collision

} /* namespace collision */
} /* namespace motion */
