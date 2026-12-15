#ifndef MOTION_TIMESTEPPER_H
#define MOTION_TIMESTEPPER_H

#include <cstdlib>
#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"
#include "motion/serialization/Archive.h"
#include "motion/timestepper/Integrable.h"
#include "motion/timestepper/State.h"

namespace motion {

/// @addtogroup motion_时间步进器
/// @{

/// 基类 for 时间步进器s, i.e., time integrators that can advance a system state.
/// It operates on systems inherited from MotionIntegrable.
class MotionApi MotionTimestepper {
  public:
    /// Available methods for time 积分 (time steppers).
    enum class Type {
        EULER_IMPLICIT_LINEARIZED = 0,
        EULER_IMPLICIT_PROJECTED = 1,
        EULER_IMPLICIT = 2,
        TRAPEZOIDAL = 3,
        TRAPEZOIDAL_LINEARIZED = 4,
        HHT = 5,
        HEUN = 6,
        RUNGEKUTTA45 = 7,
        EULER_EXPLICIT = 8,
        LEAPFROG = 9,
        NEWMARK = 10,
        CUSTOM = 20
    };

    /// Constructor
    MotionTimestepper(MotionIntegrable* intgr = nullptr)
        : integrable(intgr), T(0), verbose(false), Qc_do_clamp(false), Qc_clamping(0) {}

    /// Destructor
    virtual ~MotionTimestepper() {}

    /// Return type of the 积分 method.
    /// Default is CUSTOM. 派生类es should override this function.
    virtual Type GetType() const { return Type::CUSTOM; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) = 0;

    /// Access the lagrangian multipliers, if any.
    virtual MotionVectorDynamic<>& get_L() { return L; }

    /// 设置 integrable object.
    virtual void SetIntegrable(MotionIntegrable* intgr) { integrable = intgr; }

    /// 获取 integrable object.
    MotionIntegrable* GetIntegrable() { return integrable; }

    /// 获取 current time.
    virtual double GetTime() const { return T; }

    /// 设置 current time.
    virtual void SetTime(double mt) { T = mt; }

    /// Turn on/off logging of messages.
    void SetVerbose(bool verb) { verbose = verb; }

    /// Turn on/off clamping on the Qcterm.
    void SetQcDoClamp(bool dc) { Qc_do_clamp = dc; }

    /// Turn on/off clamping on the Qcterm.
    void SetQcClamping(double cl) { Qc_clamping = cl; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& archive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& archive);

  protected:
    MotionIntegrable* integrable;
    double T;

    MotionVectorDynamic<> L;

    bool verbose;

    bool Qc_do_clamp;
    double Qc_clamping;
};

/// 基类 for 1st order 时间步进器s, that is a time integrator for a MotionIntegrable.
class MotionApi MotionTimestepperIorder : public MotionTimestepper {
  protected:
    MotionState Y;
    MotionStateDelta dYdt;

  public:
    /// Constructor
    MotionTimestepperIorder(MotionIntegrable* intgr = nullptr) : MotionTimestepper(intgr) { SetIntegrable(intgr); }

    /// Destructor
    virtual ~MotionTimestepperIorder() {}

    /// Access the state at current time
    virtual MotionState& get_Y() { return Y; }

    /// Access the derivative of state at current time
    virtual MotionStateDelta& get_dYdt() { return dYdt; }

    /// 设置 integrable object
    virtual void SetIntegrable(MotionIntegrable* intgr) {
        MotionTimestepper::SetIntegrable(intgr);
        Y.setZero(1, intgr);
        dYdt.setZero(1, intgr);
    }
};

/// 基类 for 2nd order 时间步进器s, i.e., a time integrator for a MotionIntegrableIIorder.
/// A MotionIntegrableIIorder is a special subclass of integrable objects that have a state comprised
/// of position and velocity y={x,v}, and state derivative dy/dt={v,a}, where a=acceleration.
class MotionApi MotionTimestepperIIorder : public MotionTimestepper
{
  protected:
    MotionState X;          // 广义位置状态；刚体转动采用四元数表示。
    MotionStateDelta V;     // 广义速度状态。
    MotionStateDelta A;     // 广义加速度状态。

  public:
    /// Constructor
    MotionTimestepperIIorder(MotionIntegrableIIorder* intgr = nullptr) : MotionTimestepper(intgr) { SetIntegrable(intgr); }

