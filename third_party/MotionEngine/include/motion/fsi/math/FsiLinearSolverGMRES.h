#ifndef MOTION_FSILINEARSOLVER_GMRES_H_
#define MOTION_FSILINEARSOLVER_GMRES_H_

#include <ctype.h>
#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <typeinfo>
#include "cublas_v2.h"
#include "cusparse_v2.h"
#include "motion/fsi/utils/MotionUtilsDevice.cuh"
#include "motion/fsi/math/FsiLinearSolver.h"

namespace motion {
namespace fsi {

/// @addtogroup fsi_求解器
/// @{

/// GMRES iterative linear 求解器.
class MotionFsiLinearSolverGMRES : public MotionFsiLinearSolver {
  public:
    /// Constructor of the MotionFsiLinearSolverGMRES class.
    MotionFsiLinearSolverGMRES(Real mrel_res = 1e-8, Real mabs_res = 1e-4, int mmax_iter = 1000, bool mverbose = false)
        : MotionFsiLinearSolver(SolverType::GMRES, mrel_res, mabs_res, mmax_iter, mverbose) {}

    /// Destructor of the MotionFsiLinearSolverGMRES class.
    ~MotionFsiLinearSolverGMRES() {}

    /// Solve the linear system on the device.
    virtual void Solve(int SIZE, int NNZ, Real* A, unsigned int* ArowIdx, unsigned int* AcolIdx, Real* x, Real* b) override;

    /// 设置 restart parameter in the GMRES method.
    void SetRestart(int R) { restart = R; }

  private:
    int restart = 100;
};

/// @} fsi_求解器

}  // end namespace fsi
}  // end namespace motion
#endif
