#ifndef CURIOSITY_H
#define CURIOSITY_H

#include <array>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "motion/assets/Color.h"
#include "motion/physics/System.h"
#include "motion/physics/LinkMotorRotation.h"

#include "motion/models/ApiModels.h"

namespace motion {

/// Namespace with classes for the Curiosity 模型.
namespace curiosity {

/// @addtogroup robot_模型s_curiosity
/// @{

// -----------------------------------------------------------------------------

/// Curiosity wheel/suspension identifiers.
enum CuriosityWheelID {
    C_LF = 0,  ///< left front
    C_RF = 1,  ///< right front
    C_LM = 2,  ///< left middle
    C_RM = 3,  ///< right middle
    C_LB = 4,  ///< left back
    C_RB = 5   ///< right back
};

/// Curiosity chassis type.
enum class CuriosityChassisType { FullRover, Scarecrow };

/// Curiostiy wheel type.
enum class CuriosityWheelType { RealWheel, SimpleWheel, CylWheel };

// -----------------------------------------------------------------------------

/// 基类 definition for all Curiosity Rover parts.
class MOTION_MODELS_API CuriosityPart {
  public:
    CuriosityPart(const std::string& name,                 ///< part name
                  const MotionFrame<>& rel_pos,                ///< position relative to chassis frame
                  std::shared_ptr<MotionMaterialSurface> mat,  ///< contact material
                  bool collide                             ///< enable collision?
    );
    virtual ~CuriosityPart() {}

    /// 返回 name of the part.
    const std::string& GetName() const { return m_name; }

    /// 设置 name of the part.
    void SetName(const std::string& name) { m_name = name; }

    /// Enable/disable visualization.
    void SetVisualize(bool state) { m_visualize = state; }

    /// Enable/disable collision.
    void SetCollide(bool state) { m_collide = state; }

    /// 返回 MotionBody of the corresponding Curiosity part.
    std::shared_ptr<MotionBodyAuxRef> GetBody() const { return m_body; }

    /// 返回 position of the Curiosity part.
    /// This is the absolute location of the part reference frame.
    const MotionVector<>& GetPos() const { return m_body->GetFrame_REF_to_abs().GetPos(); }

    /// 返回 rotation of the Curiosity part.
    /// This is the orientation wrt the global frame of the part reference frame.
    const MotionQuaternion<>& GetRot() const { return m_body->GetFrame_REF_to_abs().GetRot(); }

    /// 返回 linear velocity of the Curiopsity part.
    /// This is the absolute linear velocity of the part reference frame.
    const MotionVector<>& GetLinVel() const { return m_body->GetFrame_REF_to_abs().GetPos_dt(); }

    /// 返回 angular velocity of the Curiosity part.
    /// This is the absolute angular velocity of the part reference frame.
    const MotionVector<> GetAngVel() const { return m_body->GetFrame_REF_to_abs().GetWvel_par(); }

    /// 返回 linear acceleration of the Curiosity part.
    /// This is the absolute linear acceleration of the part reference frame.
    const MotionVector<>& GetLinAcc() const { return m_body->GetFrame_REF_to_abs().GetPos_dtdt(); }

    /// 返回 angular acceleratino of the Curiosity part.
    /// This is the absolute angular acceleratin of the part reference frame.
    const MotionVector<> GetAngAcc() const { return m_body->GetFrame_REF_to_abs().GetWacc_par(); }

    /// Initialize the rover part by attaching it to the specified chassis body.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> chassis);

  protected:
    /// 工具函数 function for calculating mass properties using the part's collision mesh.
    void CalcMassProperties(double density);

    /// Construct the part body.
    void Construct(MotionSystem* system);

    std::string m_name;                        ///< subsystem name
    std::shared_ptr<MotionBodyAuxRef> m_body;      ///< rigid body
    std::shared_ptr<MotionMaterialSurface> m_mat;  ///< contact material

    std::string m_mesh_name;  ///< visualization mesh name
    MotionFrame<> m_mesh_xform;   ///< mesh transform (translate, rotate, scale)
    MotionColor m_color;          ///< visualization asset color

    MotionFrame<> m_pos;       ///< relative position wrt the chassis
    double m_mass;         ///< mass
    MotionVector<> m_inertia;  ///< principal moments of inertia
    MotionFrame<> m_cog;       ///< COG frame (relative to body frame)

    bool m_visualize;  ///< part visualization flag
    bool m_collide;    ///< Curiosity part's collision indicator
};

// -----------------------------------------------------------------------------

/// Curiosity rover Chassis.
class MOTION_MODELS_API CuriosityChassis : public CuriosityPart {
  public:
    CuriosityChassis(const std::string& name,                ///< part name
                     CuriosityChassisType chassis_type,      ///< chassis type
                     std::shared_ptr<MotionMaterialSurface> mat  ///< contact material
    );
    ~CuriosityChassis() {}

