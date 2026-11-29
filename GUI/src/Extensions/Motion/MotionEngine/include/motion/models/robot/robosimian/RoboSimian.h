#ifndef ROBOSIMIAN_H
#define ROBOSIMIAN_H

#include <array>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "motion/assets/Color.h"
#include "motion/physics/LinkMotorRotation.h"
#include "motion/physics/System.h"

#include "motion/models/ApiModels.h"

namespace motion {

/// Namespace with classes for the RoboSimian 模型.
namespace robosimian {

/// @addtogroup robot_模型s_robosimian
/// @{

// -----------------------------------------------------------------------------
// Various definitions
// -----------------------------------------------------------------------------

/// RoboSimian limb identifiers.
enum LimbID {
    FR = 0,  ///< front right
    RR = 1,  ///< rear right
    RL = 2,  ///< rear left
    FL = 3   ///< front left
};

/// Visualization type for a RoboSimian part.
enum class VisualizationType {
    NONE,       ///< no visualization
    COLLISION,  ///< render primitive collision shapes
    MESH        ///< render meshes
};

/// RoboSimian collision families.
namespace CollisionFamily {
enum Enum {
    LIMB_FR = 1,  ///< front-right limb
    LIMB_RR = 2,  ///< rear-right limb
    LIMB_RL = 3,  ///< rear-left limb
    LIMB_FL = 4,  ///< front-left limb
    CHASSIS = 5,  ///< chassis (torso)
    SLED = 6,     ///< sled
    WHEEL_DD = 7  ///< direct-drive wheels
};
}

/// RoboSimian collision flags (specify which part carries collision shapes).
namespace CollisionFlags {
enum Enum {
    NONE = 0,          ///< no collision shapes on any body
    CHASSIS = 1 << 0,  ///< chassis (torso)
    SLED = 1 << 1,     ///< sled
    LIMBS = 1 << 2,    ///< all limb bodies (excluding final wheels)
    WHEELS = 1 << 3,   ///< all wheels
    ALL = 0xFFFF       ///< collision enabled on all bodies
};
}

/// RoboSimian actuation modes.
enum class ActuationMode {
    ANGLE,  ///< prescribe time-series for joint angle
    SPEED   ///< prescribe time-series for joint angular speed
};

/// RoboSimian locomotion modes.
enum class LocomotionMode {
    WALK,      ///< walking
    SCULL,     ///< crawl/slide on the sled
    INCHWORM,  ///< inchworm-type movement
    DRIVE      ///< driving
};

// -----------------------------------------------------------------------------
// Definition of a part (body + collision shapes + visualization assets)
// -----------------------------------------------------------------------------

struct MOTION_MODELS_API BoxShape {
    BoxShape(const motion::MotionVector<>& pos, const motion::MotionQuaternion<>& rot, const motion::MotionVector<>& dims)
        : m_pos(pos), m_rot(rot), m_dims(dims) {}
    motion::MotionVector<> m_pos;
    motion::MotionQuaternion<> m_rot;
    motion::MotionVector<> m_dims;
};

struct MOTION_MODELS_API SphereShape {
    SphereShape(const motion::MotionVector<>& pos, double radius) : m_pos(pos), m_radius(radius) {}
    motion::MotionVector<> m_pos;
    double m_radius;
};

struct MOTION_MODELS_API CylinderShape {
    CylinderShape(const motion::MotionVector<>& pos, const motion::MotionQuaternion<>& rot, double radius, double length)
        : m_pos(pos), m_rot(rot), m_radius(radius), m_length(length) {}
    motion::MotionVector<> m_pos;
    motion::MotionQuaternion<> m_rot;
    double m_radius;
    double m_length;
};

struct MOTION_MODELS_API MeshShape {
    enum class Type { CONVEX_HULL, TRIANGLE_SOUP, NODE_CLOUD };
    MeshShape(const motion::MotionVector<>& pos, const motion::MotionQuaternion<>& rot, const std::string& name, Type type)
        : m_pos(pos), m_rot(rot), m_name(name), m_type(type) {}
    motion::MotionVector<> m_pos;
    motion::MotionQuaternion<> m_rot;
    std::string m_name;
    Type m_type;
};

/// RoboSimian part.
/// A robot part encapsulates a Motion body with its collision and visualization shapes.
class MOTION_MODELS_API RS_Part {
  public:
    RS_Part(const std::string& name, std::shared_ptr<MotionMaterialSurface> mat, motion::MotionSystem* system);
    virtual ~RS_Part() {}

