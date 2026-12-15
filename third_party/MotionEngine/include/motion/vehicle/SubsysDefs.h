#ifndef MOTION_SUBSYS_DEFS_H
#define MOTION_SUBSYS_DEFS_H

#include <string>
#include <vector>

#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"

#include "motion/vehicle/ApiVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

// -----------------------------------------------------------------------------
// 工具函数 classes and structures for data exchange
// -----------------------------------------------------------------------------

/// Enum for the side (left/right) of a vehicle.
enum VehicleSide {
    LEFT = 0,  ///< left side of vehicle is always 0
    RIGHT = 1  ///< right side of vehicle is always 1
};

/// Enum for wheel location on spindle.
enum WheelLocation {
    SINGLE = 0,  ///< wheel on one side of a single-wheel axle
    INNER = 1,   ///< inner wheel on one side of a double-wheel axle
    OUTER = 2    ///< outer wheel on one side of a double-wheel axle
};

/// Structure to communicate a full body state.
struct BodyState {
    MotionVector<> pos;      ///< global position
    MotionQuaternion<> rot;  ///< orientation with respect to global frame
    MotionVector<> lin_vel;  ///< linear velocity, expressed in the global frame
    MotionVector<> ang_vel;  ///< angular velocity, expressed in the global frame
};

/// Vector of body state structures
typedef std::vector<BodyState> BodyStates;

/// Structure to communicate a full wheel body state.
/// In addition to the quantities communicated for a generic body, the wheel
/// state also includes the wheel angular speed about its axis of rotation.
struct WheelState {
    MotionVector<> pos;      ///< global position
    MotionQuaternion<> rot;  ///< orientation with respect to global frame
    MotionVector<> lin_vel;  ///< linear velocity, expressed in the global frame
    MotionVector<> ang_vel;  ///< angular velocity, expressed in the global frame
    double omega;        ///< wheel angular speed about its rotation axis
};

/// Vector of wheel state structures
typedef std::vector<WheelState> WheelStates;

/// Structure to communicate a set of generalized terrain contact forces (tire or track shoe).
struct TerrainForce {
    TerrainForce() : force(VNULL), point(VNULL), moment(VNULL) {}
    MotionVector<> force;   ///< force vector, epxressed in the global frame
    MotionVector<> point;   ///< global location of the force application point
    MotionVector<> moment;  ///< moment vector, expressed in the global frame
};

/// Vector of terrain conatct force structures.
typedef std::vector<TerrainForce> TerrainForces;

/// Driver (vehicle control) inputs.
struct DriverInputs {
    double m_转向;  ///< 转向 input [-1, +1]
    double m_throttle;  ///< throttle input [0, 1]
    double m_braking;   ///< braking input [0, 1]
};

// -----------------------------------------------------------------------------
// 工具函数 functor classes for force elements
// -----------------------------------------------------------------------------

/// 工具函数 class for specifying a linear translational spring force.
class MOTION_VEHICLE_API LinearSpringForce : public MotionLinkTSDA::ForceFunctor {
  public:
    LinearSpringForce(double k, double preload = 0);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_k;
    double m_f;
};

/// 工具函数 class for specifying a linear translational damper force.
class MOTION_VEHICLE_API LinearDamperForce : public MotionLinkTSDA::ForceFunctor {
  public:
    LinearDamperForce(double c, double preload = 0);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_c;
};

/// 工具函数 class for specifying a linear translational spring-damper force.
class MOTION_VEHICLE_API LinearSpringDamperForce : public MotionLinkTSDA::ForceFunctor {
  public:
    LinearSpringDamperForce(double k, double c, double preload = 0);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_k;
    double m_c;
    double m_f;
};

/// 工具函数 class for specifying a map translational spring force.
class MOTION_VEHICLE_API MapSpringForce : public MotionLinkTSDA::ForceFunctor {
  public:
    MapSpringForce(double preload = 0);
    MapSpringForce(const std::vector<std::pair<double, double>>& data, double preload = 0);
    void add_point(double x, double y);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    MotionFunction_Recorder m_map;
    double m_f;
};

