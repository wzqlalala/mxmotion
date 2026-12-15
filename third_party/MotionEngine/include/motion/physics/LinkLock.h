#ifndef MOTION_LINKLOCK_H
#define MOTION_LINKLOCK_H

#include <array>
#include <memory>

#include "motion/physics/Limit.h"
#include "motion/physics/LinkForce.h"
#include "motion/physics/LinkMarkers.h"
#include "motion/physics/LinkMask.h"
#include "motion/solver/KblockGeneric.h"

namespace motion {

/// Parameters for joint friction in MotionLinkLock-based joints.
/// The friction model is a penalty force/torque that opposes the relative
/// motion along the free translational or rotational DOFs.  It combines
/// a regularized Coulomb term (static/kinetic) and an optional viscous term.
struct MotionApi MotionLinkLockFrictionParameters {
    bool enabled = false;      ///< if true, friction is added to the free DOFs
    double mu_static = 0.0;    ///< static Coulomb friction coefficient
    double mu_kinetic = 0.0;   ///< kinetic Coulomb friction coefficient
    double viscous = 0.0;      ///< viscous friction coefficient (force proportional to velocity)
    double v_tol = 1e-4;       ///< velocity tolerance for static/kinetic transition regularization
    //double normal_force = 0.0; ///< user-supplied normal force magnitude used to scale Coulomb friction
    double radius = 0.0;       ///< effective radius for converting rotational Coulomb friction to torque

    double cached_normal_force = 0.0;

    /// Opt-in bounded stick/slip constraint. Supported with PSOR and linearized
    /// implicit Euler only. The legacy force model remains the default.
    bool use_stiction_constraint = false;

    void SetDefault() {
        enabled = false;
        mu_static = 0.0;
        mu_kinetic = 0.0;
        viscous = 0.0;
        v_tol = 1e-4;
        cached_normal_force = 0.0;
        radius = 0.0;
        use_stiction_constraint = false;
    }
};

/// 基类 for joints implemented using the "lock formulation".
/// 派生类es provide models for revolute, prismatic, spherical, etc.
/// Note that certain kinematic joints (e.g., Universal) cannot be modeled using the lock formulation.
/// Joints of this type can optionally specify 'limits' over upper-lower motions of their respective
/// degrees of freedom, using the MotionLinkLimit objects.
class MotionApi MotionLinkLock : public MotionLinkMarkers {
  public:
    using MotionConstraintVectorX = Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor, 7, 1>;
    using MotionConstraintMatrixX6 = Eigen::Matrix<double, Eigen::Dynamic, BODY_DOF, Eigen::RowMajor, 7, BODY_DOF>;
    using MotionConstraintMatrixX7 = Eigen::Matrix<double, Eigen::Dynamic, BODY_QDOF, Eigen::RowMajor, 7, BODY_QDOF>;

    /// 默认构造函数. Builds a MotionLinkLockSpherical.
    MotionLinkLock();

    /// 拷贝构造函数.
    MotionLinkLock(const MotionLinkLock& other);

    virtual ~MotionLinkLock();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLock* Clone() const override { return new MotionLinkLock(*this); }

    /// If some constraint is redundant, return to normal state.
    int RestoreRedundant() override;

    /// Enable/disable all constraints of the link.
    virtual void SetDisabled(bool mdis) override;

    /// For example, a 3rd party software can set the 'broken' status via this method
    virtual void SetBroken(bool mon) override;

    /// 获取 link mask (a container for the MotionConstraint items).
    MotionLinkMask& GetMask() { return mask; }

    /// 设置 two markers associated with this link.
    virtual void SetUpMarkers(MotionMarker* mark1, MotionMarker* mark2) override;