    /// Destructor
    virtual ~MotionTimestepperIIorder() {}

    /// Access the state, position part, at current time
    virtual MotionState& get_X() { return X; }

    /// Access the state, speed part, at current time
    virtual MotionStateDelta& get_V() { return V; }

    /// Access the acceleration, at current time
    virtual MotionStateDelta& get_A() { return A; }

    /// 设置 integrable object
    virtual void SetIntegrable(MotionIntegrableIIorder* intgr) {
        MotionTimestepper::SetIntegrable(intgr);
        X.setZero(1, intgr);
        V.setZero(1, intgr);
        A.setZero(1, intgr);
    }

  private:
    using MotionTimestepper::SetIntegrable;
};

/// 基类 for implicit 求解器s (double inheritance)
class MotionApi MotionImplicitTimestepper {};

/// Base properties for implicit 求解器s.
/// Such integrators require solution of a nonlinear problem, typically solved
/// using an iterative process, up to a desired tolerance. At each iteration,
/// a linear system must be solved.
class MotionApi MotionImplicitIterativeTimestepper : public MotionImplicitTimestepper {
  protected:
    int maxiters;    ///< maximum number of iterations
    double reltol;   ///< relative tolerance
    double abstolS;  ///< absolute tolerance (states)
    double abstolL;  ///< absolute tolerance (Lagrange multipliers)

    int numiters;   ///< number of iterations
    int numsetups;  ///< number of calls to the 求解器's Setup function
    int numsolves;  ///< number of calls to the 求解器's Solve function

  public:
    MotionImplicitIterativeTimestepper()
        : maxiters(6), reltol(1e-4), abstolS(1e-10), abstolL(1e-10), numiters(0), numsetups(0), numsolves(0) {}
    virtual ~MotionImplicitIterativeTimestepper() {}

    /// 设置 max number of iterations using the Newton Raphson procedure
    void SetMaxiters(int iters) { maxiters = iters; }
    /// 获取 max number of iterations using the Newton Raphson procedure
    double GetMaxiters() { return maxiters; }

    /// 设置 relative tolerance.
    /// This tolerance is optionally used by derived classes in the Newton-Raphson
    /// convergence test.
    void SetRelTolerance(double rel_tol) { reltol = rel_tol; }

    /// 设置 absolute tolerances.
    /// These tolerances are optionally used by derived classes in the Newton-Raphson
    /// convergence test.  This version sets separate absolute tolerances for states
    /// and Lagrange multipliers.
    void SetAbsTolerances(double abs_tolS, double abs_tolL) {
        abstolS = abs_tolS;
        abstolL = abs_tolL;
    }

    /// 设置 absolute tolerances.
    /// These tolerances are optionally used by derived classes in the Newton-Raphson
    /// convergence test.  This version sets equal absolute tolerances for states and
    /// Lagrange multipliers.
    void SetAbsTolerances(double abs_tol) {
        abstolS = abs_tol;
        abstolL = abs_tol;
    }

    /// 返回 number of iterations.
    int GetNumIterations() const { return numiters; }

    /// 返回 number of calls to the 求解器's Setup function.
    int GetNumSetupCalls() const { return numsetups; }

    /// 返回 number of calls to the 求解器's Solve function.
    int GetNumSolveCalls() const { return numsolves; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& archive) {
        // version number
        archive.VersionWrite(1);
        // serialize all member data:
        archive << MOTION_NVP(maxiters);
        archive << MOTION_NVP(reltol);
        archive << MOTION_NVP(abstolS);
        archive << MOTION_NVP(abstolL);
    }

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& archive) {
        // version number
        /*int version =*/ archive.VersionRead();
        // stream in all member data:
        archive >> MOTION_NVP(maxiters);
        archive >> MOTION_NVP(reltol);
        archive >> MOTION_NVP(abstolS);
        archive >> MOTION_NVP(abstolL);
    }
};

/// Euler explicit 时间步进器.
/// This performs the typical  y_new = y+ dy/dt * dt 积分 with Euler formula.
class MotionApi MotionTimestepperEulerExpl : public MotionTimestepperIorder {
  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerExpl(MotionIntegrable* intgr = nullptr) : MotionTimestepperIorder(intgr) {}

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
    );
};

