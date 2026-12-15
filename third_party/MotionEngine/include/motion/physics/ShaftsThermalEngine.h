#ifndef MOTION_SHAFTHERMALENGINE_H
#define MOTION_SHAFTHERMALENGINE_H

#include "motion/functions/Function.h"
#include "motion/physics/ShaftsTorqueBase.h"

namespace motion {

/// 类： defining a thermal engine between two one-degree-of-freedom parts;
/// i.e., shafts that can be used to build 1D models of power trains.
/// The first shaft is the 'crankshaft' to whom the torque is applied, the second
/// is the motor block, that receives the negative torque.

class MotionApi MotionShaftsThermalEngine : public MotionShaftsTorqueBase {

  private:
    std::shared_ptr<MotionFunction> Tw;  ///< torque as function of angular vel.
    double throttle;

    bool error_backward;

  public:
    MotionShaftsThermalEngine();
    MotionShaftsThermalEngine(const MotionShaftsThermalEngine& other);
    ~MotionShaftsThermalEngine() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsThermalEngine* Clone() const override { return new MotionShaftsThermalEngine(*this); }

    /// 设置 torque curve T(w), function of angular speed between shaft1 and shaft2.
    /// Output units: [Nm]  , input units: [rad/s]
    void SetTorqueCurve(std::shared_ptr<MotionFunction> mf) { Tw = mf; }
    /// 获取 torque curve T(w).
    std::shared_ptr<MotionFunction> GetTorqueCurve() { return Tw; }

    /// 设置 current throttle value 's' in [0,1] range. If s=1,
    /// the torque is exactly T=T(w), otherwise it is linearly
    /// scaled as T=T(w)*s.
    /// This is a simplified model of real torque modulation, but
    /// enough for a basic model. An advanced approach would require a 2D map T(w,s)
    void SetThrottle(double mt) { throttle = mt; }
    /// 获取 current throttle value
    double GetThrottle() const { return throttle; }

    /// Tell if the engine is rotating backward.
    /// If so, it's an erroneous situation
    bool IsRotatingBackward() { return error_backward; }

    /// This is the function that actually contains the
    /// formula for computing T=T(w,throttle)
    virtual double ComputeTorque() override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsThermalEngine,0)

}  // end namespace motion

#endif
