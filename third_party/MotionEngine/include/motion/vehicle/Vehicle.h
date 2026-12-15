#ifndef MOTION_VEHICLE_H
#define MOTION_VEHICLE_H

#include <numeric>

#include "motion/core/RealtimeStep.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleOutput.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/Powertrain.h"

namespace motion {
namespace vehicle {

// Forward reference
class MotionVehicleVisualSystem;

/// @addtogroup vehicle
/// @{

/// 基类 formotion 车辆系统s.
/// The reference frame for a vehicle follows the ISO standard: Z-axis up, X-axis
/// pointing forward, and Y-axis towards the left of the vehicle.
class MOTION_VEHICLE_API MotionVehicle {
  public:
    /// Destructor.
    virtual ~MotionVehicle();

    /// 获取 name identifier for this vehicle.
    const std::string& GetName() const { return m_name; }

    /// 设置 name identifier for this vehicle.
    void SetName(const std::string& name) { m_name = name; }

    /// Get the name of the 车辆系统 template.
    virtual std::string GetTemplateName() const = 0;

    /// 获取一个 pointer to the Motion MotionSystem.
    MotionSystem* GetSystem() { return m_system; }

    /// 获取 current simulation time of the underlying MotionSystem.
    double GetMotionTime() const { return m_system->GetMotionTime(); }

    /// 获取一个 handle to the vehicle's main 底盘 subsystem.
    std::shared_ptr<MotionChassis> GetChassis() const { return m_chassis; }

    /// Get the specified specified rear 底盘 subsystem.
    std::shared_ptr<MotionChassisRear> GetChassisRear(int id) const { return m_chassis_rear[id]; }

    /// 获取一个 handle to the specified 底盘 connector.
    std::shared_ptr<MotionChassisConnector> GetChassisConnector(int id) const { return m_chassis_connectors[id]; }

    /// 获取一个 handle to the vehicle's 底盘 body.
    std::shared_ptr<MotionBodyAuxRef> GetChassisBody() const { return m_chassis->GetBody(); }

    /// 获取一个 handle to the specified rear 底盘 body.
    std::shared_ptr<MotionBodyAuxRef> GetChassisRearBody(int id) const { return m_chassis_rear[id]->GetBody(); }

    /// Get the 动力总成 attached to this vehicle.
    virtual std::shared_ptr<MotionPowertrain> GetPowertrain() const { return nullptr; }

    /// 获取 vehicle total mass.
    /// This includes the mass of the 底盘 and all vehicle subsystems.
    double GetMass() const { return m_mass; }

    /// 获取 current vehicle COM frame (relative to and expressed in the vehicle reference frame).
    /// This is a frame aligned with the vehicle reference frame and origin at the current vehicle COM.
    const MotionFrame<>& GetCOMFrame() const { return m_com; }

    /// 获取 current vehicle inertia (relative to the vehicle COM frame).
    const MotionMatrix33<>& GetInertia() const { return m_inertia; }

    /// 获取 current vehicle transform relative to the global frame.
    /// This is the same as the global transform of the main 底盘.
    const MotionFrame<>& GetTransform() const { return m_chassis->GetTransform(); }

    /// 获取 vehicle global location.
    /// This is the global location of the main 底盘 reference frame origin.
    const MotionVector<>& GetPos() const { return m_chassis->GetPos(); }

    /// 获取 vehicle orientation.
    /// This is the main 底盘 orientation, returned as a quaternion representing a rotation with respect to the
    /// global reference frame.
    MotionQuaternion<> GetRot() const { return m_chassis->GetRot(); }

    /// 获取 vehicle speed.
    /// 返回 speed measured at the origin of the main 底盘 reference frame.
    double GetSpeed() const { return m_chassis->GetSpeed(); }

    /// 获取 global position of the specified point.
    /// The point is assumed to be given relative to the main 底盘 reference frame.
    /// The returned location is expressed in the global reference frame.
    MotionVector<> GetPointLocation(const MotionVector<>& locpos) const { return m_chassis->GetPointLocation(locpos); }

    /// 获取 global velocity of the specified point.
    /// The point is assumed to be given relative to the main 底盘 reference frame.
    /// The returned velocity is expressed in the global reference frame.
    MotionVector<> GetPointVelocity(const MotionVector<>& locpos) const { return m_chassis->GetPointVelocity(locpos); }

    /// 获取 acceleration at the specified point.
    /// The point is assumed to be given relative to the main 底盘 reference frame.
    /// The returned acceleration is expressed in the 底盘 reference frame.
    MotionVector<> GetPointAcceleration(const MotionVector<>& locpos) const { return m_chassis->GetPointAcceleration(locpos); }

    /// 获取一个 handle to the vehicle's driveshaft body.
    virtual std::shared_ptr<MotionShaft> GetDriveshaft() const = 0;

    /// 获取 global location of the driver.
    MotionVector<> GetDriverPos() const { return m_chassis->GetDriverPos(); }

    /// Enable/disable soft real-time (default: false).
    /// If enabled, a spinning timer is used to maintain simulation time in sync with real time (if simulation is faster).
    void EnableRealtime(bool val) { m_realtime_force = val; }

    /// Get current estimated RTF (real time factor).
    /// Note that the "true" RTF is returned, even if soft real-time is enforced.
    double GetRTF() const { return m_RTF; }