/// Euler explicit 时间步进器 customized for II order.
/// (It gives the same results of MotionTimestepperEulerExpl, but performs a bit faster because it
/// can exploit the special structure of MotionIntegrableIIorder)
/// This integrator implements the typical Euler scheme:
///    x_new = x + v * dt
///    v_new = v + a * dt
class MotionApi MotionTimestepperEulerExplIIorder : public MotionTimestepperIIorder {
  protected:
    MotionStateDelta Dv;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerExplIIorder(MotionIntegrableIIorder* intgr = nullptr) : MotionTimestepperIIorder(intgr) {}

    virtual Type GetType() const override { return Type::EULER_EXPLICIT; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Euler semi-implicit 时间步进器.
/// This performs the typical
///    v_new = v + a * dt
///    x_new = x + v_new * dt
/// 积分 with Euler semi-implicit formula.
class MotionApi MotionTimestepperEulerSemiImplicit : public MotionTimestepperIIorder {
  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerSemiImplicit(MotionIntegrableIIorder* intgr = nullptr) : MotionTimestepperIIorder(intgr) {}

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
    );
};

/// Performs a step of a 4th order explicit Runge-Kutta 积分 scheme.
class MotionApi MotionTimestepperRungeKuttaExpl : public MotionTimestepperIorder {
  protected:
    MotionState y_new;
    MotionStateDelta Dydt1;
    MotionStateDelta Dydt2;
    MotionStateDelta Dydt3;
    MotionStateDelta Dydt4;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperRungeKuttaExpl(MotionIntegrable* intgr = nullptr) : MotionTimestepperIorder(intgr) {}

