#ifndef MOTION_SHAFTSTORSIONSPRING_H
#define MOTION_SHAFTSTORSIONSPRING_H

#include "motion/physics/ShaftsTorqueBase.h"

namespace motion {

/// 类： defining a torsional spring-damper between two 1D parts;
/// i.e., shafts that can be used to build 1D models of powertrains. This is
/// more efficient than simulating power trains modeled with full 3D MotionBody
/// objects.

class MotionApi MotionShaftsTorsionSpring : public MotionShaftsTorqueBase {

  private:
    double stiffness;
    double damping;

  public:
    MotionShaftsTorsionSpring();
    MotionShaftsTorsionSpring(const MotionShaftsTorsionSpring& other);
    ~MotionShaftsTorsionSpring() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsTorsionSpring* Clone() const override { return new MotionShaftsTorsionSpring(*this); }

    /// 设置 torsional stiffness between the two shafts
    void SetTorsionalStiffness(double mt) { stiffness = mt; }
    /// 获取 torsional stiffness between the two shafts
    double GetTorsionalStiffness() const { return stiffness; }

    /// 设置 torsional damping between the two shafts
    void SetTorsionalDamping(double mt) { damping = mt; }
    /// 获取 torsional damping between the two shafts
    double GetTorsionalDamping() const { return damping; }

    /// This is the function that actually contains the
    /// formula for computing T=T(rot,vel,time,etc)
    virtual double ComputeTorque() override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsTorsionSpring,0)

}  // end namespace motion

#endif