    //@{
    /// 访问器 for internal forces on free degrees of freedom.
    /// These functions provide access to initialize and set parameters for link
    /// forces acting on different degrees of freedom of the joint.
    /// Note that they use "lazy initialization"; an internal link force object is
    /// created on the first invocation of the corresponding accessor function.
    MotionLinkForce& GetForce_D();
    MotionLinkForce& GetForce_R();
    MotionLinkForce& GetForce_X();
    MotionLinkForce& GetForce_Y();
    MotionLinkForce& GetForce_Z();
    MotionLinkForce& GetForce_Rx();
    MotionLinkForce& GetForce_Ry();
    MotionLinkForce& GetForce_Rz();
    //@}

    //@{
    /// 访问器 for limits on free degrees of freedom.
    /// These functions provide access to initialize and set parameters for link
    /// limits on different free degrees of freedom of the joint.
    /// Note that they use "lazy initialization"; an internal link limit object is
    /// created on the first invocation of the corresponding accessor function.
    MotionLinkLimit& GetLimit_X();
    MotionLinkLimit& GetLimit_Y();
    MotionLinkLimit& GetLimit_Z();
    MotionLinkLimit& GetLimit_Rx();
    MotionLinkLimit& GetLimit_Ry();
    MotionLinkLimit& GetLimit_Rz();
    MotionLinkLimit& GetLimit_Rp();
    MotionLinkLimit& GetLimit_D();
    //@}

    //@{
    /// 访问器 for friction parameters on free degrees of freedom.
    /// By default friction is disabled. When enabled, the solver adds a penalty
    /// friction force/torque opposing the relative motion along the free DOFs
    /// (translation along Z for prismatic/cylindrical, rotation about Z for
    /// revolute/cylindrical). The normal force can be set explicitly by the user
    /// or estimated from the constraint reactions of the previous time step.
    void SetFriction(const MotionLinkLockFrictionParameters& fp);
    const MotionLinkLockFrictionParameters& GetFriction() const { return friction; }
    void SetFrictionEnabled(bool enabled);
    void SetFrictionCoefficients(double mu_static, double mu_kinetic, double viscous = 0.0);
    //void SetFrictionNormalForce(double normal_force) { friction.normal_force = normal_force; }
    void SetFrictionRadius(double radius);
    /// Body-1 generalized dry-friction force/torque along marker-2 local Z.
    /// Viscous forces are reported separately through the existing force path.
    double GetStictionForce() const { return stiction_reaction[0]; }
    double GetStictionTorque() const { return stiction_reaction[1]; }

    /// 开启关节软限位与内力元的对称半正定隐式切线矩阵块（K/R），避免微惯量高刚度限位不动点迭代发散
    void SetStiffLimits(bool val);
    bool HasStiffLimits() const { return m_stiff_limits; }
    //@}

    /// 获取 number of scalar constraints for this link.
    virtual int GetDOC() override { return GetDOC_c() + GetDOC_d(); }

    /// 获取 number of bilateral constraints for this link.
    virtual int GetDOC_c() override { return ndoc_c; }

    /// 获取 number of unilateral constraints for this link.
    virtual int GetDOC_d() override;

    // LINK VIOLATIONS

    /// Link violation (residuals of the link constraint equations).
    virtual MotionVectorDynamic<> GetConstraintViolation() const override { return C; }

    /// Time derivatives of link violation.
    const MotionConstraintVectorX& GetConstraintViolation_dt() const { return C_dt; }
    /// Second time derivatives of link violation.
    const MotionConstraintVectorX& GetConstraintViolation_dtdt() const { return C_dtdt; }

    // LINK STATE MATRICES

    // Functions used by simulation engines to fetch the system state matrices
    // (the jacobians, the Q vector, etc.) for building the state system matrices
    // Note that these functions do not compute/update such matrices; this happens
    // in the Update functions.

    /// The jacobian (body n.1 part, i.e. columns= 7 ,  rows= ndoc)
    const MotionConstraintMatrixX7& GetCq1() const { return Cq1; }
    /// The jacobian (body n.2 part, i.e. columns= 7 ,  rows= ndoc)
    const MotionConstraintMatrixX7& GetCq2() const { return Cq2; }

