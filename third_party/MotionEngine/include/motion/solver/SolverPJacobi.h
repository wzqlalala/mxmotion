#ifndef MOTION_SOLVERJACOBI_H
#define MOTION_SOLVERJACOBI_H

#include "motion/solver/IterativeSolverVI.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 for VI based on projective fixed point method (projected Jacobi). \n
/// Note: this method is here mostly for comparison and tests; we suggest you to use the more efficient MotionSolverPSOR.\n
///
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
class MotionApi MotionSolverPJacobi : public MotionIterativeSolverVI {
  public:
    MotionSolverPJacobi();

    ~MotionSolverPJacobi() {}

    virtual Type GetType() const override { return Type::PJACOBI; }

    /// Performs the solution of the problem.
    /// \return  the maximum constraint violation after termination.
    virtual double Solve(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
                         ) override;

    /// 返回 tolerance error reached during the last solve.
    /// For the PJacobi 求解器, this is the maximum constraint violation.
    virtual double GetError() const override { return maxviolation; }

  private:
    double maxviolation;
};

/// @} motion_求解器

}  // end namespace motion

#endif