/// 工具函数 class for specifying a map translational damper force.
class MOTION_VEHICLE_API MapDamperForce : public MotionLinkTSDA::ForceFunctor {
  public:
    MapDamperForce();
    MapDamperForce(const std::vector<std::pair<double, double>>& data);
    void add_point(double x, double y);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    MotionFunction_Recorder m_map;
};

/// 工具函数 class for specifying a map translational spring-damper force with pre-tension.
class MOTION_VEHICLE_API MapSpringDamperForce : public MotionLinkTSDA::ForceFunctor {
  public:
    MapSpringDamperForce(double preload = 0);
    MapSpringDamperForce(const std::vector<std::pair<double, double>>& dataK,
                         const std::vector<std::pair<double, double>>& dataC,
                         double preload = 0);
    void add_pointK(double x, double y);
    void add_pointC(double x, double y);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    MotionFunction_Recorder m_mapK;
    MotionFunction_Recorder m_mapC;
    double m_f;
};

/// 工具函数 class for specifying a map translational spring force with bump and rebound stop.
class MOTION_VEHICLE_API MapSpringBistopForce : public MotionLinkTSDA::ForceFunctor {
  public:
    MapSpringBistopForce(double spring_min_length, double spring_max_length, double preload = 0);
    MapSpringBistopForce(const std::vector<std::pair<double, double>>& data,
                         double spring_min_length,
                         double spring_max_length,
                         double preload = 0);
    void add_point(double x, double y);
    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    void setup_stop_maps();
    MotionFunction_Recorder m_map;
    MotionFunction_Recorder m_bump;
    MotionFunction_Recorder m_rebound;
    double m_min_length;
    double m_max_length;
    double m_f;
};

/// 工具函数 class for specifying a linear translational spring force with bump and rebound stop.
class MOTION_VEHICLE_API LinearSpringBistopForce : public MotionLinkTSDA::ForceFunctor {
  public:
    /// Use default bump stop and rebound stop maps
    LinearSpringBistopForce(double k, double min_length, double max_length, double preload = 0);

    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_k;
    double m_f;
    double m_min_length;
    double m_max_length;

    MotionFunction_Recorder m_bump;
    MotionFunction_Recorder m_rebound;
};

/// 工具函数 class for specifying a degressive translational damper force.
class MOTION_VEHICLE_API DegressiveDamperForce : public MotionLinkTSDA::ForceFunctor {
  public:
    /// Fallback to LinearDamperForce
    DegressiveDamperForce(double c_compression);

    /// Fallback to LinearDamperForce with different compression and expansion bins
    DegressiveDamperForce(double c_compression, double c_expansion);

    /// Different compression and expansion degressivity, same damper coefficient at origin
    DegressiveDamperForce(double c_compression, double degr_compression, double degr_expansion);

    /// Full parametrization
    DegressiveDamperForce(double c_compression, double degr_compression, double c_expansion, double degr_expansion);

    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_c_compression;
    double m_c_expansion;
    double m_degr_compression;
    double m_degr_expansion;
};

/// 工具函数 class for specifying a linear rotational spring torque.
class MOTION_VEHICLE_API LinearSpringTorque : public MotionLinkRSDA::TorqueFunctor {
  public:
    LinearSpringTorque(double k, double rest_angle = 0, double preload = 0);
    virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;

  private:
    double m_k;
    double m_t;
    double m_rest_angle;
};

/// 工具函数 class for specifying a linear rotational damper torque.
class MOTION_VEHICLE_API LinearDamperTorque : public MotionLinkRSDA::TorqueFunctor {
  public:
    LinearDamperTorque(double c);
    virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;

  private:
    double m_c;
};

/// 工具函数 class for specifying a linear rotational spring-damper torque.
class MOTION_VEHICLE_API LinearSpringDamperTorque : public MotionLinkRSDA::TorqueFunctor {
  public:
    LinearSpringDamperTorque(double k, double c, double rest_angle = 0, double preload = 0);
    virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;

  private:
    double m_k;
    double m_c;
    double m_t;
    double m_rest_angle;
};

/// 工具函数 class for specifying a map rotational spring torque.
class MOTION_VEHICLE_API MapSpringTorque : public MotionLinkRSDA::TorqueFunctor {
  public:
    MapSpringTorque(double rest_angle = 0, double preload = 0);
    MapSpringTorque(const std::vector<std::pair<double, double>>& data, double rest_angle = 0, double preload = 0);
    void add_point(double x, double y);
    virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;

