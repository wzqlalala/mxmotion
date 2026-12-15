#ifndef MOTION_IRRGUIDRIVER_H
#define MOTION_IRRGUIDRIVER_H

#include <string>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/VehicleModelData.h"

#include "motion/vehicle/driver/DataDriver.h"
#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"

#define JOYSTICK_SHIFT_DELAY (2)

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Irrlicht interface to a specific joystick axis and its calibration data.
struct MOTION_VEHICLE_API MotionIrrJoystickAxis {
    MotionIrrJoystickAxis();

    /// Exposes the unnamed enum of irrlicht axes to enforce right values in API usage.
    enum Axis {
        AXIS_X = irr::SEvent::SJoystickEvent::AXIS_X,
        AXIS_Y = irr::SEvent::SJoystickEvent::AXIS_Y,
        AXIS_Z = irr::SEvent::SJoystickEvent::AXIS_Z,
        AXIS_R = irr::SEvent::SJoystickEvent::AXIS_R,
        AXIS_U = irr::SEvent::SJoystickEvent::AXIS_U,
        AXIS_V = irr::SEvent::SJoystickEvent::AXIS_V,
        NONE
    };

    /// Get value from joystick event (if triggered by this axis).
    double GetValue(const irr::SEvent::SJoystickEvent& joystickEvent);

    /// Read axis configuration from JSON file.
    void Read(rapidjson::Document& d, const std::string& elementName, bool dbg_print);

    int id;                         ///< controller ID
    Axis axis;                      ///< controller axis
    std::string name;               ///< axis name
    double min, max;                ///< input range
    double scaled_min, scaled_max;  ///< output range
    double value;                   ///< current output value
};

/// Irrlicht interface to a specific joystick button.
struct MOTION_VEHICLE_API MotionIrrJoystickButton {
    MotionIrrJoystickButton();

    /// Return press state for this joystick event (if triggered by this button).
    bool IsPressed(const irr::SEvent::SJoystickEvent& joystickEvent, bool continuous = false);

    /// Read button configuration from JSON file.
    void Read(rapidjson::Document& d, const std::string& elementName, bool dbg_print);

    int id;                  ///< controller ID
    int button;              ///< controller button
    std::string name;        ///< buttoin name
    int buttonPressedCount;  ///< counter to identify continuous press
    bool buttonPressed;      ///< current output value
};

/// Interactive driver model using keyboard inputs.
/// Irrlicht-based GUI driver for the a vehicle. This class implements the functionality required by its base MotionDriver
/// class using keyboard or joystick inputs. As an Irrlicht event receiver, its OnEvent() callback is used to keep track
/// and update the current driver inputs.
///
/// @sa MotionDataDriver
class MOTION_VEHICLE_API MotionIrrGuiDriver : public MotionDriver, public irr::IEventReceiver {
  public:
    /// Functioning modes for a MotionIrrGuiDriver.
    enum class InputMode {
        LOCK,      ///< driver inputs locked at current values
        KEYBOARD,  ///< driver inputs from keyboard
        DATAFILE,  ///< driver inputs from data file
        JOYSTICK   ///< driver inputs from joystick
    };

    /// Construct an Irrlicht GUI driver.
    MotionIrrGuiDriver(MotionVehicleVisualSystemIrrlicht& vsys);

    virtual ~MotionIrrGuiDriver() {}

    /// Intercept and process keyboard inputs.
    virtual bool OnEvent(const irr::SEvent& event) override;

    /// Initialize this driver system.
    virtual void Initialize() override;

    /// Update the state of this driver system at the specified time.
    virtual void Synchronize(double time) override;

    /// Advance the state of this driver system by the specified time step.
    virtual void Advance(double step) override;

    /// 设置 current functioning mode.
    void SetInputMode(InputMode mode);

    /// 返回 current functioning mode as a string.
    std::string GetInputModeAsString() const;

    /// 设置 increment in throttle input for each recorded keypress (default 1/50).
    void SetThrottleDelta(double delta);

    /// Set the increment in 转向 input for each recorded keypress (default 1/50).
    void SetSteeringDelta(double delta);

    /// 设置 increment in braking input for each recorded keypress (default 1/50).
    void SetBrakingDelta(double delta);

    /// 设置 step size for integration of the internal driver dynamics.
    void SetStepsize(double val) { m_stepsize = val; }

    /// Set gains for internal dynamics.
    /// Default values are 4.0.
    void SetGains(double steering_gain, double throttle_gain, double braking_gain);

    /// 设置 input file for the underlying data driver.
    void SetInputDataFile(const std::string& filename);

    /// Set joystick JSON configuration file name.
    void SetJoystickConfigFile(const std::string& filename);

    /// Enable/disable joystick debugging output (default: false).
    void SetJoystickDebug(bool val) { m_joystick_debug = val; }

    /// Feed button number and callback function to implement a custom callback.
    void SetButtonCallback(int button, void (*cbfun)());

  protected:
    bool ProcessJoystickEvents(const irr::SEvent& event);
    bool ProcessKeyboardEvents(const irr::SEvent& event);

    MotionVehicleVisualSystemIrrlicht& m_vsys;

    InputMode m_mode;  ///< current mode of the driver

    // Variables for mode=KEYBOARD
    double m_转向_target;  ///< current target value for 转向 input
    double m_throttle_target;  ///< current target value for throttle input
    double m_braking_target;   ///< current target value for braking input

    double m_stepsize;  ///< time step for internal dynamics

    double m_转向_delta;  ///< 转向 increment on each keypress
    double m_throttle_delta;  ///< throttle increment on each keypress
    double m_braking_delta;   ///< braking increment on each keypress

    double m_转向_gain;  ///< gain for 转向 internal dynamics
    double m_throttle_gain;  ///< gain for throttle internal dynamics
    double m_braking_gain;   ///< gain for braking internal dynamics

    // Variables for mode=JOYSTICK
    irr::core::array<irr::SJoystickInfo> m_joystick_info;  ///< Irrlicht joystick information
    std::string m_joystick_file;                           ///< JSON specification file
    int m_joystick_proccess_frame;                         ///< counter for successive event processing frames
    bool m_joystick_debug;                                 ///< enable/disable debug output
    int m_joystick_debug_frame;                            ///< counter for successive output frames

    MotionIrrJoystickAxis steerAxis;
    MotionIrrJoystickAxis throttleAxis;
    MotionIrrJoystickAxis brakeAxis;
    MotionIrrJoystickAxis clutchAxis;
    MotionIrrJoystickButton shiftUpButton;
    MotionIrrJoystickButton shiftDownButton;
    MotionIrrJoystickButton gearReverseButton;
    MotionIrrJoystickButton gear1Button;
    MotionIrrJoystickButton gear2Button;
    MotionIrrJoystickButton gear3Button;
    MotionIrrJoystickButton gear4Button;
    MotionIrrJoystickButton gear5Button;
    MotionIrrJoystickButton gear6Button;
    MotionIrrJoystickButton gear7Button;
    MotionIrrJoystickButton gear8Button;
    MotionIrrJoystickButton gear9Button;
    MotionIrrJoystickButton toggleManualGearboxButton;

    int m_callback_button;          ///< joystick button associated to the custom callback
    void (*m_callback_function)();  ///< custom callback, can be implemented in the application

    // Variables for mode=DATAFILE
    double m_time_shift;                          ///< time at which mode was switched to DATAFILE
    std::shared_ptr<MotionDataDriver> m_data_driver;  ///< embedded data driver (for playback)
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
