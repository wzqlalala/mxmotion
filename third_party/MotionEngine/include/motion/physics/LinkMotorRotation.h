#ifndef MOTION_LINKMOTORROTATION_H
#define MOTION_LINKMOTORROTATION_H

#include "motion/physics/LinkMotor.h"

namespace motion {

/// 基类 for all rotational "motor" constraints between
/// two frames on two bodies. Motors of this type assume that
/// the spindle is directed along Z direction of the master frame.
/// Look for children classes for specialized behaviors,
/// for example motion::MotionLinkMotorRotationAngle

class MotionApi MotionLinkMotorRotation : public MotionLinkMotor {
  public:
    /// Type of guide constraint
    enum class SpindleConstraint { FREE, REVOLUTE, CYLINDRICAL, OLDHAM };

    MotionLinkMotorRotation();
    MotionLinkMotorRotation(const MotionLinkMotorRotation& other);
    virtual ~MotionLinkMotorRotation();

    /// Sets which movements (of frame 1 respect to frame 2) are constrained.
    /// By default, acts as bearing, like a revolute joint.
    /// Note that the Z direction is the motorized one, and is never affected by
    /// this option.
    void SetSpindleConstraint(const SpindleConstraint mconstraint);

    /// Sets which movements (of frame 1 respect to frame 2) are constrained.
    /// By default, acts as bearing, like a revolute joint.
    /// Note that the Z direction is the motorized one, and is never affected by
    /// this option.
    void SetSpindleConstraint(bool mc_x, bool mc_y, bool mc_z, bool mc_rx, bool mc_ry);

    /// 获取 current actuator rotation [rad], including error etc.
    /// This rotation keeps track of multiple turns, so it is not limited in periodic -PI..+PI,
    /// and rotation accumulates indefinitely. Use GetMotorRotTurns() and GetMotorRotPeriodic() otherwise.
    virtual double GetMotorRot() const { return mrot; }

    /// 覆盖当前累计转角（多圈）。用于马达与已有运动副共存（SpindleConstraint::FREE）
    /// 且反馈量由外部传感器（如角度传感器）承担时，将马达内部转角与实测转角对齐，
    /// 避免 Update() 用马达自身坐标系测出的转角跨 ±π 回绕后丢失整圈数。
    virtual void SetMotorRot(double rot) { mrot = rot; }

    /// In case of multi-turns, gets the current actuator number of (integer) rotations,
    virtual int GetMotorRotTurns() const { return int(mrot / MOTION_2PI); }

    /// In case of multi-turns, gets the current actuator rotation angle [rad], in periodic -PI..+PI.
    virtual double GetMotorRotPeriodic() const { return fmod(mrot, MOTION_2PI); }

    /// 获取 current actuator speed [rad/s], including error etc.
    virtual double GetMotorRot_dt() const { return mrot_dt; }

    /// 获取 current actuator acceleration [rad/s^2], including error etc.
    virtual double GetMotorRot_dtdt() const { return mrot_dtdt; }

    /// 获取 current actuator reaction torque [Nm]
    virtual double GetMotorTorque() const = 0;

    void Update(double mytime, bool update_assets) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    // aux data for optimization
    double mrot;
    double mrot_dt;
    double mrot_dtdt;
};

MOTION_CLASS_VERSION(MotionLinkMotorRotation, 0)

}  // end namespace motion

#endif
