#ifndef MOTION_SHAFTS_DRIVELINE_2WD_H
#define MOTION_SHAFTS_DRIVELINE_2WD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"

#include "motion/physics/ShaftsBody.h"
#include "motion/physics/ShaftsClutch.h"
#include "motion/physics/ShaftsGear.h"
#include "motion/physics/ShaftsGearboxAngled.h"
#include "motion/physics/ShaftsMotor.h"
#include "motion/physics/ShaftsPlanetary.h"
#include "motion/physics/ShaftsTorque.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// 2WD 传动系统 model template based on MotionShaft objects. This template can be
/// used to model either a FWD or a RWD 传动系统.
class MOTION_VEHICLE_API MotionShaftsDriveline2WD : public MotionDrivelineWV {
  public:
    MotionShaftsDriveline2WD(const std::string& name);

    virtual ~MotionShaftsDriveline2WD();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ShaftsDriveline2WD"; }

    /// 设置 direction of the motor block.
    /// This direction is a unit vector, relative to the 底盘 frame (for the
    /// ISO coordinate system, this is [1, 0, 0] for a longitudinal engine and
    /// [0, 1, 0] for a transversal engine).
    void SetMotorBlockDirection(const MotionVector<>& dir) { m_dir_motor_block = dir; }

    /// 设置 direction of the wheel axles.
    /// This direction is a unit vector, relative to the 底盘 frame. It must be
    /// specified for the design configuration (for the ISO vehicle coordinate
    /// system, this is typically [0, 1, 0]).
    void SetAxleDirection(const MotionVector<>& dir) { m_dir_axle = dir; }

    /// Lock/unlock the differential on the specified axle.
    /// Differential locking is implemented through a friction torque between the output shafts
    /// of the differential. The locking effect is limited by a maximum locking torque.
    /// This function ignores the argument 'axle' and locks/unlocks its one and only differential.
    virtual void LockAxleDifferential(int axle, bool lock) override;

    virtual void LockCentralDifferential(int which, bool lock) override;

    /// 返回 number of driven axles.
    /// A MotionShaftsDriveline2WD 传动系统 connects to a single axle.
    virtual int GetNumDrivenAxles() const final override { return 1; }

    /// Initialize the 传动系统 subsystem.
    /// This function connects this 传动系统 subsystem to the specified axle subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,   ///< associated 底盘 subsystem
                            const MotionAxleList& axles,              ///< list of all vehicle axle subsystems
                            const std::vector<int>& driven_axles  ///< indexes of the driven vehicle axles
                            ) override;

    /// 获取 motor torque to be applied to the specified spindle.
    virtual double GetSpindleTorque(int axle, VehicleSide side) const override;

    /// Disconnect 传动系统 from driven wheels.
    virtual void Disconnect() override;

  protected:
    /// 返回 inertia of the driveshaft.
    virtual double GetDriveshaftInertia() const = 0;
    /// 返回 inertia of the differential box.
    virtual double GetDifferentialBoxInertia() const = 0;

    /// 返回 gear ratio for the conical gear.
    virtual double GetConicalGearRatio() const = 0;

    /// 返回 limit for the axle differential locking torque.
    virtual double GetAxleDifferentialLockingLimit() const = 0;

  private:
    std::shared_ptr<MotionShaftsGearboxAngled> m_conicalgear;
    std::shared_ptr<MotionShaft> m_differentialbox;
    std::shared_ptr<MotionShaftsPlanetary> m_differential;
    std::shared_ptr<MotionShaftsClutch> m_clutch;

    MotionVector<> m_dir_motor_block;
    MotionVector<> m_dir_axle;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
