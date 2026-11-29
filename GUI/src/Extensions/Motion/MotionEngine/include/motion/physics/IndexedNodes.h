#ifndef MOTION_INDEXEDNODES_H
#define MOTION_INDEXEDNODES_H

#include "motion/physics/NodeBase.h"

namespace motion {

/// Interface class for clusters of points that can
/// be accessed with an index.
/// Must be inherited by children classes.

class MotionApi MotionIndexedNodes : public MotionPhysicsItem {

  public:
    MotionIndexedNodes() {}
    MotionIndexedNodes(const MotionIndexedNodes& other) : MotionPhysicsItem(other) {}
    virtual ~MotionIndexedNodes() {}

    //
    // 函数
    //

    /// 获取 number of nodes
    virtual unsigned int GetNnodes() const = 0;

    /// Access the N-th node
    virtual std::shared_ptr<MotionNodeBase> GetNode(unsigned int n) = 0;

    /// 添加 new node to the particle cluster, passing a
    /// vector as initial position.
    //	virtual void AddNode(MotionVector<double> initial_state) =0;

    /// Resize the node cluster. Also clear the state of
    /// previously created particles, if any.
    //	virtual void ResizeNnodes(int newsize) =0;

    /// Number of coordinates of the node cluster
    //	virtual int GetDOF  ()   {return 3*GetNnodes();}

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionIndexedNodes,0)

}  // end namespace motion

#endif