    /// The jacobian for Wl (col 6, rows= ndoc), as [Cqw1_rot]=[Cq_rot]*[Gl_1]'
    const MotionConstraintMatrixX6& GetCqw1() const { return Cqw1; }
    /// The jacobian for Wl (col 6, rows= ndoc)	as [Cqw2_rot]=[Cq_rot]*[Gl_2]'
    const MotionConstraintMatrixX6& GetCqw2() const { return Cqw2; }

    // 对应各侧模态幅值的约束列，未连接柔性节点时列数为零。
    const Eigen::MatrixXd& GetCqModal1() const { return modal_jacobians[0]; }
    const Eigen::MatrixXd& GetCqModal2() const { return modal_jacobians[1]; }


    /// The gamma vector used in dynamics,  [Cq]x''=Qc
    const MotionConstraintVectorX& GetQc() const { return Qc; }

    /// The Ct vector used in kinematics,  [Cq]x'=Ct
    const MotionConstraintVectorX& GetCt() const { return Ct; }

    /// Access the reaction vector, after dynamics computations
    const MotionConstraintVectorX& GetReact() const { return react; }

    // UPDATE FUNCTIONS

    /// Given current time and body state, computes the constraint differentiation to get the the state matrices Cq1,
    /// Cq2,  Qc,  Ct , and also C, C_dt, C_dtd.
    virtual void UpdateState();

    /// Updates the local F, M forces adding penalties from MotionLinkLimit objects, if any.
    virtual void UpdateForces(double mytime) override;

    /// Updates Cqw1 and Cqw2  given updated  Cq1 and Cq2, i.e. computes the jacobians with 'Wl' rotational coordinates
    /// knowing the jacobians for body rotations in quaternion coordinates.
    void UpdateCqw();

    /// Full update. Fills-in all the matrices of the link, and does all required calculations by calling specific
    /// Update functions in sequence: <pre>
    ///     UpdateTime;
    ///     UpdateRelMarkerCoords;
    ///     UpdateState;
    ///     UpdateCqw
    ///     UpdateForces;
    /// </pre>
    virtual void Update(double mytime, bool update_assets = true) override;

    void Setup() override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    /// Type of link-lock
    enum class LinkType {
        LOCK,
        SPHERICAL,
        POINTPLANE,
        POINTLINE,
        CYLINDRICAL,
        PRISMATIC,
        PLANEPLANE,
        OLDHAM,
        REVOLUTE,
        FREE,
        ALIGN,
        PARALLEL,
        PERPEND,
        TRAJECTORY,
        CLEARANCE,
        REVOLUTEPRISMATIC,
        ORIENTATION
    };

    LinkType type;  ///< type of link_lock joint

    // The mask of the locked coords, with the status of the scalar constraints.
    // This object also encapsulates the jacobians and residuals for the solver.
    MotionLinkMaskLF mask;  ///< scalar constraints

    // Degrees of constraint (excluding constraints from joint limits)
    int ndoc;    ///< number of degrees of constraint
    int ndoc_c;  ///< number of degrees of constraint (bilateral constraintss)
    int ndoc_d;  ///< number of degrees of constraint (unilateral constraints, excluding joint limits)

    std::unique_ptr<MotionLinkForce> force_D;   ///< the force acting on the straight line m1-m2 (distance)
    std::unique_ptr<MotionLinkForce> force_R;   ///< the torque acting about rotation axis
    std::unique_ptr<MotionLinkForce> force_X;   ///< the force acting along X dof
    std::unique_ptr<MotionLinkForce> force_Y;   ///< the force acting along Y dof
    std::unique_ptr<MotionLinkForce> force_Z;   ///< the force acting along Z dof
    std::unique_ptr<MotionLinkForce> force_Rx;  ///< the torque acting about Rx dof
    std::unique_ptr<MotionLinkForce> force_Ry;  ///< the torque acting about Ry dof
    std::unique_ptr<MotionLinkForce> force_Rz;  ///< the torque acting about Rz dof
    double d_restlength;                    ///< the rest length of the "d_spring" spring