    const std::string& GetName() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }
    void SetVisualizationType(VisualizationType vis);

    std::shared_ptr<motion::MotionBodyAuxRef> GetBody() const { return m_body; }
    const motion::MotionVector<>& GetPos() const { return m_body->GetFrame_REF_to_abs().GetPos(); }
    const motion::MotionQuaternion<>& GetRot() const { return m_body->GetFrame_REF_to_abs().GetRot(); }

  protected:
    void AddVisualizationAssets(VisualizationType vis);
    void AddCollisionShapes();

    std::string m_name;                            ///< subsystem name
    std::shared_ptr<motion::MotionBodyAuxRef> m_body;  ///< rigid body
    std::shared_ptr<MotionMaterialSurface> m_mat;      ///< contact material (shared among all shapes)
    std::vector<BoxShape> m_boxes;                 ///< set of collision boxes
    std::vector<SphereShape> m_spheres;            ///< set of collision spheres
    std::vector<CylinderShape> m_cylinders;        ///< set of collision cylinders
    std::vector<MeshShape> m_meshes;               ///< set of collision meshes
    std::string m_mesh_name;                       ///< visualization mesh name
    motion::MotionVector<> m_offset;                   ///< offset for visualization mesh
    motion::MotionColor m_color;                       ///< visualization asset color

    friend class RoboSimian;
    friend class RS_Limb;
};

// -----------------------------------------------------------------------------
// Robot chassis (torso)
// -----------------------------------------------------------------------------

/// RoboSimian chassis (torso).
class MOTION_MODELS_API RS_Chassis : public RS_Part {
  public:
    RS_Chassis(const std::string& name, bool fixed, std::shared_ptr<MotionMaterialSurface> mat, motion::MotionSystem* system);
    ~RS_Chassis() {}

    /// Initialize the chassis at the specified (absolute) position.
    void Initialize(const motion::MotionCoordsys<>& pos);

    /// Enable/disable collision for the sled (Default: false).
    void SetCollide(bool state);

  private:
    /// Translate the chassis by the specified value.
    void Translate(const motion::MotionVector<>& shift);

    bool m_collide;  ///< true if collision enabled

    friend class RoboSimian;
};

// -----------------------------------------------------------------------------
// Robot sled (fixed to chassis)
// -----------------------------------------------------------------------------

/// RoboSimian sled (attached to chassis).
class MOTION_MODELS_API RS_Sled : public RS_Part {
  public:
    RS_Sled(const std::string& name, std::shared_ptr<MotionMaterialSurface> mat, motion::MotionSystem* system);
    ~RS_Sled() {}

    /// Initialize the sled at the specified position (relative to the chassis).
    void Initialize(std::shared_ptr<motion::MotionBodyAuxRef> chassis,  ///< chassis body
                    const motion::MotionVector<>& xyz,                  ///< location (relative to chassis)
                    const motion::MotionVector<>& rpy                   ///< roll-pitch-yaw (relative to chassis)
    );

    /// Enable/disable collision for the sled (default: true).
    void SetCollide(bool state);

  private:
    /// Translate the sled by the specified value.
    void Translate(const motion::MotionVector<>& shift);

    bool m_collide;  ///< true if collision enabled