    /// Initialize the chassis at the specified (absolute) position.
    void Initialize(MotionSystem* system, const MotionFrame<>& pos);

  private:
    CuriosityChassisType m_chassis_type;
};

/// Curiosity rover Wheel.
class MOTION_MODELS_API CuriosityWheel : public CuriosityPart {
  public:
    CuriosityWheel(const std::string& name,                 ///< part name
                   const MotionFrame<>& rel_pos,                ///< position relative to chassis frame
                   std::shared_ptr<MotionMaterialSurface> mat,  ///< contact material
                   CuriosityWheelType wheel_type            ///< wheel type
    );
    ~CuriosityWheel() {}

    friend class Curiosity;
};

/// Curiosity rover suspension rocker.
class MOTION_MODELS_API CuriosityRocker : public CuriosityPart {
  public:
    CuriosityRocker(const std::string& name,                 ///< part name
                    const MotionFrame<>& rel_pos,                ///< position relative to chassis frame
                    std::shared_ptr<MotionMaterialSurface> mat,  ///< contact material
                    int side                                 ///< rover side (0: L, 1: R)
    );
    ~CuriosityRocker() {}
};

/// Curiosity rover suspension bogie.
class MOTION_MODELS_API CuriosityBogie : public CuriosityPart {
  public:
    CuriosityBogie(const std::string& name,                 ///< part name
                   const MotionFrame<>& rel_pos,                ///< position relative to chassis frame
                   std::shared_ptr<MotionMaterialSurface> mat,  ///< contact material
                   int side                                 ///< rover side (0: L, 1: R)
    );
    ~CuriosityBogie() {}
};

/// Curiosity rover steering upright.
class MOTION_MODELS_API CuriosityUpright : public CuriosityPart {
  public:
    CuriosityUpright(const std::string& name,                ///< part name
                     const MotionFrame<>& rel_pos,               ///< position relative to chassis frame
                     std::shared_ptr<MotionMaterialSurface> mat  ///< contact material
    );
    ~CuriosityUpright() {}
};

/// Curiosity rover differential bar.
class MOTION_MODELS_API CuriosityDifferentialBar : public CuriosityPart {
  public:
    CuriosityDifferentialBar(const std::string& name,                ///< part name
                             const MotionFrame<>& rel_pos,               ///< position relative to chassis frame
                             std::shared_ptr<MotionMaterialSurface> mat  ///< contact material
    );
    ~CuriosityDifferentialBar() {}
};

/// Curiosity rover differential link.
class MOTION_MODELS_API CuriosityDifferentialLink : public CuriosityPart {
  public:
    CuriosityDifferentialLink(const std::string& name,                 ///< part name
                              const MotionFrame<>& rel_pos,                ///< position relative to chassis frame
                              std::shared_ptr<MotionMaterialSurface> mat,  ///< contact material
                              int side                                 ///< rover side (0: L, 1: R)
    );
    ~CuriosityDifferentialLink() {}
};

// -----------------------------------------------------------------------------

class CuriosityDriver;

/// Curiosity rover class.
/// This class encapsulates the location and rotation information of all Curiosity parts wrt the chassis.
/// This class should be the entry point to create a complete rover.
class MOTION_MODELS_API Curiosity {
  public:
    Curiosity(MotionSystem* system,
              CuriosityChassisType chassis_type = CuriosityChassisType::FullRover,
              CuriosityWheelType wheel_type = CuriosityWheelType::RealWheel);
    ~Curiosity() {}

    /// 获取 containing system.
    MotionSystem* GetSystem() { return m_system; }

    /// 设置 curiosity driver
    void SetDriver(std::shared_ptr<CuriosityDriver> driver);

    /// Set wheel contact material.
    void SetWheelContactMaterial(std::shared_ptr<MotionMaterialSurface> mat);

    /// Fix the chassis to ground.
    /// This function can only be invoked after the call to Initialize().
    void FixChassis(bool fixed);

    /// Fix the suspension joints.
    /// This function can only be invoked after the call to Initialize().
    void FixSuspension(bool fixed);

    /// Enable/disable visualization of the rover chassis (default: true).
    void SetChassisVisualization(bool state);

    /// Enable/disable visualization of rover wheels (default: true).
    void SetWheelVisualization(bool state);

    /// Enable/disable visualization of rover suspensions (default: true).
    void SetSuspensionVisualization(bool state);

    /// Initialize the Curiosity rover at the specified position.
    void Initialize(const MotionFrame<>& pos);

    /// General control update function.
    /// This function must be called before each integration step.
    void Update();

    /// 获取 rover chassis.
    std::shared_ptr<CuriosityChassis> GetChassis() const { return m_chassis; }

