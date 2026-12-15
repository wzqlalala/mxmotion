#ifndef MOTION_SOLVERPARDISOPROJECT_H
#define MOTION_SOLVERPARDISOPROJECT_H

#include "motion/pardisoproject/ApiPardisoProject.h"
#include "motion/pardisoproject/PardisoProjectEngine.h"
#include "motion/solver/DirectSolverLS.h"


namespace motion{

/// @addtogroup pardisoproject_module
/// @{

/** \class MotionSolverPardisoProject
\brief Interface to the Pardiso Project sparse direct solver.

Sparse linear direct solver.
Cannot handle VI and complementarity problems, so it cannot be used with NSC formulations.

The solver is equipped with two main features:
- sparsity pattern lock
- sparsity pattern learning

See MotionDirectSolverLS for more details.

<div class="ce-warning">
If appropriate and warranted by the problem setup, it is \e highly recommended to enable the sparsity pattern \e lock.
This can significantly improve performance for more complex problems (larger size and/or problems which include
constraints).
</div>

Minimal usage example, to be put anywhere in the code, before starting the main simulation loop:
\code{.cpp}
auto pardisoproject_solver = motion_types::make_shared<MotionSolverPardisoProject>();
system.SetSolver(pardisoproject_solver);
\endcode

See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the solver.
*/
class MotionApiPardisoProject MotionSolverPardisoProject : public MotionDirectSolverLS {
  public:
    MotionSolverPardisoProject(int num_threads = 0, 
        MotionPardisoProjectEngine::parproj_SYM symmetry = MotionPardisoProjectEngine::parproj_SYM::UNSYMMETRIC);
    ~MotionSolverPardisoProject() {}
    virtual Type GetType() const override { return Type::PARDISO_PROJECT; }

    /// 获取一个 handle to the underlying PardisoProject engine.
    MotionPardisoProjectEngine* GetPardisoProjectEngine() { return &m_engine; }

    virtual void SetMatrixSymmetryType(MatrixSymmetryType symmetry) override;

    virtual bool Setup(MotionSystemDescriptor& sysd) override;

  private:
    /// Factorize the current sparse matrix and return true if successful.
    virtual bool FactorizeMatrix() override;

    /// Solve the linear system using the current factorization and right-hand side vector.
    /// Load the solution vector (already of appropriate size) and return true if succesful.
    virtual bool SolveSystem() override;

    /// Display an error message corresponding to the last failure.
    /// This function is only called if Factorize or Solve returned false.
    virtual void PrintErrorMessage() override;

    MotionPardisoProjectEngine m_engine;
    
};

/// @} pardisoproject_module

}  // end namespace motion

#endif
