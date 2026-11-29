#ifndef MOTION_IMPACT_NORMAL_LAW_H
#define MOTION_IMPACT_NORMAL_LAW_H

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace motion {

/// Legacy delegates normal force to the system's existing Hooke/Hertz selection.
/// Impact is an explicit, per-material power law with a cubic damping ramp.
enum class MotionSMCNormalForceLaw { Legacy = 0, Impact = 1 };

inline void ValidateImpactNormalLaw(double stiffness, double damping, double exponent, double full_depth) {
    if (!std::isfinite(stiffness) || stiffness < 0.0 || !std::isfinite(damping) || damping < 0.0 ||
        !std::isfinite(exponent) || exponent <= 0.0 || !std::isfinite(full_depth) || full_depth <= 0.0)
        throw std::invalid_argument("IMPACT requires finite K>=0, C>=0, exponent>0 and damping full depth>0");
}

/// Evaluate max(0, K*delta^exponent - C*step3(delta/full_depth)*normal_speed).
/// Positive normal_speed means separation. K has units force/length^exponent;
/// C has units force*time/length and is not multiplied by effective mass.
/// full_depth controls only the damping ramp; it is neither a zero-force
/// deadband nor a cap on penetration or elastic force. All units must agree.
inline double EvaluateImpactNormalForce(double stiffness,
                                       double damping,
                                       double exponent,
                                       double full_depth,
                                       double delta,
                                       double normal_speed) {
    ValidateImpactNormalLaw(stiffness, damping, exponent, full_depth);
    if (!std::isfinite(delta) || !std::isfinite(normal_speed))
        throw std::invalid_argument("IMPACT requires finite penetration and normal speed");
    if (delta <= 0.0)
        return 0.0;
    const double x = std::min(1.0, delta / full_depth);
    const double ramp = x * x * (3.0 - 2.0 * x);
    return std::max(0.0, stiffness * std::pow(delta, exponent) - damping * ramp * normal_speed);
}

}  // namespace motion

#endif
