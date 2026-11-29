#ifndef MOTION_COLLISIONSYSTEM_H
#define MOTION_COLLISIONSYSTEM_H

#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionInfo.h"
#include "motion/core/ApiCE.h"
#include "motion/core/Frame.h"
#include "motion/assets/Color.h"

namespace motion {

// forward references
class MotionSystem;
class MotionBody;
class MotionVariablesBody;
class MotionContactContainer;
class MotionProximityContainer;

namespace collision {

/// @addtogroup motion_collision
/// @{

/// 基类 for generic collision engine.
class MotionApi MotionCollisionSystem {
  public:
    MotionCollisionSystem() : m_system(nullptr) {}
    virtual ~MotionCollisionSystem() {}

    /// 返回 type of this 碰撞系统.
    virtual MotionCollisionSystemType GetType() const = 0;

    /// Clears all data instanced by this algorithm
    /// if any (like persistent contact manifolds)
    virtual void Clear(void) = 0;

    /// Adds a 碰撞模型 to the collision
    /// engine (custom data may be allocated).
    virtual void Add(MotionCollisionModel* model) = 0;

    /// Removes a 碰撞模型 from the collision
    /// engine (custom data may be deallocated).
    virtual void Remove(MotionCollisionModel* model) = 0;

    /// Removes all 碰撞模型s from the collision
    /// engine (custom data may be deallocated).
    // virtual void RemoveAll() = 0;

    /// Optional synchronization operations, invoked before running the 碰撞检测.
    virtual void PreProcess() {}

    /// Run the 碰撞检测 and finds the contacts.
    /// This function will be called at each simulation step.
    virtual void Run() = 0;

    /// Optional synchronization operations, invoked after running the 碰撞检测.
    virtual void PostProcess() {}

    /// 返回一个n AABB bounding all 碰撞形状s in the system
    virtual void GetBoundingBox(MotionVector<>& aabb_min, MotionVector<>& aabb_max) const = 0;

    /// 返回 time (in seconds) for broadphase 碰撞检测.
    virtual double GetTimerCollisionBroad() const = 0;

    /// 返回 time (in seconds) for narrowphase 碰撞检测.
    virtual double GetTimerCollisionNarrow() const = 0;

    /// Reset any timers associated with 碰撞检测.
    virtual void ResetTimers() {}

    /// Set the number of OpenMP threads for 碰撞检测.
    /// The default implementation does nothing. 派生类es implement this function as applicable.
    virtual void SetNumThreads(int nthreads) {}

    /// After the Run() has completed, you can call this function to
    /// fill a 'contact container', that is an object inherited from class
    /// MotionContactContainer. For instance MotionSystem, after each Run()
    /// 碰撞检测, calls this method multiple times for all contact containers in the system,
    /// Children classes _must_ implement this.
    /// The basic behavior of the implementation should be the following: 碰撞系统
    /// will call in sequence the functions BeginAddContact(), AddContact() (x n times),
    /// EndAddContact() of the contact container.
    /// In case a specialized implementation (ex. a GPU parallel collision engine)
    /// finds that the contact container is a specialized one (ex with a GPU buffer)
    /// it can call more performant methods to add directly the contacts in batches, for instance
    /// by recognizing that he can call, say, some special AddAllContactsAsGpuBuffer() instead of many AddContact().
    virtual void ReportContacts(MotionContactContainer* mcontactcontainer) = 0;

    /// After the Run() has completed, you can call this function to
    /// fill a 'proximity container' (container of 窄相碰撞检测 pairs), that is
    /// an object inherited from class MotionProximityContainer. For instance MotionSystem, after each Run()
    /// 碰撞检测, calls this method multiple times for all proximity containers in the system,
    /// Children classes _must_ implement this.
    /// The basic behavior of the implementation should be the following: 碰撞系统
    /// will call in sequence the functions BeginAddProximities(), AddProximity() (x n times),
    /// EndAddProximities() of the proximity container.
    /// In case a specialized implementation (ex. a GPU parallel collision engine)
    /// finds that the proximity container is a specialized one (ex with a GPU buffer)
    /// it can call more performant methods to add directly the proximities in batches, for instance
    /// by recognizing that he can call, say, some special AddAllProximitiesAsGpuBuffer() instead of many
    /// AddProximity().
    virtual void ReportProximities(MotionProximityContainer* mproximitycontainer) = 0;

    /// 类：用于 be used as a callback interface for user-defined actions to be performed
    /// for each 'near enough' pair of 碰撞形状s found by the broad-phase collision step.
    class MotionApi BroadphaseCallback {
      public:
        virtual ~BroadphaseCallback() {}

