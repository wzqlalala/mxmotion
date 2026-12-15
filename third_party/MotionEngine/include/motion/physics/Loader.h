#ifndef MOTION_LOADER_H
#define MOTION_LOADER_H

#include "motion/core/Matrix.h"
#include "motion/core/Quadrature.h"
#include "motion/physics/Loadable.h"

namespace motion {

/// 类： loads applied to a single MotionLoadable object.
/// Loads can be forces, torques, pressures, thermal loads, etc. depending
/// on the loaded MotionLoadable object. For example if the load references
/// a MotionBody, the load is a wrench (force+torque), for a tetrahedron FE it is a force, etc.
/// Objects of this class must be capable of computing the generalized load Q from
/// the load F.

class MotionLoader {
  public:
    MotionVectorDynamic<> Q;

    virtual ~MotionLoader() {}

    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) = 0;

    virtual std::shared_ptr<MotionLoadable> GetLoadable() = 0;

    virtual bool IsStiff() { return false; }
};

}  // end namespace motion

#endif
