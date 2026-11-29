#ifndef MOTION_SHAFTSLOADS_H
#define MOTION_SHAFTSLOADS_H

#include "motion/physics/Shaft.h"
#include "motion/physics/Load.h"

namespace motion {

/// 基类 for defining loads between a couple of two one-degree-of-freedom
/// parts; i.e., shafts that can be used to build 1D models of powertrains.

class MotionApi MotionShaftsLoad : public MotionLoadCustomMultiple {
  public:
    MotionShaftsLoad(std::shared_ptr<MotionShaft> shaftA,  ///< shaft A
                 std::shared_ptr<MotionShaft> shaftB   ///< shaft B
    );

    /// Compute the torque between the two shafts, given relative rotation and velocity.
    /// Torque is assumed applied to shaft B, and its opposite to A.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeShaftShaftTorque(const double rel_rot, const double rel_rot_dt, double& result_torque) = 0;

    // Optional: inherited classes could implement this to avoid the
    // default numerical computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied torque, assumed applied to body B
    double GetTorque() const { return torque; }

    std::shared_ptr<MotionShaft> GetShaftA() const;
    std::shared_ptr<MotionShaft> GetShaftB() const;

  protected:
    double torque;  ///< store computed values here

    /// Compute Q, the generalized load. It calls ComputeBodyBodyForceTorque, so in
    /// children classes you do not need to implement it.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;
};

MOTION_CLASS_VERSION(MotionShaftsLoad, 0)

/// 类： defining a torsional spring-damper between two 1D parts;
/// i.e., shafts that can be used to build 1D models of powertrains. This is
/// more efficient than simulating power trains modeled with full 3D MotionBody
/// objects.
/// This supersedes the old MotionShaftsTorsionSpring (which cannot handle
/// extremely stiff spring values)

class MotionApi MotionShaftsTorsionSpringDamper : public MotionShaftsLoad {
  public:
    MotionShaftsTorsionSpringDamper(std::shared_ptr<MotionShaft> mbodyA,  ///< shaft A
                                std::shared_ptr<MotionShaft> mbodyB,  ///< shaft B
                                const double mstiffness,          ///< torsional stiffness
                                const double mdamping             ///< torsional damping
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsTorsionSpringDamper* Clone() const override { return new MotionShaftsTorsionSpringDamper(*this); }

    /// Set torsional stiffness, es. [Nm/rad]
    void SetTorsionalStiffness(const double mstiffness) { stiffness = mstiffness; }
    double GetTorsionalStiffness() const { return stiffness; }

    /// Set torsional damping, es [Nm s/rad]
    void SetTorsionalDamping(const double mdamping) { damping = mdamping; }
    double GetTorsionalDamping() const { return damping; }

    /// 设置 phase shaftA-shaftB for zero torsion of the spring (default = 0 [rad])
    void SetRestPhase(const double mphase) { rest_phase = mphase; }
    double GetRestPhase() const { return rest_phase; }

  protected:
    double stiffness;
    double damping;
    double rest_phase;

    virtual bool IsStiff() override { return true; }

    /// Implement the computation of the torque between the two shafts,
    /// given relative rotation and velocity.
    /// Torque is assumed applied to shaft B, and it's opposite to A.
    virtual void ComputeShaftShaftTorque(const double rel_rot, const double rel_rot_dt, double& result_torque) override;
};

/// 类： defining a torsional spring-damper between two 1D parts;
/// i.e., shafts that can be used to build 1D models of powertrains. This is
/// more efficient than simulating power trains modeled with full 3D MotionBody
/// objects.
/// This supersedes the old MotionShaftsTorsionSpring (which cannot handle
/// extremely stiff spring values)

class MotionApi MotionShaftsElasticGear : public MotionLoadCustomMultiple {
  public:
    MotionShaftsElasticGear(
        std::shared_ptr<MotionShaft> mbodyA,  ///< shaft A
        std::shared_ptr<MotionShaft> mbodyB,  ///< shaft B
        const double mstiffness,          ///< normal stiffness at teeth contact, tangent direction to primitive
        const double mdamping,            ///< normal damping at teeth contact, tangent direction to primitive
        const double mRa,                 ///< primitive radius of the gear on shaft A (the radius of B is not needed)
        const double mratio = -1          ///< transmission ratio (negative for outer gear, positive for inner gears)
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsElasticGear* Clone() const override { return new MotionShaftsElasticGear(*this); }

    /// Set teeth stiffness, at contact point, in tangent direction to the two primitives. Es. [N/m]
    void SetTeethStiffness(const double mstiffness) { stiffness = mstiffness; }
    double GetTeethStiffness() const { return stiffness; }

    /// Set teeth damping, at contact point, in tangent direction to the two primitives. Es. [Ns/m]
    void SetTeethDamping(const double mdamping) { damping = mdamping; }
    double GetTeethDamping() const { return damping; }

    /// 设置 phase shaftA-tau*shaftB for zero compression of the spring (default = 0 [rad])
    void SetRestPhase(const double mphase) { rest_phase = mphase; }
    double GetRestPhase() const { return rest_phase; }

    /// 设置 transmission ratio t, as in w2=t*w1, or t=w2/w1 , or  t*w1 - w2 = 0.
    /// For example, t=1 for a rigid joint; t=-0.5 for representing
    /// a couple of spur gears with teeth z1=20 & z2=40; t=0.1 for
    /// a gear with inner teeth (or epicycloidal reducer), etc.
    /// Differently from the ideal MotionShaftsGear constraint, this model includes
    /// elasticity, so at least the radius of one of the two gear wheels is needed, namely Ra.
    void SetTransmissionRatioAndRadiusA(double mt, double mRa) {
        ratio = mt;
        Ra = mRa;
    }

    /// 设置 transmission ratio t, as in w2=t*w1, using the two primitive radii Ra and Rb.
    /// It will be computed as t=Ra/Rb by default, otherwise t=-Ra/Rb if the bigger wheel has inner teeth.
    void SetTransmissionRatioFromRadii(double mRa, double mRb, bool minternal = false) {
        Ra = mRa;
        ratio = fabs(mRa / mRb);
        if (minternal)
            ratio = -ratio;
    }

    /// 获取 transmission ratio t, as in w2=t*w1, or t=w2/w1
    double GetTransmissionRatio() const { return ratio; }

    /// 获取 primitive radius of the gear wheel of shaftA
    double GetGearRadiusA() const { return Ra; }

    /// 获取 primitive radius of the gear wheel of shaftB
    double GetGearRadiusB() const { return Ra * fabs(1.0 / ratio); }

    /// Get the last computed 接触力, for diagnostics.
    /// The force is assumed tangent to the primitives of the gear wheels,
    /// it can be positive or negative depending on clock/counterclock effect.
    double GetContactForce() const { return contact_force; }

  protected:
    double stiffness;
    double damping;
    double rest_phase;
    double Ra;
    double ratio;
    double contact_force;

    virtual bool IsStiff() override { return true; }

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;
};

}  // end namespace motion

#endif
