#ifndef MOTION_IRRGUIDRIVER_TTR_H
#define MOTION_IRRGUIDRIVER_TTR_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"
#include "motion/vehicle/tracked_vehicle/test_rig/DriverTTR.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_test_rig
/// @{

/// Irrlicht-based GUI driver for the a track test rig.This class implements
/// the functionality required by its base MotionDriverSTR class using keyboard inputs.
/// As an Irrlicht event receiver, its OnEvent() callback is used to keep track
/// and update the current driver inputs.
class MOTION_VEHICLE_API MotionIrrGuiDriverTTR : public MotionDriverTTR, public irr::IEventReceiver {
  public:
    MotionIrrGuiDriverTTR(irrlicht::MotionVisualSystemIrrlicht& vsys);

    ~MotionIrrGuiDriverTTR() {}

    void SetThrottleDelta(double delta) { m_throttleDelta = delta; }
    void SetDisplacementDelta(double delta) { m_displDelta = delta; }

  private:
    virtual bool OnEvent(const irr::SEvent& event) override;
    virtual std::string GetInfoMessage() const override { return m_msg; }

    double m_throttleDelta;
    double m_displDelta;
    int m_current_post;
    std::string m_msg;
};

/// @} vehicle_tracked_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