    friend class RoboSimian;
};

// -----------------------------------------------------------------------------
// Direct-drive robot wheels (not used in current 模型)
// -----------------------------------------------------------------------------

/// RoboSimian direct-drive wheel.
/// Note that this part is not used in the current 模型.
class MOTION_MODELS_API RS_WheelDD : public RS_Part {
  public:
    RS_WheelDD(const std::string& name, int id, std::shared_ptr<MotionMaterialSurface> mat, motion::MotionSystem* system);
    ~RS_WheelDD() {}

    /// Initialize the direct-drive wheel at the specified position (relative to the chassis).
    void Initialize(std::shared_ptr<motion::MotionBodyAuxRef> chassis,  ///< chassis body
                    const motion::MotionVector<>& xyz,                  ///< location (relative to chassis)
                    const motion::MotionVector<>& rpy                   ///< roll-pitch-yaw (relative to chassis)
    );
};

// -----------------------------------------------------------------------------
// Robot limb components
// -----------------------------------------------------------------------------

/// RoboSimian link.
/// A robot link encapsulates information for a body in a robot limb.
class MOTION_MODELS_API Link {
  public:
    Link(const std::string& mesh_name,             ///< name of associated mesh
         const motion::MotionVector<>& offset,         ///< mesh offset
         const motion::MotionColor& color,             ///< mesh color
         double mass,                              ///< link mass
         const motion::MotionVector<>& com,            ///< location of COM
         const motion::MotionVector<>& inertia_xx,     ///< moments of inertia
         const motion::MotionVector<>& inertia_xy,     ///< products of inertia
         const std::vector<CylinderShape>& shapes  ///< list of collision shapes
         )
        : m_mesh_name(mesh_name),
          m_offset(offset),
          m_color(color),
          m_mass(mass),
          m_com(com),
          m_inertia_xx(inertia_xx),
          m_inertia_xy(inertia_xy),
          m_shapes(shapes) {}

  private:
    std::string m_mesh_name;
    motion::MotionVector<> m_offset;
    motion::MotionColor m_color;
    double m_mass;
    motion::MotionVector<> m_com;
    motion::MotionVector<> m_inertia_xx;
    motion::MotionVector<> m_inertia_xy;
    std::vector<CylinderShape> m_shapes;

    friend class RS_Limb;
};

struct MOTION_MODELS_API LinkData {
    LinkData(std::string myname, Link mylink, bool inc) : name(myname), link(mylink), include(inc) {}
    ////LinkData(LinkData&&) {}

    std::string name;
    Link link;
    bool include;
};

struct MOTION_MODELS_API JointData {
    std::string name;
    std::string linkA;
    std::string linkB;
    bool fixed;
    motion::MotionVector<> xyz;
    motion::MotionVector<> rpy;
    motion::MotionVector<> axis;
};

/// RoboSimian limb.
/// A robot limb represents a multibody chain composed of robot links and joints.
class MOTION_MODELS_API RS_Limb {
  public:
    RS_Limb(const std::string& name,                       ///< limb name
            LimbID id,                                     ///< limb ID
            const LinkData data[],                         ///< data for limb links
            std::shared_ptr<MotionMaterialSurface> wheel_mat,  ///< contact material for the limb wheel
            std::shared_ptr<MotionMaterialSurface> link_mat,   ///< contact material for the limb links
            motion::MotionSystem* system                       ///< containing system
    );
    ~RS_Limb() {}

    /// Initialize the limb at the specified position (relative to the chassis).
    void Initialize(std::shared_ptr<motion::MotionBodyAuxRef> chassis,  ///< chassis body
                    const motion::MotionVector<>& xyz,                  ///< location (relative to chassis)
                    const motion::MotionVector<>& rpy,                  ///< roll-pitch-yaw (relative to chassis)
                    CollisionFamily::Enum collision_family,         ///< collision family
                    ActuationMode wheel_mode                        ///< motor type for wheel actuation
    );

    /// Set visualization type for all limb links.
    void SetVisualizationType(VisualizationType vis);

    /// Enable/disable collision on all links, except final wheel (default: false).
    void SetCollideLinks(bool state);