    /// Change the default collision detection system.
    /// Note that this function should be called *before* initialization of the 车辆系统 in order to create
    /// consistent collision models.
    void SetCollisionSystemType(collision::MotionCollisionSystemType collsys_type);

    /// Enable output for this 车辆系统.
    void SetOutput(MotionVehicleOutput::Type type,   ///< [int] type of output DB
                   const std::string& out_dir,   ///< [in] output directory name
                   const std::string& out_name,  ///< [in] rootname of output file
                   double output_step            ///< [in] interval between output times
    );

    /// Initialize this vehicle at the specified global location and orientation.
    /// 派生类es must invoke this base class implementation after they initialize all their subsystem.
    virtual void Initialize(const MotionCoordsys<>& 底盘Pos,  ///< [in] initial global position and orientation
                            double 底盘FwdVel = 0         ///< [in] initial 底盘 forward velocity
                            );

    /// Calculate total vehicle mass from subsystems.
    /// This function is called at the end of the vehicle initialization, but can also be called explicitly.
    virtual void InitializeInertiaProperties() = 0;

    /// Set visualization mode for the 底盘 subsystem.
    void SetChassisVisualizationType(VisualizationType vis);

    /// Set visualization mode for the rear 底盘 subsystems.
    void SetChassisRearVisualizationType(VisualizationType vis);

    /// Enable/disable collision for the 底盘 subsystem. This function controls
    /// contact of the 底盘 with all other collision shapes in the simulation.
    void SetChassisCollide(bool state);

    /// Enable/disable collision between the 底盘 and all other vehicle
    /// subsystems. Note that some of these collisions may be always disabled,
    /// as set by the particular derived vehicle class.
    virtual void SetChassisVehicleCollide(bool state) {}

    /// Enable/disable output from the 底盘 subsystem.
    void SetChassisOutput(bool state);

    /// Return true if the vehicle model contains bushings.
    bool HasBushings() const { return m_chassis->HasBushings(); }

    /// Advance the state of this vehicle by the specified time step.
    /// A call to MotionSystem::DoStepDynamics is done only if the vehicle owns the underlying Motion system.
    /// Otherwise, the caller is responsible for advancing the sate of the entire system.
    virtual void Advance(double step);

    /// Log current constraint violations.
    virtual void LogConstraintViolations() = 0;

    /// 返回一个 JSON string with information on all modeling components in the 车辆系统.
    /// These include bodies, shafts, joints, spring-damper elements, markers, etc.
    virtual std::string ExportComponentList() const = 0;

    /// Write a JSON-format file with information on all modeling components in the 车辆系统.
    /// These include bodies, shafts, joints, spring-damper elements, markers, etc.
    virtual void ExportComponentList(const std::string& filename) const = 0;

    /// Output data for all modeling components in the 车辆系统.
    virtual void Output(int frame, MotionVehicleOutput& database) const = 0;

  protected:
    /// Construct a 车辆系统 with an underlying MotionSystem.
    MotionVehicle(const std::string& name,                               ///< [in] vehicle name
              MotionContactMethod contact_method = MotionContactMethod::NSC  ///< [in] contact method
    );

    /// Construct a 车辆系统 using the specified MotionSystem.
    /// All physical components of the vehicle will be added to that system.
    MotionVehicle(const std::string& name,  ///< [in] vehicle name
              MotionSystem* system          ///< [in] containing mechanical system
    );

    /// 设置 associated Motion system.
    void SetSystem(MotionSystem* sys) { m_system = sys; }

    /// Calculate current vehicle inertia properties from subsystems.
    /// This function is called at the end of each vehicle state advance.
    virtual void UpdateInertiaProperties() = 0;

    /// 工具函数 function for testing if any subsystem in a list generates output.
    template <typename T>
    static bool AnyOutput(const std::vector<std::shared_ptr<T>>& list) {
        bool val = std::accumulate(list.begin(), list.end(), false,
            [](bool a, std::shared_ptr<T> b) {return a || b->OutputEnabled(); });
        return val;
    }

    std::string m_name;  ///< vehicle name
    MotionSystem* m_system;  ///< pointer to the Motion system
    bool m_ownsSystem;   ///< true if system created at construction

    double m_mass;           ///< total vehicle mass
    MotionFrame<> m_com;         ///< current vehicle COM (relative to the vehicle reference frame)
    MotionMatrix33<> m_inertia;  ///< current total vehicle inertia (Relative to the vehicle COM frame)

    bool m_output;                 ///< generate ouput for this 车辆系统
    MotionVehicleOutput* m_output_db;  ///< vehicle output database
    double m_output_step;          ///< output time step
    double m_next_output_time;     ///< time for next output
    int m_output_frame;            ///< current output frame

    std::shared_ptr<MotionChassis> m_底盘;         ///< handle to the main 底盘 subsystem
    MotionChassisRearList m_底盘_rear;             ///< list of rear 底盘 subsystems (can be empty)
    MotionChassisConnectorList m_底盘_connectors;  ///< list of 底盘 connector (must match m_底盘_rear)

  private:
    bool m_initialized;
    bool m_realtime_force;
    MotionRealtimeStepTimer m_realtime_timer;
    MotionTimer<> m_sim_timer;
    double m_RTF;

    friend class MotionVehicleCosimWheeledVehicleNode;
    friend class MotionVehicleCosimTrackedVehicleNode;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
