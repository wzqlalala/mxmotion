#ifndef MOTION_RIGIDTIRE_H
#define MOTION_RIGIDTIRE_H

#include <vector>

#include "motion/physics/Body.h"
#include "motion/physics/MaterialSurfaceNSC.h"
#include "motion/physics/MaterialSurfaceSMC.h"
#include "motion/geometry/TriangleMeshConnected.h"
#include "motion/assets/CylinderShape.h"

#include "motion/vehicle/wheeled_vehicle/Tire.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Rigid 轮胎模型.
/// This tire is modeled as a rigid cylinder.  Requires a terrain system that
/// supports rigid contact with friction.
class MOTION_VEHICLE_API MotionRigidTire : public MotionTire {
  public:
    MotionRigidTire(const std::string& name  ///< [in] name of this tire system
                );

    virtual ~MotionRigidTire();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RigidTire"; }

    /// Set Wavefront OBJ file for contact mesh.
    void SetMeshFilename(const std::string& mesh_file,   ///< [in] name of Wavefront file
                         double sweep_sphere_radius = 0  ///< [in] radius of sweeping sphere
                         );

    /// Check whether or not this tire uses a contact mesh.
    bool UseContactMesh() const { return m_use_contact_mesh; }

    /// Report the tire force and moment.
    /// This generalized force encapsulates the tire-terrain forces (i.e. the resultant
    /// of all contact forces acting on the tire). The force and moment are expressed
    /// in global frame, as applied to the center of the associated wheel.
    virtual TerrainForce ReportTireForce(MotionTerrain* terrain) const override;

    /// 获取 tire contact material.
    /// Note that this is not set until after tire initialization.
    std::shared_ptr<MotionMaterialSurface> GetContactMaterial() const { return m_material; }

    /// Add visualization assets for the rigid tire subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the rigid tire subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// 获取 contact mesh.
    std::shared_ptr<geometry::MotionTriangleMeshConnected> GetContactMesh() const;

    /// 获取 current state of the collision mesh.
    /// Mesh vertex positions and velocities are returned in the absolute frame.
    void GetMeshVertexStates(std::vector<MotionVector<>>& pos,  ///< mesh vertex positions (expressed in absolute frame)
                             std::vector<MotionVector<>>& vel   ///< mesh vertex velocities (expressed in absolute frame)
    ) const;

  protected:
    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) = 0;

    std::shared_ptr<MotionMaterialSurface> m_material;  ///< contact material;

    /// 返回 tire mass.
    virtual double GetTireMass() const = 0;

    /// 返回 tire moments of inertia (in the tire centroidal frame).
    virtual MotionVector<> GetTireInertia() const = 0;

    virtual void InitializeInertiaProperties() override final;
    virtual void UpdateInertiaProperties() override final;

    virtual double GetAddedMass() const override final;
    virtual MotionVector<> GetAddedInertia() const override final;

    /// 获取 tire force and moment.
    /// A MotionRigidTire always returns zero force and moment since tire
    /// forces are automatically applied to the associated wheel through Motion's
    /// frictional contact system.
    virtual TerrainForce GetTireForce() const override final;

    /// Initialize this tire by associating it to the specified wheel.
    virtual void Initialize(std::shared_ptr<MotionWheel> wheel) override;

    bool m_use_contact_mesh;         ///< flag indicating use of a contact mesh
    std::string m_contact_meshFile;  ///< name of the OBJ file for contact mesh
    double m_sweep_sphere_radius;    ///< radius of sweeping sphere for mesh contact

    std::shared_ptr<geometry::MotionTriangleMeshConnected> m_trimesh;  ///< contact mesh

    std::shared_ptr<MotionCylinderShape> m_cyl_shape;  ///< visualization cylinder asset
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
