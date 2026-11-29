#ifndef MOTION_SOLVERBB_H
#define MOTION_SOLVERBB_H

#include "motion/solver/IterativeSolverVI.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 based on modified Krylov iteration of spectral projected gradients with Barzilai-Borwein.
///
/// The Barzilai-Borwein 求解器 can use diagonal preconditioning (enabled by default).
///
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
class MotionApi MotionSolverBB : public MotionIterativeSolverVI {
  public:
    MotionSolverBB();

    ~MotionSolverBB() {}

    virtual Type GetType() const override { return Type::BARZILAIBORWEIN; }

    /// Performs the solution of the problem.
    /// \return  the maximum constraint violation after termination.
    virtual double Solve(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
                         ) override;

    /// Number of max tolerated steps in non-monotone Armijo
    /// line search; usually good values are in 1..10 range.
    void SetNarmijo(int mf) { n_armijo = mf; }
    double GetNarmijo() { return n_armijo; }

    void SetMaxArmijoBacktrace(int mm) { max_armijo_backtrace = mm; }
    int GetMaxArmijoBacktrace() { return max_armijo_backtrace; }

    /// 返回 tolerance error reached during the last solve.
    /// For the Barzilai-Borwein 求解器, this is the norm of the projected gradient.
    virtual double GetError() const override { return lastgoodres; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    int n_armijo;
    int max_armijo_backtrace;
    double lastgoodres;
};

/// @} motion_求解器

}  // end namespace motion

#endif
