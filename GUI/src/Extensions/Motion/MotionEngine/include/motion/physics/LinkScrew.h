#ifndef MOTION_LINKSCREW_H
#define MOTION_LINKSCREW_H

#include "motion/physics/LinkLock.h"

namespace motion {

/// Screw joint between two rigid bodies. This
/// link type is able to couple translation and rotation.

class MotionApi MotionLinkScrew : public MotionLinkLock {

  protected:
    double tau;  ///< transmission coeff.

  public:
    MotionLinkScrew();
    MotionLinkScrew(const MotionLinkScrew& other);
    virtual ~MotionLinkScrew() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkScrew* Clone() const override { return new MotionLinkScrew(*this); }

    // Inherit the link-lock computations like it were a
    // normal "revolute" joint, but then modifies the Z-lock parts of C,
    // Cdt, Cdtdt, [Cq] etc., in order to have z = tau * alpha.
    virtual void UpdateState() override;

    double Get_tau() const { return tau; };
    void Set_tau(double mset) { tau = mset; }
    double Get_thread() const { return tau * (2 * MOTION_PI); };
    void Set_thread(double mset) { tau = mset / (2 * MOTION_PI); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkScrew,0)

}  // end namespace motion

#endif
