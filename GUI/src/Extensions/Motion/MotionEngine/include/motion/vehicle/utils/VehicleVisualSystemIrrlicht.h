#ifndef MOTION_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H
#define MOTION_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H

#include <string>

#include "motion/physics/System.h"
#include "motion/utils/UtilsChaseCamera.h"

#include "motion/irrlicht/VisualSystemIrrlicht.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/VehicleVisualSystem.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/ConfigVehicle.h"

#ifdef MOTION_IRRKLANG
#include <irrKlang.h>
#endif

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_utils
/// @{

// Forward declaration
class MotionChaseCameraEventReceiver;  ///< custom event receiver for chase-cam control

/// Customized Motion Irrlicht visualization for vehicle simulations.
/// This class implements an Irrlicht-based visualization wrapper for vehicles.
/// This class extends MotionVisualSystemIrrlicht and provides the following functionality:
///   - rendering of the entire Irrlicht scene
///   - custom chase-camera (which can be controlled with keyboard)
///   - optional rendering of links, springs, stats, etc.
class MOTION_VEHICLE_API MotionVehicleVisualSystemIrrlicht : public MotionVehicleVisualSystem, public irrlicht::MotionVisualSystemIrrlicht {
  public:
    /// Construct a vehicle Irrlicht visualization system
    MotionVehicleVisualSystemIrrlicht();

    virtual ~MotionVehicleVisualSystemIrrlicht();

    /// Attach a vehicle to this Irrlicht vehicle visualization system.
    virtual void AttachVehicle(vehicle::MotionVehicle* vehicle) override;

    /// 设置 upper-left point of HUD elements.
    void SetHUDLocation(int HUD_x, int HUD_y) {
        m_HUD_x = HUD_x;
        m_HUD_y = HUD_y;
    }

    /// Turn on/off rendering of stats (HUD).
    void EnableStats(bool val) { m_renderStats = val; }

    /// Turn on/off Irrklang sound generation.
    /// Note that this has an effect only if Irrklang support was enabled at configuration.
    void EnableSound(bool sound);

    virtual void Initialize() override;

    /// Render the Irrlicht scene and additional visual elements.
    virtual void Render() override;

    /// Render a horizontal grid at the specified location.
    void RenderGrid(const MotionVector<>& loc, int num_divs, double delta);

    /// Render the specified reference frame.
    void RenderFrame(const MotionFrame<>& frame, double axis_length = 1);

    /// Advance the dynamics of the chase camera.
    /// The integration of the underlying ODEs is performed using as many steps as needed to advance
    /// by the specified duration.
    void Advance(double step);

  protected:
    /// Render additional graphics
    virtual void renderOtherGraphics() {}

    /// Render additional vehicle information.
    virtual void renderOtherStats(int left, int top) {}

    void renderLinGauge(const std::string& msg,
                        double factor,
                        bool sym,
                        int xpos,
                        int ypos,
                        int length = 120,
                        int height = 15);

    void renderTextBox(const std::string& msg,
                       int xpos,
                       int ypos,
                       int length = 120,
                       int height = 15,
                       irr::video::SColor color = irr::video::SColor(255, 20, 20, 20));

    void renderStats();

    MotionChaseCameraEventReceiver* m_camera_control;  ///< event receiver for chase-cam control
    bool m_renderStats;                            ///< turn on/off rendering of stats
    int m_HUD_x;                                   ///< x-coordinate of upper-left corner of HUD elements
    int m_HUD_y;                                   ///< y-coordinate of upper-left corner of HUD elements

#ifdef MOTION_IRRKLANG
    irrklang::ISoundEngine* m_sound_engine;  ///< Sound player
    irrklang::ISound* m_car_sound;           ///< Sound
#endif

    friend class MotionChaseCameraEventReceiver;
    friend class MotionIrrGuiDriver;
    friend class MotionIrrGuiDriverSTR;
};

// @} vehicle_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
