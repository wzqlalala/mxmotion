#ifndef MOTION_SOLVERAPGD_H
#define MOTION_SOLVERAPGD_H

#include "motion/solver/IterativeSolverVI.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 based on Nesterov's Projected Gradient Descent.
///
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
class MotionApi MotionSolverAPGD : public MotionIterativeSolverVI {
  public:
    MotionSolverAPGD();

    ~MotionSolverAPGD() {}

    virtual Type GetType() const override { return Type::APGD; }

    /// Performs the solution of the problem.
    virtual double Solve(MotionSystemDescriptor& sysd) override;

    /// 返回 tolerance error reached during the last solve.
    /// For the APGD 求解器, this is the norm of the projected gradient.
    virtual double GetError() const override { return residual; }

    void Dump_Rhs(std::vector<double>& temp);
    void Dump_Lambda(std::vector<double>& temp);

  private:
    void ShurBvectorCompute(MotionSystemDescriptor& sysd);
    double Res4(MotionSystemDescriptor& sysd);

    double residual;
    int nc;
    MotionVectorDynamic<> gamma_hat, gammaNew, g, y, gamma, yNew, r, tmp;
};

/// @} motion_求解器

}  // end namespace motion

#endif
