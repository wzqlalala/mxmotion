#ifndef MOTION_SHAFTS_DRIVELINE_8WD_H
#define MOTION_SHAFTS_DRIVELINE_8WD_H

#include <array>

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
class MOTION_VEHICLE_API MotionShaftsDriveline8WD : public MotionDrivelineWV {
  public:
    MotionShaftsDriveline8WD(const std::string& name);

    virtual ~MotionShaftsDriveline8WD();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ShaftsDriveline8WD"; }

    /// 设置 direction of the motor block.
    /// This direction is a unit vector, relative to the 底盘 frame (for the ISO coordinate system, this is [1, 0, 0]
    /// for a longitudinal engine and [0, 1, 0] for a transversal engine).
    void SetMotorBlockDirection(const MotionVector<>& dir) { m_dir_motor_block = dir; }

    /// 设置 direction of the wheel axles.
    /// This direction is a unit vector, relative to the 底盘 frame. It must be specified for the design
    /// configuration (for the ISO vehicle coordinate system, this is typically [0, 1, 0]).
    void SetAxleDirection(const MotionVector<>& dir) { m_dir_axle = dir; }

    /// Lock/unlock the differential on the specified axle.
    /// By convention, axles are counted front to back, starting with index 0 for the front-most axle.
    /// Pass axle=-1 to simultaneously lock/unlock both axle differentials. Differential locking is implemented through
    /// a friction torque between the output shafts of the differential. The locking effect is limited by a maximum
    /// locking torque.
    virtual void LockAxleDifferential(int axle, bool lock) override;

    /// Lock/unlock the specified central or group differential.
    /// Pass which=0 to lock/unlock the group 0 differential, which=1 to lock/unlock the group 1 differential, and
    /// which=2 to lock/unlock the centrtal differential.  Pass which=-1 to lock/unlock all 3 differential
    /// simultaneously. Differential locking is implemented through a friction torque between the output shafts of the
    /// differential. The locking effect is limited by a maximum locking torque.
    virtual void LockCentralDifferential(int which, bool lock) override;

    /// 返回 number of driven axles.
    /// A MotionShaftsDriveline8WD 传动系统 connects to two axles.
    virtual int GetNumDrivenAxles() const final override { return 4; }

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
    /// 返回 inertia of the group differential input shaft.
    virtual double GetGroupDiffInputShaftInertia() const = 0;
    /// 返回 inertia of the axle differential input shaft.
    virtual double GetAxleDiffInputShaftInertia() const = 0;
    /// 返回 inertia of the axle differential casing.
    virtual double GetAxleDiffBoxInertia() const = 0;

    /// 返回 gear ratio for the axle differential conical gear.
    virtual double GetAxleDiffConicalGearRatio() const = 0;

    /// 返回 limit for the central differential locking torque.
    virtual double GetCentralDifferentialLockingLimit() const = 0;
    /// 返回 limit for the group differential locking limit.
    virtual double GetGroupDifferentialLockingLimit() const = 0;
    /// 返回 limit for the axle differential locking torque.
    virtual double GetAxleDifferentialLockingLimit() const = 0;

  private:
    // Central differential
    std::shared_ptr<MotionShaftsPlanetary> m_central_differential;  ///< central differential
    std::shared_ptr<MotionShaftsClutch> m_central_clutch;           ///< clutch for locking central differential

    // Group differentials
    std::array<std::shared_ptr<MotionShaft>, 2> m_GD_inshaft;                 ///< input shafts
    std::array<std::shared_ptr<MotionShaftsPlanetary>, 2> m_GD_differential;  ///< differentials
    std::array<std::shared_ptr<MotionShaftsClutch>, 2> m_GD_clutch;           ///< differential locking clutches

    // Axle differentials
    std::array<std::shared_ptr<MotionShaft>, 4> m_AD_inshaft;                    ///< input shafts
    std::array<std::shared_ptr<MotionShaftsGearboxAngled>, 4> m_AD_conicalgear;  ///< conical gears
    std::array<std::shared_ptr<MotionShaftsPlanetary>, 4> m_AD_differential;     ///< differentials
    std::array<std::shared_ptr<MotionShaft>, 4> m_AD_differentialbox;            ///< differential casings
    std::array<std::shared_ptr<MotionShaftsClutch>, 4> m_AD_clutch;              ///< differential locking clutches

    MotionVector<> m_dir_motor_block;
    MotionVector<> m_dir_axle;

    void Create(std::shared_ptr<MotionChassis> chassis, const MotionAxleList& axles);
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
