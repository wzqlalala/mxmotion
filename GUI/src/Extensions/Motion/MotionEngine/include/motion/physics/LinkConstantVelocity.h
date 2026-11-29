#ifndef MOTION_LINKCONSTANTVELOCITY_H
#define MOTION_LINKCONSTANTVELOCITY_H

#include "motion/physics/Body.h"
#include "motion/physics/Link.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

/// 类： an ideal constant-velocity (CV) joint between two MotionBodyFrame objects.
///
/// The joint introduces four bilateral constraints:
///   1) coincidence of the two joint-frame origins (3 scalar constraints),
///   2) a constant-velocity rotational relation (1 scalar constraint).
///
/// Each joint frame uses its local Z axis as the corresponding shaft axis.
/// The rotational constraint is written with the relative quaternion
/// q_12 = conjugate(q_frame1_abs) * q_frame2_abs as
///
///                      C_cv = 2 * q_12.z = 0.
///
/// This leaves two relative rotational DOFs (bend and azimuth), while coupling
/// the signed spin rates about the two marker Z axes with ratio +1.
///
/// Notes
/// -----
/// - This is an idealization of a fixed-angle CV coupling, not a detailed
///   ball-and-cage model.
/// - The formulation is singular for parallel shaft axes; use a revolute joint
///   for that special case.
/// - The shaft directions are the marker Z axes (consistent with the other
///   rotational links in this library, e.g. MotionLinkRevolute).

class MotionApi MotionLinkConstantVelocity : public MotionLink {

  public:
    MotionLinkConstantVelocity();
    MotionLinkConstantVelocity(const MotionLinkConstantVelocity& other);
    ~MotionLinkConstantVelocity() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkConstantVelocity* Clone() const override { return new MotionLinkConstantVelocity(*this); }

    /// 获取 number of (bilateral) constraints introduced by this joint.
    virtual int GetDOC_c() override { return 4; }

    /// 获取 link coordinate system, expressed relative to Body2.
    virtual MotionCoordsys<> GetLinkRelativeCoords() override { return m_frame2.GetCoord(); }

    /// 获取 joint frame on Body1, expressed in Body1 coordinate system.
    const MotionFrame<>& GetFrame1Rel() const { return m_frame1; }
    /// 获取 joint frame on Body2, expressed in Body2 coordinate system.
    const MotionFrame<>& GetFrame2Rel() const { return m_frame2; }

    /// 获取 joint frame on Body1, expressed in absolute coordinate system.
    MotionFrame<> GetFrame1Abs() const { return m_frame1 >> *Body1; }
    /// 获取 joint frame on Body2, expressed in absolute coordinate system.
    MotionFrame<> GetFrame2Abs() const { return m_frame2 >> *Body2; }

    /// 获取 joint violation (residuals of the constraint equations)
    virtual MotionVectorDynamic<> GetConstraintViolation() const override { return m_C; }

    /// 获取 the current bend angle between the two shaft Z axes, in radians [0, pi].
    double GetBendAngle() const;

    /// Angular-velocity component of body 1 along joint-frame-1 Z.
    /// This is the ordinary shaft spin when the shaft axis is fixed in space.
    double GetShaftSpeed1() const;

    /// Angular-velocity component of body 2 along joint-frame-2 Z.
    /// This is the ordinary shaft spin when the shaft axis is fixed in space.
    double GetShaftSpeed2() const;

    /// Dimensionless rotational constraint residual 2*q_rel.z.
    double GetCVViolation() const { return m_C(3); }

    /// Initialize this joint by specifying the two bodies to be connected and a
    /// joint frame specified in the absolute frame. Two local joint frames, one
    /// on each body, are constructed so that they coincide with the specified
    /// global joint frame at the current configuration. The shaft directions are
    /// the local Z axes of the two joint frames. This overload builds the two
    /// shafts as coaxial; use the overload below to define an angled CV joint.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    const MotionFrame<>& frame          ///< joint frame (in absolute frame)
    );

    /// Initialize this joint by specifying the two bodies to be connected and the
    /// joint frames on each body. If local = true, it is assumed that these
    /// quantities are specified in the local body frames. Otherwise, it is assumed
    /// that they are specified in the absolute frame. The shaft directions are the
    /// local Z axes of the two frames.
    ///
    /// If auto_phase is true, frame 2 is rotated only about its own Z axis so
    /// the current body configuration satisfies C_cv = 0 without an assembly
    /// jump. The shaft axis and joint center are unchanged by this correction.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    bool local,                         ///< true if data given in body local frames
                    const MotionFrame<>& frame1,        ///< joint frame on body 1
                    const MotionFrame<>& frame2,        ///< joint frame on body 2
                    bool auto_phase = true              ///< auto-align phase to current configuration
    );

    /// Convenience initializer from an absolute joint center and two absolute
    /// shaft-axis directions. x_hint_abs only controls the initial marker X/Y
    /// orientation; the final phase is made consistent automatically.
    void InitializeFromAxes(std::shared_ptr<MotionBody> body1,
                            std::shared_ptr<MotionBody> body2,
                            const MotionVector<>& center_abs,
                            const MotionVector<>& axis1_abs,
                            const MotionVector<>& axis2_abs,
                            const MotionVector<>& x_hint_abs = MotionVector<>(1, 0, 0));

    //
    // UPDATING FUNCTIONS
    //

    /// Perform the update of this joint at the specified time: compute jacobians
    /// and constraint violations, cache in internal structures
    virtual void Update(double time, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntToDescriptor(const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const MotionVectorDynamic<>& R,
                                 const unsigned int off_L,
                                 const MotionVectorDynamic<>& L,
                                 const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,
                                   MotionStateDelta& v,
                                   const unsigned int off_L,
                                   MotionVectorDynamic<>& L) override;

    //
    // SOLVER INTERFACE
    //

    virtual void InjectConstraints(MotionSystemDescriptor& descriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    void BindConstraintVariables();
    void AutoPhaseCurrentConfiguration();
    void UpdateReaction(double lambda_x, double lambda_y, double lambda_z, double lambda_cv);

    // Joint frames (in body local frames). The marker Z axes are the shaft axes.
    MotionFrame<> m_frame1;  ///< joint frame on body 1 (Z = input shaft axis)
    MotionFrame<> m_frame2;  ///< joint frame on body 2 (Z = output shaft axis)

    // The 4 constraint objects.
    MotionConstraintTwoBodies m_cnstr_x;   ///< point coincidence: x2_abs - x1_abs = 0
    MotionConstraintTwoBodies m_cnstr_y;   ///< point coincidence: y2_abs - y1_abs = 0
    MotionConstraintTwoBodies m_cnstr_z;   ///< point coincidence: z2_abs - z1_abs = 0
    MotionConstraintTwoBodies m_cnstr_cv;  ///< constant-velocity: 2*q_rel.z = 0

    // Current constraint violations (position level).
    MotionVectorN<double, 4> m_C;

    // Lagrange multipliers (reactions).
    double m_multipliers[4];

    // Cached relative quaternion and CV Jacobians.
    MotionQuaternion<> m_q_rel;
    MotionVector<> m_jac_cv_body1;
    MotionVector<> m_jac_cv_body2;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

MOTION_CLASS_VERSION(MotionLinkConstantVelocity, 0)

}  // end namespace motion

#endif
