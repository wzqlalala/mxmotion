#ifndef MOTION_ASSEMBLYANALYSIS_H
#define MOTION_ASSEMBLYANALYSIS_H

#include "motion/core/ApiCE.h"
#include "motion/timestepper/State.h"
#include "motion/timestepper/Integrable.h"

namespace motion {

/// Enumerations for assembly level.
namespace AssemblyLevel {
enum Enum { POSITION = 1 << 0, VELOCITY = 1 << 1, ACCELERATION = 1 << 2 };
}

/// 类： assembly analysis.
/// Assembly is performed by satisfying constraints at a position, velocity, and acceleration levels.
/// Assembly at position level involves solving a non-linear problem. Assembly at velocity level is
/// performed by taking a small 积分 step. Consistent accelerations are obtained through
/// finite differencing.
class MotionApi MotionAssemblyAnalysis {
  protected:
    MotionIntegrableIIorder* integrable;

    MotionState X;
    MotionStateDelta V;
    MotionStateDelta A;
    MotionVectorDynamic<> L;
    int max_assembly_iters;

  public:
    MotionAssemblyAnalysis(MotionIntegrableIIorder& mintegrable);

    ~MotionAssemblyAnalysis() {}

    /// Perform the assembly analysis.
    /// Assembly is performed by satisfying constraints at a position, velocity, and acceleration levels.
    /// Assembly at position level involves solving a non-linear problem. Assembly at velocity level is
    /// performed by taking a small 积分 step. Consistent accelerations are obtained through
    /// finite differencing.
    void AssemblyAnalysis(int action, double dt = 1e-7);

    /// 设置 max number of Newton-Raphson iterations for the position assembly procedure.
    void SetMaxAssemblyIters(int mi) { max_assembly_iters = mi; }
    /// 获取 max number of Newton-Raphson iterations for the position assembly procedure.
    int GetMaxAssemblyIters() { return max_assembly_iters; }

    /// 获取 integrable object.
    MotionIntegrable* GetIntegrable() { return integrable; }

    /// Access the Lagrange multipliers.
    const MotionVectorDynamic<>& get_L() const { return L; }

    /// Access the current position state vector.
    const MotionState& get_X() const { return X; }

    /// Access the current velocity state vector.
    const MotionStateDelta& get_V() const { return V; }

    /// Access the current acceleration state vector.
    const MotionStateDelta& get_A() const { return A; }
};

}  // end namespace motion

#endif
