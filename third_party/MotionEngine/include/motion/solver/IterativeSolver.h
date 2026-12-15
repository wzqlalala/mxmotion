#ifndef MOTION_ITERATIVESOLVER_H
#define MOTION_ITERATIVESOLVER_H

#include "motion/core/ApiCE.h"
#include "motion/solver/SystemDescriptor.h"

namespace motion {

/// @addtogroup motion_求解器
/// @{

/// 基类 for iterative 求解器s.
/// Provides basic settings, common to both linear and complementarity iterative 求解器s.
class MotionApi MotionIterativeSolver {
  public:
    virtual ~MotionIterativeSolver() {}

    /// 设置 maximum number of iterations.
    void SetMaxIterations(int max_iterations) { m_max_iterations = max_iterations; }

    /// 设置 tolerance threshold used by the stopping criteria.
    void SetTolerance(double tolerance) { m_tolerance = tolerance; }

    /// Enable/disable use of a simple diagonal preconditioner (default: true).
    /// If enabled, 求解器 that support this feature will use the diagonal of the system matrix for preconditioning.
    void EnableDiagonalPreconditioner(bool val) { m_use_precond = val; }

    /// Enable/disable warm starting by providing an initial guess (default: false).\n
    /// If enabled, the 求解器s use as an initial guess the current values for [x; -lambda].\n
    /// ATTENTION: enable this option **only** if using the Euler implicit linearized integrator!
    void EnableWarmStart(bool val) { m_warm_start = val; }

    /// 获取 current maximum number of iterations.
    int GetMaxIterations() const { return m_max_iterations; }

    /// 获取 current tolerance value.
    double GetTolerance() const { return m_tolerance; }

    /// 返回 number of iterations performed during the last solve.
    virtual int GetIterations() const = 0;

    /// 返回 tolerance error reached during the last solve.
    virtual double GetError() const = 0;

  protected:
    MotionIterativeSolver(int max_iterations, double tolerance, bool use_precond, bool warm_start);

    // Debugging utilities
    void SaveMatrix(MotionSystemDescriptor& sysd);
    double CheckSolution(MotionSystemDescriptor& sysd, const MotionVectorDynamic<>& x);

    bool m_use_precond;    ///< use diagonal preconditioning?
    bool m_warm_start;     ///< use initial guesss?
    int m_max_iterations;  ///< maximum number of iterations
    double m_tolerance;    ///< tolerance threshold in stopping criteria

    friend class MotionSystem;
};

/// @} motion_求解器

}  // end namespace motion

#endif
