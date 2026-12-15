#ifndef MOTION_SOLVER_LS_H
#define MOTION_SOLVER_LS_H

#include "motion/solver/Solver.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// 基类 for 求解器s aimed at solving linear systems.
class MotionApi MotionSolverLS : public MotionSolver {
  public:
    virtual ~MotionSolverLS() {}
};

/// @} motion_求解器

}  // end namespace motion

#endif
