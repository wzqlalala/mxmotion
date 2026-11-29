#ifndef MOTION_C_BROADPHASECOLLIDER_H
#define MOTION_C_BROADPHASECOLLIDER_H

#if (_MSC_VER >= 1200)
#pragma warning(4 : 4786)
#endif

#include <list>

#include "motion/collision/edgetempest/CMates.h"

namespace motion {
namespace collision {

///
/// 基类 for generic broad-phase collision engine.
/// Most methods are 'pure virtual': they need to be implemented
/// by child classes.
///

template <class model_type>
class MotionBroadPhaseCollider {
  public:
    typedef typename std::list<MotionMates<model_type>*> MotionMatesPtrList;

  public:
    MotionBroadPhaseCollider(){};
    virtual ~MotionBroadPhaseCollider(){};

    /// Clears all data instanced by this algorithm.
    virtual void Clear(void) = 0;

    /// Adds a 碰撞模型 to the broad-phase
    /// engine (custom data may be allocated).
    virtual void Add(model_type* model) = 0;

    /// Removes a 碰撞模型 from the broad-phase
    /// engine (custom data may be deallocated).
    virtual void Remove(model_type* model) = 0;

    /// Run the broad-phase collision algorithm, which finds the
    /// overlapping pairs of 包围盒es
    virtual void Run() = 0;

    /// After the 宽相碰撞检测 algorithm has run, you can use
    /// this method to access the list with the reported pairs of
    /// overlapping models.
    virtual MotionMatesPtrList& GetReportedMates() = 0;
};

}  // end namespace collision
}  // end namespace motion

#endif
