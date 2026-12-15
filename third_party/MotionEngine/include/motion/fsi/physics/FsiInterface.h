#ifndef MOTION_FSI_INTERFACE_H
#define MOTION_FSI_INTERFACE_H

#include "motion/Config.h"
#include "motion/physics/System.h"
#include "motion/fsi/ApiFsi.h"
#include "motion/fsi/physics/MotionSystemFsi_impl.cuh"
#include "motion/fsi/physics/FsiGeneral.h"

namespace motion {

// Forward declarations
namespace fea {
class MotionNodeFEAxyzD;
class MotionMesh;
class MotionElementCableANCF;
class MotionElementShellANCF_3423;
}  // namespace fea

namespace fsi {

/// @addtogroup fsi_physics
/// @{

/// 基类 for processing the interface between Motion and FSI modules.
class MotionFsiInterface : public MotionFsiGeneral {
  public:
    /// Constructor of the FSI interface class.
    MotionFsiInterface(MotionSystemFsi_impl& fsi,
                   std::shared_ptr<SimParams> params);

    /// Destructor of the FSI interface class.
    ~MotionFsiInterface();

    /// Read the surface-integrated pressure and viscous forces form the fluid/granular dynamics system,
    /// and add these forces and torques as external forces to the MotionSystem rigid bodies.
    void Add_Rigid_ForceTorques_To_ChSystem();

    /// Copy rigid bodies' information from MotionSystem to FsiSystem, then to the GPU memory.
    void Copy_FsiBodies_ChSystem_to_FsiSystem(std::shared_ptr<FsiBodiesDataD> fsiBodiesD);

    /// Add forces and torques as external forces to the MotionSystem flexible bodies.
    void Add_Flex_Forces_To_ChSystem();

    /// Resize number of cable elements used in the flexible elements.
    void ResizeChronoCablesData(const std::vector<std::vector<int>>& CableElementsNodesSTDVector);

    /// Resize number of 壳单元s used in the flexible elements.
    void ResizeChronoShellsData(const std::vector<std::vector<int>>& ShellElementsNodesSTDVector);

    /// Copy flexible nodes' information from MotionSystem to FsiSystem, then to the GPU memory.
    void Copy_FsiNodes_ChSystem_to_FsiSystem(std::shared_ptr<FsiMeshDataD> FsiMeshD);

  private:
    MotionSystemFsi_impl& m_sysFSI;            ///< FSI system
    std::shared_ptr<SimParams> m_paramsH;  ///< simulation parameters
    bool m_verbose;                        ///< enable/disable m_verbose terminal output (default: true)

    std::shared_ptr<fea::MotionMesh> m_fsi_mesh;
    std::vector<std::shared_ptr<MotionBody>> m_fsi_bodies;             ///< bodies handled by the FSI system
    std::vector<std::shared_ptr<fea::MotionNodeFEAxyzD>> m_fsi_nodes;  ///< FEA nodes available in FSI system

    friend class MotionSystemFsi;
};

/// @} fsi_physics

}  // end namespace fsi
}  // end namespace motion

#endif