        /// Callback used to process 'near enough' pairs of 碰撞模型s found by the
        /// broad-phase collision algorithm.
        /// Return false to skip narrow-phase contact generation for this pair of bodies.
        virtual bool OnBroadphase(MotionCollisionModel* modelA,  ///< 1st model
                                  MotionCollisionModel* modelB   ///< 2nd model
                                  ) = 0;
    };

    /// Specify a callback object to be used each time a pair of 'near enough' 碰撞形状s
    /// is found by the broad-phase collision step. The OnBroadphase() method of the provided
    /// callback object will be called for each pair of 'near enough' shapes.
    void RegisterBroadphaseCallback(std::shared_ptr<BroadphaseCallback> callback) { broad_callback = callback; }

    /// 类：用于 be used as a callback interface for user-defined actions to be performed
    /// at each collision pair found during the narrow-phase collision step.
    /// It can be used to override the geometric information.
    class MotionApi NarrowphaseCallback {
      public:
        virtual ~NarrowphaseCallback() {}

        /// Callback used to process collision pairs found by the narrow-phase collision step.
        /// Return true to generate a contact for this pair of overlapping bodies.
        virtual bool OnNarrowphase(MotionCollisionInfo& contactinfo) = 0;
    };

    /// Specify a callback object to be used each time a collision pair is found during
    /// the narrow-phase 碰撞检测 step. The OnNarrowphase() method of the provided
    /// callback object will be called for each collision pair found during 窄相碰撞检测.
    void RegisterNarrowphaseCallback(std::shared_ptr<NarrowphaseCallback> callback) { narrow_callback = callback; }

    /// Recover results from RayHit() raycasting.
    struct MotionRayhitResult {
        bool hit;                    ///< if true, there was an hit
        MotionVector<> abs_hitPoint;     ///< hit point in absolute space coordinates
        MotionVector<> abs_hitNormal;    ///< normal to surface in absolute space coordinates
        double dist_factor;          ///< from 0 .. 1 means the distance of hit point along the segment
        MotionCollisionModel* hitModel;  ///< pointer to intersected model
    };

    /// Perform a ray-hit test with the 碰撞模型s.
    virtual bool RayHit(const MotionVector<>& from, const MotionVector<>& to, MotionRayhitResult& result) const = 0;

    /// Perform a ray-hit test with the specified 碰撞模型.
    virtual bool RayHit(const MotionVector<>& from,
                        const MotionVector<>& to,
                        MotionCollisionModel* model,
                        MotionRayhitResult& result) const = 0;

    /// 类：用于 be used as a callback interface for user-defined visualization of 碰撞形状s.
    class MotionApi VisualizationCallback {
      public:
        virtual ~VisualizationCallback() {}

        /// Method for rendering a line of specified color between the two given points.
        virtual void DrawLine(const MotionVector<>& from, const MotionVector<>& to, const MotionColor& color) = 0;

        /// Set scaling factor for normal vectors (default 1.0).
        virtual double GetNormalScale() const { return 1.0; }
    };

    /// Specify a callback object to be used for debug rendering of 碰撞形状s.
    virtual void RegisterVisualizationCallback(std::shared_ptr<VisualizationCallback> callback) {
        vis_callback = callback;
    }

    /// Enumeration of supported flags for collision debug visualization.
    enum VisualizationModes {
        VIS_None = 0,           ///< no debug collision visualization
        VIS_Shapes = 1 << 0,    ///< wireframe representation of 碰撞形状s
        VIS_Aabb = 1 << 1,      ///< axis-aligned 包围盒es of collision shapes
        VIS_Contacts = 1 << 2,  ///< contact points and normals
        VIS_MAX_MODES
    };

    /// Method to trigger debug visualization of 碰撞形状s.
    /// The 'flags' argument can be any of the VisualizationModes enums, or a combination thereof (using bit-wise
    /// operators). The calling program must invoke this function from within the simulation loop. A derived class
    /// should implement a no-op if a visualization callback was not specified.
    virtual void Visualize(int flags) {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) {
        // version number
        marchive.VersionWrite<MotionCollisionSystem>();
    }

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) {
        // version number
        /*int version =*/ marchive.VersionRead<MotionCollisionSystem>();
    }

    /// 设置一个ssociated Motion system
    void SetSystem(MotionSystem* sys) { m_system = sys; }

  protected:
    MotionSystem* m_system;                                    ///< associated Motion system
    std::shared_ptr<BroadphaseCallback> broad_callback;    ///< user callback for each near-enough pair of shapes
    std::shared_ptr<NarrowphaseCallback> narrow_callback;  ///< user callback for each collision pair
    std::shared_ptr<VisualizationCallback> vis_callback;   ///< user callback for debug visualization
    int m_vis_flags;
};

/// @} motion_collision

}  // end namespace collision

MOTION_CLASS_VERSION(collision::MotionCollisionSystem, 0)

}  // end namespace motion

#endif
