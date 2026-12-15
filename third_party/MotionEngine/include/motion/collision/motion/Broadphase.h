#pragma once

#include "motion/collision/CollisionModel.h"
#include "motion/collision/motion/CollisionData.h"

namespace motion {
namespace collision {

/// @addtogroup collision_mc
/// @{

/// Class for performing broad-phase 碰撞检测.
class MotionApi MotionBroadphase {
  public:
    /// Method for computing grid resolution
    enum class GridType {
        FIXED_RESOLUTION,  ///< user-specified number of bins in each direction
        FIXED_BIN_SIZE,    ///< user-specified grid bin dimension
        FIXED_DENSITY      ///< user-specified density of shapes per bin
    };

    MotionBroadphase();

    /// Perform broadphase 碰撞检测.
    /// Collision detection results are loaded in the shared data object (see MotionCollisionData).
    void Process();

  private:
    void OneLevelBroadphase();
    void DetermineBoundingBox();
    void OffsetAABB();
    void ComputeTopLevelResolution();
    void RigidBoundingBox();
    void FluidBoundingBox();

    std::shared_ptr<MotionCollisionData> cd_data;

    GridType grid_type;    ///< (input) method for setting grid resolution
    vec3 grid_resolution;  ///< (input) number of bins (used for GridType::FIXED_RESOLUTION)
    real3 bin_size;        ///< (input) desired bin dimensions (used for GridType::FIXED_BIN_SIZE)
    real grid_density;     ///< (input) collision grid density (used for GridType::FIXED_DENSITY)

    friend class MotionCollisionSystemMotion;
    friend class MotionCollisionSystemMotionMulticore;
};

/// @} collision_mc

}  // end namespace collision
}  // end namespace motion