    std::unique_ptr<MotionLinkLimit> limit_X;   ///< the upper/lower limits for X dof
    std::unique_ptr<MotionLinkLimit> limit_Y;   ///< the upper/lower limits for Y dof
    std::unique_ptr<MotionLinkLimit> limit_Z;   ///< the upper/lower limits for Z dof
    std::unique_ptr<MotionLinkLimit> limit_Rx;  ///< the upper/lower limits for Rx dof
    std::unique_ptr<MotionLinkLimit> limit_Ry;  ///< the upper/lower limits for Ry dof
    std::unique_ptr<MotionLinkLimit> limit_Rz;  ///< the upper/lower limits for Rz dof
    std::unique_ptr<MotionLinkLimit> limit_Rp;  ///< the polar (conical) limit for "shoulder"rotation
    std::unique_ptr<MotionLinkLimit> limit_D;   ///< the polar (conical) limit for "shoulder"rotation

    MotionLinkLockFrictionParameters friction;  ///< friction parameters for the free DOFs

    /// A scalar boxed velocity constraint. Unlike contact friction triples this
    /// uses its own projection and is never tagged CONSTRAINT_FRIC.
    class StictionConstraint : public MotionConstraintTwoBodies {
      public:
        StictionConstraint();
        StictionConstraint* Clone() const override { return new StictionConstraint(*this); }
        bool IsLinear() const override { return false; }
        bool IsUnilateral() const override { return true; }
        void Project() override;
        double Violation(double residual) override;
        void Bind(MotionLinkLock* owner, bool rotation, double speed);

      private:
        double NormalMultiplier() const;
        MotionLinkLock* owner = nullptr;
        bool rotation = false;
        bool sliding = false;
    };
    std::array<StictionConstraint, 2> stiction_constraints;
    std::array<double, 2> stiction_reaction{{0, 0}};
    int StictionRowCount() const;
    StictionConstraint& StictionRow(int row);
    int StictionOffset();
    void CheckStictionConfiguration();
    void AddStictionReactionWrench();

    MotionConstraintVectorX C;       ///< C(q,q_dt,t), the constraint violations
    MotionConstraintVectorX C_dt;    ///< Speed constraint violations
    MotionConstraintVectorX C_dtdt;  ///< Acceleration constraint violations

    MotionConstraintMatrixX7 Cq1;  ///< [Cq1], the jacobian of the constraint, for coords1, [ndoc,7]
    MotionConstraintMatrixX7 Cq2;  ///< [Cq2], the jacobian of the constraint, for coords2. [ndoc,7]

    MotionConstraintMatrixX6 Cqw1;  ///< [Cqw1], the jacobian [ndoc,6] for 3 Wl rot.coordinates instead of quaternions
    MotionConstraintMatrixX6 Cqw2;  ///< [Cqw2], the jacobian [ndoc,6] for 3 Wl rot.coordinates instead of quaternions

    MotionConstraintVectorX Qc;     ///< {Qc}, the known part, {Qc}=-{C_dtdt}-([Cq]{q_dt})q-2[Cq_dt]{q_dt}
    MotionConstraintVectorX Ct;     ///< partial derivative of the link kin. equation wrt to time
    MotionConstraintVectorX react;  ///< {l}, the lagrangians forces in the constraints

    // Only for intermediate calculus
    MotionMatrixNM<double, 7, BODY_QDOF> Cq1_temp;  //
    MotionMatrixNM<double, 7, BODY_QDOF> Cq2_temp;  //   the temporary "lock" jacobians,
    MotionVectorN<double, 7> Qc_temp;               //   i.e. the full x,y,z,r0,r1,r2,r3 joint
    Coordsys Ct_temp;                           //

    std::array<MotionVariables*, 2> modal_variables{{nullptr, nullptr}};
    std::array<Eigen::MatrixXd, 2> modal_twist;
    std::array<Eigen::MatrixXd, 2> modal_jacobians;

