#ifndef MOTION_SOLVERADMM_H
#define MOTION_SOLVERADMM_H

#include "motion/solver/IterativeSolverVI.h"
#include "motion/solver/DirectSolverLS.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// An iterative 求解器 based on modified version of ADMM Alternating Direction Method of Multipliers.
///
/// See MotionSystemDescriptor for more information about the problem formulation and the data structures passed to the
/// 求解器.
class MotionApi MotionSolverADMM : public MotionIterativeSolverVI {
  public:

    /// 默认构造函数: uses the SparseQR direct 求解器 from Eigine, slow and UNOPTIMAL.
    /// Prefer the other constructor where you can pass the MKL direct 求解器.
    MotionSolverADMM();

    /// Constructor where you can pass a better direct 求解器 than the
    /// default SparseQR 求解器. The custom direct 求解器 will be
    /// used in the factorization and solves in the inner loop.
    MotionSolverADMM(std::shared_ptr<MotionDirectSolverLS> my_LS_engine);

    ~MotionSolverADMM() {}

    virtual Type GetType() const override { return Type::ADDM; }

    /// Performs the solution of the problem.
    /// \return  the maximum constraint violation after termination, as  dual (speed) residual
    virtual double Solve(MotionSystemDescriptor& sysd  ///< system description with constraints and variables
                         ) override;

    /// Enable the diagonal preconditioner
    void SetDiagonalPreconditioner(bool mp) { precond = mp; }
    bool GetDiagonalPreconditioner() { return precond; }

    /// 设置 initial ADMM step. Could change later if adaptive step is used.
    void SetRho(double mr) { rho = mr; }
    double GetRho() { return rho; }

    /// 设置 ADMM step for bilateral constraints only.
    void SetRhoBilaterals(double mr) { rho_b = mr; }
    double GetRhoBilaterals() { return rho_b; }

    /// 设置 sigma regularization.
    void SetSigma(double mr) { sigma = mr; }
    double GetSigma() { return sigma; }

    /// Set how frequently the rho step is adjusted.
    void SetStepAdjustEach(int mr) { stepadjust_each = mr; }
    int GetStepAdjustEach() { return stepadjust_each; }

    /// 设置 step adjust threshold T, ex. 1.5; if new step scaling is in
    /// the interval [1/T, T], no adjustment is done anyway, to save CPU effort.
    void SetStepAdjustThreshold(double mr) { stepadjust_threshold = mr; }
    double GetStepAdjustThreshold() { return stepadjust_threshold; }

    /// 设置 step adjust max factor F, if new step scaling is higher than F
    /// it is clamped to F, if lower than 1/F it is clamped to F, to avoid exploding results.
    void SetStepAdjustMaxfactor(double mr) { stepadjust_maxfactor = mr; }
    double GetStepAdjustMaxfactor() { return stepadjust_maxfactor; }

    /// Types of step adaption policies for the ADMM 求解器
    enum  AdmmStepType {
        NONE = 0,            
        BALANCED_UNSCALED,
        BALANCED_FAST,
        BALANCED_RANGE
    };

    /// 设置 step adjust max factor F, if new step scaling is higher than F
    /// it is clamped to F, if lower than 1/F it is clamped to F, to avoid exploding results.
    void SetStepAdjustPolicy(AdmmStepType mr) { stepadjust_type = mr; }
    AdmmStepType GetStepAdjustPolicy() { return stepadjust_type; }

    /// Types of ADMM enhancements
    enum  AdmmAcceleration {
        BASIC = 0,      // basic ADMM        
        NESTEROV,       // inspired to  FAST ALTERNATING DIRECTION OPTIMIZATION METHODS, 2015, T. Goldstein et al.
    };
    /// 设置 type of ADMM iteration, enabling acceleration variants
    void   SetAcceleration(AdmmAcceleration mr) { acceleration = mr; }
    AdmmAcceleration GetAcceleration() { return acceleration; }

    /// 设置 absolute tolerance for the primal residual (force impulses error), if 
    /// the iteration falls below this and the dual tolerance, it stops iterating.
    void SetTolerancePrimal(double mr) { tol_prim = mr; }
    double GetTolerancePrimal() { return tol_prim; }

    /// 设置 absolute tolerance for the dual residual (constraint speed error), if
    /// the iteration falls below this and the primal tolerance, it stops iterating.
    void SetToleranceDual(double mr) { tol_dual = mr; }
    double GetToleranceDual() { return tol_dual; }

    /// 返回 primal residual (force impulses error) reached during the last solve.
    double GetErrorPrimal() const { return r_prim; }

    /// 返回 dual residual (constraint speed error) reached during the last solve.
    double GetErrorDual() const { return r_dual; }

    /// 返回 number of iterations performed during the last solve.
    // virtual int GetIterations() const = 0;

    /// 返回 tolerance error reached during the last solve (here refer to the ADMM dual residual)
    virtual double GetError() const override { return r_dual; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    double r_prim;
    double r_dual;
    bool precond;
    double rho;
    double rho_b;
    double sigma;
    int stepadjust_each;
    double stepadjust_threshold;
    double stepadjust_maxfactor;
    AdmmStepType stepadjust_type;
    double tol_prim;
    double tol_dual;
    AdmmAcceleration acceleration;

    std::shared_ptr<MotionDirectSolverLS> LS_solver;
    //Eigen::SparseQR<MotionSparseMatrix, Eigen::COLAMDOrdering<int>> m_engine;  ///< Eigen SparseQR 求解器 (do not use SparseLU: it is broken!)
    // SparseLU: it is broken!)
    /// Performs basic ADMM, as in solve_kkt_ADMMbasic.m prototype 
    virtual double _SolveBasic(MotionSystemDescriptor& sysd);

    /// Performs ADMM with Nesterov acceleration, as in solve_kkt_ADMMfast.m prototype 
    virtual double _SolveFast(MotionSystemDescriptor& sysd);

};

/// @} motion_求解器

}  // end namespace motion

#endif
