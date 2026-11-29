#ifndef MOTION_COLLISION_SYSTEM_MOTION_MULTICORE_H
#define MOTION_COLLISION_SYSTEM_MOTION_MULTICORE_H

#include "motion/multicore/ApiMulticore.h"
#include "motion/multicore/DataManager.h"

#include "motion/collision/CollisionSystemMotion.h"

namespace motion {

// Forward declaration for friend class declaration
class MotionSystemMulticore;

namespace collision {

/// @addtogroup 多核_collision
/// @{

/// Motion custom 多核 collision system.
/// Contains both the broadphase and the narrow phase methods.
class MOTION_MULTICORE_API MotionCollisionSystemMotionMulticore : public MotionCollisionSystemMotion {
  public:
    MotionCollisionSystemMotionMulticore(MotionMulticoreDataManager* dc);
    ~MotionCollisionSystemMotionMulticore();

    /// 设置 number of OpenMP threads for collision detection.
    virtual void SetNumThreads(int nthreads) override;

    /// Synchronization operations, invoked before running the collision detection.
    /// Different from the base class function, this overrides points to already allocated contactable state
    /// information (in the Motion::Multicore data manager).
    virtual void PreProcess() override;

    /// Synchronization operations, invoked after running the collision detection.
    virtual void PostProcess() override;

    /// Fill in the provided contact container with collision information after Run().
    /// Different from the base class function, this override loads into a MotionContactContainerMulticore.
    virtual void ReportContacts(MotionContactContainer* container) override;

    /// Fill in the provided proximity container with near point information after Run().
    /// Not used.
    virtual void ReportProximities(MotionProximityContainer* mproximitycontainer) override {}

  private:
    MotionMulticoreDataManager* data_manager;

    friend class motion::MotionSystemMulticore;
};

/// @} 多核_colision

}  // end namespace collision
}  // end namespace motion

#endif