    /// Enable/disable collision for final wheel (default: true).
    void SetCollideWheel(bool state);

    /// 获取 total mass of this limb.
    double GetMass() const;

    /// 获取一个 handle to the wheel body.
    std::shared_ptr<motion::MotionBodyAuxRef> GetWheelBody() const { return m_wheel->GetBody(); }

    /// Get location of the wheel body.
    const motion::MotionVector<>& GetWheelPos() const { return m_wheel->GetPos(); }

    /// 获取一个ngular velocity of the wheel body (expressed in local coordinates).
    motion::MotionVector<> GetWheelAngVelocity() const { return m_wheel->GetBody()->GetWvel_loc(); }

    /// Get wheel angle.
    double GetWheelAngle() const { return m_wheel_motor->GetMotorRot(); }

    /// Get wheel angular speed.
    double GetWheelOmega() const { return m_wheel_motor->GetMotorRot_dt(); }

    /// 获取一个ngle for specified motor.
    /// Motors are named "joint1", "joint2", ... , "joint8", starting at the chassis.
    double GetMotorAngle(const std::string& motor_name) const;

    /// 获取一个ngular speed for specified motor.
    /// Motors are named "joint1", "joint2", ... , "joint8", starting at the chassis.
    double GetMotorOmega(const std::string& motor_name) const;

    /// 获取一个ctuator reaction torque [Nm] for specified motor.
    /// Motors are named "joint1", "joint2", ... , "joint8", starting at the chassis.
    double GetMotorTorque(const std::string& motor_name) const;

    /// 获取一个ngles for all 8 limb motors.
    std::array<double, 8> GetMotorAngles();

    /// 获取一个ngular velocities for all 8 limb motors.
    std::array<double, 8> GetMotorOmegas();

    /// 获取一个ctuator torques for all 8 limb motors.
    std::array<double, 8> GetMotorTorques();

    /// Get current motor actuations.
    void GetMotorActuations(std::array<double, 8>& angles, std::array<double, 8>& speeds);

    /// 设置一个ctivation for given motor at current time.
    void Activate(const std::string& motor_name, double time, double val);

    /// 设置一个ctivations for all motors at current time.
    void Activate(double time, const std::array<double, 8>& vals);

  private:
    /// Translate the limb bodies by the specified value.
    void Translate(const motion::MotionVector<>& shift);

    std::string m_name;
    std::unordered_map<std::string, std::shared_ptr<RS_Part>> m_links;
    std::unordered_map<std::string, std::shared_ptr<motion::MotionLink>> m_joints;
    std::unordered_map<std::string, std::shared_ptr<motion::MotionLinkMotorRotation>> m_motors;
    std::shared_ptr<RS_Part> m_wheel;
    std::shared_ptr<motion::MotionLinkMotorRotation> m_wheel_motor;

    bool m_collide_links;  ///< collide flag for all links (except final wheel)
    bool m_collide_wheel;  ///< collide flag for the final wheel

    friend class RoboSimian;
};

// -----------------------------------------------------------------------------
// Definition of the RoboSimian robot
// -----------------------------------------------------------------------------

class ContactManager;
class ContactMaterial;
class RS_Driver;

/// RoboSimian robot 模型.
/// The robot 模型 consists of a chassis (torso) with an attached sled and four limbs (legs).
class MOTION_MODELS_API RoboSimian {
  public:
    /// Construct a RoboSimian with an implicit Motion system.
    RoboSimian(motion::MotionContactMethod contact_method,  ///< contact formulation (SMC or NSC)
               bool has_sled = false,                   ///< true if robot has sled body attached to chassis
               bool fixed = false                       ///< true if robot chassis fixed to ground
    );

    /// Construct a RoboSimian within the specified Motion system.
    RoboSimian(motion::MotionSystem* system,  ///< containing system
               bool has_sled = false,     ///< true if robot has sled body attached to chassis
               bool fixed = false         ///< true if robot chassis fixed to ground
    );

