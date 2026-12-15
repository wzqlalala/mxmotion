#ifndef MOTION_RACKPINION_H
#define MOTION_RACKPINION_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// 基类 for a Rack-Pinion 转向 subsystem.
///
/// The 转向 subsystem is modeled with respect to a right-handed frame with
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 转向 link translates along the Y axis. We do not explicitly model the
/// pinion but instead use the implied rack-pinion constraint to calculate the
/// rack displacement from a given pinion rotation angle.
class MOTION_VEHICLE_API MotionRackPinion : public MotionSteering {
  public:
    /// Construct a rack-pinion 转向 mechanism with given base name.
    MotionRackPinion(const std::string& name  ///< [in] name of the subsystem
                 );

    virtual ~MotionRackPinion();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RackPinion"; }

    /// Initialize this 转向 subsystem.
    /// The steering subsystem is initialized by attaching it to the specified 底盘 at the specified location (with
    /// respect to and expressed in the reference frame of the 底盘) and with specified orientation (with respect to
    /// the 底盘 reference frame).
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation       ///< [in] orientation relative to the 底盘 frame
                            ) override;

    /// Add visualization assets for the 转向 subsystem.
    /// This default implementation uses primitives.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 转向 subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Update the state of this 转向 subsystem at the current time.
    /// The 转向 subsystem is provided the current 转向 driver input (a value between -1 and +1).  Positive
    /// 转向 input indicates 转向 to the left. This function is called during the vehicle update.
    virtual void Synchronize(double time,                           ///< [in] current time
                             const DriverInputs& driver_inputs  ///< [in] current driver inputs
                             ) override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() override;

  protected:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 mass of the 转向 link.
    virtual double GetSteeringLinkMass() const = 0;

    /// 返回 moments of inertia of the 转向 link.
    virtual MotionVector<> GetSteeringLinkInertia() const = 0;

    /// 返回 转向 link COM offset in Y direction (positive to the left).
    virtual double GetSteeringLinkCOM() const = 0;

    /// 返回 radius of the 转向 link (visualization only).
    virtual double GetSteeringLinkRadius() const = 0;

    /// 返回 length of the 转向 link (visualization only).
    virtual double GetSteeringLinkLength() const = 0;

    /// 返回 radius of the pinion.
    virtual double GetPinionRadius() const = 0;

    /// 返回 maximum rotation angle of the pinion (in either direction).
    virtual double GetMaxAngle() const = 0;

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    std::shared_ptr<MotionLinkLockPrismatic> m_prismatic;  ///< handle to the prismatic joint 底盘-link
    std::shared_ptr<MotionLinkLinActuator> m_actuator;     ///< handle to the linear actuator on 转向 link
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
