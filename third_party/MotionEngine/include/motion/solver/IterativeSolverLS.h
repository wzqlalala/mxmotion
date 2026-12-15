#ifndef MOTION_ITERATIVESOLVER_LS_H
#define MOTION_ITERATIVESOLVER_LS_H

#include "motion/solver/SolverLS.h"
#include "motion/solver/IterativeSolver.h"

#include <Eigen/IterativeLinearSolvers>
#include <unsupported/Eigen/IterativeSolvers>

namespace motion {

/// @addtogroup motion_求解器
/// @{

// ---------------------------------------------------------------------------

// Forward declarations of wrapper class for SPMV operations and custom preconditioner
class MotionMatrixSPMV;
class MotionDiagonalPreconditioner;

// ---------------------------------------------------------------------------

/** \class MotionIterativeSolverLS
\brief Base class for Motion solvers based on Eigen iterative linear solvers.

Iterative linear solvers.\n
Cannot handle VI and complementarity problems, so they cannot be used with NSC formulations.

All iterative solvers are implemented in a matrix-free context and rely on the system descriptor for the required
SPMV operations. See MotionSystemDescriptor for more information about the problem formulation and the data structures
passed to the solver.

The default value for the maximum number of iterations is twice the matrrix size.

The threshold value specified through #SetTolerance is used by the stopping criteria as an upper bound to the relative
residual error: |Ax - b|/|b|. Default: machine precision.

By default, these solvers use a diagonal preconditioner and no warm start. Recall that the warm start option should
be used **only** in conjunction with the Euler implicit linearized integrator.
*/
class MotionApi MotionIterativeSolverLS : public MotionIterativeSolver, public MotionSolverLS {
  public:
    virtual ~MotionIterativeSolverLS();

    /// Perform the 求解器 setup operations.\n
    /// Here, sysd is the system description with constraints and variables.
    /// Returns true if successful and false otherwise.
    virtual bool Setup(MotionSystemDescriptor& sysd) override;

    /// Performs the solution of the problem.\n
    /// 返回 maximum constraint violation after termination.
    virtual double Solve(MotionSystemDescriptor& sysd) override;

  protected:
    MotionIterativeSolverLS();

    /// Indicate whether or not the #Solve() phase requires an up-to-date problem matrix.
    virtual bool SolveRequiresMatrix() const override final { return true; }

    /// Initialize the 求解器 with the current sparse matrix and return true if successful.
    virtual bool SetupProblem() = 0;

    /// Solve the linear system using the current factorization and right-hand side vector.
    /// Load the solution vector (already of appropriate size) and return true if succesful.
    virtual bool SolveProblem() = 0;

    MotionMatrixSPMV* m_spmv;                 ///< matrix-like wrapper for SPMV operations
    MotionVectorDynamic<double> m_sol;        ///< solution vector
    MotionVectorDynamic<double> m_rhs;        ///< right-hand side vector
    MotionVectorDynamic<double> m_invdiag;    ///< inverse diagonal entries (for preconditioning)
    MotionVectorDynamic<double> m_initguess;  ///< initial guess (for warm start)
};

// ---------------------------------------------------------------------------

/// GMRES iterative 求解器.\n
/// Solves Ax=b for general sparse matrix a, using the Generalized Minimal Residual Algorithm based on the Arnoldi
/// algorithm implemented with Householder reflections.\n
/// See MotionIterativeSolverLS for supported 求解器 settings and paramters.
class MotionApi MotionSolverGMRES : public MotionIterativeSolverLS {
  public:
    MotionSolverGMRES();
    ~MotionSolverGMRES();
    virtual Type GetType() const override { return Type::GMRES; }
    virtual int GetIterations() const override;
    virtual double GetError() const override;

  private:
    virtual bool SetupProblem() override;
    virtual bool SolveProblem() override;

    Eigen::GMRES<MotionMatrixSPMV, MotionDiagonalPreconditioner>* m_engine;
};

// ---------------------------------------------------------------------------

/// BiCGSTAB iterative 求解器.\n
/// Solves for Ax = b sparse linear problems using a bi-conjugate gradient stabilized algorithm.\n
/// See MotionIterativeSolverLS for supported 求解器 settings and paramters.
class MotionApi MotionSolverBiCGSTAB : public MotionIterativeSolverLS {
  public:
    MotionSolverBiCGSTAB();
    ~MotionSolverBiCGSTAB();
    virtual Type GetType() const override { return Type::BICGSTAB; }
    virtual int GetIterations() const override;
    virtual double GetError() const override;

  private:
    virtual bool SetupProblem() override;
    virtual bool SolveProblem() override;

    Eigen::BiCGSTAB<MotionMatrixSPMV, MotionDiagonalPreconditioner>* m_engine;
};

// ---------------------------------------------------------------------------

/// MINRES iterative 求解器.
/// Solves Ax=b for symmetric sparse matrix A, using a conjugate-gradient type method based on Lanczos
/// tridiagonalization.\n
/// See MotionIterativeSolverLS for supported 求解器 settings and paramters.
class MotionApi MotionSolverMINRES : public MotionIterativeSolverLS {
  public:
    MotionSolverMINRES();
    ~MotionSolverMINRES();
    virtual Type GetType() const override { return Type::MINRES; }
    virtual int GetIterations() const override;
    virtual double GetError() const override;

  private:
    virtual bool SetupProblem() override;
    virtual bool SolveProblem() override;

    Eigen::MINRES<MotionMatrixSPMV, Eigen::Lower | Eigen::Upper, MotionDiagonalPreconditioner>* m_engine;
};

/// @} motion_求解器

}  // end namespace motion

#endif
