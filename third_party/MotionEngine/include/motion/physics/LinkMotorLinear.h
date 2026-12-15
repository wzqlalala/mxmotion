#ifndef MOTION_LINKMOTORLINEAR_H
#define MOTION_LINKMOTORLINEAR_H

#include "motion/physics/LinkMotor.h"

namespace motion {

/// 基类 for all linear "motor" constraints between
/// two frames on two bodies. Motors of this type assume that
/// the actuator is directed along X direction of the master frame.
/// Look for children classes for specialized behaviors, for example
/// ex. motion::MotionLinkMotorLinearPosition

class MotionApi MotionLinkMotorLinear : public MotionLinkMotor {
  public:
    /// Type of guide constraint
    enum class GuideConstraint { FREE, PRISMATIC, SPHERICAL };

    MotionLinkMotorLinear();
    MotionLinkMotorLinear(const MotionLinkMotorLinear& other);
    virtual ~MotionLinkMotorLinear();

    /// "Virtual" copy constructor (covariant return type).
    // virtual MotionLinkMotorLinear* Clone() const override { return new MotionLinkMotorLinear(*this); }

    /// Sets which movements (of frame 1 respect to frame 2) are constrained.
    /// By default, acts as a pure prismatic guide.
    /// Note that the x direction is the motorized one, and is never affected by
    /// this option.
    void SetGuideConstraint(const GuideConstraint mconstraint);

    /// Sets which movements (of frame 1 respect to frame 2) are constrained.
    /// By default, acts as a pure prismatic guide.
    /// Note that the x direction is the motorized one, and is never affected by
    /// this option.
    void SetGuideConstraint(bool mc_y, bool mc_z, bool mc_rx, bool mc_ry, bool mc_rz);

    /// 获取 current actuator displacement [m], including error etc.
    virtual double GetMotorPos() const { return mpos; }
    /// 获取 current actuator speed [m/s], including error etc.
    virtual double GetMotorPos_dt() const { return mpos_dt; }
    /// 获取 current actuator acceleration [m/s^2], including error etc.
    virtual double GetMotorPos_dtdt() const { return mpos_dtdt; }
    /// 获取 current actuator reaction force [N]
    virtual double GetMotorForce() const = 0;

    void Update(double mytime, bool update_assets) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    // aux data for optimization
    double mpos;
    double mpos_dt;
    double mpos_dtdt;
};

MOTION_CLASS_VERSION(MotionLinkMotorLinear, 0)

}  // end namespace motion

#endif
