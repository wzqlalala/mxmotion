// 运动学、约束及驱动的统一测量定义。采用 mm-kg-s 一致单位，角度量为 rad。
// 只读求值，禁止在试算步累加计数、展开转角或改变控制器状态。
#pragma once

#include "motion/physics/System.h"
#include "motion/physics/Body.h"
#include "motion/physics/MeasurementGeometry.h"

#include <array>
#include <algorithm>
#include <limits>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace motion {
namespace measure {


enum class Quantity {
    Position, Velocity, Acceleration, EulerYXZ, AngularVelocity, AngularAcceleration,
    Distance, DistanceRate, DistanceAcceleration, RelativePosition, RelativeVelocity,
    RelativeAcceleration, SignedPlaneDistance, SurfaceDistance, FeatureDistance, Twist,
    JointForce, JointTorque, JointForceOnI, JointTorqueOnI, JointCoordinate, JointRate,
    DriveForce, DriveTorque, DriveReactionForce, DriveReactionTorque,
    DriveInput, DriveSpeed, DriveAcceleration,
    LoadSigned, LoadMagnitude, LoadForceI, LoadForceJ, LoadTorqueI, LoadTorqueJ,
    LoadCoordinate, LoadDeformation, LoadRate, ScalarChannel, SwingAngle
};
enum class Component { Scalar, X, Y, Z, Magnitude };
enum class Availability { State, Acceleration, Recorded };

struct Point {
    int body = -1;                         ///< -1 表示世界，其余为稳定运动体编号
    Vector local_mm = Vector(0, 0, 0);      ///< 相对体质心的局部坐标
};

struct Definition {
    Quantity quantity = Quantity::Distance;
    Point a, b;                           ///< 距离从 A 指向 B，点面测量以 A 为点，B 为面原点
    int source = -1;                      ///< 运动副或驱动编号
    int axes = -1;                        ///< 表达坐标系所在体，仅变换分量，不改变物理量
    int axisBody = -1;
    Vector axis = Vector(0, 0, 1);
    bool rotational = false;               ///< 驱动或副的广义量是角度
    std::shared_ptr<const std::vector<Triangle>> surface_mm; ///< B 所在体局部三角面片
    std::shared_ptr<const FeatureGeometry> geometryA_mm, geometryB_mm; ///< 原点随体，保留边界
    bool shiftMoment = false;
    Point momentPoint;
    Vector axisB = Vector(0, 0, 1); ///< 摆角测量的 B 体局部轴，A 体使用 axis
    std::string outputKey;                ///< 标准力元 TYPE:id 或注册的标量通道名称
    std::string outputUnit;               ///< 引擎通道自身的单位

};

inline bool isVector(Quantity q) {
    using Q = Quantity;
    switch (q) {
        case Q::Position: case Q::Velocity: case Q::Acceleration: case Q::EulerYXZ:
        case Q::AngularVelocity: case Q::AngularAcceleration:
        case Q::RelativePosition: case Q::RelativeVelocity: case Q::RelativeAcceleration:
        case Q::JointForce: case Q::JointTorque: case Q::JointForceOnI: case Q::JointTorqueOnI:
        case Q::DriveForce: case Q::DriveTorque: case Q::DriveReactionForce: case Q::DriveReactionTorque:
        case Q::LoadForceI: case Q::LoadForceJ: case Q::LoadTorqueI: case Q::LoadTorqueJ:
            return true;
        default: return false;
    }
}

inline Availability availability(Quantity q) {
    using Q = Quantity;
    switch (q) {
        case Q::Acceleration: case Q::AngularAcceleration: case Q::DistanceAcceleration:
        case Q::RelativeAcceleration: return Availability::Acceleration;
        case Q::Position: case Q::Velocity: case Q::EulerYXZ: case Q::AngularVelocity:
        case Q::Distance: case Q::DistanceRate: case Q::RelativePosition: case Q::RelativeVelocity:
        case Q::SignedPlaneDistance: case Q::SurfaceDistance: case Q::FeatureDistance: case Q::Twist: case Q::SwingAngle: return Availability::State;
        default: return Availability::Recorded;
    }
}

inline const char* unit(const Definition& d) {
    using Q = Quantity;
    switch (d.quantity) {
        case Q::Velocity: case Q::DistanceRate: case Q::RelativeVelocity: return "mm/s";
        case Q::Acceleration: case Q::DistanceAcceleration: case Q::RelativeAcceleration: return "mm/s^2";
        case Q::EulerYXZ: case Q::Twist: case Q::SwingAngle: return "rad";
        case Q::AngularVelocity: return "rad/s";
        case Q::AngularAcceleration: return "rad/s^2";
        case Q::JointForce: case Q::JointForceOnI: case Q::DriveForce: case Q::DriveReactionForce: return "mN";
        case Q::JointTorque: case Q::JointTorqueOnI: case Q::DriveTorque: case Q::DriveReactionTorque: return "mN*mm";
        case Q::JointCoordinate: case Q::DriveInput: return d.rotational ? "rad" : "mm";
        case Q::JointRate: case Q::DriveSpeed: return d.rotational ? "rad/s" : "mm/s";
        case Q::DriveAcceleration: return d.rotational ? "rad/s^2" : "mm/s^2";
        case Q::LoadSigned: case Q::LoadMagnitude: return d.rotational ? "mN*mm" : "mN";
        case Q::LoadForceI: case Q::LoadForceJ: return "mN";
        case Q::LoadTorqueI: case Q::LoadTorqueJ: return "mN*mm";
        case Q::LoadCoordinate: case Q::LoadDeformation: return d.rotational ? "rad" : "mm";
        case Q::LoadRate: return d.rotational ? "rad/s" : "mm/s";
        case Q::ScalarChannel: return d.outputUnit.c_str();
        default: return "mm";
    }
}

struct Sample {
    Vector value = Vector(0, 0, 0);
    bool vector = false;

