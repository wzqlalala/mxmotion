#ifndef MOTION_LINKCLEARANCE_H
#define MOTION_LINKCLEARANCE_H

#include "motion/physics/LinkLock.h"

namespace motion {

/// 类： the custom fast simulation of revolute joints with clearance.
/// ***OBSOLETE***

class MotionApi MotionLinkClearance : public MotionLinkLockLock {

  protected:
    double clearance;           ///< distance offset
    double c_friction;          ///< friction coeff.
    double c_restitution;       ///< restitution coeff.
    double c_tang_restitution;  ///< restitution coeff tangential
    double c_viscous;           ///< viscous friction in contact point

    double diameter;  ///< radius of shaft (in case of circular shaft)

    Vector contact_F_abs;  ///< [internal]
    Vector contact_V_abs;  ///< [internal]

  public:
    // builders and destroyers
    MotionLinkClearance();
    MotionLinkClearance(const MotionLinkClearance& other);
    ~MotionLinkClearance() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkClearance* Clone() const override { return new MotionLinkClearance(*this); }

    // Updates marker positions, etc.
    virtual void UpdateTime(double mytime) override;
    // Updates forces
    virtual void UpdateForces(double mytime) override;

    // data get/set
    double Get_clearance() { return clearance; }
    void Set_clearance(double mset) {
        clearance = mset;
        limit_X->SetMax(clearance);
    }
    double Get_c_friction() { return c_friction; }
    void Set_c_friction(double mset) { c_friction = mset; }
    double Get_c_restitution() { return c_restitution; }
    void Set_c_restitution(double mset) {
        c_restitution = mset;
        limit_X->SetMaxElastic(c_restitution);
    }
    double Get_c_tang_restitution() { return c_tang_restitution; }
    void Set_c_tang_restitution(double mset) { c_tang_restitution = mset; }
    double Get_c_viscous() { return c_viscous; }
    void Set_c_viscous(double mset) { c_viscous = mset; }
    double Get_diameter() { return diameter; }
    void Set_diameter(double mset) { diameter = mset; }

    double Get_axis_eccentricity();  // distance between the two shafts
    double Get_axis_phase();         // phase of center of shaft, respect to hole
    double Get_rotation_angle();     // rotation of shafti in hole (relative)
    Vector Get_contact_P_abs();      // absolute contact point
    Vector Get_contact_N_abs();      // absolute normal to contact
    Vector Get_contact_F_abs();      // absolute force in contact
    double Get_contact_F_n();        // normal  part of force
    double Get_contact_F_t();        // tangent part of force
    double Get_contact_V_t();        // tangent part of speed

    int Get_is_in_contact();  // returns: 1= is sliding contact, 0= is flying

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkClearance,0)


}  // end namespace motion

#endif
