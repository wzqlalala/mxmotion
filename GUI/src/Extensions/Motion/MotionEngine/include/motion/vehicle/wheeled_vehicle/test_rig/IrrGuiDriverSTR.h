#ifndef MOTION_IRRGUIDRIVER_STR_H
#define MOTION_IRRGUIDRIVER_STR_H

#include <string>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"
#include "motion/vehicle/wheeled_vehicle/test_rig/DriverSTR.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_test_rig
/// @{

/// Irrlicht-based GUI driver for the a 悬架 test rig.  This class implements
/// the functionality required by its base MotionDriverSTR class using keyboard inputs.
/// As an Irrlicht event receiver, its OnEvent() callback is used to keep track
/// and update the current inputs.
class MOTION_VEHICLE_API MotionIrrGuiDriverSTR : public MotionDriverSTR, public irr::IEventReceiver {
  public:
    MotionIrrGuiDriverSTR(irrlicht::MotionVisualSystemIrrlicht& vsys);

    ~MotionIrrGuiDriverSTR() {}

    /// Set the time response for 转向 control.
    /// The provided value represents the time (in seconds) for increasing the
    /// 转向 input from 0 to 1 (or decreasing it from 0 to -1).
    void SetSteeringDelta(double delta) { m_steeringDelta = delta; }

    /// 设置 time response for post displacement control.
    /// The provided value represents the time (in seconds) for increasing the
    /// displacement input from 0 to 1 (or decreasing it from 0 to -1).
    void SetDisplacementDelta(double delta) { m_displDelta = delta; }

  private:
    /// Override for OnEvent.
    virtual bool OnEvent(const irr::SEvent& event) override;

    /// Get string message.
    virtual std::string GetInfoMessage() const override { return m_msg; }

    irrlicht::MotionVisualSystemIrrlicht& m_vsys;

    double m_steeringDelta;
    double m_displDelta;
    int m_current_post;
    std::string m_msg;
};

/// @} vehicle_wheeled_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
