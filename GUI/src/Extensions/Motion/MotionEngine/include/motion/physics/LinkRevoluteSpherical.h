#ifndef MOTION_LINKREVOLUTESPHERICAL_H
#define MOTION_LINKREVOLUTESPHERICAL_H

#include "motion/physics/Link.h"
#include "motion/physics/Body.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

/// 类： modeling a composite revolute-spherical joint between two
/// two MotionBodyFrame objects.  This joint is defined through a point and
/// direction on the first body (the revolute side), a point on the second
/// body (the spherical side), and a distance.  Kinematically, the two points
/// are maintained at the prescribed distance while the vector between the
/// two points is always perpendicular to the provided direction of the
/// revolute joint.

class MotionApi MotionLinkRevoluteSpherical : public MotionLink {

  public:
    MotionLinkRevoluteSpherical();
    MotionLinkRevoluteSpherical(const MotionLinkRevoluteSpherical& other);
    ~MotionLinkRevoluteSpherical() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkRevoluteSpherical* Clone() const override { return new MotionLinkRevoluteSpherical(*this); }

    /// 获取 number of (bilateral) constraints introduced by this joint.
    virtual int GetDOC_c() override { return 2; }

    /// 获取 point on Body1 (revolute side), expressed in Body1 coordinate system.
    const MotionVector<>& GetPoint1Rel() const { return m_pos1; }
    /// 获取 direction of the revolute joint, expressed in Body1 coordinate system.
    const MotionVector<>& GetDir1Rel() const { return m_dir1; }
    /// 获取 point on Body2 (spherical side), expressed in Body2 coordinate system.
    const MotionVector<>& GetPoint2Rel() const { return m_pos2; }

    /// 获取 imposed distance (length of massless connector).
    double GetImposedDistance() const { return m_dist; }
    /// 获取 current distance between the two points.
    double GetCurrentDistance() const { return m_cur_dist; }

    /// 获取 point on Body1 (revolute side), expressed in absolute coordinate system.
    MotionVector<> GetPoint1Abs() const { return Body1->TransformPointLocalToParent(m_pos1); }
    /// 获取 direction of the revolute joint, expressed in absolute coordinate system.
    MotionVector<> GetDir1Abs() const { return Body1->TransformDirectionLocalToParent(m_dir1); }
    /// 获取 point on Body2 (spherical side), expressed in absolute coordinate system.
    MotionVector<> GetPoint2Abs() const { return Body2->TransformPointLocalToParent(m_pos2); }

    /// 获取 link coordinate system, expressed relative to Body2 (spherical side).
    /// This represents the 'main' reference of the link: reaction forces
    /// and reaction torques are reported in this coordinate system.
    virtual MotionCoordsys<> GetLinkRelativeCoords() override;

    /// 获取 joint violation (residuals of the constraint equations)
    virtual MotionVectorDynamic<> GetConstraintViolation() const override { return m_C; }

    /// Initialize this joint by specifying the two bodies to be connected, a
    /// coordinate system specified in the absolute frame, and the distance of
    /// the massless connector.  The composite joint is constructed such that the
    /// direction of the revolute joint is aligned with the z axis of the specified
    /// coordinate system and the spherical joint is at the specified distance
    /// along the x axis.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first frame (revolute side)
                    std::shared_ptr<MotionBody> body2,  ///< second frame (spherical side)
                    const MotionCoordsys<>& csys,       ///< joint coordinate system (in absolute frame)
                    double distance                 ///< imposed distance
    );

    /// Initialize this joint by specifying the two bodies to be connected, a point
    /// and a direction on body1 defining the revolute joint, and a point on the
    /// second body defining the spherical joint. If local = true, it is assumed
    /// that these quantities are specified in the local body frames. Otherwise,
    /// it is assumed that they are specified in the absolute frame. The imposed
    /// distance between the two points can be either inferred from the provided
    /// configuration (auto_distance = true) or specified explicitly.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first frame (revolute side)
                    std::shared_ptr<MotionBody> body2,  ///< second frame (spherical side)
                    bool local,                     ///< true if data given in body local frames
                    const MotionVector<>& pos1,         ///< point on first frame (center of revolute)
                    const MotionVector<>& dir1,         ///< direction of revolute on first frame
                    const MotionVector<>& pos2,         ///< point on second frame (center of spherical)
                    bool auto_distance = true,      ///< true if imposed distance equal to |pos1 - po2|
                    double distance = 0             ///< imposed distance (used only if auto_distance = false)
    );

    //
    // UPDATING FUNCTIONS
    //

    /// Perform the update of this joint at the specified time: compute jacobians,
    /// constraint violations, etc. and cache in internal structures
    virtual void Update(double time, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //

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
    // EXTRA REACTION FORCE & TORQUE FUNCTIONS
    //

    MotionVector<> Get_react_force_body1();
    MotionVector<> Get_react_torque_body1();
    MotionVector<> Get_react_force_body2();
    MotionVector<> Get_react_torque_body2();

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    MotionVector<> m_pos1;  ///< point on first frame (in local frame)
    MotionVector<> m_pos2;  ///< point on second frame (in local frame)
    MotionVector<> m_dir1;  ///< direction of revolute on first frame (in local frame)
    double m_dist;      ///< imposed distance between pos1 and pos2

    double m_cur_dist;  ///< actual distance between pos1 and pos2
    double m_cur_dot;   ///< actual value of dot constraint

    MotionConstraintTwoBodies m_cnstr_dist;  ///< constraint: ||pos2_abs - pos1_abs|| - dist = 0
    MotionConstraintTwoBodies m_cnstr_dot;   ///< constraint: dot(dir1_abs, pos2_abs - pos1_abs) = 0

    MotionVectorN<double, 2> m_C;  ////< current constraint violations

    double m_multipliers[2];  ///< Lagrange multipliers
};

MOTION_CLASS_VERSION(MotionLinkRevoluteSpherical,0)

}  // end namespace motion

#endif
