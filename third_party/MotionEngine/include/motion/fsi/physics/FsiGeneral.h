#ifndef MOTION_FSI_GENERAL_H
#define MOTION_FSI_GENERAL_H

#include <memory>
#include "motion/fsi/ApiFsi.h"
#include "motion/fsi/physics/Params.h"

namespace motion {
namespace fsi {

/// @addtogroup fsi_physics
/// @{

/**
 * @brief Number of rigid and flexible solid bodies, fluid SPH particles, solid SPH particles, boundary SPH particles
 * @details
 * 		This structure holds the number of SPH particles and rigid/flexible bodies. Note that the order of makers in
 * 		the memory is as follows: i) fluid particles (type = -1), ii) particles attached to fixed objects (boundary
 * 		particles with type = 0), iii) particles attached to rigid bodies (type = 1), and iv) particles attached to
 *    flexible bodies (type = 2).
 */
struct MotionCounters {
    size_t numRigidBodies;      ///< Number of rigid bodies
    size_t numFlexNodes;        ///< Number of Nodes in a flexible mesh; each FE is made up of nodes
    size_t numFlexBodies1D;     ///< Number of 1D-Flexible bodies; each FE is one body
    size_t numFlexBodies2D;     ///< Number of 2D-Flexible bodies; each FE is one body
    size_t numGhostMarkers;     ///< Number of Ghost SPH particles that comes into play with Variable Resolution methods
    size_t numHelperMarkers;    ///< Number of helper SPH particles that is used for merging particles
    size_t numFluidMarkers;     ///< Number of fluid SPH particles
    size_t numBoundaryMarkers;  ///< Number of BCE markers on boundaries
    size_t numRigidMarkers;     ///< Number of BCE markers on rigid bodies
    size_t numFlexMarkers;      ///< Number of BCE markers on flexible bodies
    size_t numAllMarkers;       ///< Total number of particles in the simulation
    size_t startRigidMarkers;   ///< Index of the first BCE marker that covers the first rigid body.
    size_t startFlexMarkers;    ///< Index of the first BCE marker that covers the first flexible body.
};

/// 类： FSI properties and functions.
class MotionFsiGeneral {
  public:
    MotionFsiGeneral();

    /// Constructor for the MotionFsiGeneral class.
    MotionFsiGeneral(std::shared_ptr<SimParams> hostParams,      ///< Simulation parameters on host
                 std::shared_ptr<MotionCounters> hostNumObjects  ///< Counters of objects and markers
    );

    /// Destructor of the MotionFsiGeneral class.
    virtual ~MotionFsiGeneral() {}

    /// Compute number of blocks and threads for calculation on GPU.
    /// This function calculates the number of blocks and threads for a given number of elements based on the blockSize
    void computeGridSize(uint n,           ///< Total num elements
                         uint blockSize,   ///< BlockSize Number of threads per block
                         uint& numBlocks,  ///< numBlocks (output)
                         uint& numThreads  ///< numThreads (output)
    );

  protected:
    /// 返回一个/b or a/b + 1
    uint iDivUp(uint a, uint b);

  private:
    std::shared_ptr<SimParams> paramsH;       ///< Simulation parameters on host.
    std::shared_ptr<MotionCounters> numObjectsH;  ///< NUmber of objects on host.
};

/// @} fsi_physics

}  // end namespace fsi
}  // end namespace motion

#endif
