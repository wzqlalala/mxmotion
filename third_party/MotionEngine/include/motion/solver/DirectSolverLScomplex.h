#ifndef MOTION_DIRECTSOLVER_LS_COMPLEX_H
#define MOTION_DIRECTSOLVER_LS_COMPLEX_H

#include "motion/core/Matrix.h"
#include "motion/core/Timer.h"
#include "motion/solver/SolverLS.h"

#include <Eigen/SparseLU>

namespace motion {

/// @addtogroup motion_求解器
/// @{

/** \class MotionDirectSolverLScomplex
\brief Base class for sparse direct linear solvers with complex coefficients.

Sparse linear direct solvers A*x=b for complex A,b,x.

These solvers are mostly meant to work in problems of finding eigenpairs, where
one might need to compute the shift-and-invert operator during Arnoldi or Krylov-Schur
iterations, that might have complex shifts.
*/

class MotionApi MotionDirectSolverLScomplex  {
  public:
    
    virtual ~MotionDirectSolverLScomplex() {}

    /// Get shortcut handle to underlying A matrix, for A*x=b
    Eigen::SparseMatrix<std::complex<double>, Eigen::ColMajor>& A() { return m_mat; }

    /// Get shortcut handle to underlying x solution vector, for A*x=b
    MotionVectorDynamic<std::complex<double>>& x() { return m_sol; }

    /// Perform the 求解器 setup operations (factorization)
    /// Returns true if successful and false otherwise.
    virtual bool Setup();

    /// Solve linear system.
    virtual double Solve(const MotionVectorDynamic<std::complex<double>>& b);

    bool verbose = false;

  protected:
    MotionDirectSolverLScomplex();

    /// Factorize the current sparse matrix and return true if successful.
    virtual bool FactorizeMatrix() = 0;

    /// Solve the linear system using the current factorization and right-hand side vector.
    /// Load the solution vector (already of appropriate size) and return true if succesful.
    virtual bool SolveSystem(const MotionVectorDynamic<std::complex<double>>& b) = 0;

    /// Display an error message corresponding to the last failure.
    /// This function is only called if Factorize or Solve returned false.
    virtual void PrintErrorMessage() = 0;

   
    Eigen::SparseMatrix<std::complex<double>, Eigen::ColMajor> m_mat;           ///< problem matrix
    int m_dim;                      ///< problem size
    MotionVectorDynamic<std::complex<double>> m_sol;  ///< solution vector
};

// ---------------------------------------------------------------------------

/// Sparse complex LU direct 求解器.\n
/// Interface to Eigen's SparseLU 求解器, a supernodal LU factorization for general matrices.\n
/// Cannot handle VI and complementarity problems, so it cannot be used with NSC formulations.\n
/// See MotionDirectSolverLS for more details.
class MotionApi MotionSolverSparseComplexLU : public MotionDirectSolverLScomplex {
  public:
    MotionSolverSparseComplexLU() {}
    ~MotionSolverSparseComplexLU() {}

  private:
    /// Factorize the current sparse matrix and return true if successful.
    virtual bool FactorizeMatrix() override;

    /// Solve the linear system using the current factorization and right-hand side vector.
    /// Load the solution vector (already of appropriate size) and return true if succesful.
    virtual bool SolveSystem(const MotionVectorDynamic<std::complex<double>>& b) override;

    /// Display an error message corresponding to the last failure.
    /// This function is only called if Factorize or Solve returned false.
    virtual void PrintErrorMessage() override;

    Eigen::SparseLU<Eigen::SparseMatrix<std::complex<double>, Eigen::ColMajor>, Eigen::COLAMDOrdering<int>> m_engine;  ///< Eigen SparseLU 求解器
};

/// Sparse complex QR direct 求解器.\n
/// Interface to Eigen's SparseQR 求解器, a left-looking rank-revealing QR factorization.\n
/// Cannot handle VI and complementarity problems, so it cannot be used with NSC formulations.\n
/// See MotionDirectSolverLS for more details.
class MotionApi MotionSolverSparseComplexQR : public MotionDirectSolverLScomplex {
  public:
    MotionSolverSparseComplexQR() {}
    ~MotionSolverSparseComplexQR() {}

  private:
    /// Factorize the current sparse matrix and return true if successful.
    virtual bool FactorizeMatrix() override;

    /// Solve the linear system using the current factorization and right-hand side vector.
    /// Load the solution vector (already of appropriate size) and return true if succesful.
    virtual bool SolveSystem(const MotionVectorDynamic<std::complex<double>>& b) override;

    /// Display an error message corresponding to the last failure.
    /// This function is only called if Factorize or Solve returned false.
    virtual void PrintErrorMessage() override;

    Eigen::SparseQR<Eigen::SparseMatrix<std::complex<double>, Eigen::ColMajor>, Eigen::COLAMDOrdering<int>> m_engine;  ///< Eigen SparseQR 求解器
};

/// @} motion_求解器

}  // end namespace motion

#endif
