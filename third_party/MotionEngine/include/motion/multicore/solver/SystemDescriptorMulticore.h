#pragma once

#include "motion/solver/SystemDescriptor.h"

#include "motion/multicore/MulticoreDefines.h"
#include "motion/multicore/solver/IterativeSolverMulticore.h"
#include "motion/math/MulticoreMath.h"

namespace motion {

/// @addtogroup 多核_solver
/// @{

/// System descriptor for Motion::Multicore.
class MOTION_MULTICORE_API MotionSystemDescriptorMulticore : public MotionSystemDescriptor {
  public:
    MotionSystemDescriptorMulticore(MotionMulticoreDataManager* dc) {}
    ~MotionSystemDescriptorMulticore() {}
};

/// @} 多核_solver

} // end namespace motion
