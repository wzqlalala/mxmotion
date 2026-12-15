#ifndef MOTION_SOLVER_H
#define MOTION_SOLVER_H

#include <vector>

#include "motion/solver/Constraint.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/solver/Variables.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// 基类 for all Motion 求解器s (for linear problems or complementarity problems). \n
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
class MotionApi MotionSolver {
  public:
    /// Available types of 求解器s.
    enum class Type {
        // Iterative VI 求解器s
        PSOR = 0,         ///< Projected SOR (Successive Over-Relaxation)
        PSSOR,            ///< Projected symmetric SOR
        PJACOBI,          ///< Projected Jacobi
        PMINRES,          ///< Projected MINRES
        BARZILAIBORWEIN,  ///< Barzilai-Borwein
        APGD,             ///< Accelerated Projected Gradient Descent
        ADDM,             ///< Alternating Direction Method of Multipliers
        // Direct linear 求解器s
        SPARSE_LU,        ///< Sparse supernodal LU factorization
        SPARSE_QR,        ///< Sparse left-looking rank-revealing QR factorization
        PARDISO_MKL,      ///< Pardiso MKL (super-nodal sparse direct 求解器)
        PARDISO_PROJECT,  ///< Pardiso (from PardisoProject) (super-nodal sparse direct 求解器)
        MUMPS,            ///< Mumps (MUltifrontal Massively Parallel sparse direct Solver)
        // Iterative linear 求解器s
        GMRES,     ///< Generalized Minimal RESidual Algorithm
        MINRES,    ///< MINimum RESidual method
        BICGSTAB,  ///< Bi-conjugate gradient stabilized
        // Other
        CUSTOM,
    };

    virtual ~MotionSolver() {}

    /// Return type of the 求解器.
    virtual Type GetType() const { return Type::CUSTOM; }

    /// Indicate whether or not the Solve() phase requires an up-to-date problem matrix.
    /// Typically, direct 求解器s only need the matrix for the Setup() phase. However, iterative 求解器s likely require
    /// the matrix to perform the necessary matrix-vector operations.
    virtual bool SolveRequiresMatrix() const = 0;

    /// Performs the solution of the problem.
    /// This function MUST be implemented in children classes, with specialized methods such as iterative or direct
    /// 求解器s.  The system descriptor contains the constraints and variables. Returns true if it successfully solves
    /// the problem and false otherwise.
    virtual double Solve(MotionSystemDescriptor& sysd) = 0;

    /// This function does the setup operations for the 求解器.
    /// The purpose of this function is to prepare the 求解器 for subsequent calls to the solve function. The system
    /// descriptor contains the constraints and variables. This function is called only as frequently it is determined
    /// that it is appropriate to perform the setup phase.
    virtual bool Setup(MotionSystemDescriptor& sysd) { return true; }

    /// Set verbose output from 求解器.
    void SetVerbose(bool mv) { verbose = mv; }

    /// Enable/disable debug output of matrix, RHS, and solution vector.
    void EnableWrite(bool val, const std::string& frame, const std::string& out_dir = ".");

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

  protected:
    MotionSolver() : verbose(false) {  }

    bool verbose;
    bool write_matrix;
    std::string output_dir;
    std::string frame_id;
};

/// @} motion_求解器

}  // end namespace motion

#endif
