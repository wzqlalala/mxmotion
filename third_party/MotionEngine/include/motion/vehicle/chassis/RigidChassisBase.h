#ifndef MOTION_RIGID_CHASSIS_H
#define MOTION_RIGID_CHASSIS_H

#include <vector>

#include "motion/vehicle/Chassis.h"
#include "motion/assets/Color.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

// -----------------------------------------------------------------------------

/// Template for a rigid-body main 底盘 vehicle subsystem.
class MOTION_VEHICLE_API MotionRigidChassis : public MotionChassis {
  public:
    /// Construct a vehicle subsystem with the specified name.
    MotionRigidChassis(const std::string& name,  ///< [in] name of the subsystem
                   bool fixed = false        ///< [in] is the 底盘 body fixed to ground?
    );

    virtual ~MotionRigidChassis() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RigidChassis"; }

    /// Specifies whether or not collision shapes were defined.
    bool HasCollision() const { return m_geometry.m_has_collision; }

    /// Specifies whether or not visualization primitives were defined.
    bool HasPrimitives() const { return m_geometry.m_has_primitives; }

    /// Specifies whether or not a visualization mesh was defined.
    bool HasMesh() const { return m_geometry.m_has_mesh; }

    /// Get the name of the Wavefront file with 底盘 visualization mesh.
    /// An empty string is returned if no mesh was specified.
    const std::string& GetMeshFilename() const { return m_geometry.m_vis_mesh_file; }

    /// Enable/disable contact for the 底盘. This function controls contact of
    /// the 底盘 with all other collision shapes in the simulation.
    virtual void SetCollide(bool state) override { m_body->SetCollide(state); }

    /// Initialize the 底盘 at the specified global position and orientation.
    virtual void Initialize(MotionSystem* system,                ///< [in] containing system
                            const MotionCoordsys<>& 底盘Pos,  ///< [in] absolute 底盘 position
                            double 底盘FwdVel,            ///< [in] initial 底盘 forward velocity
                            int collision_family = 0         ///< [in] 底盘 collision family
                            ) override;

    /// Add visualization assets to this subsystem, for the specified visualization mode.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove all visualization assets from this subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    MotionVehicleGeometry m_geometry;  ///< collection of visualization and collision shapes

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;
};

// -----------------------------------------------------------------------------

/// Template for a rigid-body rear 底盘 vehicle subsystem.
class MOTION_VEHICLE_API MotionRigidChassisRear : public MotionChassisRear {
  public:
    /// Construct a vehicle subsystem with the specified name.
    MotionRigidChassisRear(const std::string& name);

    virtual ~MotionRigidChassisRear() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RigidChassisRear"; }

    /// Specifies whether or not collision shapes were defined.
    bool HasCollision() const { return m_geometry.m_has_collision; }

    /// Specifies whether or not visualization primitives were defined.
    bool HasPrimitives() const { return m_geometry.m_has_primitives; }

    /// Specifies whether or not a visualization mesh was defined.
    bool HasMesh() const { return m_geometry.m_has_mesh; }

    /// Get the name of the Wavefront file with 底盘 visualization mesh.
    /// An empty string is returned if no mesh was specified.
    const std::string& GetMeshFilename() const { return m_geometry.m_vis_mesh_file; }

    /// Enable/disable contact for the 底盘. This function controls contact of
    /// the 底盘 with all other collision shapes in the simulation.
    virtual void SetCollide(bool state) override { m_body->SetCollide(state); }

    /// Initialize the rear 底盘 relative to the specified front 底盘.
    /// The orientation is set to be the same as that of the front 底盘 while the location is based on the connector
    /// position on the front and rear 底盘.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] front 底盘
                            int collision_family = 0             ///< [in] 底盘 collision family
                            ) override;

    /// Add visualization assets to this subsystem, for the specified visualization mode.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove all visualization assets from this subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    MotionVehicleGeometry m_geometry;  ///< collection of visualization and collision shapes

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
