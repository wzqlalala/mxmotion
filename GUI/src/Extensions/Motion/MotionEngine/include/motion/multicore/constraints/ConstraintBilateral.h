#pragma once

#include "motion/multicore/DataManager.h"

namespace motion {

/// @addtogroup 多核_constraint
/// @{

/// Bilateral (joint) constraints.
class MOTION_MULTICORE_API MotionConstraintBilateral {
  public:
    MotionConstraintBilateral() {}
    ~MotionConstraintBilateral() {}

    void Setup(MotionMulticoreDataManager* data_container_) { data_manager = data_container_; }

    /// Compute the vector of corrections.
    void Build_b();
    /// Compute the diagonal compliance matrix.
    void Build_E();
    /// Compute the jacobian matrix, no allocation is performed here,
    /// GenerateSparsity should take care of that.
    void Build_D();

    //// Fill-in the non zero entries in the bilateral jacobian with ones.
    // This operation is sequential.
    void GenerateSparsity();

    MotionMulticoreDataManager* data_manager;  ///< Pointer to the system's data manager.
};

/// @} 多核_constraint

} // end namespace motion
