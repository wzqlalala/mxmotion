#ifndef MOTION_INTEGRABLE_H
#define MOTION_INTEGRABLE_H

#include <cstdlib>

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"
#include "motion/timestepper/State.h"

namespace motion {

// -----------------------------------------------------------------------------

/// Interface class for all objects that support time 积分.
/// Derived concrete classes can use time integrators for the MotionTimestepper hierarchy.
class MotionApi MotionIntegrable {
  public:
    /// 返回 number of coordinates in the state Y.
    virtual int GetNcoords_y() = 0;

    /// 返回 number of coordinates in the state increment.
    /// This is a base implementation that works in many cases where dim(Y) = dim(dy),
    /// but it can be overridden in the case that y contains quaternions for rotations
    /// rather than simple y+dy
    virtual int GetNcoords_dy() { return GetNcoords_y(); }

    /// 返回 number of lagrangian multipliers (constraints).
    /// By default returns 0.
    virtual int GetNconstr() { return 0; }

    /// Set up the system state.
    virtual void StateSetup(MotionState& y, MotionStateDelta& dy) {
        y.resize(GetNcoords_y());
        dy.resize(GetNcoords_dy());
    }

    /// Gather system state in specified array.
    /// Optionally, they will copy system private state, if any, to Y.
    virtual void StateGather(MotionState& y, double& T) {}

    /// Scatter the states from the provided array to the system.
    /// This function is called by time integrators every time they modify the Y state.
    /// In some cases, the MotionIntegrable object might contain dependent data structures
    /// that might need an update at each change of Y. If so, this function must be overridden.
    virtual void StateScatter(const MotionState& y, const double T, bool full_update) {}

    /// Gather from the system the state derivatives in specified array.
    /// Optional: the integrable object might contain last computed state derivative, some integrators might reuse it.
    virtual void StateGatherDerivative(MotionStateDelta& Dydt) {}

    /// Scatter the state derivatives from the provided array to the system.
    /// Optional: the integrable object might need to store last computed state derivative, ex. for plotting etc.
    virtual void StateScatterDerivative(const MotionStateDelta& Dydt) {}

    /// Gather from the system the Lagrange multipliers in specified array.
    /// Optional: the integrable object might contain Lagrange multipliers (reaction in constraints)
    virtual void StateGatherReactions(MotionVectorDynamic<>& L) {}

    /// Scatter the Lagrange multipliers from the provided array to the system.
    /// Optional: the integrable object might contain Lagrange multipliers (reaction in constraints)
    virtual void StateScatterReactions(const MotionVectorDynamic<>& L) {}

    /// Solve for state derivatives: dy/dt = f(y,t).
    /// Given current state y , computes the state derivative dy/dt and Lagrange multipliers L (if any).
    /// NOTE: some 求解器s (ex in DVI) cannot compute a classical derivative dy/dt when v is a function of
    /// bounded variation, and f or L are distributions (e.g., when there are impulses and discontinuities),
    /// so they compute a finite Dy through a finite dt. This is the reason why this function has an optional
    /// parameter dt. In a DVI setting, one computes Dy, and returns Dy*(1/dt) here in Dydt parameter; if the
    /// original Dy has to be known, just multiply Dydt*dt. The same for impulses: a DVI would compute
    /// impulses I, and return L=I*(1/dt).
    /// NOTES:
    ///    - derived classes must take care of calling StateScatter(y,T) before computing Dy, only if
    ///      force_state_scatter = true (otherwise it is assumed state is already in sync)
    ///    - derived classes must take care of resizing Dy and L if needed.
    ///
    /// This function must return true if successful and false otherwise.
    virtual bool StateSolve(MotionStateDelta& Dydt,        ///< result: computed Dydt
                            MotionVectorDynamic<>& L,      ///< result: computed lagrangian multipliers, if any
                            const MotionState& y,          ///< current state y
                            const double T,            ///< current time T
                            const double dt,           ///< timestep (if needed, ex. in DVI)
                            bool force_state_scatter,  ///< if false, y and T are not scattered to the system
                            bool full_update           ///< if true, perform a full update during scatter
                            ) = 0;