  private:
    MotionFunction_Recorder m_map;
    double m_rest_angle;
    double m_t;
};

/// 工具函数 class for specifying a map rotational damper torque.
class MOTION_VEHICLE_API MapDamperTorque : public MotionLinkRSDA::TorqueFunctor {
  public:
    MapDamperTorque();
    MapDamperTorque(const std::vector<std::pair<double, double>>& data);
    void add_point(double x, double y);
    virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;

  private:
    MotionFunction_Recorder m_map;
};

// -----------------------------------------------------------------------------
// Enums and flags for wheeled and 履带式车辆s
// -----------------------------------------------------------------------------

/// Enum for visualization types.
enum class VisualizationType {
    NONE,        ///< no visualization
    PRIMITIVES,  ///< use primitve shapes
    MESH         ///< use meshes
};

/// Enum for available 轮胎模型s.
enum class TireModelType {
    RIGID,       ///< rigid tire (cylindrical)
    RIGID_MESH,  ///< rigid tire (mesh)
    FIALA,       ///< Fiala tire
    ANCF,        ///< ANCF shell element-based tire
    REISSNER,    ///< Reissner 6-field shell element-based tire
    FEA,         ///< FEA co-rotational tire
    PAC89,       ///< Pacejka 89 (magic formula) tire
    TMEASY,      ///< Tire Model Made Easy tire (G. Rill)
    PAC02        ///< Pacejka 02 (magic formula) tire
};

/// Enum for available 动力总成 model templates.
enum class PowertrainModelType {
    SHAFTS,      ///< 动力总成 based on MotionShaft elements
    SIMPLE_MAP,  ///< simple 动力总成 model (based on engine-map)
    SIMPLE,      ///< simple 动力总成 model (similar to a DC motor)
    SIMPLE_CVT   ///< simple cvt 动力总成 model (like a DC motor / CVT gearbox)
};

/// Enum for available wheeled-vehicle 悬架 model templates.
enum class SuspensionTypeWV {
    DOUBLE_WISHBONE,                  ///< double wishbone
    DOUBLE_WISHBONE_REDUCED,          ///< simplified double wishbone (constraint-based)
    HENDRICKSON_PRIMAXX,              ///< Hendrickson PRIMAXX (walking beam)
    LEAF_SPRING_AXLE,                 ///< leaf-spring solid axle
    SAE_LEAF_SPRING_AXLE,             ///< leaf-spring solid axle with kinematic leaf-spring model
    MACPHERSON_STRUT,                 ///< MacPherson strut
    MULTI_LINK,                       ///< multi-link
    RIGID_PINNED,                     ///< pinned rigid beam
    RIGID_SUSPENSION,                 ///< rigid 悬架
    SEMI_TRAILING_ARM,                ///< semi trailing arm
    SOLID_AXLE,                       ///< solid axle
    SOLID_THREE_LINK_AXLE,            ///< rigid 悬架 + 3 guiding links
    SOLID_BELLCRANK_THREE_LINK_AXLE,  ///< rigid suspension + 3 guiding linls + bellcrank 转向 mechanism
    THREE_LINK_IRS,                   ///< three-link independent rear 悬架
    TOE_BAR_LEAF_SPRING_AXLE,         ///< steerable leaf-spring solid axle
    SAE_TOE_BAR_LEAF_SPRING_AXLE      ///< steerable leaf-spring solid axle with kinematic leaf-spring model
};

/// Enum for available 制动器 model templates.
enum class BrakeType {
    SHAFTS,  ///< 制动器 model using a clutch between two shafts
    SIMPLE   ///< 制动器 model using a simple speed-dependent torque
};

/// Enum for available wheeled-vehicle 转向 model templates.
enum class SteeringTypeWV {
    PITMAN_ARM,         ///< Pitman arm (input to revolute joint)
    PITMAN_ARM_SHAFTS,  ///< Pitman arm with compliant column (input to 转向 wheel)
    RACK_PINION         ///< rack-pinion (input to pinion)
};

