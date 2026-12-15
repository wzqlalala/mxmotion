#ifndef MOTION_NLSOLVER_H
#define MOTION_NLSOLVER_H

#include <cmath>

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"

namespace motion {

///
/// Solver for systems of nonlinear equations.
///
///  The 求解器 is provided as a static function, so it can be called
/// without the need of creating a class instance. That is, you just need to
/// type: MotionNonlinearSolver::NewtonRaphson(etc...)
///
///

class MotionApi MotionNonlinearSolver {
  public:
    /// Function which computes the jacobian matrix of a nonlinear vectorial
    /// function (i.e. set of N scalar functions) respect to M variables.
    /// It is used internally by NewtonRaphson, but it can also be used by the user.
    /// If you want to use JacobianCompute, remember that matrices mJ, mx and res
    /// must be already allocated with the correct sizes (i.e. mJ(N,M), mx(M), res(N) )
    /// Also, res must be already computed, for current mx, and mx must be the
    /// current state in which the jacobian is desired.
    /// \test

    static void JacobianCompute(void (*m_func)(MotionVectorRef mx, MotionVectorRef res, void* my_data),
                                MotionVectorRef mx,
                                MotionVectorRef res,
                                void* my_data,
                                MotionMatrixRef mJ,
                                double diff_step);

    /// Static function which solves 数值ly a set of N nonlinear equations in N unknowns.
    /// You must pass the address of the function m_func() which computes the
    /// residuals values of the nonlinear equations (being zero when satisfied).
    /// Your m_func must return the N residuals in the column matrix 'res', given
    /// the values of the variables in column 'mx', each time it is called -no need
    /// to create res and mx inside your m_func!!!  Also, the generic pointer my_data
    /// is passed to my_func just for your convenience, for auxiliary data.
    /// You can pass the m_jacob() function address if you have a _fast_ custom routine to
    /// 计算 jacobian mJ at mx, otherwise set it to NULL and a generic numerical
    /// method will be used by default.
    /// \return  Return value is norm of residual vector (should be near zero after root finding).
    /// \test

    static double NewtonRaphson(void (*m_func)(MotionVectorRef mx, MotionVectorRef res, void* my_data),
                                void (*m_jacob)(MotionVectorRef mx, MotionMatrixRef mJ, void* my_data),
                                MotionVectorRef mx,
                                void* my_data,
                                int maxiters,
                                double tolerance);
};

}  // end namespace motion

#endif