    /// Increment state array: y_new = y + Dy.
    /// This is a base implementation that works in many cases, but it can be overridden
    /// in the case that y contains quaternions for rotations, in which case rot. exponential is needed
    /// instead of simply doing y+Dy.
    /// NOTE: the system is not updated automatically after the state increment, so one might
    /// need to call StateScatter().
    virtual void StateIncrement(MotionState& y_new,         ///< resulting y_new = y + Dy
                                const MotionState& y,       ///< initial state y
                                const MotionStateDelta& Dy  ///< state increment Dy
                                );

    //
    // Functions required by implicit 积分 schemes
    //

    /// Assuming an explicit ODE
    /// <pre>
    ///    H*dy/dt = F(y,t)
    /// </pre>
    /// or an explicit DAE
    /// <pre>
    ///    H*dy/dt = F(y,t) + Cq*L
    ///     C(y,t) = 0
    /// </pre>
    /// this function must 计算 state increment as required for a Newton iteration within an implicit integration
    /// scheme. 
    /// For an ODE:
    /// <pre>
    ///  Dy = [ c_a*H + c_b*dF/dy ]^-1 * R
    ///  Dy = [ G ]^-1 * R
    /// </pre>
    /// For a DAE with constraints:
    /// <pre>
    ///  |Dy| = [ G   Cq' ]^-1 * | R |
    ///  |DL|   [ Cq  0   ]      | Qc|
    /// </pre>
    /// where R is a given residual and dF/dy is the Jacobian of F.
    ///
    /// This function must return true if successful and false otherwise.
    virtual bool StateSolveCorrection(MotionStateDelta& Dy,             ///< result: computed Dy
                                      MotionVectorDynamic<>& L,         ///< result: computed lagrangian multipliers, if any
                                      const MotionVectorDynamic<>& R,   ///< the R residual
                                      const MotionVectorDynamic<>& Qc,  ///< the Qc residual
                                      const double a,               ///< the factor in c_a*H
                                      const double b,               ///< the factor in c_b*dF/dy
                                      const MotionState& y,             ///< current state y
                                      const double T,               ///< current time T
                                      const double dt,              ///< timestep (if needed)
                                      bool force_state_scatter,     ///< if false, y is not scattered to the system
                                      bool full_update,             ///< if true, perform a full update during scatter
                                      bool force_setup              ///< if true, call the 求解器's Setup() function
    ) {
        throw MotionException("StateSolveCorrection() not implemented, implicit integrators cannot be used. ");
    }

    /// Increment a vector R (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with a term that has H multiplied a given vector w:
    ///    R += c*H*w
    virtual void LoadResidual_Hv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*v
                                 const MotionVectorDynamic<>& v,  ///< the v vector
                                 const double c               ///< a scaling factor
                                 ) {
        throw MotionException("LoadResidual_Hv() not implemented, implicit integrators cannot be used. ");
    }

    /// Increment a vector R (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with the term c*F:
    ///    R += c*F
    virtual void LoadResidual_F(MotionVectorDynamic<>& R,  ///< result: the R residual, R += c*F
                                const double c         ///< a scaling factor
                                ) {
        throw MotionException("LoadResidual_F() not implemented, implicit integrators cannot be used. ");
    }

    /// Increment a vector R (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with the term Cq'*L:
    ///    R += c*Cq'*L
    virtual void LoadResidual_CqL(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*Cq'*L
                                  const MotionVectorDynamic<>& L,  ///< the L vector
                                  const double c               ///< a scaling factor
                                  ) {
        throw MotionException("LoadResidual_CqL() not implemented, implicit integrators cannot be used. ");
    }

    /// Increment a vector Qc (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step, constraint part) with the term C:
    ///    Qc += c*C
    virtual void LoadConstraint_C(MotionVectorDynamic<>& Qc,        ///< result: the Qc residual, Qc += c*C
                                  const double c,               ///< a scaling factor
                                  const bool do_clamp = false,  ///< enable optional clamping of Qc
                                  const double mclam = 1e30     ///< clamping value
                                  ) {
        throw MotionException("LoadConstraint_C() not implemented, implicit integrators cannot be used. ");
    }

    /// Increment a vector Qc (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step, constraint part) with the term Ct = partial derivative dC/dt:
    ///    Qc += c*Ct
    virtual void LoadConstraint_Ct(MotionVectorDynamic<>& Qc,  ///< result: the Qc residual, Qc += c*Ct
                                   const double c          ///< a scaling factor
                                   ) {
        throw MotionException("LoadConstraint_Ct() not implemented, implicit integrators cannot be used. ");
    }
};

// -----------------------------------------------------------------------------

