#ifndef MOTION_SHAFTSTORQUE_H
#define MOTION_SHAFTSTORQUE_H

#include "motion/physics/ShaftsTorqueBase.h"

namespace motion {

/// 类： defining a user-defined torque between two one-degree-of-freedom parts;
/// i.e., shafts that can be used to build 1D models of powertrains. This is more
/// efficient than simulating power trains modeled with full 3D MotionBody objects.
/// Two shafts are needed, because one gets the torque, and the other is the
/// 'reference' that gets the negative torque as a reaction. For instance, a
/// thermal engine applies a torque T to a crankshaft, but also applies -T to the
/// engine block!
/// Note that another way of imposing a torque is to do just
///       my_shaftA->SetAppliedTorque(6);
/// but in such case is an 'absolute' torque does not create a reaction.

class MotionApi MotionShaftsTorque : public MotionShaftsTorqueBase {

  public:
    MotionShaftsTorque() {}
    MotionShaftsTorque(const MotionShaftsTorque& other);
    ~MotionShaftsTorque() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsTorque* Clone() const override { return new MotionShaftsTorque(*this); }

    /// 设置 imposed torque between the two shafts
    void SetTorque(double mt) { torque = mt; }
    /// 获取 imposed torque between the two shafts
    double GetTorque() const { return torque; }

    /// (does nothing, just eaves the last user defined torque)
    virtual double ComputeTorque() override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsTorque,0)

}  // end namespace motion

#endif
