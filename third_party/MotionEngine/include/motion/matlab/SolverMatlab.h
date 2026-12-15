#ifndef MOTION_SOLVERMATLAB_H
#define MOTION_SOLVERMATLAB_H

#include "motion/matlab/ApiMatlab.h"
#include "motion/matlab/MatlabEngine.h"

#include "motion/solver/Solver.h"

namespace motion {

/// @addtogroup matlab_module
/// @{

/// 类： using a Matlab linear solver from Motion programs.
class MotionApiMatlab MotionSolverMatlab : public MotionSolver {

  protected:
    MotionMatlabEngine* mengine;

  public:
    MotionSolverMatlab(MotionMatlabEngine& me);
    MotionSolverMatlab();

    virtual ~MotionSolverMatlab() {}

    /// 设置 Matlab engine.
    void SetEngine(MotionMatlabEngine* me) { mengine = me; }

    /// Indicate whether or not the Solve() phase requires an up-to-date problem matrix.
    /// As typical of direct solvers, the Pardiso solver only requires the matrix for its Setup() phase.
    virtual bool SolveRequiresMatrix() const override { return false; }

    /// Solve using the Matlab default direct solver (as in x=A\\b)
    virtual double Solve(MotionSystemDescriptor& sysd) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} matlab_module

}  // end namespace motion

#endif