/// Special subcase: II-order differential system.
/// Interface class for all objects that support time 积分 with state y that is second order:
///     y = {x, v} , dy/dt={v, a}
/// with positions x, speeds v=dx/dt, and accelerations a=ddx/dtdt.
/// Such systems permit the use of special integrators that can exploit the particular system structure.
class MotionApi MotionIntegrableIIorder : public MotionIntegrable {
  public:
    /// 返回 number of position coordinates x in y = {x, v}
    virtual int GetNcoords_x() = 0;

    /// 返回 number of speed coordinates of v in y = {x, v} and  dy/dt={v, a}
    /// This is a base implementation that works in many cases where dim(v) = dim(x), but
    /// might be less ex. if x uses quaternions and v uses angular vel.
    virtual int GetNcoords_v() { return GetNcoords_x(); }

    /// 返回 number of acceleration coordinates of a in dy/dt={v, a}
    /// This is a default implementation that works in almost all cases, as dim(a) = dim(v),
    virtual int GetNcoords_a() { return GetNcoords_v(); }

    /// Set up the system state with separate II order components x, v, a
    /// for y = {x, v} and  dy/dt={v, a}
    virtual void StateSetup(MotionState& x, MotionStateDelta& v, MotionStateDelta& a);

    /// From system to state y={x,v}
    /// Optionally, they will copy system private state, if any, to y={x,v}
    virtual void StateGather(MotionState& x, MotionStateDelta& v, double& T) {}

    /// Scatter the states from the provided arrays to the system.
    /// This function is called by time integrators all times they modify the Y state.
    /// In some cases, the MotionIntegrable object might contain dependent data structures
    /// that might need an update at each change of Y. If so, this function must be overridden.
    virtual void StateScatter(const MotionState& x, const MotionStateDelta& v, const double T, bool full_update) {}

    /// Gather from the system the acceleration in specified array.
    /// Optional: the integrable object might contain last computed state derivative, some integrators might use it.
    virtual void StateGatherAcceleration(MotionStateDelta& a) {}

    /// Scatter the acceleration from the provided array to the system.
    /// Optional: the integrable object might contain last computed state derivative, some integrators might use it.
    virtual void StateScatterAcceleration(const MotionStateDelta& a) {}

    /// Solve for accelerations: a = f(x,v,t)
    /// Given current state y={x,v} , computes acceleration a in the state derivative dy/dt={v,a} and
    /// lagrangian multipliers L (if any).
    /// NOTES
    ///  - some 求解器s (ex in DVI) cannot compute a classical derivative dy/dt when v is a function
    ///    of bounded variation, and f or L are distributions (e.g., when there are impulses and
    ///    discontinuities), so they compute a finite Dv through a finite dt. This is the reason why
    ///    this function has an optional parameter dt. In a DVI setting, one computes Dv, and returns
    ///    Dv*(1/dt) here in Dvdt parameter; if the original Dv has to be known, just multiply Dvdt*dt later.
    ///    The same for impulses: a DVI would compute impulses I, and return L=I*(1/dt).
    ///  - derived classes must take care of calling StateScatter(y,T) before computing Dy, only if
    ///    force_state_scatter = true (otherwise it is assumed state is already in sync)
    ///  - derived classes must take care of resizing Dv if needed.
    ///
    /// This function must return true if successful and false otherwise.
    ///
    /// This default implementation uses the same functions already used for implicit 积分.
    /// WARNING: this implementation avoids the computation of the analytical expression for Qc, but
    /// at the cost of three StateScatter updates (always complete updates).
    virtual bool StateSolveA(MotionStateDelta& Dvdt,        ///< result: computed a for a=dv/dt
                             MotionVectorDynamic<>& L,      ///< result: computed lagrangian multipliers, if any
                             const MotionState& x,          ///< current state, x
                             const MotionStateDelta& v,     ///< current state, v
                             const double T,            ///< current time T
                             const double dt,           ///< timestep (if needed)
                             bool force_state_scatter,  ///< if false, x,v and T are not scattered to the system
                             bool full_update           ///< if true, perform a full update during scatter
    );

    /// Increment state array:  x_new = x + dx    for x in    Y = {x, dx/dt}
    /// This is a base implementation that works in many cases, but it can be overridden
    /// in the case that x contains quaternions for rotations
    /// NOTE: the system is not updated automatically after the state increment, so one might
    /// need to call StateScatter() if needed.
    virtual void StateIncrementX(MotionState& x_new,         ///< resulting x_new = x + Dx
                                 const MotionState& x,       ///< initial state x
                                 const MotionStateDelta& Dx  ///< state increment Dx
                                 );

