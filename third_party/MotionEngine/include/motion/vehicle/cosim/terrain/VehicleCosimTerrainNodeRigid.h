#ifndef MOTION_VEHCOSIM_TERRAIN_NODE_RIGID_H
#define MOTION_VEHCOSIM_TERRAIN_NODE_RIGID_H

#include "motion/Config.h"
#include "motion/multicore/physics/SystemMulticore.h"

#include "motion/vehicle/cosim/terrain/VehicleCosimTerrainNodeMotion.h"

#ifdef MOTION_OPENGL
    #include "motion/opengl/VisualSystemOpenGL.h"
#endif

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_motion
/// @{

/// Definition of the rigid terrain node (using Motion::Multicore).
class MOTION_VEHICLE_API MotionVehicleCosimTerrainNodeRigid : public MotionVehicleCosimTerrainNodeMotion {
  public:
    /// Create a rigid terrain node using the specified contact method (SMC or NSC).
    MotionVehicleCosimTerrainNodeRigid(double length, double width, MotionContactMethod method);

    /// Create a rigid terrain node using the specified contact method (SMC or NSC) and set parameters from the provided
    /// JSON specfile.
    MotionVehicleCosimTerrainNodeRigid(MotionContactMethod method, const std::string& specfile);

    ~MotionVehicleCosimTerrainNodeRigid();

    virtual MotionSystem* GetSystem() override { return m_system; }

    /// Set full terrain specification from JSON specfile.
    void SetFromSpecfile(const std::string& specfile);

    /// 设置 material properties for terrain.
    /// The type of material must be consistent with the contact method (SMC or NSC)
    /// specified at construction. These parameters characterize the material for the container and
    /// (if applicable) the granular material.  Object contact material is received from the rig node.
    void SetMaterialSurface(const std::shared_ptr<MotionMaterialSurface>& mat);

    /// Specify whether contact coefficients are based on material properties (default: true).
    /// Note that this setting is only relevant when using the SMC method.
    void UseMaterialProperties(bool flag);

    /// 设置 normal contact force model (default: Hertz)
    /// Note that this setting is only relevant when using the SMC method.
    void SetContactForceModel(MotionSystemSMC::ContactForceModel model);

    /// Set proxy contact radius (default: 0.01).
    /// When using a rigid object mesh, this is a "thickness" for the collision mesh (a non-zero value can improve
    /// robustness of the collision detection algorithm).  When using a flexible object, this is the radius of the proxy
    /// spheres attached to each FEA mesh node.
    void SetProxyContactRadius(double radius) { m_radius_p = radius; }

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override final;

  private:
    MotionSystemMulticore* m_system;  ///< containing system
    double m_radius_p;            ///< radius for a proxy body

#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL* m_vsys;  ///< OpenGL visualization system
#endif

    virtual bool SupportsMeshInterface() const override { return true; }

    virtual void Construct() override;

    /// Return current total number of contacts.
    virtual int GetNumContacts() const override { return m_system->GetNcontacts(); }

    virtual void CreateMeshProxy(unsigned int i) override;
    virtual void UpdateMeshProxy(unsigned int i, MeshState& mesh_state) override;
    virtual void GetForceMeshProxy(unsigned int i, MeshContact& mesh_contact) override;
    void PrintMeshProxiesUpdateData(unsigned int i, const MeshState& mesh_state);

    virtual void CreateRigidProxy(unsigned int i) override;
    virtual void UpdateRigidProxy(unsigned int i, BodyState& rigid_state) override;
    virtual void GetForceRigidProxy(unsigned int i, TerrainForce& rigid_contact) override;

    virtual void OnAdvance(double step_size) override;
    virtual void Render(double time) override;
};

/// @} vehicle_cosim_motion

}  // end namespace vehicle
}  // end namespace motion

#endif
