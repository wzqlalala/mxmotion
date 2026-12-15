#ifndef MOTION_WHEEL_H
#define MOTION_WHEEL_H

#include "motion/assets/CylinderShape.h"
#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Part.h"

namespace motion {
namespace vehicle {

// Forward declaration
class MotionTire;

/// @addtogroup vehicle_wheeled_wheel
/// @{

/// 基类 for a vehicle wheel subsystem.
/// A wheel subsystem does not own a body. Instead, when attached to a 悬架
/// subsystem, the wheel's mass properties are used to update those of the
/// spindle body owned by the 悬架.
/// A concrete wheel subsystem can optionally carry its own visualization assets
/// (which are associated with the 悬架's spindle body).
class MOTION_VEHICLE_API MotionWheel : public MotionPart {
  public:
    virtual ~MotionWheel() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "Wheel"; }

    /// 获取 wheel radius (for visualization only).
    virtual double GetRadius() const { return 0; }

    /// 获取 wheel width (for visualization only).
    virtual double GetWidth() const { return 0; }

    /// Initialize this wheel subsystem by associating it to an existing spindle of a 悬架 subsystem.
    /// The optional 'offset' argument allows models with double wheels(tires). The default value offset=0 corresponds
    /// to an axle with a single tire. A positive offset corresponds to an "outer" wheel, while a negative offset
    /// corresponds to an "inner" wheel. The wheel mass and inertia are used to increment those of the associated
    /// spindle body.
    virtual void Initialize(std::shared_ptr<MotionBody> spindle,  ///< associated 悬架 spindle body
                            VehicleSide side,                 ///< wheel mounted on left/right side
                            double offset = 0                 ///< offset from associated spindle center
    );

    /// Synchronize the wheel subsystem. 
    /// This queries the forces from the attached tire and passes it to the associated 悬架.
    void Synchronize();

    /// 获取 tire attached to this wheel.
    std::shared_ptr<MotionTire> GetTire() const { return m_tire; }

    /// Associate the given tire with this wheel.
    void SetTire(std::shared_ptr<MotionTire> tire) { m_tire = tire; }

    /// 获取 associated spindle body.
    std::shared_ptr<MotionBody> GetSpindle() const { return m_spindle; }

    /// 获取 vehicle side on which this wheel is mounted.
    VehicleSide GetSide() const { return m_side; }

    /// Get wheel position (expressed in absolute frame).
    MotionVector<> GetPos() const;

    /// 获取 current state for this wheel.
    /// This includes the location, orientation, linear and angular velocities,
    /// all expressed in the global reference frame, as well as the wheel angular
    /// speed about its rotation axis.
    WheelState GetState() const;

    /// Add visualization assets for the wheel subsystem.
    /// This default implementation uses primitives.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the wheel subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// 获取 name of the Wavefront file with wheel visualization mesh.
    /// An empty string is returned if no mesh was specified.
    const std::string& GetMeshFilename() const { return m_vis_mesh_file; }

  protected:
    /// Construct a wheel subsystem with given name.
    MotionWheel(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    virtual double GetWheelMass() const = 0;
    virtual const MotionVector<>& GetWheelInertia() const = 0;

    std::shared_ptr<MotionBody> m_spindle;             ///< associated 悬架 spindle body
    std::shared_ptr<MotionTire> m_tire;                ///< attached tire subsystem
    VehicleSide m_side;                            ///< wheel mounted on left/right side
    double m_offset;                               ///< offset from spindle center

    std::string m_vis_mesh_file;                           ///< visualization mesh file (may be empty)
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;  ///< visualization mesh asset
    std::shared_ptr<MotionCylinderShape> m_cyl_shape;          ///< visualization cylinder asset

    friend class MotionTire;
    friend class MotionWheeledVehicle;
    friend class MotionTireTestRig;
};

/// Vector of handles to wheel subsystems.
typedef std::vector<std::shared_ptr<MotionWheel> > MotionWheelList;

/// @} vehicle_wheeled_wheel

}  // end namespace vehicle
}  // end namespace motion

#endif
