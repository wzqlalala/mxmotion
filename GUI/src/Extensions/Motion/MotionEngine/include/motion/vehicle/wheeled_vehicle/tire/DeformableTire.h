#ifndef MOTION_DEFORMABLETIRE_H
#define MOTION_DEFORMABLETIRE_H

#include "motion/physics/Body.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/SystemSMC.h"
#include "motion/physics/LinkMate.h"

#include "motion/fea/ContactSurfaceMesh.h"
#include "motion/fea/ContactSurfaceNodeCloud.h"
#include "motion/fea/LinkDirFrame.h"
#include "motion/fea/LinkPointFrame.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAbase.h"
#include "motion/assets/VisualShapeFEA.h"

#include "motion/vehicle/wheeled_vehicle/Tire.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// 基类 for a deformable 轮胎模型.
class MOTION_VEHICLE_API MotionDeformableTire : public MotionTire {
  public:
    /// Type of the mesh contact surface.
    enum class ContactSurfaceType { NODE_CLOUD, TRIANGLE_MESH };

    /// Construct a deformable tire with the specified name.
    MotionDeformableTire(const std::string& name);

    virtual ~MotionDeformableTire();

    /// 返回 tire mass.
    virtual double GetTireMass() const override final;

    /// 返回 tire moments of inertia (in the tire centroidal frame).
    virtual MotionVector<> GetTireInertia() const override final;

    /// 设置 type of contact surface.
    void SetContactSurfaceType(ContactSurfaceType type) { m_contact_type = type; }
    ContactSurfaceType GetContactSurfaceType() const { return m_contact_type; }

    /// Set radius of contact nodes.
    /// This value is relevant only for NODE_CLOUD contact surface type.
    void SetContactNodeRadius(double radius) { m_contact_node_radius = radius; }
    double GetContactNodeRadius() const { return m_contact_node_radius; }

    /// Set thickness of contact faces (radius of swept sphere).
    /// This value is relevant only for TRIANGLE_MESH contact surface type.
    void SetContactFaceThickness(double thickness) { m_contact_face_thickness = thickness; }
    double GetContactFaceThickness() const { return m_contact_face_thickness; }

    /// 获取 tire contact material.
    /// Note that this is not set until after tire initialization.
    std::shared_ptr<MotionMaterialSurfaceSMC> GetContactMaterial() const { return m_contact_mat; }

    /// Enable/disable tire pressure (default: true).
    void EnablePressure(bool val) { m_pressure_enabled = val; }
    bool IsPressureEnabled() const { return m_pressure_enabled; }

    /// Enable/disable tire contact (default: true).
    void EnableContact(bool val) { m_contact_enabled = val; }
    bool IsContactEnabled() const { return m_contact_enabled; }

    /// Enable/disable tire-rim connection (default: true).
    void EnableRimConnection(bool val) { m_connection_enabled = val; }
    bool IsRimConnectionEnabled() const { return m_connection_enabled; }

    /// 获取一个 handle to the mesh visualization.
    MotionVisualShapeFEA* GetMeshVisualization() const { return m_visualization.get(); }

    /// 获取 underlying FEA mesh.
    std::shared_ptr<fea::MotionMesh> GetMesh() const { return m_mesh; }

    /// 获取 mesh contact surface.
    /// If contact is not enabled, an empty shared pointer is returned.
    std::shared_ptr<fea::MotionContactSurface> GetContactSurface() const;

    /// 获取 load container associated with this tire.
    std::shared_ptr<MotionLoadContainer> GetLoadContainer() const { return m_load_container; }

    /// 设置 tire pressure.
    void SetPressure(double pressure) {
        assert(m_pressure > 0);
        m_pressure = pressure;
    }

    /// 获取 rim radius (inner tire radius).
    virtual double GetRimRadius() const = 0;

    /// Report the tire force and moment.
    /// This generalized force encapsulates the tire-terrain forces, as well as the weight
    /// of the tire itself and is calculated as the resultant of all reaction forces and
    /// torques in the tire-wheel connections, as applied at the wheel body center of mass.
    /// The force and moment are expressed in the global frame.
    virtual TerrainForce ReportTireForce(MotionTerrain* terrain) const override;

    /// Add visualization assets for the rigid tire subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override final;

    /// Remove visualization assets for the rigid tire subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    /// 返回 default tire pressure.
    virtual double GetDefaultPressure() const = 0;

    /// Return list of nodes connected to the rim.
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetConnectedNodes() const = 0;

    /// Create the FEA nodes and elements.
    /// The wheel rotational axis is assumed to be the Y axis.
    virtual void CreateMesh(const MotionFrameMoving<>& wheel_frame,  ///< [in] frame of associated wheel
                            VehicleSide side                     ///< [in] left/right vehicle side
                            ) = 0;

    /// Create the MotionLoad for applying pressure to the tire.
    /// A derived class must create a load and add it to the underlying load container.
    virtual void CreatePressureLoad() = 0;

    /// Create the contact surface for the tire mesh.
    /// A derived class must create a contact surface and add it to the underlying mesh.
    virtual void CreateContactSurface() = 0;

    /// Create the tire-rim connections.
    /// A derived class must create the various constraints between the tire and the
    /// provided wheel body and add them to the underlying system.
    virtual void CreateRimConnections(std::shared_ptr<MotionBody> wheel  ///< [in] associated wheel body
                                      ) = 0;

    /// Create the SMC contact material.
    virtual void CreateContactMaterial() = 0;

    std::shared_ptr<fea::MotionMesh> m_mesh;                                ///< tire mesh
    std::shared_ptr<MotionLoadContainer> m_load_container;                  ///< load container (for pressure load)
    std::vector<std::shared_ptr<fea::MotionLinkPointFrame>> m_connections;  ///< tire-wheel point connections
    std::vector<std::shared_ptr<fea::MotionLinkDirFrame>> m_connectionsD;   ///< tire-wheel direction connections
    std::vector<std::shared_ptr<MotionLinkMateFix>> m_connectionsF;         ///< tire-wheel fix connection (point+rotation)

    bool m_connection_enabled;  ///< enable tire connections to rim
    bool m_pressure_enabled;    ///< enable internal tire pressure
    bool m_contact_enabled;     ///< enable tire-terrain contact

    double m_pressure;  ///< internal tire pressure

    ContactSurfaceType m_contact_type;  ///< type of contact surface model (node cloud or mesh)
    double m_contact_node_radius;       ///< node radius (for node cloud contact surface)
    double m_contact_face_thickness;    ///< face thickness (for mesh contact surface)

    std::shared_ptr<MotionMaterialSurfaceSMC> m_contact_mat;  ///< tire contact material
    std::shared_ptr<MotionVisualShapeFEA> m_visualization;    ///< tire mesh visualization

    // The mass properties of a deformable tire are implicitly included through the FEA mesh.
    // No mass and inertia are added to the associated spindle body.
    virtual double GetAddedMass() const override final { return 0; }
    virtual MotionVector<> GetAddedInertia() const override final { return MotionVector<>(0, 0, 0); }

     /// 返回 tire mass.
    virtual void InitializeInertiaProperties() override final;

    /// 返回 tire moments of inertia (in the tire centroidal frame).
    virtual void UpdateInertiaProperties() override final;

    /// Initialize this tire by associating it to the specified wheel.
    virtual void Initialize(std::shared_ptr<MotionWheel> wheel) override;

    /// 获取 tire force and moment.
    /// A MotionDeformableTire always returns zero forces and moments since tire forces
    /// are implicitly applied to the associated wheel through the tire-wheel connections.
    virtual TerrainForce GetTireForce() const override final;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