    ~RoboSimian();

    /// 获取 containing system.
    motion::MotionSystem* GetSystem() { return m_system; }

    /// 设置一个ctuation type for wheel motors (default: SPEED).
    void SetMotorActuationMode(ActuationMode mode) { m_wheel_mode = mode; }

    /// Set collision flags for the various subsystems.
    /// By default, collision is enabled for the sled and wheels only.
    /// The 'flags' argument can be any of the CollisionFlag enums, or a combination thereof (using bit-wise operators).
    void SetCollide(int flags);

    /// Set coefficients of friction for sled-terrain and wheel-terrain contacts.
    /// Default values: 0.8.
    void SetFrictionCoefficients(float sled_friction, float wheel_friction);

    /// Attach a driver system.
    void SetDriver(std::shared_ptr<RS_Driver> driver);

    /// Set visualization type for chassis subsystem.
    void SetVisualizationTypeChassis(VisualizationType vis);
    /// Set visualization type for sled subsystem.
    void SetVisualizationTypeSled(VisualizationType vis);
    /// Set visualization type for all limb subsystems.
    void SetVisualizationTypeLimbs(VisualizationType vis);
    /// Set visualization type for thr specified limb subsystem.
    void SetVisualizationTypeLimb(LimbID id, VisualizationType vis);
    /// Set visualization type for all wheel subsystem.
    void SetVisualizationTypeWheels(VisualizationType vis);

    /// Set output directory.
    void SetOutputDirectory(const std::string& outdir, const std::string& root = "results");

    /// 获取 total mass of the robot.
    double GetMass() const;

    /// 获取一个 handle to the robot's chassis subsystem.
    std::shared_ptr<RS_Chassis> GetChassis() const { return m_chassis; }

    /// 获取一个 handle to the robot's chassis body.
    std::shared_ptr<motion::MotionBodyAuxRef> GetChassisBody() const { return m_chassis->GetBody(); }

    /// Get location of the chassis body.
    const motion::MotionVector<>& GetChassisPos() const { return m_chassis->GetPos(); }

    /// Get orientation of the chassis body.
    const motion::MotionQuaternion<>& GetChassisRot() const { return m_chassis->GetRot(); }

    /// 获取一个 handle to the robot's sled subsystem.
    std::shared_ptr<RS_Sled> GetSled() const { return m_sled; }

    /// 获取一个 handle to the robot's sled body.
    std::shared_ptr<motion::MotionBodyAuxRef> GetSledBody() const { return m_sled->GetBody(); }

    /// 获取一个 handle to the robot's specified limb subsystem.
    std::shared_ptr<RS_Limb> GetLimb(LimbID id) const { return m_limbs[id]; }

    /// 获取一个 handle to the wheel body for the specified limb.
    std::shared_ptr<motion::MotionBodyAuxRef> GetWheelBody(LimbID id) const { return m_limbs[id]->GetWheelBody(); }

    /// Get location of the wheel body for the specified limb.
    const motion::MotionVector<>& GetWheelPos(LimbID id) const { return m_limbs[id]->GetWheelPos(); }

    /// 获取一个ngular velocity of the wheel body for the specified limb (expressed in local coordinates).
    motion::MotionVector<> GetWheelAngVelocity(LimbID id) const { return m_limbs[id]->GetWheelAngVelocity(); }

    /// Get wheel angle for the specified limb.
    double GetWheelAngle(LimbID id) const { return m_limbs[id]->GetWheelAngle(); }

    /// Get wheel angular speed for the specified limb.
    double GetWheelOmega(LimbID id) const { return m_limbs[id]->GetWheelOmega(); }

    /// 获取一个ngles for all 8 limb motors.
    std::array<double, 8> GetMotorAngles(LimbID id) { return m_limbs[id]->GetMotorAngles(); }

    /// 获取一个ngular velocities for all 8 limb motors.
    std::array<double, 8> GetMotorOmegas(LimbID id) { return m_limbs[id]->GetMotorOmegas(); }