    //
    // Functions required by implicit 积分 schemes
    //

    /// Assuming an explicit ODE in the form
    /// <pre>
    ///        M*a = F(x,v,t)
    /// </pre>
    /// or an explicit DAE in the form
    /// <pre>
    ///        M*a = F(x,v,t) + Cq'*L
    ///     C(x,t) = 0
    /// </pre>
    /// this function must 计算 solution of the change Du (in a or v or x) for a Newton iteration within an
    /// implicit 积分 scheme. 
    /// If in ODE case: <pre>
    ///  Du = [ c_a*M + c_v*dF/dv + c_x*dF/dx ]^-1 * R
    ///  Du = [ G ]^-1 * R
    /// </pre>
    /// If with DAE constraints:
    /// <pre>
    ///  |Du| = [ G   Cq' ]^-1 * | R |
    ///  |DL|   [ Cq  0   ]      | Qc|
    /// </pre>
    /// where R is a given residual, dF/dv and dF/dx, dF/dv are jacobians (that are also
    /// -R and -K, damping and stiffness (tangent) matrices in many mechanical problems, note the minus sign!).
    /// It is up to the derived class how to solve such linear system.
    ///
    /// This function must return true if successful and false otherwise.
    // 为下一次隐式修正提供当前迭代的惯性乘数与反力，默认实现保持原积分接口行为。
    // mass_vector 满足当前有效力 F + Cqᵀλ − M*mass_vector。
    virtual void SetImplicitTangentState(const MotionVectorDynamic<>& mass_vector,
                                         const MotionVectorDynamic<>& reactions) {}

    virtual bool StateSolveCorrection(
        MotionStateDelta& Dv,             ///< result: computed Dv
        MotionVectorDynamic<>& L,         ///< result: computed lagrangian multipliers, if any
        const MotionVectorDynamic<>& R,   ///< the R residual
        const MotionVectorDynamic<>& Qc,  ///< the Qc residual
        const double c_a,             ///< the factor in c_a*M
        const double c_v,             ///< the factor in c_v*dF/dv
        const double c_x,             ///< the factor in c_x*dF/dv
        const MotionState& x,             ///< current state, x part
        const MotionStateDelta& v,        ///< current state, v part
        const double T,               ///< current time T
        bool force_state_scatter,     ///< if false, x and v are not scattered to the system
        bool full_update,             ///< if true, perform a full update during scatter
        bool force_setup              ///< if true, call the 求解器's Setup() function
    ) {
        throw MotionException("StateSolveCorrection() not implemented, implicit integrators cannot be used. ");
    }

    /// Assuming   M*a = F(x,v,t) + Cq'*L
    ///         C(x,t) = 0
    /// increment a vector R (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with the term c*F:
    ///    R += c*F
    virtual void LoadResidual_F(MotionVectorDynamic<>& R,  ///< result: the R residual, R += c*F
                                const double c         ///< a scaling factor
                                ) override {
        throw MotionException("LoadResidual_F() not implemented, implicit integrators cannot be used. ");
    }

