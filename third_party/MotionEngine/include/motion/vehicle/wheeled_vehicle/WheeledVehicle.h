#ifndef MOTION_WHEELED_VEHICLE_H
#define MOTION_WHEELED_VEHICLE_H

#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/Terrain.h"
#include "motion/vehicle/wheeled_vehicle/Subchassis.h"
#include "motion/vehicle/wheeled_vehicle/Axle.h"
#include "motion/vehicle/wheeled_vehicle/AntirollBar.h"
#include "motion/vehicle/wheeled_vehicle/Brake.h"
#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"
#include "motion/vehicle/wheeled_vehicle/Tire.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled
/// @{

/// 基类 formotion 轮式车辆 systems.
/// This class provides the interface between the 车辆系统 and other
/// systems (tires, driver, etc.).
/// The reference frame for a vehicle follows the ISO standard: Z-axis up, X-axis
/// pointing forward, and Y-axis towards the left of the vehicle.
class MOTION_VEHICLE_API MotionWheeledVehicle : public MotionVehicle {
  public:
    /// Destructor.
    virtual ~MotionWheeledVehicle() {}

    /// Get the name of the 车辆系统 template.
    virtual std::string GetTemplateName() const override { return "WheeledVehicle"; }

    /// Get the 动力总成 attached to this vehicle.
    virtual std::shared_ptr<MotionPowertrain> GetPowertrain() const override { return m_powertrain; }

    /// 获取一个ll vehicle axle subsystems.
    const MotionAxleList& GetAxles() const { return m_axles; }

    /// 获取 specified vehicle axle subsystem.
    std::shared_ptr<MotionAxle> GetAxle(int id) const { return m_axles[id]; }

    /// Get the specified 悬架 subsystem.
    std::shared_ptr<MotionSuspension> GetSuspension(int id) const { return m_axles[id]->m_suspension; }

    /// 获取一个ll vehicle 转向 subsystems.
    const MotionSteeringList& GetSteerings() const { return m_steerings; }

    /// Get the specified 转向 subsystem.
    std::shared_ptr<MotionSteering> GetSteering(int id) const { return m_steerings[id]; }

    /// 获取 specified vehicle wheel, by specifying the axle, side, and wheel location.
    /// Axles are assumed to be indexed starting from the front of the vehicle. On each axle, wheels are assumed to be
    /// ordered from inner to outer wheels, first left then right: for a single-wheel axle the order is left wheel,
    /// right wheel; for a double-wheel axle, the order is inner left, inner right, outer left, outer right.
    std::shared_ptr<MotionWheel> GetWheel(int axle, VehicleSide side, WheelLocation location = SINGLE) const;

    /// 获取 specified vehicle tire, by specifying the axle, side, and wheel location.
    /// Axles are assumed to be indexed starting from the front of the vehicle. On each axle, wheels are assumed to be
    /// ordered from inner to outer wheels, first left then right: for a single-wheel axle the order is left wheel,
    /// right wheel; for a double-wheel axle, the order is inner left, inner right, outer left, outer right.
    std::shared_ptr<MotionTire> GetTire(int axle, VehicleSide side, WheelLocation location = SINGLE) const;

    /// Get the specified vehicle 制动器, by specifying the axle and side.
    /// Axles are assumed to be indexed starting from the front of the vehicle.
    std::shared_ptr<MotionBrake> GetBrake(int axle, VehicleSide side) const;

    /// 获取一个 handle to the vehicle's 传动系统 subsystem.
    std::shared_ptr<MotionDrivelineWV> GetDriveline() const { return m_driveline; }

    /// Get the sub底盘 system (if none present, returns an empty pointer).
    std::shared_ptr<MotionSubchassis> GetSubchassis(int id) const { return m_subchassis[id]; }

    /// 获取一个 handle to the vehicle's driveshaft body.
    virtual std::shared_ptr<MotionShaft> GetDriveshaft() const override { return m_driveline->GetDriveshaft(); }

    /// 返回 number of axles for this vehicle.
    virtual int GetNumberAxles() const = 0;

