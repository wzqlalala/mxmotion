#pragma once

#include "motion/solver/IterativeSolverVI.h"

#include "motion/multicore/MulticoreDefines.h"
#include "motion/multicore/DataManager.h"

#include "motion/multicore/physics/3DOFContainer.h"

#include "motion/math/MulticoreMath.h"
#include "motion/multicore/solver/SolverMulticore.h"

namespace motion {

/// @addtogroup 多核_solver
/// @{

/// 基类 for all iterative solvers.
class MOTION_MULTICORE_API MotionIterativeSolverMulticore : public MotionIterativeSolverVI {
  public:
    virtual ~MotionIterativeSolverMulticore();

    /// Each child class must define its own solve method.
    virtual double Solve(MotionSystemDescriptor& sysd) override { return 0; }
    /// Similarly, the run timestep function needs to be defined.
    virtual void RunTimeStep() = 0;
    /// This function computes the new velocities based on the lagrange multipliers.
    virtual void ComputeImpulses() = 0;

    /// Compute the inverse mass matrix and the term v+M_inv*hf.
    void ComputeInvMassMatrix();
    /// Compute mass matrix.
    void ComputeMassMatrix();
    /// Solves just the bilaterals so that they can be warm started.
    void PerformStabilization();

    real GetResidual() const;
    virtual double GetError() const override { return (double)GetResidual(); }

    MotionMulticoreDataManager* data_manager;
    MotionSolverMulticore* solver;
    MotionSolverMulticore* bilateral_solver;

  protected:
    MotionIterativeSolverMulticore(MotionMulticoreDataManager* dc);

    MotionShurProductBilateral ShurProductBilateral;
    MotionProjectNone ProjectNone;
};

/// Wrapper class for all complementarity solvers.
class MOTION_MULTICORE_API MotionIterativeSolverMulticoreNSC : public MotionIterativeSolverMulticore {
  public:
    MotionIterativeSolverMulticoreNSC(MotionMulticoreDataManager* dc) : MotionIterativeSolverMulticore(dc) {}

    virtual void RunTimeStep();
    virtual void ComputeImpulses();

    /// Compute the constraint Jacobian matrix.
    void ComputeD();
    /// Compute the compliance matrix.
    void ComputeE();
    /// Compute the RHS vector. This will not change depending on the solve.
    void ComputeR();
    /// Compute the Shur matrix N.
    void ComputeN();
    /// 设置 RHS vector depending on the local solver mode.
    void SetR();
    /// This function computes an initial guess for each contact.
    void PreSolve();
    /// This function is used to change the solver algorithm.
    void ChangeSolverType(SolverType type);

  private:
    MotionShurProduct ShurProductFull;
    MotionProjectConstraints ProjectFull;
};

/// Iterative solver for SMC (penalty-based) problems.
class MOTION_MULTICORE_API MotionIterativeSolverMulticoreSMC : public MotionIterativeSolverMulticore {
  public:
    MotionIterativeSolverMulticoreSMC(MotionMulticoreDataManager* dc) : MotionIterativeSolverMulticore(dc) {}

    virtual void RunTimeStep();
    virtual void ComputeImpulses();

    /// Compute the constraint Jacobian matrix.
    void ComputeD();
    /// Compute the compliance matrix.
    void ComputeE();
    /// Compute the RHS vector.
    void ComputeR();

    void ProcessContacts();

  private:
    void host_CalcContactForces(custom_vector<int>& ct_bid,
                                custom_vector<real3>& ct_force,
                                custom_vector<real3>& ct_torque,
                                custom_vector<vec2>& shape_pairs,
                                custom_vector<char>& shear_touch);

    void host_AddContactForces(uint ct_body_count, const custom_vector<int>& ct_body_id);

    void host_SetContactForcesMap(uint ct_body_count, const custom_vector<int>& ct_body_id);
};

/// @} 多核_solver

} // end namespace motion