/// Enum for wheeled-vehicle 传动系统 types.
enum class DrivelineTypeWV {
    FWD,        ///< front-wheel drive
    RWD,        ///< rear-wheel drive
    AWD,        ///< all-wheel drive (4x4)
    AWD6,       ///< all-wheel drive (6x4 / 6x6 locked)
    AWD8,       ///< all-wheel drive (8x8)
    SIMPLE,     ///< simple kinematic 传动系统
    SIMPLE_XWD  ///< simple kinematic 传动系统 for more than 2 axles
};

/// Enum for tracked-vehicle 传动系统 types.
enum class DrivelineTypeTV {
    BDS,    ///< 制动器d differential steering
    SIMPLE  ///< simple kinematic 传动系统
};

/// Enumerations for 轮式车辆 collision families.
namespace WheeledCollisionFamily {
// Note: we cannot use strongly typed enums, since these are passed as integers
enum Enum {
    CHASSIS = 0,  ///< 底盘 collision family
    TIRES = 1     ///< collision family for tire systems
};
}  // namespace WheeledCollisionFamily

/// Enum for track shoe types.
enum class TrackShoeType {
    SINGLE_PIN,    ///< single-pin track shoe and sprocket
    DOUBLE_PIN,    ///< double-pin track shoe and sprocket
    BAND_BUSHING,  ///< rigid tooth-rigid web continuous band track shoe and sprocket
    BAND_ANCF      ///< rigid tooth-ANCF web continuous band track shoe and sprocket
};

/// Topology of the double-pin track shoe.
/// The "full" double-pin track shoe mechanism uses separate bodies for the left and right connector bodies.  The
/// "reduced" model uses a single connector body. The mass and inertia of the composite connector body in the reduced
/// model are calculated based on the provided values for an individual connector body.  Furthermore, the collision
/// geometry is the same, meaning both models of a double-pin track shoe can interact with the same type of sprocket.
enum class DoublePinTrackShoeType {
    TWO_CONNECTORS,  ///< two connector bodies
    ONE_CONNECTOR    ///< one connector body
};

/// Enum for guide pin (track shoe/roadwheel/idler).
enum class GuidePinType {
    CENTRAL_PIN,  ///< track shoes with central guiding pin and double wheels
    LATERAL_PIN   ///< track shoes with lateral guiding pins and single wheels
};

/// Enumerations for track collision flags.
namespace TrackedCollisionFlag {
// Note: we cannot use strongly typed enums since these are used as integers
enum Enum {
    NONE = 0,
    CHASSIS = 1 << 0,
    SPROCKET_LEFT = 1 << 1,
    SPROCKET_RIGHT = 1 << 2,
    IDLER_LEFT = 1 << 3,
    IDLER_RIGHT = 1 << 4,
    WHEELS_LEFT = 1 << 5,
    WHEELS_RIGHT = 1 << 6,
    SHOES_LEFT = 1 << 7,
    SHOES_RIGHT = 1 << 8,
    ROLLERS_LEFT = 1 << 9,
    ROLLERS_RIGHT = 1 << 10,
    ALL = 0xFFFF
};
}  // namespace TrackedCollisionFlag

/// Enumerations for 履带式车辆 collision families.
namespace TrackedCollisionFamily {
// Note: we cannot use strongly typed enums, since these are passed as integers
enum Enum {
    CHASSIS = 0,  ///< 底盘 collision family
    IDLERS = 1,   ///< collision family for idler subsystems
    WHEELS = 2,   ///< collision family for road-wheel assemblies
    ROLLERS = 3,  ///< collision family for roller subsystems
    SHOES = 4     ///< collision family for track shoe subsystems
};
}  // namespace TrackedCollisionFamily

/// Flags for output (log/debug).
/// These flags can be bit-wise ORed and used as a mask.
enum OutputInformation {
    OUT_SPRINGS = 1 << 0,      ///< 悬架 spring information
    OUT_SHOCKS = 1 << 1,       ///< 悬架 shock information
    OUT_CONSTRAINTS = 1 << 2,  ///< constraint violation information
    OUT_TESTRIG = 1 << 3       ///< test-rig specific information
};

/// Identifiers for specific component bodies.
enum BodyID {
    CHASSIS_BODY = -99990,
    SPROCKET_BODY = -99991,
    IDLER_BODY = -99992,
    WHEEL_BODY = -99993,
    ROLER_BODY = -99994,
    SHOE_BODY = -99995
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
