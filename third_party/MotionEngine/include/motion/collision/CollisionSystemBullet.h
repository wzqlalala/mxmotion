#ifndef MOTION_COLLISION_SYSTEM_BULLET_H
#define MOTION_COLLISION_SYSTEM_BULLET_H

#include "motion/collision/CollisionSystem.h"
#include "motion/collision/bullet/cbtBulletCollisionCommon.h"
#include "motion/core/ApiCE.h"

namespace motion {
namespace collision {

/// @addtogroup collision_bullet
/// @{

/// Collision engine based on the Bullet library.
/// Contains both the broadphase and the 窄相碰撞检测 Bullet methods.
class MotionApi MotionCollisionSystemBullet : public MotionCollisionSystem {
  public:
    MotionCollisionSystemBullet();
    virtual ~MotionCollisionSystemBullet();

    /// 返回 type of this 碰撞系统.
    virtual MotionCollisionSystemType GetType() const override { return MotionCollisionSystemType::BULLET; }

    /// Clears all data instanced by this algorithm
    /// if any (like persistent contact manifolds)
    virtual void Clear(void) override;

    /// Adds a 碰撞模型 to the collision
    /// engine (custom data may be allocated).
    virtual void Add(MotionCollisionModel* model) override;

    /// Removes a 碰撞模型 from the collision
    /// engine (custom data may be deallocated).
    virtual void Remove(MotionCollisionModel* model) override;

    /// Removes all 碰撞模型s from the collision
    /// engine (custom data may be deallocated).
    // virtual void RemoveAll();

    /// Set the number of OpenMP threads for 碰撞检测.
    virtual void SetNumThreads(int nthreads) override;

    /// Run the algorithm and finds all the contacts.
    /// (Contacts will be managed by the Bullet persistent contact cache).
    virtual void Run() override;

    /// 返回一个n AABB bounding all 碰撞形状s in the system
    virtual void GetBoundingBox(MotionVector<>& aabb_min, MotionVector<>& aabb_max) const override;

    /// Reset timers for 碰撞检测.
    virtual void ResetTimers() override;

    /// 返回 time (in seconds) for broadphase 碰撞检测.
    virtual double GetTimerCollisionBroad() const override;

    /// 返回 time (in seconds) for narrowphase 碰撞检测.
    virtual double GetTimerCollisionNarrow() const override;

    /// After the Run() has completed, you can call this function to
    /// fill a 'contact container', that is an object inherited from class
    /// MotionContactContainer. For instance MotionSystem, after each Run()
    /// 碰撞检测, calls this method multiple times for all contact containers in the system,
    /// The basic behavior of the implementation is the following: 碰撞系统
    /// will call in sequence the functions BeginAddContact(), AddContact() (x n times),
    /// EndAddContact() of the contact container.
    virtual void ReportContacts(MotionContactContainer* mcontactcontainer) override;

    /// After the Run() has completed, you can call this function to
    /// fill a 'proximity container' (container of 窄相碰撞检测 pairs), that is
    /// an object inherited from class MotionProximityContainer. For instance MotionSystem, after each Run()
    /// 碰撞检测, calls this method multiple times for all proximity containers in the system,
    /// The basic behavior of the implementation is  the following: 碰撞系统
    /// will call in sequence the functions BeginAddProximities(), AddProximity() (x n times),
    /// EndAddProximities() of the proximity container.
    virtual void ReportProximities(MotionProximityContainer* mproximitycontainer) override;

    /// Perform a ray-hit test with all 碰撞模型s.
    virtual bool RayHit(const MotionVector<>& from, const MotionVector<>& to, MotionRayhitResult& result) const override;

    /// Perform a ray-hit test with the specified 碰撞模型.
    virtual bool RayHit(const MotionVector<>& from,
                        const MotionVector<>& to,
                        MotionCollisionModel* model,
                        MotionRayhitResult& result) const override;

    /// Specify a callback object to be used for debug rendering of 碰撞形状s.
    virtual void RegisterVisualizationCallback(std::shared_ptr<VisualizationCallback> callback) override;

    /// Method to trigger debug visualization of 碰撞形状s.
    /// The 'flags' argument can be any of the VisualizationModes enums, or a combination thereof (using bit-wise
    /// operators). The calling program must invoke this function from within the simulation loop. No-op if a
    /// visualization callback was not specified with RegisterVisualizationCallback().
    virtual void Visualize(int flags) override;

    // 获取 underlying Bullet collision world.
    cbtCollisionWorld* GetBulletCollisionWorld() { return bt_collision_world; }

    // Change default contact breaking/merging threshold tolerance of Bullet.
    // This is the static gContactBreakingThreshold scalar in Bullet.
    // Call this function only once, before running the simulation.
    static void SetContactBreakingThreshold(double threshold);

  private:
    /// Perform a ray-hit test with all 碰撞模型s. This version allows specifying the Bullet
    /// collision filter group and mask (see cbtBroadphaseProxy::CollisionFilterGroups).
    bool RayHit(const MotionVector<>& from,
                const MotionVector<>& to,
                MotionRayhitResult& result,
                short int filter_group,
                short int filter_mask) const;

    /// Perform a ray-hit test with the specified 碰撞模型. This version allows specifying the Bullet
    /// collision filter group and mask (see cbtBroadphaseProxy::CollisionFilterGroups).
    bool RayHit(const MotionVector<>& from,
                const MotionVector<>& to,
                MotionCollisionModel* model,
                MotionRayhitResult& result,
                short int filter_group,
                short int filter_mask) const;

    cbtCollisionConfiguration* bt_collision_configuration;
    cbtCollisionDispatcher* bt_dispatcher;
    cbtBroadphaseInterface* bt_broadphase;
    cbtCollisionWorld* bt_collision_world;

    cbtCollisionAlgorithmCreateFunc* m_collision_capsule_box;
    cbtCollisionAlgorithmCreateFunc* m_collision_box_capsule;
    cbtCollisionAlgorithmCreateFunc* m_collision_cylshell_box;
    cbtCollisionAlgorithmCreateFunc* m_collision_box_cylshell;
    cbtCollisionAlgorithmCreateFunc* m_collision_arc_seg;
    cbtCollisionAlgorithmCreateFunc* m_collision_seg_arc;
    cbtCollisionAlgorithmCreateFunc* m_collision_arc_arc;
    cbtCollisionAlgorithmCreateFunc* m_collision_cetri_cetri;
    void* m_tmp_mem;
    cbtCollisionAlgorithmCreateFunc* m_emptyCreateFunc;

    cbtIDebugDraw* m_debug_drawer;
};

/// @} collision_bullet

}  // end namespace collision
}  // end namespace motion

#endif
