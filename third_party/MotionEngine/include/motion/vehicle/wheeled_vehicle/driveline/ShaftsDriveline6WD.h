#ifndef MOTION_SHAFTS_DRIVELINE_6WD_H
#define MOTION_SHAFTS_DRIVELINE_6WD_H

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

/// 4WD 传动系统 model template based on MotionShaft objects.
class MOTION_VEHICLE_API MotionShaftsDriveline6WD : public MotionDrivelineWV {
  public:
    MotionShaftsDriveline6WD(const std::string& name);

    virtual ~MotionShaftsDriveline6WD();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ShaftsDriveline6WD"; }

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
    /// By convention, axles are counted front to back, starting with index 0 for the front-most axle.
    /// Pass axle=-1 to simultaneously lock/unlock both axle differentials.
    /// Differential locking is implemented through a friction torque between the output shafts
    /// of the differential. The locking effect is limited by a maximum locking torque.
    virtual void LockAxleDifferential(int axle, bool lock) override;

    /// Lock/unlock the central differential.
    /// Differential locking is implemented through a friction torque between the output shafts
    /// of the differential. The locking effect is limited by a maximum locking torque.
    virtual void LockCentralDifferential(int which, bool lock) override;

    /// 返回 number of driven axles.
    /// A MotionShaftsDriveline6WD 传动系统 connects to three axles.
    virtual int GetNumDrivenAxles() const final override { return 3; }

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
    virtual double GetCentralDifferentialBoxInertia() const = 0;
    /// 返回 inertia of the front driveshaft.
    virtual double GetToFrontDiffShaftInertia() const = 0;
    /// 返回 inertia of the rear driveshaft.
    virtual double GetToRearDiffShaftInertia() const = 0;
    /// 返回 inertia of the rear differential box.
    virtual double GetRearDifferentialBoxInertia() const = 0;
    /// 返回 inertia of the front differential box.
    virtual double GetFrontDifferentialBoxInertia() const = 0;

    /// 返回 gear ratio for the rear conical gear.
    virtual double GetRearConicalGearRatio() const = 0;
    /// 返回 gear ratio for the front conical gear.
    virtual double GetFrontConicalGearRatio() const = 0;

    /// 返回 limit for the axle differential locking torque.
    virtual double GetAxleDifferentialLockingLimit() const = 0;

    /// 返回 limit for the central differential locking torque.
    virtual double GetCentralDifferentialLockingLimit() const = 0;

  private:
    std::shared_ptr<MotionShaftsPlanetary> m_central_differential;  ///< central differential
    std::shared_ptr<MotionShaftsClutch> m_central_clutch;           ///< clutch for locking central differential

    std::shared_ptr<MotionShaftsClutch> m_hang_on_clutch;  ///< clutch for hanging on the front axle to the drive train

    std::shared_ptr<MotionShaft> m_front_shaft;  ///< shaft to front axle
    std::shared_ptr<MotionShaft> m_rear1_shaft;  ///< shaft to rear1 axle
    std::shared_ptr<MotionShaft> m_rear2_shaft;  ///< shaft to rear2 axle

    std::shared_ptr<MotionShaftsGearboxAngled> m_front_conicalgear;  ///< front conic gear
    std::shared_ptr<MotionShaftsPlanetary> m_front_differential;     ///< front differential
    std::shared_ptr<MotionShaft> m_front_differentialbox;            ///< front differential casing
    std::shared_ptr<MotionShaftsClutch> m_front_clutch;              ///< clutch for locking front differential

    std::shared_ptr<MotionShaftsGearboxAngled> m_rear1_conicalgear;  ///< rear1 conic gear
    std::shared_ptr<MotionShaftsPlanetary> m_rear1_differential;     ///< rear1 differential
    std::shared_ptr<MotionShaft> m_rear1_differentialbox;            ///< rear1 differential casing
    std::shared_ptr<MotionShaftsClutch> m_rear1_clutch;              ///< clutch for locking rear1 differential

    std::shared_ptr<MotionShaftsGearboxAngled> m_rear2_conicalgear;  ///< rear2 conic gear
    std::shared_ptr<MotionShaftsPlanetary> m_rear2_differential;     ///< rear2 differential
    std::shared_ptr<MotionShaft> m_rear2_differentialbox;            ///< rear2 differential casing
    std::shared_ptr<MotionShaftsClutch> m_rear2_clutch;              ///< clutch for locking rear2 differential

    MotionVector<> m_dir_motor_block;
    MotionVector<> m_dir_axle;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
