#ifndef MOTION_PROXIMITY_CONTAINER_H
#define MOTION_PROXIMITY_CONTAINER_H

#include "motion/collision/CollisionInfo.h"
#include "motion/physics/PhysicsItem.h"

namespace motion {

/// Class representing the interface for containers of proximity pairs,
/// that is pairs of 碰撞模型s that have been obtained from the
/// broadphase collision.
/// There might be implementations of this interface
/// in form of plain CPU linked lists of objects (ex. springs or similar
/// forcefields for cloth simulation etc.) or highly optimized GPU buffers,
/// etc. etc.
/// This is only the basic interface with the features that are in common.
class MotionApi MotionProximityContainer : public MotionPhysicsItem {
  public:
    MotionProximityContainer() : add_proximity_callback(nullptr), report_proximity_callback(nullptr) {}
    MotionProximityContainer(const MotionProximityContainer& other);
    virtual ~MotionProximityContainer() {}

    /// Tell the number of added proximity pairs. To be implemented by child classes.
    virtual int GetNproximities() const = 0;

    /// Remove (delete) all contained proximity pairs. To be implemented by child classes.
    virtual void RemoveAllProximities() = 0;

    /// The collision system will call BeginAddProximity() before adding
    /// all proximity pairs (for example with AddProximity() or similar). By default
    /// it deletes all previous contacts. Custom more efficient implementations
    /// might reuse contacts if possible.
    virtual void BeginAddProximities() { RemoveAllProximities(); }

    /// Add a proximity pair between two 碰撞模型s, storing it into this container.
    /// To be implemented by child classes.
    /// Some specialized child classes (ex. one that uses GPU buffers)
    /// could implement also other more efficient functions to add many proximity pairs
    /// in a batch (so that, for example, a special GPU collision system can exploit it);
    /// yet most collision system might still fall back to this function if no other
    /// specialized add-functions are found.
    virtual void AddProximity(collision::MotionCollisionModel* modA,  ///< get contact model 1
                              collision::MotionCollisionModel* modB   ///< get contact model 2
                              ) = 0;

    /// The collision system will call this after adding
    /// all pairs (for example with AddProximity() or similar). By default
    /// it does nothing.
    virtual void EndAddProximities() {}

    /// 类： be used as a callback interface for some user defined
    /// action to be taken each time a proximity info is added to the container.
    class MotionApi AddProximityCallback {
      public:
        virtual ~AddProximityCallback() {}

        /// Callback used to process proximity pairs being added to the container.
        /// A derived user-provided callback class must implement this.
        virtual void OnAddProximity(const collision::MotionCollisionModel& modA,  ///< contact model 1
                                    const collision::MotionCollisionModel& modB   ///< contact model 2
                                    ) = 0;
    };

    /// Specify a callback object to be used each time a proximity pair is
    /// added to the container. Note that not all derived classes can support this.
    /// If supported, the OnAddProximity() method of the provided callback object
    /// will be called for each proximity pair as it is created.
    void RegisterAddProximityCallback(AddProximityCallback* mcallback) { add_proximity_callback = mcallback; }

    /// 类： be used as a callback interface for some user defined action to be taken
    /// for each proximity pair (already added to the container).
    /// It can be used to report or post-process proximity pairs.
    class MotionApi ReportProximityCallback {
      public:
        virtual ~ReportProximityCallback() {}

        /// Callback used to report contact points already added to the container.
        /// If it returns false, the contact scanning will be stopped.
        virtual bool OnReportProximity(
            collision::MotionCollisionModel* modA,  ///< model A (could be nullptr, if the container does not support it)
            collision::MotionCollisionModel* modB   ///< model B (could be nullptr, if the container does not support it)
            ) = 0;
    };

    /// Scans all the proximity pairs and, for each pair, executes the OnReportProximity()
    /// function of the provided callback object.
    /// 派生类es of MotionProximityContainer should try to implement this.
    virtual void ReportAllProximities(ReportProximityCallback* mcallback) = 0;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

  protected:
    AddProximityCallback* add_proximity_callback;
    ReportProximityCallback* report_proximity_callback;
};

}  // end namespace motion

#endif