    /// Assuming   M*a = F(x,v,t) + Cq'*L
    ///         C(x,t) = 0
    /// increment a vector R (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with a term that has M multiplied a given vector w:
    ///    R += c*M*w
    virtual void LoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*v
                                 const MotionVectorDynamic<>& w,  ///< the w vector
                                 const double c               ///< a scaling factor
                                 ) {
        throw MotionException("LoadResidual_Mv() not implemented, implicit integrators cannot be used. ");
    }

    /// Assuming   M*a = F(x,v,t) + Cq'*L
    ///         C(x,t) = 0
    /// increment a vectorR (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step) with the term Cq'*L:
    ///    R += c*Cq'*L
    virtual void LoadResidual_CqL(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*Cq'*L
                                  const MotionVectorDynamic<>& L,  ///< the L vector
                                  const double c               ///< a scaling factor
                                  ) override {
        throw MotionException("LoadResidual_CqL() not implemented, implicit integrators cannot be used. ");
    }

    /// Assuming   M*a = F(x,v,t) + Cq'*L
    ///         C(x,t) = 0
    /// Increment a vector Qc (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step, constraint part) with the term C:
    ///    Qc += c*C
    virtual void LoadConstraint_C(MotionVectorDynamic<>& Qc,        ///< result: the Qc residual, Qc += c*C
                                  const double c,               ///< a scaling factor
                                  const bool do_clamp = false,  ///< enable optional clamping of Qc
                                  const double mclam = 1e30     ///< clamping value
                                  ) override {
        throw MotionException("LoadConstraint_C() not implemented, implicit integrators cannot be used. ");
    }

    /// Assuming   M*a = F(x,v,t) + Cq'*L
    ///         C(x,t) = 0
    /// Increment a vector Qc (usually the residual in a Newton Raphson iteration
    /// for solving an implicit 积分 step, constraint part) with the term Ct = partial derivative dC/dt:
    ///    Qc += c*Ct
    virtual void LoadConstraint_Ct(MotionVectorDynamic<>& Qc,  ///< result: the Qc residual, Qc += c*Ct
                                   const double c          ///< a scaling factor
                                   ) override {
        throw MotionException("LoadConstraint_Ct() not implemented, implicit integrators cannot be used. ");
    }

    /// 状态变化后刷新约束雅可比缓存。
    virtual void ConstraintsLoadJacobians() {}

    /// 计算当前状态的速度约束残差 J*v + Ct。
    /// 调整结果大小并赋值，不累加。
    void LoadConstraintVelocityResidual(MotionVectorDynamic<>& result, const MotionStateDelta& v);

    /// 计算加速度约束 J*a + b = 0 的偏置 b。
    /// 保持 v 不变，沿 qdot=N(q)*v 和时间对 J*v + Ct 求导。
    /// 调用前状态须为 (x,v,T)；差分后恢复该状态及雅可比缓存。
    void LoadConstraintAccelerationBias(MotionVectorDynamic<>& bias,
                                                const MotionState& x,
                                                const MotionStateDelta& v,
                                                double T);

    //
    // OVERRIDE MotionIntegrable BASE MEMBERS TO SUPPORT 1st ORDER INTEGRATORS:
    //

    // The following functions override the members in the base MotionIntegrable class
    // using a default bookkeeping that allows you to use 时间步进器s for 1st
    // order 积分 with this II order system. The trick is that
    // the x and v state parts are assembled into y={x,y} as this is needed,
    // and viceversa. Same for dy/dt={v,a}.
    // NOTE: PERFORMANCE WARNING: this default bookkeeping requires temporary allocation
    //  and deallocation of temporary vectors and some copies.
    // NOTE: performance penalty is not a big issue since one should try to use
    //   custom II order 时间步进器s if possible.
    // NOTE: children classes does not need to override those default functions.

    /// 返回 number of coordinates in the state Y.
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    virtual int GetNcoords_y() override { return GetNcoords_x() + GetNcoords_v(); }

    /// 返回 number of coordinates in the state increment.
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    virtual int GetNcoords_dy() override { return GetNcoords_v() + GetNcoords_a(); }

    /// Gather system state in specified array.
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    /// PERFORMANCE WARNING! temporary vectors allocated on heap. This is only to support
    /// compatibility with 1st order integrators.
    virtual void StateGather(MotionState& y, double& T) override;

    /// Scatter the states from the provided array to the system.
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    /// PERFORMANCE WARNING! temporary vectors allocated on heap. This is only to support
    /// compatibility with 1st order integrators.
    virtual void StateScatter(const MotionState& y, const double T, bool full_update) override;

    /// Gather from the system the state derivatives in specified array.
    /// The integrable object might contain last computed state derivative, some integrators might reuse it.
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    /// PERFORMANCE WARNING! temporary vectors allocated on heap. This is only to support
    /// compatibility with 1st order integrators.
    virtual void StateGatherDerivative(MotionStateDelta& Dydt) override;

    /// Scatter the state derivatives from the provided array to the system.
    /// The integrable object might need to store last computed state derivative, ex. for plotting etc.
    /// NOTE! the velocity in dsdt={v,a} is not scattered to the II order integrable, only acceleration is scattered!
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    /// PERFORMANCE WARNING! temporary vectors allocated on heap. This is only to support
    /// compatibility with 1st order integrators.
    virtual void StateScatterDerivative(const MotionStateDelta& Dydt) override;

    /// Increment state array: y_new = y + Dy.
    /// This is a base implementation that works in many cases.
    /// It calls StateIncrementX() if used on x in y={x, dx/dt}.
    /// It calls StateIncrementX() for x, and a normal sum for dx/dt if used on y in y={x, dx/dt}
    virtual void StateIncrement(MotionState& y_new,         ///< resulting y_new = y + Dy
                                const MotionState& y,       ///< initial state y
                                const MotionStateDelta& Dy  ///< state increment Dy
                                ) override;

    /// Solve for state derivatives: dy/dt = f(y,t).
    /// (overrides base - just a fallback to enable using with plain 1st order 时间步进器s)
    /// PERFORMANCE WARNING! temporary vectors allocated on heap. This is only to support
    /// compatibility with 1st order integrators.
    virtual bool StateSolve(MotionStateDelta& dydt,        ///< result: computed dydt
                            MotionVectorDynamic<>& L,      ///< result: computed lagrangian multipliers, if any
                            const MotionState& y,          ///< current state y
                            const double T,            ///< current time T
                            const double dt,           ///< timestep (if needed, ex. in DVI)
                            bool force_state_scatter,  ///< if false, y and T are not scattered to the system
                            bool full_update           ///< if true, perform a full update during scatter
                            ) override;

    /// Override of method for Ist order implicit integrators.
    /// This is disabled here because implicit integrators for Ist order cannot be used for a IInd order system.
    virtual bool StateSolveCorrection(MotionStateDelta& Dy,
                                      MotionVectorDynamic<>& L,
                                      const MotionVectorDynamic<>& R,
                                      const MotionVectorDynamic<>& Qc,
                                      const double a,
                                      const double b,
                                      const MotionState& y,
                                      const double T,
                                      const double dt,
                                      bool force_state_scatter,
                                      bool full_update,
                                      bool force_setup) override final {
        throw MotionException(
            "StateSolveCorrection() not implemented for MotionIntegrableIIorder, implicit integrators for Ist order cannot "
            "be used. ");
    }

  private:
    using MotionIntegrable::StateSetup;
};

