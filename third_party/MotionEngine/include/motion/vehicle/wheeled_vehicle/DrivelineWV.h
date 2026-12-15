#ifndef MOTION_DRIVELINE_WV_H
#define MOTION_DRIVELINE_WV_H

#include "motion/vehicle/Driveline.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/wheeled_vehicle/Axle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// 基类 for a wheeled vehicle 传动系统 subsystem.
class MOTION_VEHICLE_API MotionDrivelineWV : public MotionDriveline {
  public:
    virtual ~MotionDrivelineWV() {}

    /// 返回 number of driven axles.
    virtual int GetNumDrivenAxles() const = 0;

    /// Initialize the 传动系统 subsystem.
    /// This function connects this 传动系统 subsystem to the specified axle subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,   ///< associated 底盘 subsystem
                            const MotionAxleList& axles,              ///< list of all vehicle axle subsystems
                            const std::vector<int>& driven_axles  ///< indexes of the driven vehicle axles
                            ) = 0;

    /// Update the 传动系统 subsystem.
    /// The motor torque represents the input to the driveline subsystem from the 动力总成 system.
    /// The default implementation applies this torque to the 传动系统's driveshaft.
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                           ///< [in] motor torque
    );

    /// Lock/unlock the differential on the specified axle.
    /// By convention, axles are counted front to back, starting with index 0 for the front-most axle.
    virtual void LockAxleDifferential(int axle, bool lock);

    /// Lock/unlock the specified central differential.
    /// By convention, central differentials are counted from front to back, starting with index 0.
    virtual void LockCentralDifferential(int which, bool lock);

    /// Get the indexes of the vehicle's axles driven by this 传动系统 subsystem.
    const std::vector<int>& GetDrivenAxleIndexes() const { return m_driven_axles; }

    /// 获取 motor torque to be applied to the specified spindle.
    virtual double GetSpindleTorque(int axle, VehicleSide side) const = 0;

    /// Disconnect 传动系统 from driven wheels.
    virtual void Disconnect() = 0;

  protected:
    MotionDrivelineWV(const std::string& name);

    std::vector<int> m_driven_axles;  ///< indexes of the driven vehicle axles
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
