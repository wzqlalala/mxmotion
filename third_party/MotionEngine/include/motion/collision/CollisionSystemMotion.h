#ifndef MOTION_COLLISION_SYSTEM_MOTION_H
#define MOTION_COLLISION_SYSTEM_MOTION_H

#include "motion/core/Timer.h"

#include "motion/collision/CollisionSystem.h"
#include "motion/collision/CollisionModelMotion.h"
#include "motion/collision/motion/CollisionData.h"
#include "motion/collision/motion/Broadphase.h"
#include "motion/collision/motion/Narrowphase.h"

#include "motion/math/MulticoreMath.h"

namespace motion {
namespace collision {

/// @addtogroup collision_mc
/// @{

/// Motion custom multicore 碰撞系统.
/// Contains both the broadphase and the 窄相碰撞检测 methods.
class MotionApi MotionCollisionSystemMotion : public MotionCollisionSystem {
  public:
    MotionCollisionSystemMotion();
    virtual ~MotionCollisionSystemMotion();

    /// 返回 type of this 碰撞系统.
    virtual MotionCollisionSystemType GetType() const override { return MotionCollisionSystemType::MULTICORE; }

    /// Set collision envelope for rigid shapes (default: MotionCollisionModel::GetDefaultSuggestedEnvelope).
    /// For stability of NSC contact, the envelope should be set to 5-10% of the smallest 碰撞形状 size (too
    /// large a value will slow down the narrowphase 碰撞检测). The envelope is the amount by which each
    /// 碰撞形状 is inflated prior to performing the collision detection, in order to create contact constraints
    /// before shapes actually come in contact. This 碰撞检测 system uses a global envelope, used for all
    /// rigid shapes in the system.
    void SetEnvelope(double envelope);

    /// 设置一个 fixed number of grid bins (default 10x10x10).
    /// This is the default setting; to continuously adjust the number of bins, use SetBroadphaseGridSize or
    /// SetBroadphaseGridDensity.
    void SetBroadphaseGridResolution(const MotionVector<int>& num_bins);

    /// 设置一个 variable number of grids, such that each bin has roughly the specified size.
    /// By default, a fixed grid resolution is used (see SetBroadphaseGridResolution).
    void SetBroadphaseGridSize(const MotionVector<>& bin_size);

    /// 设置一个 variable number of grid bins, such that there are roughly `density` 碰撞形状s per bin.
    /// By default, a fixed number of bins is used (see SetBroadphaseGridResolution).
    void SetBroadphaseGridDensity(double density);

    /// 设置 narrowphase algorithm (default: MotionNarrowphase::Algorithm::HYBRID).
    /// The Motion 碰撞检测 system provides several analytical 碰撞检测 algorithms, for particular
    /// pairs of shapes (see MotionNarrowphasePRIMS). For general convex shapes, the 碰撞系统 relies on the
    /// Minkovski Portal Refinement algorithm (see MotionNarrowphaseMPR).
    void SetNarrowphaseAlgorithm(MotionNarrowphase::Algorithm algorithm);

    /// Enable monitoring of shapes outside active 包围盒 (default: false).
    /// If enabled, objects whose collision shapes exit the active 包围盒 are deactivated (frozen).
    /// The size of the 包围盒 is specified by its min and max extents.
    void EnableActiveBoundingBox(const MotionVector<>& aabb_min, const MotionVector<>& aabb_max);

    /// 获取 dimensions of the "active" box.
    /// The return value indicates whether or not the active box feature is enabled.
    bool GetActiveBoundingBox(MotionVector<>& aabb_min, MotionVector<>& aabb_max) const;

    /// Clear all data instanced by this algorithm if any (like persistent contact manifolds).
    virtual void Clear(void) override {}

    /// Add a 碰撞模型 to the collision engine.
    virtual void Add(MotionCollisionModel* model) override;

    /// Remove a 碰撞模型 from the collision engine.
    /// Currently not implemented.
    virtual void Remove(MotionCollisionModel* model) override;

    /// Set the number of OpenMP threads for 碰撞检测.
    virtual void SetNumThreads(int nthreads) override;

    /// Synchronization operations, invoked before running the 碰撞检测.
    /// This function copies contactable state information in the 碰撞系统's data structures.
    virtual void PreProcess() override;

    /// Run the algorithm and finds all the contacts.
    virtual void Run() override;

    /// Synchronization operations, invoked after running the 碰撞检测.
    /// This function updates the list of active bodies (if active 包围盒 enabled).
    virtual void PostProcess() override;

    /// 返回一个n AABB bounding all 碰撞形状s in the system
    virtual void GetBoundingBox(MotionVector<>& aabb_min, MotionVector<>& aabb_max) const override;

    /// Reset any timers associated with 碰撞检测.
    virtual void ResetTimers() override;

    /// 返回 time (in seconds) for broadphase 碰撞检测.
    virtual double GetTimerCollisionBroad() const override;

    /// 返回 time (in seconds) for narrowphase 碰撞检测.
    virtual double GetTimerCollisionNarrow() const override;

    /// Fill in the provided contact container with collision information after Run().
    virtual void ReportContacts(MotionContactContainer* container) override;

    /// Fill in the provided proximity container with near point information after Run().
    /// Not used.
    virtual void ReportProximities(MotionProximityContainer* mproximitycontainer) override {}

    /// Perform a ray-hit test with all 碰撞模型s.
    /// Currently not implemented.
    virtual bool RayHit(const MotionVector<>& from, const MotionVector<>& to, MotionRayhitResult& result) const override;

    /// Perform a ray-hit test with the specified 碰撞模型.
    /// Currently not implemented.
    virtual bool RayHit(const MotionVector<>& from,
                        const MotionVector<>& to,
                        MotionCollisionModel* model,
                        MotionRayhitResult& result) const override;

    /// Method to trigger debug visualization of 碰撞形状s.
    /// The 'flags' argument can be any of the VisualizationModes enums, or a combination thereof (using bit-wise
    /// operators). The calling program must invoke this function from within the simulation loop. No-op if a
    /// visualization callback was not specified with RegisterVisualizationCallback().
    virtual void Visualize(int flags) override;

    /// 返回 pairs of IDs for overlapping contact shapes.
    virtual std::vector<vec2> GetOverlappingPairs();

  protected:
    /// Mark bodies whose AABB is contained within the specified box.
    virtual void GetOverlappingAABB(std::vector<char>& active_id, real3 Amin, real3 Amax);

    /// Generate the current axis-aligned 包围盒es of collision shapes.
    void GenerateAABB();

    /// Visualize 碰撞形状s (wireframe).
    void VisualizeShapes();

    ///  Visualize 碰撞形状 AABBs
    void VisualizeAABB();

    /// Visualize contact points and normals.
    void VisualizeContacts();

    std::shared_ptr<MotionCollisionData> cd_data;

    collision::MotionBroadphase broadphase;    ///< methods for broad-phase 碰撞检测
    collision::MotionNarrowphase narrowphase;  ///< methods for narrow-phase 碰撞检测

    std::vector<char> body_active;

    bool use_aabb_active;   ///< enable freezing of objects outside the active 包围盒
    real3 active_aabb_min;  ///< lower corner of active 包围盒
    real3 active_aabb_max;  ///< upper corner of active 包围盒

    MotionTimer<> m_timer_broad;
    MotionTimer<> m_timer_narrow;
};

/// @} collision_mc

}  // end namespace collision
}  // end namespace motion

#endif