    explicit Sample(double x) : value(x, 0, 0) { check(); }
    explicit Sample(const Vector& v) : value(v), vector(true) { check(); }

    double select(Component c) const {
        if (!vector && c == Component::Scalar) return value.x();
        if (!vector || c == Component::Scalar) throw std::invalid_argument("measurement component mismatch");
        switch (c) {
            case Component::X: return value.x();
            case Component::Y: return value.y();
            case Component::Z: return value.z();
            default: return std::hypot(std::hypot(value.x(), value.y()), value.z());
        }
    }
  private:
    void check() const {
        if (!std::isfinite(value.x()) || !std::isfinite(value.y()) || !std::isfinite(value.z()))
            throw std::domain_error("non-finite measurement");
    }
};

inline Vector xyz(const MotionVec3& p) { return Vector(p.x, p.y, p.z); }
inline MotionVec3 components(const Vector& v) { return {v.x(), v.y(), v.z()}; }

inline state_kinematic readState(const MotionBody& b) {
    state_kinematic s{};
    s.pos = components(b.GetPos());
    s.vel = components(b.GetPos_dt());
    s.acc = components(b.GetPos_dtdt());
    s.rpos = b.GetRot();
    s.rvel = components(b.GetWvel_par());
    s.racc = components(b.GetWacc_par());
    return s;
}

struct View {
    std::function<state_kinematic(int)> body;
    std::function<const joint_result&(int)> joint;
    std::function<const motion_result&(int)> drive;
    std::function<const force_element_result&(const std::string&)> load;
    std::function<double(const std::string&, const std::string&)> scalar;
    // 同一个编号可同时属于普通副、耦合副和独立驱动。完整记录键不与整数编号互相回退。
    std::function<const joint_result&(const std::string&)> namedJoint;
    std::function<const motion_result&(const std::string&)> namedDrive;