    /// 获取一个ctuator torques for all 8 limb motors.
    std::array<double, 8> GetMotorTorques(LimbID id) { return m_limbs[id]->GetMotorTorques(); }

    /// Access the chassis contact material.
    std::shared_ptr<MotionMaterialSurface> GetChassisContactMaterial() { return m_chassis_material; }

    /// Access the sled contact material.
    std::shared_ptr<MotionMaterialSurface> GetSledContactMaterial() { return m_sled_material; }

    /// Access the wheel contact material. Note that this material is shared by all wheels.
    std::shared_ptr<MotionMaterialSurface> GetWheelContactMaterial() { return m_wheel_material; }

    /// Access the wheelDD contact material. Note that this material is shared by all DD wheels.
    std::shared_ptr<MotionMaterialSurface> GetWheelDDContactMaterial() { return m_wheelDD_material; }

    /// Access the link contact material. Note that this material is shared by all non-wheel links.
    std::shared_ptr<MotionMaterialSurface> GetLinkContactMaterial() { return m_link_material; }

    /// Initialize the robot at the specified chassis position and orientation.
    void Initialize(const motion::MotionCoordsys<>& pos);

    /// Directly activate the specified motor on the specified limb.
    void Activate(LimbID id, const std::string& motor_name, double time, double val);

    /// Advance dynamics of underlying system.
    /// If a driver system is specified, apply motor actuations at current time.
    void DoStepDynamics(double step);

    /// Translate all robot bodies by the specified value.
    void Translate(const motion::MotionVector<>& shift);

    /// Output current data.
    void Output();

    /// Report current contacts for all robot parts.
    void ReportContacts();

  private:
    void Create(bool has_sled, bool fixed);

    motion::MotionSystem* m_system;  ///< pointer to the Motion system
    bool m_owns_system;          ///< true if system created at construction

    std::shared_ptr<RS_Chassis> m_chassis;          ///< robot chassis
    std::shared_ptr<RS_Sled> m_sled;                ///< optional sled attached to chassis
    std::vector<std::shared_ptr<RS_Limb>> m_limbs;  ///< robot limbs
    ////std::shared_ptr<RS_WheelDD> m_wheel_left;       ///< left DD wheel
    ////std::shared_ptr<RS_WheelDD> m_wheel_right;      ///< right DD wheel

    ActuationMode m_wheel_mode;  ///< type of actuation for wheel motor

    std::shared_ptr<MotionMaterialSurface> m_chassis_material;  ///< chassis contact material
    std::shared_ptr<MotionMaterialSurface> m_sled_material;     ///< sled contact material
    std::shared_ptr<MotionMaterialSurface> m_wheel_material;    ///< wheel contact material (shared across limbs)
    std::shared_ptr<MotionMaterialSurface> m_link_material;     ///< link contact material (shared across limbs)
    std::shared_ptr<MotionMaterialSurface> m_wheelDD_material;  ///< wheelDD contact material (shared across limbs)

    float m_wheel_friction;  ///< coefficient of friction wheel-terrain (used in material_override)
    float m_sled_friction;   ///< coefficient of friction sled-terrain (used in material_override)

    std::shared_ptr<RS_Driver> m_driver;   ///< robot driver system
    ContactManager* m_contact_reporter;    ///< contact reporting callback class
    ContactMaterial* m_material_override;  ///< contact material override callback class

    std::string m_outdir;     ///< path of output directory
    std::string m_root;       ///< prefix of output filenames
    std::ofstream m_outf[4];  ///< output file streams (one per limb)

    friend class ContactMaterial;
};

// -----------------------------------------------------------------------------
// RoboSimian driver classes
// -----------------------------------------------------------------------------

typedef std::array<std::array<double, 8>, 4> Actuation;

/// Driver for the RoboSimian robot.
class MOTION_MODELS_API RS_Driver {
  public:
    /// Driving phases.
    enum Phase { POSE, HOLD, START, CYCLE, STOP };

