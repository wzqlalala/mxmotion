#ifndef MOTION_LINKUNIVERSAL_H
#define MOTION_LINKUNIVERSAL_H

#include "motion/physics/Body.h"
#include "motion/physics/Link.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

class MotionMarker;

/// 类： modeling a universal joint between two two MotionBodyFrame objects.
/// This joint is defined through 4 constraint equations between two marker
/// frames, one on each body.  Kinematically, these constraints impose the
/// condition that the two marker origins coincide (3 constraints) and that
/// two directions (one on each body) are always perpendicular. Together,
/// these constraints model the cross in a physical universal joint.

class MotionApi MotionLinkUniversal : public MotionLink {

  public:
    MotionLinkUniversal();
    MotionLinkUniversal(const MotionLinkUniversal& other);
    ~MotionLinkUniversal() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkUniversal* Clone() const override { return new MotionLinkUniversal(*this); }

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

    /// Initialize this joint by specifying the two bodies to be connected and a
    /// joint frame specified in the absolute frame. Two local joint frames, one
    /// on each body, are constructed so that they coincide with the specified
    /// global joint frame at the current configuration. The kinematics of the
    /// universal joint are obtained by imposing that the origins of these two
    /// frames are the same and that the X axis of the joint frame on body 1 and
    /// the Y axis of the joint frame on body 2 are perpendicular.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    const MotionFrame<>& frame          ///< joint frame (in absolute frame)
    );

    /// Initialize this joint by specifying the two bodies to be connected and the
    /// joint frames on each body. If local = true, it is assumed that these quantities
    /// are specified in the local body frames. Otherwise, it is assumed that they are
    /// specified in the absolute frame.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    bool local,                     ///< true if data given in body local frames
                    const MotionFrame<>& frame1,        ///< joint frame on body 1
                    const MotionFrame<>& frame2         ///< joint frame on body 2
    );

    // 显式绑定两端安装 marker，并保留当前关节架相对 marker 的安装变换。
    void SetMarkers(const std::shared_ptr<MotionMarker>& marker1,
                    const std::shared_ptr<MotionMarker>& marker2);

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
    virtual void IntLoadConstraint_Ct(const unsigned int off_L, MotionVectorDynamic<>& Qc,
                                      const double c) override;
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
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsBiLoad_Qc(double factor = 1) override;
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
    void UpdateMarkerJacobians(const MotionFrameMoving<>& frame1_abs,
                               const MotionFrameMoving<>& frame2_abs);
    std::shared_ptr<MotionMarker> m_marker1;
    std::shared_ptr<MotionMarker> m_marker2;
    MotionFrame<> m_frame_in_marker1;
    MotionFrame<> m_frame_in_marker2;
    MotionVectorN<double, 4> m_Ct;
    MotionVectorN<double, 4> m_Qc;

    // Joint frames (in body local frames)
    MotionFrame<> m_frame1;  ///< joint frame on body 1
    MotionFrame<> m_frame2;  ///< joint frame on body 2

    // Cached matrices
    MotionMatrix33<> m_u1_tilde;
    MotionMatrix33<> m_v2_tilde;

    // The constraint objects
    MotionConstraintTwoBodies m_cnstr_x;    ///< constraint: x1_abs - x2_abs = 0
    MotionConstraintTwoBodies m_cnstr_y;    ///< constraint: y1_abs - y2_abs = 0
    MotionConstraintTwoBodies m_cnstr_z;    ///< constraint: z1_abs - z2_abs = 0
    MotionConstraintTwoBodies m_cnstr_dot;  ///< constraint: dot(u1_abs, v2_abs) = 0

    MotionVectorN<double, 4> m_C;  ////< current constraint violations

    double m_multipliers[4];  ///< Lagrange multipliers

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

MOTION_CLASS_VERSION(MotionLinkUniversal,0)


}  // end namespace motion

#endif