    state_kinematic at(int id) const {
        if (id == -1) {
            state_kinematic world{};
            world.rpos = QUNIT;
            return world;
        }
        if (id < 0 || !body) throw std::invalid_argument("missing measurement body");
        return body(id);
    }
};

// 只捕获弱引用，力元和被测运动体之间不能形成所有权环。
inline View live(const std::map<int, std::shared_ptr<MotionBody>>& bodies) {
    std::map<int, std::weak_ptr<MotionBody>> refs;
    for (const auto& b : bodies) refs.emplace(b.first, b.second);
    View v;
    v.body = [refs = std::move(refs)](int id) {
        const auto it = refs.find(id);
        auto b = it == refs.end() ? nullptr : it->second.lock();
        if (!b) throw std::out_of_range("missing live body " + std::to_string(id));
        return readState(*b);
    };
    return v;
}

// 只允许在整个结果帧写完以后读取。当不同历史的时刻不一致时拒绝拼帧。
template<class Map>
inline auto lastAt(const Map& histories, const std::string& key, double time) ->
    decltype((histories.begin()->second.data.back())) {
    auto it = histories.find(key);
    if (it == histories.end() || it->second.data.empty())
        throw std::out_of_range("missing recorded channel " + key);
    const auto& value = it->second.data.back();
    const double tolerance = 256 * std::numeric_limits<double>::epsilon() * std::max(1.,std::abs(time));
    if (!std::isfinite(time) || !std::isfinite(value.time) || std::abs(value.time - time) > tolerance)
        throw std::runtime_error("channel time mismatch " + key);
    return value;
}

inline View accepted(const MotionSystem& sys, double time) {
    View v;
    v.body=[&sys,time](int id) {return lastAt(sys.body_results,std::to_string(id),time).cm;};
    v.joint=[&sys,time](int id)->const joint_result& {return lastAt(sys.joint_results,std::to_string(id),time);};
    v.drive=[&sys,time](int id)->const motion_result& {return lastAt(sys.motion_results,std::to_string(id),time);};
    v.namedJoint=[&sys,time](const std::string& key)->const joint_result& {return lastAt(sys.joint_results,key,time);};
    v.namedDrive=[&sys,time](const std::string& key)->const motion_result& {return lastAt(sys.motion_results,key,time);};
    v.load=[&sys,time](const std::string& key)->const force_element_result& {return lastAt(sys.force_results,key,time);};
    v.scalar=[&sys,time](const std::string& key,const std::string& unit) {
        const auto& sample=lastAt(sys.channel_results,key,time);
        if(sys.channel_results.at(key).unit!=unit) throw std::invalid_argument("channel unit mismatch " + key);
        return sample.value;
    };
    return v;
}

inline Vector pointPosition(const state_kinematic& s, const Vector& local_mm) {
    return xyz(s.pos) + s.rpos.Rotate(local_mm);
}
inline Vector pointVelocity(const state_kinematic& s, const Vector& local_mm) {
    return xyz(s.vel) + Vcross(xyz(s.rvel), s.rpos.Rotate(local_mm));
}
inline Vector pointAcceleration(const state_kinematic& s, const Vector& local_mm) {
    const auto r = s.rpos.Rotate(local_mm);
    const auto w = xyz(s.rvel);
    return xyz(s.acc) + Vcross(xyz(s.racc), r) + Vcross(w, Vcross(w, r));
}
inline double unwrap(double previous_rad, double current_rad) {
    constexpr double twoPi = 6.2831853071795864769;
    return current_rad + twoPi * std::floor((previous_rad - current_rad) / twoPi + .5);
}

inline Vector normalized(Vector v) {
    const double length = v.Length();
    if (!(length > 1e-12) || !std::isfinite(length)) throw std::domain_error("undefined measurement direction");
    return v / length;
}

inline Vector eulerYXZ(const Orientation& q) {
    // 对应桌面端约定的绕 Y、X、Z 顺序，输出分量依次为 X、Y、Z。
    const double w = q.e0(), x = q.e1(), y = q.e2(), z = q.e3();
    const double norm = w*w + x*x + y*y + z*z;
    if (!(norm > 0)) throw std::domain_error("undefined measurement orientation");
    const double s = 2 * (w*x - y*z) / norm;
    if (std::abs(s) >= 1.0 - 1e-12)
        return Vector(std::copysign(1.5707963267948966, s), 2*std::atan2(y,w), 0);
    return Vector(std::asin(s), std::atan2(2*(w*y + x*z), norm-2*(x*x + y*y)),
                  std::atan2(2*(w*z + x*y), norm-2*(x*x + z*z)));
}

// The same finite features and body poses define the displayed ruler and the feedback quantity.
// Endpoints are in the assembly frame. A signed plane distance retains its sign in value_mm.
struct DistanceSegment {
    Vector a_mm{0,0,0},b_mm{0,0,0};
    double value_mm=0.;
};
inline bool hasDistanceSegment(Quantity q) {
    return q==Quantity::Distance || q==Quantity::SignedPlaneDistance ||
           q==Quantity::SurfaceDistance || q==Quantity::FeatureDistance;
}
inline DistanceSegment distanceSegment(const Definition& d,const state_kinematic& a,const state_kinematic& b) {
    const auto pa=pointPosition(a,d.a.local_mm);
    if(d.quantity==Quantity::SignedPlaneDistance) {
        const auto axis=b.rpos.Rotate(normalized(d.axis));
        const double height=(pa-pointPosition(b,d.b.local_mm)).Dot(axis);
        return {pa,pa-axis*height,height};
    }
    if(d.quantity==Quantity::SurfaceDistance) {
        if(!d.surface_mm) throw std::invalid_argument("missing measurement surface");
        const auto nearest=nearestOnSurface(*d.surface_mm,b.rpos.RotateBack(pa-xyz(b.pos)));
        return {pa,pointPosition(b,nearest.b_mm),nearest.distance_mm()};
    }
    if(d.quantity==Quantity::FeatureDistance) {
        if(!d.geometryA_mm || !d.geometryB_mm) throw std::invalid_argument("missing finite geometry");
        const auto offset=b.rpos.RotateBack(xyz(a.pos)-xyz(b.pos));
        const auto nearest=d.geometryA_mm->nearest(*d.geometryB_mm,offset,b.rpos.GetConjugate()*a.rpos);
        return {pointPosition(b,nearest.a_mm),pointPosition(b,nearest.b_mm),nearest.distance_mm()};
    }
    if(d.quantity!=Quantity::Distance) throw std::invalid_argument("not a distance measurement");
    const auto pb=pointPosition(b,d.b.local_mm);
    return {pa,pb,(pb-pa).Length()};
}
inline DistanceSegment distanceSegment(const Definition& d,const View& view) {
    return distanceSegment(d,view.at(d.a.body),view.at(d.b.body));
}

inline Sample evaluate(const Definition& d, const View& view) {
    using Q = Quantity;
    const auto q = d.quantity;
    auto express = [&](const Vector& v) {
        return Sample(d.axes == -1 ? v : view.at(d.axes).rpos.RotateBack(v));
    };
    if (availability(q) != Availability::Recorded) {
        const auto a = view.at(d.a.body);
        const auto& pa = d.a.local_mm;
        if (q == Q::Position) return express(pointPosition(a, pa));
        if (q == Q::Velocity) return express(pointVelocity(a, pa));
        if (q == Q::Acceleration) return express(pointAcceleration(a, pa));
        if (q == Q::EulerYXZ) return Sample(eulerYXZ(a.rpos));
        if (q == Q::AngularVelocity) return express(xyz(a.rvel));
        if (q == Q::AngularAcceleration) return express(xyz(a.racc));
        const auto b = view.at(d.b.body);
        const auto& pb = d.b.local_mm;
        if (q == Q::SwingAngle) {
            // 比较两根随体轴。绕轴自转不改变摆角，atan2 在平行与反向平行处仍有定义。
            const Vector u=a.rpos.Rotate(normalized(d.axis));
            const Vector v=b.rpos.Rotate(normalized(d.axisB));
            return Sample(std::atan2(Vcross(u,v).Length(),u.Dot(v)));
        }
        if (q == Q::Twist) {
            const auto axis = view.at(d.axisBody).rpos.Rotate(normalized(d.axis));
            const auto r = a.rpos * b.rpos.GetConjugate();
            const double along = axis.Dot(Vector(r.e1(), r.e2(), r.e3()));
            if (std::hypot(along, r.e0()) < 1e-14) throw std::domain_error("undefined axial twist");
            return Sample(2*std::atan2(along, r.e0()));
        }
        if(hasDistanceSegment(q)) return Sample(distanceSegment(d,a,b).value_mm);
        const auto delta = pointPosition(b, pb) - pointPosition(a, pa);
        if (q == Q::RelativePosition) return express(delta);
        const auto length = delta.Length();
        const auto dv = pointVelocity(b, pb) - pointVelocity(a, pa);
        if (q == Q::RelativeVelocity) return express(dv);
        const auto da = pointAcceleration(b, pb) - pointAcceleration(a, pa);
        if (q == Q::RelativeAcceleration) return express(da);
        // 两点重合时未定义径向投影，禁止当作测得零速度。
        if (!(length > 1e-12)) throw std::domain_error("distance derivative at coincident points");
        const double rate = delta.Dot(dv) / length;
        if (q == Q::DistanceRate) return Sample(rate);
        if (q == Q::DistanceAcceleration)
            return Sample((dv.Dot(dv) + delta.Dot(da) - rate*rate) / length);
    }
    if (q == Q::JointForce || q == Q::JointTorque || q == Q::JointForceOnI ||
        q == Q::JointTorqueOnI || q == Q::JointCoordinate || q == Q::JointRate) {
        if (d.outputKey.empty() ? !view.joint : !view.namedJoint)
            throw std::invalid_argument("joint measurement requires an accepted sample");
        const auto& j = d.outputKey.empty() ? view.joint(d.source) : view.namedJoint(d.outputKey);
        const auto& ref = j.node_J;
        if (q == Q::JointCoordinate) {
            if (!d.rotational) return Sample(ref.rpos.RotateBack(xyz(j.node_I.pos) - xyz(ref.pos)).z());
            const auto rotation = ref.rpos.GetConjugate() * j.node_I.rpos;
            return Sample(2*std::atan2(rotation.e3(),rotation.e0()));
        }
        if (q == Q::JointRate) {
            const auto v = d.rotational ? xyz(j.node_I.rvel) - xyz(ref.rvel) : xyz(j.node_I.vel) - xyz(ref.vel);
            return Sample(ref.rpos.RotateBack(v).z());
        }
        const bool onI = q == Q::JointForceOnI || q == Q::JointTorqueOnI;
        const auto force = xyz(j.reaction_force) * (onI ? -1.0 : 1.0);
        auto val = force;
        if (q == Q::JointTorque || q == Q::JointTorqueOnI) {
            const auto at = d.shiftMoment ? pointPosition(view.at(d.momentPoint.body), d.momentPoint.local_mm)
                                          : xyz(onI ? j.node_I.pos : ref.pos);
            val = xyz(j.reaction_torque) * (onI ? -1.0 : 1.0) + Vcross(xyz(ref.pos) - at, force);
        }
        return onI ? Sample(ref.rpos.RotateBack(val)) : express(val);
    }
    if (q==Q::ScalarChannel) {
        if(!view.scalar) throw std::invalid_argument("scalar measurement requires an accepted sample");
        return Sample(view.scalar(d.outputKey,d.outputUnit));
    }
    if (q>=Q::LoadSigned && q<=Q::LoadRate) {
        if(!view.load) throw std::invalid_argument("load measurement requires an accepted sample");
        const auto& r=view.load(d.outputKey);
        if((q==Q::LoadCoordinate || q==Q::LoadDeformation || q==Q::LoadRate) && !r.has_kinematics)
            throw std::domain_error("load does not record kinematics");
        switch(q) {
            case Q::LoadSigned:return Sample(r.signed_force);
            case Q::LoadMagnitude:return Sample(r.magnitude);
            case Q::LoadForceI:return express(xyz(r.force_I));
            case Q::LoadForceJ:return express(xyz(r.force_J));
            case Q::LoadTorqueI:return express(xyz(r.torque_I));
            case Q::LoadTorqueJ:return express(xyz(r.torque_J));
            case Q::LoadCoordinate:return Sample(r.coordinate);
            case Q::LoadDeformation:return Sample(r.deformation);
            case Q::LoadRate:return Sample(r.speed);
            default:throw std::logic_error("unknown load measurement");
        }
    }
    if (d.outputKey.empty() ? !view.drive : !view.namedDrive)
        throw std::invalid_argument("drive measurement requires an accepted sample");
    const auto& r = d.outputKey.empty() ? view.drive(d.source) : view.namedDrive(d.outputKey);
    switch (q) {
        case Q::DriveForce: return express(xyz(r.actuation_force));
        case Q::DriveTorque: return express(xyz(r.actuation_torque));
        case Q::DriveReactionForce: return express(xyz(r.reaction_force));
        case Q::DriveReactionTorque: return express(xyz(r.reaction_torque));
        case Q::DriveInput: return Sample(r.imposed_value);
        case Q::DriveSpeed: return Sample(r.imposed_speed);
        case Q::DriveAcceleration: return Sample(r.imposed_acc);
        default: throw std::invalid_argument("unknown measurement quantity");
    }
}

// 明示的单步延迟。读值不改变状态，只在完整、单调的已接受帧之后提交。
class PreviousSample {
  public:
    explicit PreviousSample(double initial):value_(initial) {
        if(!std::isfinite(initial)) throw std::invalid_argument("missing delay initial value");
    }
    double read() const { return value_; }
    void accept(double time,double value) {
        if(!std::isfinite(time) || !std::isfinite(value) || time<=time_)
            throw std::invalid_argument("invalid delay sample");
        time_=time;
        value_=value;
    }
  private:
    double value_;
    double time_=-std::numeric_limits<double>::infinity();
};

// 运行时与复算共用 evaluate。反力历史在标量总线之后才写入，禁止读取上一帧冒充本帧。
inline void registerChannel(MotionSystem& system, const std::string& name, const Definition& d,
                            Component component, std::shared_ptr<const View> view,
                            const std::string& description = {}) {
    if (!view || availability(d.quantity) == Availability::Recorded)
        throw std::invalid_argument("measurement is not available on the live bus");
    if (isVector(d.quantity) == (component == Component::Scalar))
        throw std::invalid_argument("measurement component mismatch");
    system.RegisterOutputChannel(name, unit(d), [d, component, view](const MotionSystem&, double) {
        return evaluate(d, *view).select(component);
    }, description);
}

} // namespace measure
} // namespace motion
