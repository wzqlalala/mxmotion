#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QString>
#include <functional>

class QJsonObject;

namespace MotionOcc {

class NativeMotionSystem;
struct SolverCallbacks;

struct NativeStaticCancelled {};

struct NativeStaticReport {
    int iterations = 0;
    double residual = 0.0;
    double constraintResidual = 0.0;
    QString description() const;
};

struct NativeQuasiStaticReport {
    int stepCount = 0;
    int totalIterations = 0;
    int maxStepIterations = 0;
    double maxForceResidual = 0.0;
    double maxConstraintResidual = 0.0;
    QString description() const;
};

// Equilibrate the actual engine state at t=0. Rest lengths, FEA reference
// positions, modal bases and accumulated elastic deformation are never reset.
MX_EXT_MOTION_EXPORT NativeStaticReport equilibrateNativeMotion(
    NativeMotionSystem& system,
    const QJsonObject& scenario,
    const SolverCallbacks& callbacks);

// Equilibrate the engine state at an arbitrary time instant timeSec (supports
// quasi-static position drives, external loads, and 1D servo/hydraulic steady balance).
MX_EXT_MOTION_EXPORT NativeStaticReport equilibrateNativeMotionAtTime(
    NativeMotionSystem& system,
    const QJsonObject& scenario,
    double timeSec,
    const SolverCallbacks& callbacks,
    bool allowMovingPositionDrives = true);

// Step through [0, durationSec] with stepSizeSec, solving static force + 1D actuator
// equilibrium at every instant t_k and invoking onStepAccepted(t_k, stepIndex)
// after scattering converged pose, zero mechanical velocity/acceleration, and reactions.
MX_EXT_MOTION_EXPORT NativeQuasiStaticReport solveQuasiStaticNativeMotion(
    NativeMotionSystem& system,
    const QJsonObject& scenario,
    double durationSec,
    double stepSizeSec,
    const SolverCallbacks& callbacks,
    const std::function<void(double, int)>& onStepAccepted = {});

} // namespace MotionOcc