    /// 获取 global location of the specified spindle.
    const MotionVector<>& GetSpindlePos(int axle, VehicleSide side) const;

    /// 获取 orientation of the specified spindle.
    /// 返回一个 quaternion representing a rotation with respect to the global reference frame.
    MotionQuaternion<> GetSpindleRot(int axle, VehicleSide side) const;

    /// 获取 linear velocity of the specified spindle.
    /// 返回 linear velocity of the spindle center, expressed in the global reference frame.
    const MotionVector<>& GetSpindleLinVel(int axle, VehicleSide side) const;

    /// 获取 angular velocity of the specified spindle.
    /// 返回 angular velocity of the spindle frame, expressed in the global reference frame.
    MotionVector<> GetSpindleAngVel(int axle, VehicleSide side) const;

    /// 获取 angular speed of the specified spindle.
    /// This is the angular speed of the spindle shaft.
    double GetSpindleOmega(int axle, VehicleSide side) const;

    /// 返回 vehicle wheelbase.
    virtual double GetWheelbase() const  = 0;

    /// 返回 vehicle wheel track of the specified 悬架 subsystem.
    double GetWheeltrack(int id) const { return m_axles[id]->m_suspension->GetTrack(); }

    /// 返回 minimum turning radius.
    /// A concrete 轮式车辆 class should override the default value (20 m).
    virtual double GetMinTurningRadius() const { return 20; }

    /// 返回 maximum 转向 angle.
    /// This default implementation estimates the maximum 转向 angle based on a bicycle model
    /// and the vehicle minimum turning radius.
    virtual double GetMaxSteeringAngle() const;

    /// Set visualization mode for the sub-底盘 subsystems.
    void SetSubchassisVisualizationType(VisualizationType vis);

    /// Set visualization type for the 悬架 subsystems.
    /// This function should be called only after vehicle initialization.
    void SetSuspensionVisualizationType(VisualizationType vis);

    /// Set visualization type for the 转向 subsystems.
    /// This function should be called only after vehicle initialization.
    void SetSteeringVisualizationType(VisualizationType vis);

    /// Set visualization type for the wheel subsystems.
    /// This function should be called only after vehicle initialization.
    void SetWheelVisualizationType(VisualizationType vis);

    /// Set visualization type for the tire subsystems.
    /// This function should be called only after vehicle and tire initialization.
    void SetTireVisualizationType(VisualizationType vis);

    /// Enable/disable collision between the 底盘 and all other vehicle subsystems.
    /// This only controls collisions between the 底盘 and the tire systems.
    virtual void SetChassisVehicleCollide(bool state) override;

    /// Enable/disable output from the 悬架 subsystems.
    /// See also MotionVehicle::SetOuput.
    void SetSuspensionOutput(int id, bool state);

    /// Enable/disable output from the 转向 subsystems.
    /// See also MotionVehicle::SetOuput.
    void SetSteeringOutput(int id, bool state);

    /// Enable/disable output from the sub底盘 subsystems.
    /// See also MotionVehicle::SetOuput.
    void SetSubchassisOutput(int id, bool state);

    /// Enable/disable output from the anti-roll bar subsystems.
    /// See also MotionVehicle::SetOuput.
    void SetAntirollbarOutput(int id, bool state);

    /// Enable/disable output from the 传动系统 subsystem.
    /// See also MotionVehicle::SetOuput.
    void SetDrivelineOutput(bool state);

    /// Initialize the given tire and attach it to the specified wheel.
    /// Optionally, specify tire visualization mode and tire-terrain collision detection method.
    /// This function should be called only after vehicle initialization.
    void InitializeTire(std::shared_ptr<MotionTire> tire,
                        std::shared_ptr<MotionWheel> wheel,
                        VisualizationType tire_vis = VisualizationType::PRIMITIVES,
                        MotionTire::CollisionType tire_coll = MotionTire::CollisionType::SINGLE_POINT);

