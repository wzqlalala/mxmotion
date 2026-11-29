#ifndef MOTION_SOLVER_PSOR_H
#define MOTION_SOLVER_PSOR_H

#include "motion/solver/IterativeSolverVI.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 based on projective fixed point method, with overrelaxation and immediate variable update as in
/// SOR methods.\n
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.

class MotionApi MotionSolverPSOR : public MotionIterativeSolverVI {
  public:
    MotionSolverPSOR();

    ~MotionSolverPSOR() {}

    virtual Type GetType() const override { return Type::PSOR; }

    /// Performs the solution of the problem.
    /// \return  the maximum constraint violation after termination.
    virtual double Solve(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
                         ) override;

    /// 返回 tolerance error reached during the last solve.
    /// For the PSOR 求解器, this is the maximum constraint violation.
    virtual double GetError() const override { return maxviolation; }

  private:
    double maxviolation;
};

/// @} motion_求解器

}  // end namespace motion

#endif
