#ifndef MOTION_FSILINEARSOLVER_BICGSTAB_H_
#define MOTION_FSILINEARSOLVER_BICGSTAB_H_

#include <ctype.h>
#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <typeinfo>
#include "cublas_v2.h"
#include "cusparse_v2.h"
#include "motion/fsi/math/FsiLinearSolver.h"

namespace motion {
namespace fsi {

/// @addtogroup fsi_求解器
/// @{

/// BiCG-Stab iterative linear 求解器.
class MotionFsiLinearSolverBiCGStab : public MotionFsiLinearSolver {
  public:
    /// Constructor of the MotionFsiLinearSolverBiCGStab class.
    MotionFsiLinearSolverBiCGStab(Real mrel_res = 1e-8,
                              Real mabs_res = 1e-4,
                              int mmax_iter = 1000,
                              bool mverbose = false)
        : MotionFsiLinearSolver(SolverType::BICGSTAB, mrel_res, mabs_res, mmax_iter, mverbose) {}

    /// Destructor of the MotionFsiLinearSolverBiCGStab class.
    ~MotionFsiLinearSolverBiCGStab() {}

    /// Solves the linear system on the device.
    virtual void Solve(int SIZE, int NNZ, Real* A, unsigned int* ArowIdx, unsigned int* AcolIdx, Real* x, Real* b) override;

  private:
};

/// @} fsi_求解器

}  // end namespace fsi
}  // end namespace motion

#endif
