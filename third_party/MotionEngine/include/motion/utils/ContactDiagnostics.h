#ifndef MOTION_CONTACT_DIAGNOSTICS_H
#define MOTION_CONTACT_DIAGNOSTICS_H

#include "motion/core/ApiCE.h"

namespace motion {
class MotionSystem;
namespace utils {

/// Optional, read-only snapshot of the current configured contact model.
/// The dynamics entry point calls this after the first collision pass and
/// before advancing the first step, including callers which bypass InitSolver.
/// MOTION_CONTACT_DIAGNOSTICS must name a new absolute directory whose parent
/// exists. Disabled by default. Existing directories are never overwritten.
/// Writes actual body/shape/material settings, contact container inputs and
/// double-precision local OBJ files. Does not register callbacks, run collision
/// detection, change state, or inspect unrelated environment variables.
/// Returns true only when snapshot.json was completely written. Errors are
/// reported to stderr and do not interrupt simulation.
MotionApi bool WriteContactDiagnosticsIfRequested(MotionSystem& system) noexcept;

}  // namespace utils
}  // namespace motion
#endif