    /// 获取 specified rover wheel.
    std::shared_ptr<CuriosityWheel> GetWheel(CuriosityWheelID id) const { return m_wheels[id]; }

    /// 获取一个ll rover wheels.
    std::array<std::shared_ptr<CuriosityWheel>, 6> GetWheels() const { return m_wheels; }

    /// 获取 specified rover driveshaft.
    std::shared_ptr<MotionShaft> GetDriveshaft(CuriosityWheelID id) const { return m_drive_shafts[id]; }

    /// Get chassis position.
    MotionVector<> GetChassisPos() const { return m_chassis->GetPos(); }

    /// Get chassis orientation.
    MotionQuaternion<> GetChassisRot() const { return m_chassis->GetRot(); }

    /// Get chassis linear velocity.
    MotionVector<> GetChassisVel() const { return m_chassis->GetLinVel(); }

    /// Get chassis linear acceleration.
    MotionVector<> GetChassisAcc() const { return m_chassis->GetLinAcc(); }

    /// Get wheel speed.
    MotionVector<> GetWheelLinVel(CuriosityWheelID id) const { return m_wheels[id]->GetLinVel(); }

    /// Get wheel angular velocity.
    MotionVector<> GetWheelAngVel(CuriosityWheelID id) const { return m_wheels[id]->GetAngVel(); }

    /// Get wheel contact force.
    MotionVector<> GetWheelContactForce(CuriosityWheelID id) const;

    /// Get wheel contact torque.
    MotionVector<> GetWheelContactTorque(CuriosityWheelID id) const;

    /// Get wheel total applied force.
    MotionVector<> GetWheelAppliedForce(CuriosityWheelID id) const;

    /// Get wheel total applied torque.
    MotionVector<> GetWheelAppliedTorque(CuriosityWheelID id) const;

    /// Get wheel tractive torque - if DC control is set to off.
    double GetWheelTracTorque(CuriosityWheelID id) const;

    /// Get total rover mass.
    double GetRoverMass() const;

    /// Get total wheel mass.
    double GetWheelMass() const;

    /// Get drive motor function.
    std::shared_ptr<MotionFunction_Setpoint> GetDriveMotorFunc(CuriosityWheelID id) const {
        return m_drive_motor_funcs[id];
    }
    /// Get rocker steer motor function (side: 0 for left and 1 for right).
    std::shared_ptr<MotionFunction_Const> GetRockerSteerMotorFunc(int side) const { return m_rocker_motor_funcs[side]; }
    /// Get bogie steer motor function (side: 0 for left and 1 for right).
    std::shared_ptr<MotionFunction_Const> GetBogieSteerMotorFunc(int side) const { return m_bogie_motor_funcs[side]; }

    /// Get drive motor.
    std::shared_ptr<MotionLinkMotorRotation> GetDriveMotor(CuriosityWheelID id) const { return m_drive_motors[id]; }
    /// Get rocker steer motor (side: 0 for left and 1 for right).
    std::shared_ptr<MotionLinkMotorRotation> GetRockerSteerMotor(int side) const { return m_rocker_motors[side]; }
    /// Get bogie steer motor (side: 0 for left and 1 for right).
    std::shared_ptr<MotionLinkMotorRotation> GetBogieSteerMotor(int side) const { return m_bogie_motors[side]; }

  private:
    /// Create the rover parts.
    void Create(CuriosityChassisType chassis_type, CuriosityWheelType wheel_type);

    MotionSystem* m_system;  ///< pointer to the Motion system

    bool m_initialized;  ///< flag indicating whether or not the rover was initialized

    std::shared_ptr<CuriosityChassis> m_chassis;                             ///< chassis
    std::array<std::shared_ptr<CuriosityWheel>, 6> m_wheels;                 ///< wheels (see CuriosityWheelID)
    std::array<std::shared_ptr<CuriosityRocker>, 2> m_rockers;               ///< suspension rockers (L/R)
    std::array<std::shared_ptr<CuriosityBogie>, 2> m_bogies;                 ///< suspension bogies (L/R)
    std::array<std::shared_ptr<CuriosityUpright>, 2> m_rocker_uprights;      ///< steering rocker uprights (L/R)
    std::array<std::shared_ptr<CuriosityUpright>, 2> m_bogie_uprights;       ///< steering bogie uprights (L/R)
    std::shared_ptr<CuriosityDifferentialBar> m_diff_bar;                    ///< differential bar
    std::array<std::shared_ptr<CuriosityDifferentialLink>, 3> m_diff_links;  ///< differential links (L/R)

    std::shared_ptr<MotionLinkLockRevolute> m_diff_joint;                    ///< joint connecting the differential bar
    std::array<std::shared_ptr<MotionLinkLockRevolute>, 2> m_rocker_joints;  ///< joints connecting suspension rockers (L/R)
    std::array<std::shared_ptr<MotionLinkLockRevolute>, 2> m_bogie_joints;   ///< joints connecting suspension bogies (L/R)