// -----------------------------------------------------------------------------

/// Custom operator "+" that takes care of incremental update of a state y by an increment Dy.
/// "y_new = y + Dy", invokes the specialized StateIncrement() in the MotionIntegrable. If none is 
/// provided, this defaults to a simple vector sum
inline MotionState operator+(const MotionState& y, const MotionStateDelta& Dy) {
    MotionState result(y.size(), y.GetIntegrable());
    y.GetIntegrable()->StateIncrement(result, y, Dy);
    return result;
}
inline MotionState& operator+=(MotionState& y, const MotionStateDelta& Dy) {
    MotionState tmp_y(y);
    y.GetIntegrable()->StateIncrement(y, tmp_y, Dy);
    return y;
}

/// Custom operator "+" that takes care of incremental update of a state y by an increment Dy
/// "y_new = Dy + y", invokes the specialized StateIncrement() in the MotionIntegrable. If none is 
/// provided, this defaults to a simple vector sum
inline MotionState operator+(const MotionStateDelta& Dy, const MotionState& y) {
    MotionState result(y.size(), y.GetIntegrable());
    y.GetIntegrable()->StateIncrement(result, y, Dy);
    return result;
}

/// Custom operator "-" that takes care of incremental update of a state y by an increment Dy.
/// "y_new = y - Dy", invokes the specialized StateIncrement() in the MotionIntegrable. If none is 
/// provided, this defaults to a simple vector sum
inline MotionState operator-(const MotionState& y, const MotionStateDelta& Dy) {
    MotionState result(y.size(), y.GetIntegrable());
    y.GetIntegrable()->StateIncrement(result, y, Dy*-1);
    return result;
}
inline MotionState& operator-=(MotionState& y, const MotionStateDelta& Dy) {
    MotionState tmp_y(y);
    y.GetIntegrable()->StateIncrement(y, tmp_y, Dy*-1);
    return y;
}

/// Custom operator "-" that takes care of incremental update of a state y by an increment Dy
/// "y_new = Dy - y", invokes the specialized StateIncrement() in the MotionIntegrable. If none is 
/// provided, this defaults to a simple vector sum
inline MotionState operator-(const MotionStateDelta& Dy, const MotionState& y) {
    MotionState result(y.size(), y.GetIntegrable());
    y.GetIntegrable()->StateIncrement(result, y, Dy*-1);
    return result;
}
}  // end namespace motion

#endif