    RS_Driver(const std::string& filename_start,  ///< name of file with joint actuations for start phase
              const std::string& filename_cycle,  ///< name of file with joint actuations for cycle phase
              const std::string& filename_stop,   ///< name of file with joint actuations for stop phase
              bool repeat = false                 ///< true if cycle phase is looped
    );

    ~RS_Driver();

    /// Specify time intervals to assume and then hold the initial pose.
    void SetTimeOffsets(double time_pose, double time_hold);

    /// 返回 current limb motor actuations.
    Actuation GetActuation() { return m_actuations; }

    /// Directly feed actuations to the motors.
    void SetActuation(Actuation ext_act) { m_actuations = ext_act; }

    /// 设置 driving mode to accept external inputs.
    void SetDrivingMode(bool drivemode) { driven = drivemode; }

    /// 设置 motor type (setpoint/torque).
    void UseTorqueMotors(bool use_tm) { torque_actuated = use_tm; }

    /// 返回 current phase
    std::string GetCurrentPhase() const { return m_phase_names[m_phase]; }

    /// 类：用于 be used as callback interface for user-defined actions at phase changes.
    class MOTION_MODELS_API PhaseChangeCallback {
      public:
        virtual ~PhaseChangeCallback() {}
        /// Function called on each phase change.
        virtual void OnPhaseChange(RS_Driver::Phase old_phase, RS_Driver::Phase new_phase) = 0;
    };

    /// Register a phase-change callback object.
    void RegisterPhaseChangeCallback(PhaseChangeCallback* callback) { m_callback = callback; }

  private:
    void Update(double time);
    void LoadDataLine(double& time, Actuation& activations);

    std::ifstream m_ifs_start;        ///< input file stream for start phase
    std::ifstream m_ifs_cycle;        ///< input file stream for cycle phase
    std::ifstream m_ifs_stop;         ///< input file stream for stop phase
    std::ifstream* m_ifs;             ///< active input file stream
    double m_time_pose;               ///< time interval to assume initial pose
    double m_time_hold;               ///< time interval to hold initial pose
    double m_offset;                  ///< current time offset in input files
    bool m_repeat;                    ///< repeat cycle
    Phase m_phase;                    ///< current phase
    double m_time_1;                  ///< time for cached actuations
    double m_time_2;                  ///< time for cached actuations
    Actuation m_actuations_1;         ///< cached actuations (before)
    Actuation m_actuations_2;         ///< cached actuations (after)
    Actuation m_actuations;           ///< current actuations
    PhaseChangeCallback* m_callback;  ///< user callback for phase change
    bool driven = false;           ///< true if the driver is expecting external inputs instead of reading from a file
    bool torque_actuated = false;  ///< true if using torque actuation instead of setpoints

    static const std::string m_phase_names[5];  ///< names of various driver phases

    friend class RoboSimian;
};

/// Robot driver callback to keep track of average speed and distance between phase changes.
class MOTION_MODELS_API RS_DriverCallback : public RS_Driver::PhaseChangeCallback {
  public:
    RS_DriverCallback(RoboSimian* robot) : m_start_x(0), m_start_time(0), m_robot(robot) {}
    virtual void OnPhaseChange(RS_Driver::Phase old_phase, RS_Driver::Phase new_phase) override;

    /// Get distance traveled from last phase change.
    double GetDistance() const { return m_robot->GetChassisPos().x() - m_start_x; }
    /// Get time elapsed since last phase change.
    double GetDuration() const { return m_robot->GetSystem()->GetMotionTime() - m_start_time; }
    /// 获取一个verage robot speed since last phase change.
    double GetAvgSpeed() const { return GetDistance() / GetDuration(); }

    double m_start_x;     ///< location at start of current phase
    double m_start_time;  ///< time at start of current phase

  private:
    RoboSimian* m_robot;
};

/// @} robot_模型s_robosimian

}  // namespace robosimian
}  // namespace motion
#endif