    // 将柔性 marker 的模态运动映射到现有关节公式使用的体增量。
    void UpdateModalJacobians();
    void BindModalConstraint(MotionConstraintTwoBodies& constraint);


  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

  protected:
    /// Resize matrices and initializes all mask-dependent quantities.
    /// Sets number of DOF and number DOC based on current mask information.
    void BuildLink();

    /// 设置 mask and then resize matrices.
    void BuildLinkType(LinkType link_type);
    void BuildLink(bool x, bool y, bool z, bool e0, bool e1, bool e2, bool e3);

    void ChangeLinkType(LinkType new_link_type);


    // Extend parent functions to account for any MotionLinkLimit objects.
    ////virtual void IntLoadResidual_F(const unsigned int off,	MotionVectorDynamic<>& R, const double c );
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;

    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;

    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;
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

    // Extend parent constraint functions to consider constraints possibly induced by 'limits'.
    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    struct LimitJacobians;
    bool m_stiff_limits = false;
    std::unique_ptr<LimitJacobians> m_limit_jacobians;
    void EnsureLimitJacobians();
    void UpdateLimitJacobians();
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsBiLoad_Qc(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    /// Compute regularized Coulomb+viscous friction force for a translational DOF.
    double ComputeFrictionForce(double velocity, double normal_force) const;

    /// Compute regularized Coulomb+viscous friction torque for a rotational DOF.
    double ComputeFrictionTorque(double angular_velocity, double normal_force) const;

    double ComputeJointNormalForce() const;

    friend class MotionConveyor;
};

MOTION_CLASS_VERSION(MotionLinkLock, 1)

// ---------------------------------------------------------------------------------------
// Specialization of a "weld" joint, in the link-lock formulation
// ---------------------------------------------------------------------------------------

/// 6-dof locked joint, with the link-lock formulation.
/// This specialization allows for specification of prescribed motion in the direction of
/// any of the 6 directions (3 translations and 3 rotations).
class MotionApi MotionLinkLockLock : public MotionLinkLock {
  public:
    MotionLinkLockLock();
    MotionLinkLockLock(const MotionLinkLockLock& other);

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockLock* Clone() const override { return new MotionLinkLockLock(*this); }

    // Imposed motion functions