    virtual Type GetType() const override { return Type::RUNGEKUTTA45; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of a Heun explicit integrator. It is like a 2nd Runge Kutta.
class MotionApi MotionTimestepperHeun : public MotionTimestepperIorder {
  protected:
    MotionState y_new;
    MotionStateDelta Dydt1;
    MotionStateDelta Dydt2;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperHeun(MotionIntegrable* intgr = nullptr) : MotionTimestepperIorder(intgr) {}

    virtual Type GetType() const override { return Type::HEUN; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of a Leapfrog explicit integrator.
/// This is a symplectic method, with 2nd order accuracy, at least when F depends on positions only.
/// Note: uses last step acceleration: changing or resorting  the numbering of DOFs will invalidate it.
/// Suggestion: use the MotionTimestepperEulerSemiImplicit, it gives the same accuracy with better performance.
class MotionApi MotionTimestepperLeapfrog : public MotionTimestepperIIorder {
  protected:
    MotionStateDelta Aold;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperLeapfrog(MotionIntegrableIIorder* intgr = nullptr) : MotionTimestepperIIorder(intgr) {}

    virtual Type GetType() const override { return Type::LEAPFROG; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of Euler implicit for II order systems.
class MotionApi MotionTimestepperEulerImplicit : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {
  protected:
    MotionStateDelta Dv;
    MotionVectorDynamic<> Dl;
    MotionState Xnew;
    MotionStateDelta Vnew;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerImplicit(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitIterativeTimestepper() {}

    virtual Type GetType() const override { return Type::EULER_IMPLICIT; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of Euler implicit for II order systems using the Anitescu/Stewart/Trinkle
/// single-iteration method, that is a bit like an implicit Euler where one performs only the
/// first Newton corrector iteration.
/// If using an underlying CCP complementarity 求解器, this is the typical Anitescu stabilized
/// 时间步进器 for DVIs.
class MotionApi MotionTimestepperEulerImplicitLinearized : public MotionTimestepperIIorder, public MotionImplicitTimestepper {
  protected:
    MotionStateDelta Vold;
    MotionVectorDynamic<> Dl;   // 乘子辅助向量；当前线性化步进实现仅将其清零，求解结果直接写入 L。
    MotionVectorDynamic<> R;    // 线性化动力学方程右端项，包含动量 M*v_old 和力冲量 dt*F。
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerImplicitLinearized(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitTimestepper() {}

    virtual Type GetType() const override { return Type::EULER_IMPLICIT_LINEARIZED; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of Euler implicit for II order systems using a semi implicit Euler without
/// constraint stabilization, followed by a projection. That is: a speed problem followed by a
/// position problem that keeps constraint drifting 'closed' by using a projection.
/// If using an underlying CCP complementarity 求解器, this is the typical Tasora stabilized
/// 时间步进器 for DVIs.
class MotionApi MotionTimestepperEulerImplicitProjected : public MotionTimestepperIIorder, public MotionImplicitTimestepper {
  protected:
    MotionStateDelta Vold;
    MotionVectorDynamic<> Dl;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperEulerImplicitProjected(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitTimestepper() {}

    virtual Type GetType() const override { return Type::EULER_IMPLICIT_PROJECTED; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of trapezoidal implicit for II order systems.
/// NOTE this is a modified version of the trapezoidal for DAE: the original derivation would lead
/// to a scheme that produces oscillatory reactions in constraints, so this is a modified version
/// that is first order in constraint reactions. Use damped HHT or damped Newmark for more advanced options.
class MotionApi MotionTimestepperTrapezoidal : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {
  protected:
    MotionStateDelta Dv;
    MotionVectorDynamic<> Dl;
    MotionState Xnew;
    MotionStateDelta Vnew;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Rold;
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperTrapezoidal(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitIterativeTimestepper() {}

    virtual Type GetType() const override { return Type::TRAPEZOIDAL; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of trapezoidal implicit linearized for II order systems.
class MotionApi MotionTimestepperTrapezoidalLinearized : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {
  protected:
    MotionStateDelta Dv;
    MotionVectorDynamic<> Dl;
    MotionState Xnew;
    MotionStateDelta Vnew;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Rold;
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperTrapezoidalLinearized(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitIterativeTimestepper() {}

    virtual Type GetType() const override { return Type::TRAPEZOIDAL_LINEARIZED; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;
};

/// Performs a step of trapezoidal implicit linearized for II order systems.
///*** SIMPLIFIED VERSION -DOES NOT WORK - PREFER MotionTimestepperTrapezoidalLinearized
class MotionApi MotionTimestepperTrapezoidalLinearized2 : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {
  protected:
    MotionStateDelta Dv;
    MotionState Xnew;
    MotionStateDelta Vnew;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Qc;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperTrapezoidalLinearized2(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitIterativeTimestepper() {}

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
    );
};

/// Performs a step of Newmark constrained implicit for II order DAE systems.
/// See Negrut et al. 2007.
class MotionApi MotionTimestepperNewmark : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {
  private:
    double gamma;
    double beta;
    MotionStateDelta Da;
    MotionVectorDynamic<> Dl;
    MotionState Xnew;
    MotionStateDelta Vnew;
    MotionStateDelta Anew;
    MotionVectorDynamic<> R;
    MotionVectorDynamic<> Rold;
    MotionVectorDynamic<> Qc;
    bool modified_Newton;

  public:
    /// 构造函数 (default empty)
    MotionTimestepperNewmark(MotionIntegrableIIorder* intgr = nullptr)
        : MotionTimestepperIIorder(intgr), MotionImplicitIterativeTimestepper() {
        SetGammaBeta(0.6, 0.3);  // default values with some damping, and that works also with DAE constraints
        modified_Newton = true; // default use modified Newton with jacobian factorization only at beginning
    }

    virtual Type GetType() const override { return Type::NEWMARK; }

    /// Set the 数值 damping parameter gamma and the beta parameter.
    /// Gamma: in the [1/2, 1] interval.
    /// For gamma = 1/2, no 数值 damping
    /// For gamma > 1/2, more damping
    /// Beta: in the [0, 1] interval.
    /// For beta = 1/4, gamma = 1/2 -> constant acceleration method
    /// For beta = 1/6, gamma = 1/2 -> linear acceleration method
    /// Method is second order accurate only for gamma = 1/2
    void SetGammaBeta(double mgamma, double mbeta);

    double GetGamma() { return gamma; }

    double GetBeta() { return beta; }

    /// Enable/disable modified Newton.
    /// If enabled, the Newton matrix is evaluated, assembled, and factorized only once per step.
    /// If disabled, the Newton matrix is evaluated at every iteration of the nonlinear 求解器.
    /// Modified Newton iteration is enabled by default.
    void SetModifiedNewton(bool val) { modified_Newton = val; }

    /// Performs an 积分 timestep
    virtual void Advance(const double dt  ///< timestep to advance
                         ) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& archive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& archive) override;
};

/// @} motion_时间步进器

}  // end namespace motion

#endif