    /// Initialize the given 动力总成 system and associate it to this vehicle.
    /// The powertrain is initialized by connecting it to this vehicle's 底盘 and driveline shaft.
    void InitializePowertrain(std::shared_ptr<MotionPowertrain> powertrain);

    /// Calculate total vehicle mass.
    /// This function is called at the end of the vehicle initialization, but can also be called explicitly.
    virtual void InitializeInertiaProperties() override final;

    /// Update the state of this vehicle at the current time.
    /// The vehicle system is provided the current driver inputs (throttle between 0 and 1, 转向 between -1 and +1,
    /// braking between 0 and 1), and a reference to the terrain system.
    virtual void Synchronize(double time,                        ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             const MotionTerrain& terrain            ///< [in] reference to the terrain system
    );

    /// Advance the state of this vehicle by the specified time step.
    /// In addition to advancing the state of the multibody system (if the vehicle owns the underlying system), this
    /// function also advances the state of the associated 动力总成 and the states of all associated tires.
    virtual void Advance(double step) override final;

    /// Lock/unlock the differential on the specified axle.
    /// By convention, axles are counted front to back, starting with index 0.
    void LockAxleDifferential(int axle, bool lock);

    /// Lock/unlock the specified central differential.
    /// By convention, central differentials are counted from front to back, starting with index 0 for
    /// the central differential between the two front-most axles.
    void LockCentralDifferential(int which, bool lock);

    /// Enable/disable 制动器 locking.
    /// If supported by the concrete 制动器 type used on this vehicle, the 制动器s will be locked for large enough braking
    /// inputs. By default, 制动器s do not lock.
    void EnableBrakeLocking(bool lock);

    /// Engage/disengage parking 制动器.
    /// If engaged and supported by the concrete 制动器 type on this vehicle, this locks all vehicle 制动器s.
    void ApplyParkingBrake(bool lock);

    /// 返回 state of the parking 制动器 (true if enagaged, false otherwise).
    bool ParkingBrake() const { return m_parking_on; }

    /// Disconnect 传动系统.
    /// This function has no effect if called before vehicle initialization.
    void DisconnectDriveline();

    /// Log current constraint violations.
    virtual void LogConstraintViolations() override;

    /// Log the types (template names) of current vehicle subsystems.
    void LogSubsystemTypes();

    /// 返回一个 JSON string with information on all modeling components in the 车辆系统.
    /// These include bodies, shafts, joints, spring-damper elements, markers, etc.
    virtual std::string ExportComponentList() const override;

    /// Write a JSON-format file with information on all modeling components in the 车辆系统.
    /// These include bodies, shafts, joints, spring-damper elements, markers, etc.
    virtual void ExportComponentList(const std::string& filename) const override;

  protected:
    /// Construct a 车辆系统 with a default MotionSystem.
    MotionWheeledVehicle(const std::string& name,                               ///< [in] vehicle name
                     MotionContactMethod contact_method = MotionContactMethod::NSC  ///< [in] contact method
    );

    /// Construct a 车辆系统 using the specified MotionSystem.
    MotionWheeledVehicle(const std::string& name,  ///< [in] vehicle name
                     MotionSystem* system          ///< [in] containing mechanical system
    );

    /// Calculate current vehicle inertia properties.
    /// This function is called at the end of each vehicle state advance.
    virtual void UpdateInertiaProperties() override final;

    /// Output data for all modeling components in the 车辆系统.
    virtual void Output(int frame, MotionVehicleOutput& database) const override;

    MotionSub底盘List m_sub底盘;               ///< list of sub底盘 subsystems (typically empty)
    MotionAxleList m_axles;                          ///< list of axle subsystems
    MotionSteeringList m_转向s;                  ///< list of 转向 subsystems
    std::shared_ptr<MotionDrivelineWV> m_传动系统;  ///< 传动系统 subsystem
    std::shared_ptr<MotionPowertrain> m_动力总成;  ///< associated 动力总成 system
    bool m_parking_on;                           ///< indicates whether or not parking 制动器 is engaged
};

/// @} vehicle_wheeled

}  // end namespace vehicle
}  // end namespace motion

#endif
