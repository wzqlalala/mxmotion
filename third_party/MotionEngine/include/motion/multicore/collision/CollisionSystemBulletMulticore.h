#pragma once

#include "motion/core/ApiCE.h"

#include "motion/physics/Body.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/ProximityContainer.h"

#include "motion/collision/CollisionSystem.h"
#include "motion/collision/bullet/cbtBulletCollisionCommon.h"
#include "motion/collision/gimpact/GIMPACT/Bullet/cbtGImpactCollisionAlgorithm.h"

#include "motion/collision/bullet/LinearMath/cbtPoolAllocator.h"

#include "motion/multicore/MulticoreDefines.h"

namespace motion {

class MotionSystemMulticore;  // forward declaration
class MotionMulticoreDataManager;

namespace collision {

/// @addtogroup 多核_collision
/// @{

/// Collision engine based on the 'Bullet' library.
/// Contains both the broadphase and the narrow phase Bullet methods.
class MOTION_MULTICORE_API MotionCollisionSystemBulletMulticore : public MotionCollisionSystem {
  public:
    MotionCollisionSystemBulletMulticore(MotionMulticoreDataManager* dc);
    virtual ~MotionCollisionSystemBulletMulticore();

    /// 返回 type of this collision system.
    virtual MotionCollisionSystemType GetType() const override { return MotionCollisionSystemType::BULLET; }

    /// Clear all data instanced by this algorithm if any (like persistent contact manifolds)
    virtual void Clear(void) override;

    /// Add a collision 模型 to the collision engine (custom data may be allocated).
    virtual void Add(MotionCollisionModel* model) override;

    /// Remove a collision 模型 from the collision engine.
    virtual void Remove(MotionCollisionModel* model) override;

    /// 设置 number of OpenMP threads for collision detection.
    virtual void SetNumThreads(int nthreads) override;

    /// Run the algorithm and finds all the contacts.
    /// (Contacts will be managed by the Bullet persistent contact cache).
    virtual void Run() override;

    /// 返回一个n AABB bounding all collision shapes in the system
    virtual void GetBoundingBox(MotionVector<>& aabb_min, MotionVector<>& aabb_max) const override;

    /// Reset timers for collision detection.
    virtual void ResetTimers() override;

    /// 返回 time (in seconds) for broadphase collision detection.
    virtual double GetTimerCollisionBroad() const override;

    /// 返回 time (in seconds) for narrowphase collision detection.
    virtual double GetTimerCollisionNarrow() const override;

    /// Fill in the provided contact container with collision information after Run().
    virtual void ReportContacts(MotionContactContainer* mcontactcontainer) override;

    /// Fill in the provided proximity container with near point information after Run().
    /// Not used in Motion::Multicore.
    virtual void ReportProximities(MotionProximityContainer* mproximitycontainer) override {}

    /// Perform a ray-hit test with all collision 模型s.
    /// Currently not implemented.
    virtual bool RayHit(const MotionVector<>& from, const MotionVector<>& to, MotionRayhitResult& mresult) const override {
        return false;
    }

    /// Perform a ray-hit test with the specified collision 模型.
    /// Currently not implemented.
    virtual bool RayHit(const MotionVector<>& from,
                        const MotionVector<>& to,
                        MotionCollisionModel* model,
                        MotionRayhitResult& mresult) const override {
        return false;
    }

    // For Bullet related stuff
    cbtCollisionWorld* GetBulletCollisionWorld() { return bt_collision_world; }

  private:
    cbtCollisionConfiguration* bt_collision_configuration;
    cbtCollisionDispatcher* bt_dispatcher;
    cbtBroadphaseInterface* bt_broadphase;
    cbtCollisionWorld* bt_collision_world;

    MotionMulticoreDataManager* data_manager;

    unsigned int counter;
};

/// @} 多核_colision

}  // end namespace collision
}  // end namespace motion
