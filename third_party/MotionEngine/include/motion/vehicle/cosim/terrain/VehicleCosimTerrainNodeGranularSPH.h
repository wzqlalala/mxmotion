#ifndef TESTRIG_TERRAIN_NODE_GRANULAR_SPH_H
#define TESTRIG_TERRAIN_NODE_GRANULAR_SPH_H

#include "motion/Config.h"
#include "motion/physics/SystemSMC.h"
#include "motion/fsi/SystemFsi.h"

#include "motion/vehicle/cosim/terrain/VehicleCosimTerrainNodeMotion.h"

#ifdef MOTION_OPENGL
    #include "motion/opengl/VisualSystemOpenGL.h"
#endif

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_motion
/// @{

/// Definition of the SPH continuum representation of granular terrain node (using Motion::FSI).
class MOTION_VEHICLE_API MotionVehicleCosimTerrainNodeGranularSPH : public MotionVehicleCosimTerrainNodeMotion {
  public:
    /// Create a Motion::FSI granular SPH terrain node. 
    /// No SPH parameters are set.
    MotionVehicleCosimTerrainNodeGranularSPH(double length, double width);

    /// Create a Motion::FSI granular SPH terrain node using parameters from the provided JSON specfile.
    /// See SetFromSpecfile.
    MotionVehicleCosimTerrainNodeGranularSPH(const std::string& specfile);

    ~MotionVehicleCosimTerrainNodeGranularSPH();

    virtual MotionSystem* GetSystem() override { return m_system; }

    /// Set full terrain specification from the provided JSON specfile.
    /// This function is equivalent to calling SetDimensions + SetGranularMaterial + SetPropertiesSPH.
    void SetFromSpecfile(const std::string& specfile);

    /// Specify the SPH terrain properties.
    void SetPropertiesSPH(const std::string& filename, double depth);

    /// Set properties of granular material.
    void SetGranularMaterial(double radius,  ///< particle radius (default: 0.01)
                             double density  ///< particle material density (default: 2000)
    );

    /// Initialize this Motion terrain node.
    /// Construct the terrain system and the proxy bodies, then finalize the underlying FSI system.
    virtual void OnInitialize(unsigned int num_objects) override;

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override final;

  private:
    MotionSystemSMC* m_system;          ///< containing system
    fsi::MotionSystemFsi* m_systemFSI;  ///< containing FSI system

#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL* m_vsys;  ///< OpenGL visualization system
#endif

    double m_depth;  ///< SPH soil depth

    double m_radius_g;  ///< radius of one particle of granular material
    double m_rho_g;     ///< particle material density

    virtual bool SupportsMeshInterface() const override { return true; }

    virtual void Construct() override;

    virtual void CreateMeshProxy(unsigned int i) override;
    virtual void UpdateMeshProxy(unsigned int i, MeshState& mesh_state) override;
    virtual void GetForceMeshProxy(unsigned int i, MeshContact& mesh_contact) override;
    void PrintMeshProxiesUpdateData(unsigned int i, const MeshState& mesh_state);

    virtual void CreateRigidProxy(unsigned int i) override;
    virtual void UpdateRigidProxy(unsigned int i, BodyState& rigid_state) override;
    virtual void GetForceRigidProxy(unsigned int i, TerrainForce& rigid_contact) override;

    virtual void OnOutputData(int frame) override;
    virtual void Render(double time) override;

    /// Advance simulation.
    /// This function is called after a synchronization to allow the node to advance
    /// its state by the specified time step.  A node is allowed to take as many internal
    /// integration steps as required, but no inter-node communication should occur.
    virtual void OnAdvance(double step_size) override;
};

/// @} vehicle_cosim_motion

}  // end namespace vehicle
}  // end namespace motion

#endif
