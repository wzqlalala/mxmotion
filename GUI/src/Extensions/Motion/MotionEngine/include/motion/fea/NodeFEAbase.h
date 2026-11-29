#ifndef MOTION_NODEFEABASE_H
#define MOTION_NODEFEABASE_H

#include "motion/physics/NodeBase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

// Forward
class MotionMesh;

/// 基类 for a generic 有限元 node that can be stored in MotionMesh containers.
/// 派生类es must implement specialized versions.
class MotionApi MotionNodeFEAbase : public virtual MotionNodeBase {
  public:
    MotionNodeFEAbase() {}

    /// 设置 rest position as the actual position.
    virtual void Relax() = 0;

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() = 0;

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool mev) = 0;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const = 0;

    /// 设置 global index of the node
    virtual void SetIndex(unsigned int mindex) { g_index = mindex; }

    /// 获取 global index of the node
    virtual unsigned int GetIndex() { return g_index; }

    double m_TotalMass;  ///< Nodal mass obtained from element masss matrix

  protected:
    unsigned int g_index;  ///< global node index

  private:
    /// Initial setup.
    virtual void SetupInitial(MotionSystem* system) {}

    friend class MotionMesh;
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
