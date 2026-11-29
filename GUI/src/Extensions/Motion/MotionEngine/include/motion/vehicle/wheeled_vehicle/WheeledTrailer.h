#ifndef MOTION_WHEELED_TRAILER_H
#define MOTION_WHEELED_TRAILER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/wheeled_vehicle/Axle.h"
#include "motion/vehicle/wheeled_vehicle/Tire.h"
#include "motion/vehicle/chassis/ChassisConnectorHitchBase.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled
/// @{

/// 基类 for motion wheeled trailer systems.
/// This class provides the interface between the trailer system and other
/// systems (vehicle, tires, etc.).
/// The reference frame for a trailer follows the ISO standard: Z-axis up, X-axis
/// pointing forward, and Y-axis towards the left of the vehicle.

class MOTION_VEHICLE_API MotionWheeledTrailer {
  public:
    /// Destructor.
    virtual ~MotionWheeledTrailer() {}

    /// 获取 name identifier for this vehicle.
    const std::string& GetName() const { return m_name; }

    /// 设置 name identifier for this vehicle.
    void SetName(const std::string& name) { m_name = name; }

    /// 返回 number of axles for this trailer.
    virtual int GetNumberAxles() const = 0;

    /// 获取 name of the trailer system template.
    virtual std::string GetTemplateName() const { return "WheeledTrailer"; }

    /// Get the trailer 底盘 subsystem.
    std::shared_ptr<MotionChassisRear> GetChassis() const { return m_chassis; }

    /// 获取一个ll trailer axle subsystems.
    const motion::vehicle::MotionAxleList& GetAxles() const { return m_axles; }

    /// 获取 specified trailer axle subsystem.
    std::shared_ptr<motion::vehicle::MotionAxle> GetAxle(int id) const { return m_axles[id]; }

    /// Set visualization mode for the 底盘 subsystem.
    /// This function should be called only after trailer initialization.
    void SetChassisVisualizationType(VisualizationType vis);

    /// Set visualization type for the 悬架 subsystems.
    /// This function should be called only after trailer initialization.
    void SetSuspensionVisualizationType(VisualizationType vis);

    /// Set visualization type for the wheel subsystems.
    /// This function should be called only after trailer initialization.
    void SetWheelVisualizationType(VisualizationType vis);

    /// Set visualization type for the tire subsystems.
    /// This function should be called only after trailer and tire initialization.
    void SetTireVisualizationType(VisualizationType vis);

    /// Initialize this trailer relative to the specified front 底盘.
    /// This base class implementation only initializes the trailer 底盘 and connector subsystems.
    /// 派生类es must extend this function to initialize the axle subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> frontChassis);

    /// Initialize the given tire and attach it to the specified wheel.
    /// Optionally, specify tire visualization mode and tire-terrain collision detection method.
    /// This function should be called only after trailer initialization.
    void InitializeTire(
        std::shared_ptr<MotionTire> tire,
        std::shared_ptr<MotionWheel> wheel,
        VisualizationType tire_vis = VisualizationType::PRIMITIVES,
        MotionTire::CollisionType tire_coll = MotionTire::CollisionType::SINGLE_POINT);

    /// Update the state of this trailer at the current time.
    /// The trailer system is provided the current driver inputs and a reference to the terrain system.
    void Synchronize(double time,                        ///< [in] current time
                     const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                     const MotionTerrain& terrain            ///< [in] reference to the terrain system
    );

    /// Advance the state of this trailer by the specified time step.
    /// This function advances the states of all associated tires.
    void Advance(double step);

  protected:
    /// Construct a trailer system using the specified MotionSystem.
    MotionWheeledTrailer(const std::string& name,  ///< [in] trailer system name
                     MotionSystem* system          ///< [in] containing mechanical system
    );

    std::string m_name;  ///< trailer system name

    std::shared_ptr<MotionChassisRear> m_底盘;              ///< trailer 底盘
    std::shared_ptr<MotionChassisConnectorHitch> m_connector;  ///< connector to pulling vehicle
    motion::vehicle::MotionAxleList m_axles;                   ///< list of axle subsystems
};

/// @} vehicle_wheeled

}  // end namespace vehicle
}  // end namespace motion

#endif
