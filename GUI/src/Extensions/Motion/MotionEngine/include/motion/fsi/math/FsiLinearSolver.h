#ifndef MOTION_FSILINEARSOLVER_H_
#define MOTION_FSILINEARSOLVER_H_

#include <ctype.h>
#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <typeinfo>
#include "cublas_v2.h"
#include "cusparse_v2.h"

#include "motion/fsi/math/custom_math.h"
#include "motion/fsi/DefinitionsFsi.h"

namespace motion {
namespace fsi {

/// @addtogroup fsi_求解器
/// @{

/// 基类 for solving linear systems on GPUs. 
/// Specific solution methods are implemented in derived classes.
class MotionFsiLinearSolver {
  public:
    /// Constructor of the MotionFsiLinearSolver class.
    MotionFsiLinearSolver(SolverType msolver,
                      Real mrel_res = 1e-8,
                      Real mabs_res = 1e-4,
                      int mmax_iter = 1000,
                      bool mverbose = false) {
        rel_res = mrel_res;
        abs_res = mabs_res;
        max_iter = mmax_iter;
        verbose = mverbose;
        solver_type = msolver;
    };

    /// Destructor of the MotionFsiLinearSolver class.
    virtual ~MotionFsiLinearSolver() {}

    /// 返回 求解器 type.
    SolverType GetType() { return solver_type; }

    /// Set verbose output from 求解器.
    void SetVerbose(bool mv) { verbose = mv; }

    /// Return whether or not verbose output is enabled.
    bool GetVerbose() const { return verbose; }

    /// 返回 current residual.
    Real GetResidual() { return residual; }

    /// 返回 number of current Iterations.
    int GetNumIterations() { return Iterations; }

    /// 设置 maximum number of iterations.
    void SetIterationLimit(int numIter) { max_iter = numIter; }

    /// 设置 maximum number of iterations.
    int GetIterationLimit() { return max_iter; }

    /// 设置 absolute residual.
    void SetAbsRes(Real mabs_res) { abs_res = mabs_res; }

    /// 获取 absolute residual.
    Real GetAbsRes() { return abs_res; }

    /// 获取 relative residual.
    void SetRelRes(Real mrel_res) { rel_res = mrel_res; }

    /// 获取 relative residual.
    Real GetRelRes() { return rel_res; }

    /// 返回 求解器 status.
    /// - 0: unsuccessful
    /// - 1: successfully converged
    int GetSolverStatus() { return solver_status; }

    /// Solve linear system for x.
    virtual void Solve(int SIZE, int NNZ, Real* A, unsigned int* ArowIdx, unsigned int* AcolIdx, Real* x, Real* b) = 0;

  protected:
    Real rel_res = 1e-3;
    Real abs_res = 1e-6;
    int max_iter = 500;
    bool verbose = false;
    int Iterations = 0;
    Real residual = 1e5;
    int solver_status = 0;

  private:
    SolverType solver_type;
};

/// @} fsi_求解器

}  // end namespace fsi
}  // end namespace motion

#endif