    std::array<std::shared_ptr<MotionLinkMotorRotation>, 2> m_rocker_motors;    ///< rocker steering motors
    std::array<std::shared_ptr<MotionLinkMotorRotation>, 2> m_bogie_motors;     ///< bogie steering motors
    std::array<std::shared_ptr<MotionFunction_Const>, 2> m_rocker_motor_funcs;  ///< rocker steering motor functions
    std::array<std::shared_ptr<MotionFunction_Const>, 2> m_bogie_motor_funcs;   ///< bogie steering motor functions

    std::array<std::shared_ptr<MotionLinkMotorRotation>, 6> m_drive_motors;       ///< drive motors
    std::array<std::shared_ptr<MotionFunction_Setpoint>, 6> m_drive_motor_funcs;  ///< drive motor functions

    std::array<std::shared_ptr<MotionShaft>, 6> m_drive_shafts;  ///< power shafts for torque-controlled drive mode

    std::shared_ptr<CuriosityDriver> m_driver;  ///< rover driver system

    std::shared_ptr<MotionMaterialSurface> m_default_material;  ///< common contact material for all non-wheel parts
    std::shared_ptr<MotionMaterialSurface> m_wheel_material;    ///< wheel contact material (shared across limbs)

    friend class CuriosityDCMotorControl;
};

// -----------------------------------------------------------------------------

/// 基类 definition for a Curiosity driver.
/// A derived class must implement the Update function to set the various motor controls at the current time.
/// Alternatively, a derived class may directly access the associate Curiosity rover and control it through different
/// means (such as applying torques to the wheel driveshafts).
class MOTION_MODELS_API CuriosityDriver {
  public:
    /// Type of drive motor control.
    enum class DriveMotorType {
        SPEED,  ///< angular speed
        TORQUE  ///< torque
    };
    virtual ~CuriosityDriver() {}

    /// Set current steering input (angle: negative for left turn, positive for right turn).
    /// This function sets the same steering angle for all steerable wheels.
    void SetSteering(double angle);

    /// Set current steering input (angle: negative for left turn, positive for right turn).
    /// This function sets the steering angle for the specified wheel.
    void SetSteering(double angle, CuriosityWheelID id);

    /// Indicate the control type for the drive motors.
    virtual DriveMotorType GetDriveMotorType() const = 0;

  protected:
    CuriosityDriver();

    /// 设置 current rover driver inputs.
    /// This function is called by the associated Curiosity at each rover Update. A derived class must update the values
    /// for the angular speeds for the drive motors, as well as the angles for the steering motors and the lift motors
    /// at the specified time. A positive steering input corresponds to a left turn and a negative value to a right
    /// turn.
    virtual void Update(double time) = 0;

    Curiosity* curiosity;  ///< associated Curiosity rover

    std::array<double, 6> drive_speeds;  ///< angular speeds for drive motors (positive for forward motion)
    std::array<double, 4> steer_angles;  ///< angles for steer motors (negative for left turn, positive for right turn)

    friend class Curiosity;
};

/// Concrete Curiosity driver class for a simple DC motor control.
/// This implements a simplistic DC motor control by directly applying torques to the rover's driveshafts.
/// Control of the steering is left to the caller (through SetSteering).
class MOTION_MODELS_API CuriosityDCMotorControl : public CuriosityDriver {
  public:
    CuriosityDCMotorControl();
    ~CuriosityDCMotorControl() {}

    /// Set motor stall torque for the specified wheel (default: 300).
    void SetMotorStallTorque(double torque, CuriosityWheelID id) { m_stall_torque[id] = torque; }

    /// Set DC motor no load speed (default: pi).
    void SetMotorNoLoadSpeed(double speed, CuriosityWheelID id) { m_no_load_speed[id] = speed; }

  private:
    virtual DriveMotorType GetDriveMotorType() const override { return DriveMotorType::TORQUE; }
    virtual void Update(double time) override;

    std::array<double, 6> m_stall_torque;   ///< stall torque of the motors
    std::array<double, 6> m_no_load_speed;  ///< no load speed of the motors
};

/// Concrete Curiosity speed driver.
/// This driver applies the same angular speed (ramped from 0 to a prescribed value) to all wheels.
class MOTION_MODELS_API CuriositySpeedDriver : public CuriosityDriver {
  public:
    CuriositySpeedDriver(double time_ramp, double speed);
    ~CuriositySpeedDriver() {}

  private:
    virtual DriveMotorType GetDriveMotorType() const override { return DriveMotorType::SPEED; }
    virtual void Update(double time) override;

    double m_ramp;
    double m_speed;
};

/// @} robot_模型s_curiosity

}  // namespace curiosity
}  // namespace motion

#endif