    void SetMotion_X(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_Y(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_Z(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_ang(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_ang2(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_ang3(std::shared_ptr<MotionFunction> m_funct);
    void SetMotion_axis(Vector m_axis);
    void Set_angleset(AngleSet mset) { angleset = mset; }

    std::shared_ptr<MotionFunction> GetMotion_X() const { return motion_X; }
    std::shared_ptr<MotionFunction> GetMotion_Y() const { return motion_Y; }
    std::shared_ptr<MotionFunction> GetMotion_Z() const { return motion_Z; }
    std::shared_ptr<MotionFunction> GetMotion_ang() const { return motion_ang; }
    std::shared_ptr<MotionFunction> GetMotion_ang2() const { return motion_ang2; }
    std::shared_ptr<MotionFunction> GetMotion_ang3() const { return motion_ang3; }
    const MotionVector<>& GetMotion_axis() const { return motion_axis; }
    AngleSet Get_angleset() const { return angleset; }

    /// Get constraint violations in pos/rot coordinates.
    const Coordsys& GetRelC() const { return relC; }
    /// Get first time derivative of constraint violations in pos/rot coordinates.
    const Coordsys& GetRelC_dt() const { return relC_dt; }
    /// Get second time derivative of constraint violations in pos/rot coordinates.
    const Coordsys& GetRelC_dtdt() const { return relC_dtdt; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    std::shared_ptr<MotionFunction> motion_X;     ///< user imposed motion for X coord, marker relative
    std::shared_ptr<MotionFunction> motion_Y;     ///< user imposed motion for Y coord, marker relative
    std::shared_ptr<MotionFunction> motion_Z;     ///< user imposed motion for Z coord, marker relative
    std::shared_ptr<MotionFunction> motion_ang;   ///< user imposed angle rotation about axis
    std::shared_ptr<MotionFunction> motion_ang2;  ///< user imposed angle rotation if three-angles rot.
    std::shared_ptr<MotionFunction> motion_ang3;  ///< user imposed angle rotation if three-angles rot.
    Vector motion_axis;                       ///< this is the axis for the user imposed rotation
    AngleSet angleset;                        ///< 旋转类型（3个欧拉角、角/轴等）

    Coordsys relC;       ///< relative constraint position: relC = (relM-deltaC)
    Coordsys relC_dt;    ///< relative constraint speed
    Coordsys relC_dtdt;  ///< relative constraint acceleration

    Coordsys deltaC;       ///< user-imposed rel. position
    Coordsys deltaC_dt;    ///< user-imposed rel. speed
    Coordsys deltaC_dtdt;  ///< user-imposed rel. acceleration

    /// Inherits, and also updates motion laws: deltaC, deltaC_dt, deltaC_dtdt
    virtual void UpdateTime(double mytime) override;

    /// Given current time and body state, computes the constraint differentiation to get the
    /// the state matrices Cq1,  Cq2,  Qc,  Ct , and also C, C_dt, C_dtd.
    virtual void UpdateState() override;
};

MOTION_CLASS_VERSION(MotionLinkLockLock, 0)

// ---------------------------------------------------------------------------------------
// Concrete joints using the link-lock formulation
// ---------------------------------------------------------------------------------------

/// Revolute joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockRevolute : public MotionLinkLock {
  public:
    MotionLinkLockRevolute() { ChangeLinkType(LinkType::REVOLUTE); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockRevolute* Clone() const override { return new MotionLinkLockRevolute(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Spherical joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockSpherical : public MotionLinkLock {
  public:
    MotionLinkLockSpherical() { ChangeLinkType(LinkType::SPHERICAL); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockSpherical* Clone() const override { return new MotionLinkLockSpherical(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Cylindrical joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockCylindrical : public MotionLinkLock {
  public:
    MotionLinkLockCylindrical() { ChangeLinkType(LinkType::CYLINDRICAL); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockCylindrical* Clone() const override { return new MotionLinkLockCylindrical(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Prismatic joint, with the 'MotionLinkLock' formulation.
/// Default axis along +z
class MotionApi MotionLinkLockPrismatic : public MotionLinkLock {
  public:
    MotionLinkLockPrismatic() { ChangeLinkType(LinkType::PRISMATIC); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockPrismatic* Clone() const override { return new MotionLinkLockPrismatic(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Point-plane joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockPointPlane : public MotionLinkLock {
  public:
    MotionLinkLockPointPlane() { ChangeLinkType(LinkType::POINTPLANE); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockPointPlane* Clone() const override { return new MotionLinkLockPointPlane(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Point-line joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockPointLine : public MotionLinkLock {
  public:
    MotionLinkLockPointLine() { ChangeLinkType(LinkType::POINTLINE); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockPointLine* Clone() const override { return new MotionLinkLockPointLine(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Plane-plane joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockPlanePlane : public MotionLinkLock {
  public:
    MotionLinkLockPlanePlane() { ChangeLinkType(LinkType::PLANEPLANE); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockPlanePlane* Clone() const override { return new MotionLinkLockPlanePlane(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Oldham joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockOldham : public MotionLinkLock {
  public:
    MotionLinkLockOldham() { ChangeLinkType(LinkType::OLDHAM); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockOldham* Clone() const override { return new MotionLinkLockOldham(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Free joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockFree : public MotionLinkLock {
  public:
    MotionLinkLockFree() { ChangeLinkType(LinkType::FREE); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockFree* Clone() const override { return new MotionLinkLockFree(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// 点在面上副的边界墙锁：Free 锁 + Limit_Z 单边下限 0，但墙只在动作点
/// 接近自己的弦段（切向投影落在 [-(半弦长+余量), +(半弦长+余量)] 内）时激活。
///
/// 半平面墙的禁区是无限延伸的：在弯曲边界上弦的禁区会横切面自身凹侧，
/// 孔洞内环的弦墙更会拦到孔对面的合法材料——所以墙必须"只管自己那一段"。
/// 未调用 SetChordSegment 时行为与 MotionLinkLockFree 完全一致（无限墙）。
class MotionApi MotionLinkPosWall : public MotionLinkLockFree {
  public:
    MotionLinkPosWall() : MotionLinkLockFree() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPosWall* Clone() const override { return new MotionLinkPosWall(*this); }

    /// 设置弦段（必须在限位配置完成后调用，会快照当前 Limit_Z 激活态作为
    /// "用户意图"，此后每步按接近性临时调整下限）。
    /// tangentJ 为弦向单位向量在 marker_J 局部系下的表示，halfLen 半弦长，
    /// margin 切向激活余量（相邻墙共享端点，余量取半弦长量级即无空隙），
    /// capture 贴面捕获半径（贴近墙平面时无条件激活，封死短弦/角点的绕行通道）。
    void SetChordSegment(const MotionVector<>& tangentJ, double halfLen, double margin,
                         double capture = 1.0);

  protected:
    /// 每步先按弦段接近性调整限位下限，再走基类状态更新
    virtual void UpdateState() override;

  private:
    MotionVector<> m_tanJ{1, 0, 0}; ///< 弦切向（marker_J 局部系，单位向量）
    double m_halfLen = 0.0;        ///< 半弦长
    double m_margin = 0.0;         ///< 切向激活余量
    double m_capture = 1.0;        ///< 贴面捕获半径
    bool m_armed = false;          ///< SetChordSegment 快照的限位用户意图
    double m_minVal = 0.0;         ///< 快照的限位下限（弦段内生效值）
};

/// Align joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockAlign : public MotionLinkLock {
  public:
    MotionLinkLockAlign() { ChangeLinkType(LinkType::ALIGN); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockAlign* Clone() const override { return new MotionLinkLockAlign(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Parallel joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockParallel : public MotionLinkLock {
  public:
    MotionLinkLockParallel() { ChangeLinkType(LinkType::PARALLEL); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockParallel* Clone() const override { return new MotionLinkLockParallel(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Perpendicularity joint, with the 'MotionLinkLock' formulation.
/// (allows a simpler creation of a link as a sub-type of MotionLinkLock).
class MotionApi MotionLinkLockPerpend : public MotionLinkLock {
  public:
    MotionLinkLockPerpend() { ChangeLinkType(LinkType::PERPEND); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockPerpend* Clone() const override { return new MotionLinkLockPerpend(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// RevolutePrismatic joint, with the 'MotionLinkLock' formulation.
/// Translates along x-dir, rotates about z-axis
class MotionApi MotionLinkLockRevolutePrismatic : public MotionLinkLock {
  public:
    MotionLinkLockRevolutePrismatic() { ChangeLinkType(LinkType::REVOLUTEPRISMATIC); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockRevolutePrismatic* Clone() const override { return new MotionLinkLockRevolutePrismatic(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

/// Orientation joint, with the 'MotionLinkLock' formulation.
/// Constrains only the relative rotation between two bodies (3 rotational DOF locked),
/// while leaving all 3 translational DOF free. This corresponds to ADAMS ORIENTATION joint.
class MotionApi MotionLinkLockOrientation : public MotionLinkLock {
  public:
    MotionLinkLockOrientation() { ChangeLinkType(LinkType::ORIENTATION); }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLockOrientation* Clone() const override { return new MotionLinkLockOrientation(*this); }

    /// Lock the joint.
    /// If enabled (lock = true) this effectively converts this joint into a weld joint.
    /// If lock = false, the joint reverts to its original degrees of freedom.
    void Lock(bool lock);
};

}  // end namespace motion

#endif
