#ifndef MOTION_SOLVERPMINRES_H
#define MOTION_SOLVERPMINRES_H

#include "motion/solver/IterativeSolverVI.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 based on modified Krylov iteration of MINRES type with gradient projections (similar to
/// nonlinear CG with Polyak-Ribiere).
///
/// The PMINRES 求解器 can use diagonal precondityioning (enabled by default).
///
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
///
/// \deprecated Use MotionSolverMINRES instead. This class will be removed in a future Motion release.
class MotionApi
/// \cond
MOTION_DEPRECATED("deprecated. Use MotionSolverMINRES instead.")
/// \endcond
MotionSolverPMINRES : public MotionIterativeSolverVI {
  public:
    MotionSolverPMINRES();

    ~MotionSolverPMINRES() {}

    virtual Type GetType() const override { return Type::PMINRES; }

    /// Performs the solution of the problem.
    /// \return  the maximum constraint violation after termination.
    virtual double Solve(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
                         ) override;

    /// Same as Solve(), but this also supports the presence of
    /// MotionKblock blocks. If Solve() is called and stiffness is present,
    /// Solve() automatically falls back to this function.
    /// It does not solve the Schur complement N*l-r=0 as Solve does, here the
    /// entire system KKT matrix with duals l and primals q is used.
    double Solve_SupportingStiffness(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
    );

    /// For the case where inequalities are introduced, the
    /// gradient is projected. A 数值 differentiation is used, this is the delta.
    void SetGradDiffStep(double mf) { this->grad_diffstep = mf; }
    double GetGradDiffStep() { return this->grad_diffstep; }

    /// Set relative tolerance. the iteration stops when
    /// the (projected) residual r is smaller than absolute tolerance,
    /// that you set via SetTolerance(), OR it is smaller than 'rhs_rel_tol' i.e. the norm
    /// of the right hand side multiplied by this relative tolerance.
    /// Set to 0 if you do not want relative tolerance to enter into play.
    void SetRelTolerance(double mrt) { this->rel_tolerance = mrt; }
    double GetRelTolerance() { return this->rel_tolerance; }

    
    /// 返回 tolerance error reached during the last solve.
    /// For the PMINRES 求解器, this is the norm of the projected residual.
    virtual double GetError() const override { return r_proj_resid; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    double grad_diffstep;
    double rel_tolerance;
    double r_proj_resid;
};

/// @} motion_求解器

}  // end namespace motion

#endif
