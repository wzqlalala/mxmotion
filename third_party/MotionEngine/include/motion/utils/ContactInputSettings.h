#ifndef MOTION_CONTACT_INPUT_SETTINGS_H
#define MOTION_CONTACT_INPUT_SETTINGS_H

#include <cmath>
#include <stdexcept>
#include "motion/physics/ImpactNormalLaw.h"
#include "motion/physics/System.h"

namespace motion {
namespace utils {

/// Map a GUI enable switch to explicit material coefficients before Parse.
/// has_friction means "coefficient supplied", not "friction enabled".
/// Changing the source container after Parse does not update existing shapes.
inline void ApplyContactFrictionSettings(adams_contact_struct& input,bool enabled,
                                          double static_coefficient=0,double kinetic_coefficient=0) {
    if(enabled&&(!std::isfinite(static_coefficient)||static_coefficient<0||
                  !std::isfinite(kinetic_coefficient)||kinetic_coefficient<0))
        throw std::invalid_argument("Contact friction coefficients must be finite and nonnegative");
    input.static_friction=enabled?static_coefficient:0;
    input.friction=enabled?kinetic_coefficient:0;
    input.has_friction=true;
    input.has_static_friction=true;
}

/// Configure the explicit IMPACT law in the caller's already-converted engine
/// units. No additional unit conversion occurs here. full_damping_depth maps
/// NX/Adams' damping ramp depth; it must not become a zero-force deadband.
/// The system's legacy force-model/material settings for other contacts stay
/// under the caller's control. Call this before constructing/parsing contacts.
inline void ApplyImpactContactSettings(adams_contact_struct& input,double stiffness_internal,
                                         double damping_internal,double exponent,double full_damping_depth) {
    ValidateImpactNormalLaw(stiffness_internal,damping_internal,exponent,full_damping_depth);
    input.stiffness=stiffness_internal;
    input.damping=damping_internal;
    input.has_stiffness=true;
    input.has_damping=true;
    input.exponent=exponent;
    input.max_penetration_depth=full_damping_depth;
    input.penetration_deadband=0;
    input.use_impact_law=true;
}

}  // namespace utils
}  // namespace motion
#endif
