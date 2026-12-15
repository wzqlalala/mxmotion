#ifndef MOTION_MATERIALSURFACE_NSC_H
#define MOTION_MATERIALSURFACE_NSC_H

#include "motion/physics/MaterialSurface.h"

namespace motion {

/// Material data for a collision surface for use with non-smooth (complementarity) contact method.
/// Notes:
/// \li Rolling friction \n
///   Rolling resistant torque is Tr <= (normal force) * (rolling friction parameter) \n
///   The rolling friction parameter is usually a very low value. Measuring unit: m. \n
///   A non-zero value will make the simulation 2x slower!
/// \li Spinning friction \n
///   Spinning resistant torque is Ts <= (normal force) * (spinning friction parameter) \n
///   The spinning friction parameter is usually a very low value.  Measuring unit: m. \n
///   A non-zero value will make the simulation 2x slower!
class MotionApi MotionMaterialSurfaceNSC : public MotionMaterialSurface {
  public:
    MotionMaterialSurfaceNSC();
    MotionMaterialSurfaceNSC(const MotionMaterialSurfaceNSC& other);
    ~MotionMaterialSurfaceNSC() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMaterialSurfaceNSC* Clone() const override { return new MotionMaterialSurfaceNSC(*this); }

    virtual MotionContactMethod GetContactMethod() const override { return MotionContactMethod::NSC; }

    /// The cohesion max. force for normal pulling traction in contacts. Measuring unit: N. Default 0.
    float GetCohesion() { return cohesion; }
    void SetCohesion(float mval) { cohesion = mval; }

    /// The damping in contact, as a factor 'f': damping is a multiple of stiffness [K], that is: [R]=f*[K]
    /// Measuring unit: time, s. Default 0.
    float GetDampingF() { return dampingf; }
    void SetDampingF(float mval) { dampingf = mval; }

    /// Compliance of the contact, in normal direction.
    /// It is the inverse of the stiffness [K] , so for zero value one has a perfectly rigid contact.
    /// Measuring unit: m/N. Default 0.
    float GetCompliance() { return compliance; }
    void SetCompliance(float mval) { compliance = mval; }

    /// Compliance of the contact, in tangential direction.
    /// Measuring unit: m/N. Default 0.
    float GetComplianceT() { return complianceT; }
    void SetComplianceT(float mval) { complianceT = mval; }

    /// Rolling compliance of the contact, if using a nonzero rolling friction.
    /// (If there is no rolling friction, this has no effect.)
    /// Measuring unit: rad/Nm. Default 0.
    float GetComplianceRolling() { return complianceRoll; }
    void SetComplianceRolling(float mval) { complianceRoll = mval; }

    /// Spinning compliance of the contact, if using a nonzero rolling friction.
    /// (If there is no spinning friction, this has no effect.)
    /// Measuring unit: rad/Nm. Default 0.
    float GetComplianceSpinning() { return complianceSpin; }
    void SetComplianceSpinning(float mval) { complianceSpin = mval; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    float cohesion;
    float dampingf;
    float compliance;
    float complianceT;
    float complianceRoll;
    float complianceSpin;
};

MOTION_CLASS_VERSION(MotionMaterialSurfaceNSC, 0)

/// Composite NSC material data for a contact pair.
class MotionApi MotionMaterialCompositeNSC : public MotionMaterialComposite {
  public:
    float static_friction;
    float sliding_friction;
    float rolling_friction;
    float spinning_friction;
    float restitution;
    float cohesion;
    float dampingf;
    float compliance;
    float complianceT;
    float complianceRoll;
    float complianceSpin;

    MotionMaterialCompositeNSC();

    MotionMaterialCompositeNSC(MotionMaterialCompositionStrategy* strategy,
                           std::shared_ptr<MotionMaterialSurfaceNSC> mat1,
                           std::shared_ptr<MotionMaterialSurfaceNSC> mat2);
};

}  // end namespace motion

#endif
