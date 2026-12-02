#ifndef MOTION_LOADSBODY_H
#define MOTION_LOADSBODY_H

#include "motion/functions/Function.h"
#include "motion/physics/Body.h"
#include "motion/physics/Load.h"

namespace motion {

/// Load representing a concentrated force acting on a 刚体.
/// The force can rotate together with the body (if in body local coordinates) or not.
/// The application point can follow the body (if in body local coordinates) or not.
/// The magnitude of the applied force can be optionally modulated by a function of time.
/// The default modulation is the constant function with value 1.
class MotionApi MotionLoadBodyForce : public MotionLoadCustom {
  public:
    MotionLoadBodyForce(std::shared_ptr<MotionBody> body,  ///< object to apply load to
                    const MotionVector<>& force,       ///< force to apply
                    bool local_force,              ///< force is in body local coords
                    const MotionVector<>& point,       ///< application point for the force
                    bool local_point = true        ///< application point is in body local coords
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyForce* Clone() const override { return new MotionLoadBodyForce(*this); }

    /// 设置 constant force vector.
    /// It can be expressed in absolute coordinates or body local coordinates.
    /// This value is optionally modulated by a function of time.
    void SetForce(const MotionVector<>& force, bool is_local);

    /// 返回 current force vector (scaled by the current modulation value).
    MotionVector<> GetForce() const;

    /// 设置 application point of force, assumed to be constant.
    /// It can be expressed in absolute coordinates or body local coordinates
    void SetApplicationPoint(const MotionVector<>& point, const bool is_local);

    /// 返回 location of the application point.
    MotionVector<> GetApplicationPoint() const { return m_point; }

    /// Set modulation function.
    /// This is a function of time which (optionally) modulates the specified applied force.
    /// By default the modulation is a constant function, always returning a value of 1.
    void SetModulationFunction(std::shared_ptr<MotionFunction> modulation) { m_modulation = modulation; }

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

  private:
    MotionVector<> m_force;  ///< base force value
    MotionVector<> m_point;  ///< application point
    bool m_local_force;  ///< is force expressed in local frame?
    bool m_local_point;  ///< is application expressed in local frame?

    std::shared_ptr<MotionFunction> m_modulation;  ///< modulation function of time
    double m_scale;                            ///< scaling factor (current modulation value)

    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;
};

//------------------------------------------------------------------------------------------------

/// Load representing a torque applied to a 刚体.
/// Torque direction does not rotate with the body.
/// The magnitude of the applied torque can be optionally modulated by a function of time.
/// The default modulation is the constant function with value 1.
class MotionApi MotionLoadBodyTorque : public MotionLoadCustom {
  public:
    MotionLoadBodyTorque(std::shared_ptr<MotionBody> body,  ///< object to apply load to
                     const MotionVector<>& torque,      ///< torque to apply
                     bool local_torque              ///< torque is in body local coords
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyTorque* Clone() const override { return new MotionLoadBodyTorque(*this); }

    /// 设置 constant torque vector.
    /// This value is optionally modulated by a function of time.
    void SetTorque(const MotionVector<>& torque, bool is_local);

    /// 返回 current torque vector (scaled by the current modulation value).
    MotionVector<> GetTorque() const;

    /// Set modulation function.
    /// This is a function of time which (optionally) modulates the specified applied force.
    /// By default the modulation is a constant function, always returning a value of 1.
    void SetModulationFunction(std::shared_ptr<MotionFunction> modulation) { m_modulation = modulation; }

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

  private:
    MotionVector<> m_torque;  ///< base torque value
    bool m_local_torque;  ///< is torque expressed in local frame?

    std::shared_ptr<MotionFunction> m_modulation;  ///< modulation function of time
    double m_scale;                            ///< scaling factor (current modulation value)

    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;
};

//------------------------------------------------------------------------------------------------

/// Load for adding mass and inertia to a body. Note that a MotionBody already has a mass an inertia
/// tensor, however for speed optimization reasons the MotionBody mass is limited to zero offset of center of mass,
/// moreover it does not generate a gyroscopical damping matrix. Therefore, you can use this load if you need:
///   - an offset between the body and its center of mass
///   - a gyroscopic damping matrix (and inertial stiffness matrix), ex. it may affect for advanced aeroelastic modal analysis.
/// Note that you must use the solvers for finite elements in order to exploit this feature.
class MotionApi MotionLoadBodyInertia : public MotionLoadCustom {
  public:
      MotionLoadBodyInertia(std::shared_ptr<MotionBody> body,  ///< object to apply additional inertia to
          const MotionVector<>& m_offset,     ///< offset of the center of mass, in body coordinate system
          const double m_mass,            ///< added mass [kg]
          const MotionVector<>& m_IXX=VNULL,  ///< added diag. inertia values Ixx, Iyy, Izz (in body coordinate system, centered in body)
          const MotionVector<>& m_IXY=VNULL   ///< added off.diag. inertia values Ixy, Ixz, Iyz including the "-"sign (in body coordinate system, centered in body)
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyInertia* Clone() const override { return new MotionLoadBodyInertia(*this); }

    /// 设置 inertia tensor of the body, assumed in the body reference basis, with body reference as center.
    /// The provided 3x3 matrix should be symmetric and contain the inertia tensor as:
    /// system: 
    /// <pre>
    ///               [ int{y^2+z^2}dm    -int{xy}dm    -int{xz}dm    ]
    /// newXInertia = [                  int{x^2+z^2}   -int{yz}dm    ]
    ///               [     (symm.)                    int{x^2+y^2}dm ]
    /// </pre>
    void SetInertia(const MotionMatrix33<>& newXInertia);

    /// 设置 inertia tensor of the body, assumed in the body reference basis, with body reference as center.
    /// The return 3x3 symmetric matrix contains the following values:
    /// <pre>
    ///  [ int{y^2+z^2}dm    -int{xy}dm    -int{xz}dm    ]
    ///  [                  int{x^2+z^2}   -int{yz}dm    ]
    ///  [       (symm.)                  int{x^2+y^2}dm ]
    /// </pre>
    const MotionMatrix33<>& GetInertia() const { return this->I; }

    /// 设置 diagonal part of the inertia tensor (Ixx, Iyy, Izz values). 
    /// The vector should contain these moments of inertia, assumed in the body reference basis, with body reference as center:
    /// <pre>
    /// iner = [  int{y^2+z^2}dm   int{x^2+z^2}   int{x^2+y^2}dm ]
    /// </pre>
    void SetInertiaXX(const MotionVector<>& iner);

    /// 获取 diagonal part of the inertia tensor (Ixx, Iyy, Izz values). 
    /// The vector contains these values, assumed in the body reference basis, with body reference as center:
    /// <pre>
    /// [  int{y^2+z^2}dm   int{x^2+z^2}   int{x^2+y^2}dm ]
    /// </pre>
    MotionVector<> GetInertiaXX() const;

    /// 设置 off-diagonal part of the inertia tensor (Ixy, Ixz, Iyz values).
    /// The vector contains these values, assumed in the body reference basis, with body reference as center:
    /// <pre>
    /// iner = [ -int{xy}dm   -int{xz}dm   -int{yz}dm ]
    /// </pre>
    void SetInertiaXY(const MotionVector<>& iner);

    /// 获取 extra-diagonal part of the inertia tensor (Ixy, Ixz, Iyz values).
    /// The vector contains these values, assumed in the body reference basis, with body reference as center:
    /// <pre>
    /// [ -int{xy}dm   -int{xz}dm   -int{yz}dm ]
    /// </pre>
    MotionVector<> GetInertiaXY() const;

    /// Compute Q, the generalized load. 
    /// In this case, it computes the quadratic (centrifugal, gyroscopic) terms. 
    /// Signs are negative as Q assumed at right hand side, so Q= -Fgyro -Fcentrifugal
    /// Called automatically at each Update().
    /// The M*a term is not added: to this end one could use LoadIntLoadResidual_Mv afterward.
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    /// For efficiency reasons, do not let the parent class do automatic differentiation
    /// to 计算 R, K matrices. Use analytic expressions instead. For example, R is 
    /// the well known gyroscopic damping matrix. Also, 计算 M matrix.
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result -dQ/dx
                                 MotionMatrixRef mR,         ///< result -dQ/dv
                                 MotionMatrixRef mM          ///< result -dQ/da
                                 ) override;

    /// Just for efficiency, override the default LoadIntLoadResidual_Mv, because we can do this in a simplified way.
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*w
                                        const MotionVectorDynamic<>& w,  ///< the w vector
                                        const double c               ///< scaling factor
                                        ) override;

  private:
    MotionVector<> c_m;  ///< offset of center of mass
    double mass;     ///< added mass
    MotionMatrix33<> I;  ///< added inertia tensor, in body coordinates

    virtual bool IsStiff() override { return true; }  // this to force the use of the inertial M, R and K matrices

    static bool use_inertial_damping_matrix_R;  // default true. Can be disabled globally, for testing or optimization
    static bool use_inertial_stiffness_matrix_K;// default true. Can be disabled globally, for testing or optimization
    static bool use_gyroscopic_torque;          // default true. Can be disabled globally, for testing or optimization
};



//------------------------------------------------------------------------------------------------

/// 基类 for wrench loads (a force + a torque) acting between two bodies.
/// See children classes for concrete implementations.
class MotionApi MotionLoadBodyBody : public MotionLoadCustomMultiple {
  public:
    MotionLoadBodyBody(std::shared_ptr<MotionBody> bodyA,    ///< body A
                   std::shared_ptr<MotionBody> bodyB,    ///< body B
                   const MotionFrame<>& abs_application  ///< location of load element (in abs. coordinates)
    );

    /// Compute the force between the two bodies, in local reference loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) = 0;

    // Optional: inherited classes could implement this to avoid the
    // default numerical computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetForce() const { return locB_force; }

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied torque, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetTorque() const { return locB_torque; }

    /// 设置 application frame of bushing on bodyA
    void SetApplicationFrameA(const MotionFrame<>& mpA);
    MotionFrame<> GetApplicationFrameA() const { return loc_application_A; }

    /// 设置 application frame of bushing on bodyB
    void SetApplicationFrameB(const MotionFrame<>& mpB);
    MotionFrame<> GetApplicationFrameB() const { return loc_application_B; }

    /// 获取一个bsolute coordinate of frame A (last computed)
    MotionFrameMoving<> GetAbsoluteFrameA() const { return frame_Aw; }

    /// 获取一个bsolute coordinate of frame B (last computed)
    MotionFrameMoving<> GetAbsoluteFrameB() const { return frame_Bw; }

    std::shared_ptr<MotionBody> GetBodyA() const;
    std::shared_ptr<MotionBody> GetBodyB() const;

    // 保留应用坐标系相对于 marker 的安装偏置，随 marker 的变形更新载荷。
    void SetApplicationMarkers(const std::shared_ptr<MotionMarker>& markerA,
                               const std::shared_ptr<MotionMarker>& markerB);
    void Update(double time) override;
    void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) override;

  protected:
    std::weak_ptr<MotionMarker> application_marker_A;
    std::weak_ptr<MotionMarker> application_marker_B;
    MotionFrame<> application_in_marker_A;
    MotionFrame<> application_in_marker_B;
    MotionFrame<> loc_application_A;  ///< application point on body A (local)
    MotionFrame<> loc_application_B;  ///< application point on body B (local)
    MotionVector<> locB_force;        ///< store computed values here
    MotionVector<> locB_torque;       ///< store computed values here
    MotionFrameMoving<> frame_Aw;     ///< for results
    MotionFrameMoving<> frame_Bw;     ///< for results

    /// Compute Q, the generalized load. It calls ComputeBodyBodyForceTorque, so in
    /// children classes you do not need to implement it.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;
};

//------------------------------------------------------------------------------------------------

/// Load representing a torque applied between two bodies.
/// The magnitude of the applied torque can be optionally modulated by a function of time.
/// The default modulation is the constant function with value 1.
class MotionApi MotionLoadBodyBodyTorque : public MotionLoadBodyBody {
  public:
    MotionLoadBodyBodyTorque(std::shared_ptr<MotionBody> bodyA,  ///< first body
                         std::shared_ptr<MotionBody> bodyB,  ///< second body
                         const MotionVector<> torque,        ///< applied torque
                         bool local_torque               ///< torque is in bodyB local coords
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyBodyTorque* Clone() const override { return new MotionLoadBodyBodyTorque(*this); }

    /// Set modulation function.
    /// This is a function of time which (optionally) modulates the specified applied torque.
    /// By default the modulation is a constant function, always returning a value of 1.
    void SetModulationFunction(std::shared_ptr<MotionFunction> modulation) { m_modulation = modulation; }

  private:
    MotionVector<> m_torque;  ///< base torque value
    bool m_local_torque;  ///< is torque expressed in local frame (bodyB)?

    std::shared_ptr<MotionFunction> m_modulation;  ///< modulation function of time
    double m_scale;                            ///< scaling factor (current modulation value)

    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;

    /// Implement the computation of the body-body force, in local
    /// coordinates of the loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic bushing acting between two bodies.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
class MotionApi MotionLoadBodyBodyBushingSpherical : public MotionLoadBodyBody {
  public:
    MotionLoadBodyBodyBushingSpherical(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_application,  ///< bushing location, in abs. coordinates.
        const MotionVector<>& mstiffness,      ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping         ///< damping, along x y z axes of the abs_application
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyBodyBushingSpherical* Clone() const override { return new MotionLoadBodyBodyBushingSpherical(*this); }

    /// Set stiffness, along the x y z axes of loc_application_B, es [N/m]
    void SetStiffness(const MotionVector<> mstiffness) { stiffness = mstiffness; }
    MotionVector<> GetStiffness() const { return stiffness; }

    /// Set damping, along the x y z axes of loc_application_B, es [Ns/m]
    void SetDamping(const MotionVector<> mdamping) { damping = mdamping; }
    MotionVector<> GetDamping() const { return damping; }

  protected:
    MotionVector<> stiffness;
    MotionVector<> damping;

    virtual bool IsStiff() override { return true; }

    /// Implement the computation of the bushing force, in local
    /// coordinates of the loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elasto-plastic bushing acting between two bodies.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
/// Also, it allows a very simple plasticity model, to cap the plastic force on x,y,z given three yelds.
class MotionApi MotionLoadBodyBodyBushingPlastic : public MotionLoadBodyBodyBushingSpherical {
  public:
    MotionLoadBodyBodyBushingPlastic(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_application,  ///< create the bushing here, in abs. coordinates.
        const MotionVector<>& mstiffness,      ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping,        ///< damping, along x y z axes of the abs_application
        const MotionVector<>& myield           ///< plastic yield, along x y z axes of the abs_application
    );

    /// Set plastic yield, forces beyond this limit will be capped.
    /// Expressed along the x y z axes of loc_application_B.
    void SetYeld(const MotionVector<> myeld) { yield = myeld; }
    MotionVector<> GetYeld() const { return yield; }

    /// 获取 current accumulated plastic deformation.
    /// This could become nonzero if forces went beyond the plastic yield.
    MotionVector<> GetPlasticDeformation() const { return plastic_def; }

  protected:
    MotionVector<> yield;
    MotionVector<> plastic_def;

    /// Implement the computation of the bushing force, in local
    /// coordinates of the loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic translational/rotational bushing acting between two bodies.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body , and three rotational stiffness values for (small) rotations about X Y Z of the
/// same coordinate system.
/// This is equivalent to having a bushing with 6x6 diagonal local stiffness matrix.
class MotionApi MotionLoadBodyBodyBushingMate : public MotionLoadBodyBodyBushingSpherical {
  public:
    MotionLoadBodyBodyBushingMate(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_application,  ///< create the bushing here, in abs. coordinates.
        const MotionVector<>& mstiffness,      ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping,        ///< damping, along x y z axes of the abs_application
        const MotionVector<>& mrotstiffness,   ///< rotational stiffness, about x y z axes of the abs_application
        const MotionVector<>& mrotdamping      ///< rotational damping, about x y z axes of the abs_application
    );

    /// Set radial stiffness, along the x y z axes of loc_application_B, es [N/m]
    void SetRotationalStiffness(const MotionVector<> mstiffness) { rot_stiffness = mstiffness; }
    MotionVector<> GetRotationalStiffness() const { return rot_stiffness; }

    /// Set radial damping, along the x y z axes of loc_application_B, es [Ns/m]
    void SetRotationalDamping(const MotionVector<> mdamping) { rot_damping = mdamping; }
    MotionVector<> GetRotationalDamping() const { return rot_damping; }

  protected:
    MotionVector<> rot_stiffness;
    MotionVector<> rot_damping;

    /// Implement the computation of the bushing force, in local
    /// coordinates of the loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic translational/rotational bushing acting between two bodies.
/// It uses a full user-defined 6x6 matrix [K] to express the local stiffness of the
/// bushing, assumed expressed in the bushing coordinate system  attached
/// to the second body. A user-defined 6x6 matrix [D] can be defined for damping, as well.
/// Note that this assumes small rotations.
/// Differently from the simpler MotionLoadBodyBodyBushingMate and MotionLoadBodyBodyBushingSpherical
/// this can represent coupled effects, by using extra-diagonal terms in [K] and/or [D].
class MotionApi MotionLoadBodyBodyBushingGeneric : public MotionLoadBodyBody {
  public:
    MotionLoadBodyBodyBushingGeneric(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_application,  ///< create the bushing here, in abs. coordinates.
        MotionMatrixConstRef mstiffness,       ///< stiffness as a 6x6 matrix, local in the abs_application frame
        MotionMatrixConstRef mdamping          ///< damping as a 6x6 matrix, local in the abs_application frame
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyBodyBushingGeneric* Clone() const override { return new MotionLoadBodyBodyBushingGeneric(*this); }

    /// 设置一个 generic 6x6 stiffness matrix, expressed in local
    /// coordinate system of loc_application_B.
    void SetStiffnessMatrix(MotionMatrixConstRef mstiffness) { stiffness = mstiffness; }
    const MotionMatrixNM<double, 6, 6>& GetStiffnessMatrix() const { return stiffness; }

    /// 设置一个 generic 6x6 damping matrix, expressed in local
    /// coordinate system of loc_application_B.
    void SetDampingMatrix(MotionMatrixConstRef mdamping) { damping = mdamping; }
    const MotionMatrixNM<double, 6, 6>& GetDampingMatrix() const { return damping; }

    /// 设置 initial pre-load of the bushing, applied to loc_application_A,
    /// expressed in local coordinate system of loc_application_B.
    /// By default it is zero.
    void SetNeutralForce(const MotionVector<> mf) { neutral_force = mf; }
    MotionVector<> GetNeutralForce() const { return neutral_force; }

    /// 设置 initial pre-load torque of the bushing, applied to loc_application_A,
    /// expressed in local coordinate system of loc_application_B.
    /// By default it is zero.
    void SetNeutralTorque(const MotionVector<> mt) { neutral_torque = mt; }
    MotionVector<> GetNeutralTorque() const { return neutral_torque; }

    /// Set/get the initial pre-displacement of the bushing, as the pre-displacement
    /// of A, expressed in local coordinate system of loc_application_B.
    /// Default behavior is no initial pre-displacement.
    MotionFrame<>& NeutralDisplacement() { return neutral_displacement; }

  protected:
    MotionMatrixNM<double, 6, 6> stiffness;
    MotionMatrixNM<double, 6, 6> damping;

    MotionVector<> neutral_force;
    MotionVector<> neutral_torque;
    MotionFrame<> neutral_displacement;

    virtual bool IsStiff() override { return true; }

    /// Implement the computation of the bushing force, in local
    /// coordinates of the loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

//------------------------------------------------------------------------------------------------

/// Load representing a scalar force acting between two bodies.
/// This matches the UG/NX "Scalar Force" semantics: a one-dimensional force between two
/// application points/markers, whose magnitude is a scalar function of time, relative
/// displacement and/or relative velocity along the chosen direction.
/// By default the force creates an action-reaction pair on the two bodies; optionally
/// it can be declared action-only (only body B receives the force).
class MotionApi MotionLoadBodyBodyScalarForce : public MotionLoadBodyBody {
  public:
    /// Direction mode for the scalar force.
    enum DirectionMode {
        DIRECTION_LINE,           ///< Along the line connecting the two application points.
        DIRECTION_FIXED_ABS,      ///< Fixed direction in the absolute coordinate system.
        DIRECTION_FIXED_LOCAL_A,  ///< Fixed direction in body A local coordinate system.
        DIRECTION_FIXED_LOCAL_B,  ///< Fixed direction in body B local coordinate system.
        /// UG/NX three-point force: direction = line from an "origin" point to a "target"
        /// point, both independent of the application points. The two direction points
        /// may live on any bodies (including a third-party body or ground).
        DIRECTION_THREE_POINT,
    };

    /// Callback interface for scalar force magnitude evaluation.
    /// The force magnitude is F = evaluate(time, s, s_dt), where s is the signed relative
    /// displacement along the force direction and s_dt is the signed relative velocity.
    class ForceFunctor {
      public:
        virtual ~ForceFunctor() {}
        virtual double evaluate(double time, double s, double s_dt) = 0;
    };

    MotionLoadBodyBodyScalarForce(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_applicationA, ///< application frame on body A, in abs. coordinates.
        const MotionFrame<>& abs_applicationB  ///< application frame on body B, in abs. coordinates.
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyBodyScalarForce* Clone() const override { return new MotionLoadBodyBodyScalarForce(*this); }

    /// Set the direction mode.
    void SetDirectionMode(DirectionMode mode) { m_dir_mode = mode; }
    DirectionMode GetDirectionMode() const { return m_dir_mode; }

    /// Set the fixed direction vector. Meaning depends on direction mode:
    ///   - DIRECTION_FIXED_ABS:      absolute coordinates
    ///   - DIRECTION_FIXED_LOCAL_A:  body A local coordinates
    ///   - DIRECTION_FIXED_LOCAL_B:  body B local coordinates
    void SetDirection(const MotionVector<>& dir) { m_direction = dir; }
    MotionVector<> GetDirection() const { return m_direction; }

    /// Set the constant force magnitude (used when no custom functor is registered).
    void SetMagnitude(double mag) { m_magnitude = mag; }
    double GetMagnitude() const { return m_magnitude; }

    /// Register a custom functor for force magnitude evaluation.
    void RegisterForceFunctor(std::shared_ptr<ForceFunctor> functor) { m_functor = functor; }
    std::shared_ptr<ForceFunctor> GetForceFunctor() const { return m_functor; }

    /// Get the last computed scalar force magnitude.
    double GetScalarForce() const { return m_scalar_force; }

    /// Coordinate and rate actually supplied to the force callback at the last
    /// physical update (distance for line mode, signed projection otherwise).
    double GetCoordinate() const { return m_coordinate; }
    double GetCoordinateRate() const { return m_coordinate_rate; }

    /// If true, only body B receives the force (no reaction on A).
    void SetActionOnly(bool val) { m_action_only = val; }
    bool GetActionOnly() const { return m_action_only; }

    /// Configure the three-point direction reference: direction is taken from the
    /// real-time line origin_marker -> target_marker (absolute positions each step).
    /// The two reference frames are given in absolute coordinates at configuration
    /// time and stored in the local coordinates of their host bodies, so they follow
    /// the bodies during the simulation.
    /// A null host body means the point is fixed in space (ground).
    void SetThreePointDirection(std::shared_ptr<MotionBody> origin_body,
                                const MotionFrame<>& abs_origin,
                                std::shared_ptr<MotionBody> target_body,
                                const MotionFrame<>& abs_target);

    // 三点方向的参考点直接跟随 marker，支持参考点所在柔性体的变形。
    void SetDirectionMarkers(const std::shared_ptr<MotionMarker>& origin,
                             const std::shared_ptr<MotionMarker>& target);

    /// Implement the computation of the scalar force, in local coordinates of loc_application_B.
    /// Force is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;

    /// Compute Q, the generalized load. Calls the parent implementation and then,
    /// if action-only, clears the reaction on body A.
    virtual void ComputeQ(MotionState* state_x, MotionStateDelta* state_w) override;

    virtual void ComputeJacobian(MotionState* state_x,
                                 MotionStateDelta* state_w,
                                 MotionMatrixRef mK,
                                 MotionMatrixRef mR,
                                 MotionMatrixRef mM) override;

  protected:
    DirectionMode m_dir_mode;
    MotionVector<> m_direction;
    double m_magnitude;
    double m_scalar_force;
    double m_coordinate;
    double m_coordinate_rate;
    bool m_action_only;
    std::shared_ptr<ForceFunctor> m_functor;

    // Three-point direction reference (DIRECTION_THREE_POINT only):
    // host body (null = ground) + point position in that body's local coordinates.
    std::weak_ptr<MotionMarker> m_dir_origin_marker;
    std::weak_ptr<MotionMarker> m_dir_target_marker;
    std::shared_ptr<MotionBody> m_dir_origin_body;
    MotionVector<> m_dir_origin_local;
    std::shared_ptr<MotionBody> m_dir_target_body;
    MotionVector<> m_dir_target_local;

    virtual bool IsStiff() override { return (m_functor != nullptr) || (m_magnitude != 0.0); }
};

/// 连接独立 I、J Marker 的 Adams 线性六维力元。
class MotionApi MotionLoadBodyBodyFieldElement : public MotionLoadBodyBody {
  public:
    MotionLoadBodyBodyFieldElement(std::shared_ptr<MotionBody> bodyI,
                                   std::shared_ptr<MotionBody> bodyJ,
                                   const MotionFrame<>& abs_I,
                                   const MotionFrame<>& abs_J);

    MotionLoadBodyBodyFieldElement* Clone() const override;
    bool IsStiff() override { return true; }

    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

    void SetStiffnessMatrix(const MotionMatrixNM<double, 6, 6>& stiffness) { m_stiffness = stiffness; }
    const MotionMatrixNM<double, 6, 6>& GetStiffnessMatrix() const { return m_stiffness; }
    void SetDampingMatrix(const MotionMatrixNM<double, 6, 6>& damping) { m_damping = damping; }
    const MotionMatrixNM<double, 6, 6>& GetDampingMatrix() const { return m_damping; }
    void SetReference(const MotionVectorN<double, 6>& reference) { m_reference = reference; }
    const MotionVectorN<double, 6>& GetReference() const { return m_reference; }
    void SetPreload(const MotionVectorN<double, 6>& preload) { m_preload = preload; }
    const MotionVectorN<double, 6>& GetPreload() const { return m_preload; }

  protected:
    void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
    void ComputeQ(MotionState* state_x, MotionStateDelta* state_w) override;

  private:
    MotionLoadBodyBodyFieldElement(const MotionLoadBodyBodyFieldElement&) = default;
    MotionLoadBodyBodyFieldElement& operator=(const MotionLoadBodyBodyFieldElement&) = delete;

    MotionMatrixNM<double, 6, 6> m_stiffness;
    MotionMatrixNM<double, 6, 6> m_damping;
    MotionVectorN<double, 6> m_reference;
    MotionVectorN<double, 6> m_preload;
};

//------------------------------------------------------------------------------------------------

/// Load representing a scalar torque acting between two bodies.
/// This matches the UG/NX "Scalar Torque" semantics: a one-dimensional torque between two
/// application points/markers, acting about a chosen axis, whose magnitude is a scalar function
/// of time, relative rotation angle and/or relative angular velocity about that axis.
/// By default the torque creates an action-reaction pair on the two bodies; optionally
/// it can be declared action-only (only body B receives the torque).
class MotionApi MotionLoadBodyBodyScalarTorque : public MotionLoadBodyBody {
  public:
    /// Axis mode for the scalar torque.
    enum AxisMode {
        AXIS_LINE,           ///< About the axis connecting the two application points.
        AXIS_FIXED_ABS,      ///< Fixed axis in the absolute coordinate system.
        AXIS_FIXED_LOCAL_A,  ///< Fixed axis in body A local coordinate system.
        AXIS_FIXED_LOCAL_B,  ///< Fixed axis in body B local coordinate system.
        /// UG/NX three-point torque: axis = line from an "origin" point to a "target"
        /// point, both independent of the application points (same semantics as the
        /// three-point force direction reference).
        AXIS_THREE_POINT,
    };

    /// Callback interface for scalar torque magnitude evaluation.
    /// The torque magnitude is T = evaluate(time, theta, theta_dt), where theta is the signed
    /// relative rotation angle about the torque axis and theta_dt is the signed relative angular
    /// velocity about that axis.
    class TorqueFunctor {
      public:
        virtual ~TorqueFunctor() {}
        virtual double evaluate(double time, double theta, double theta_dt) = 0;
    };

    MotionLoadBodyBodyScalarTorque(
        std::shared_ptr<MotionBody> mbodyA,    ///< body A
        std::shared_ptr<MotionBody> mbodyB,    ///< body B
        const MotionFrame<>& abs_applicationA, ///< application frame on body A, in abs. coordinates.
        const MotionFrame<>& abs_applicationB  ///< application frame on body B, in abs. coordinates.
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadBodyBodyScalarTorque* Clone() const override { return new MotionLoadBodyBodyScalarTorque(*this); }

    /// Set the axis mode.
    void SetAxisMode(AxisMode mode) { m_axis_mode = mode; }
    AxisMode GetAxisMode() const { return m_axis_mode; }

    /// Set the fixed axis vector. Meaning depends on axis mode:
    ///   - AXIS_FIXED_ABS:      absolute coordinates
    ///   - AXIS_FIXED_LOCAL_A:  body A local coordinates
    ///   - AXIS_FIXED_LOCAL_B:  body B local coordinates
    void SetAxis(const MotionVector<>& axis) { m_axis = axis; }
    MotionVector<> GetAxis() const { return m_axis; }

    /// Set the constant torque magnitude (used when no custom functor is registered).
    void SetMagnitude(double mag) { m_magnitude = mag; }
    double GetMagnitude() const { return m_magnitude; }

    /// Configure the three-point axis reference: axis is taken from the
    /// real-time line origin_marker -> target_marker (same pattern as the scalar
    /// force three-point direction). Null host body means the point is on ground.
    void SetThreePointAxis(std::shared_ptr<MotionBody> origin_body,
                           const MotionFrame<>& abs_origin,
                           std::shared_ptr<MotionBody> target_body,
                           const MotionFrame<>& abs_target);

    /// Register a custom functor for torque magnitude evaluation.
    void RegisterTorqueFunctor(std::shared_ptr<TorqueFunctor> functor) { m_functor = functor; }
    std::shared_ptr<TorqueFunctor> GetTorqueFunctor() const { return m_functor; }

    /// Get the last computed scalar torque magnitude.
    double GetScalarTorque() const { return m_scalar_torque; }

    /// Relative angle and angular rate actually supplied to the torque callback
    /// at the last physical update, in rad and rad/time.
    double GetCoordinate() const { return m_coordinate; }
    double GetCoordinateRate() const { return m_coordinate_rate; }

    /// If true, only body B receives the torque (no reaction on A).
    void SetActionOnly(bool val) { m_action_only = val; }
    bool GetActionOnly() const { return m_action_only; }

    // 三点转轴的参考点直接跟随 marker，支持参考点所在柔性体的变形。
    void SetAxisMarkers(const std::shared_ptr<MotionMarker>& origin,
                        const std::shared_ptr<MotionMarker>& target);

    /// Implement the computation of the scalar torque, in local coordinates of loc_application_B.
    /// Torque is assumed applied to loc_application_B of body B, and its opposite reaction to A.
    virtual void ComputeBodyBodyForceTorque(const MotionFrameMoving<>& rel_AB,
                                            MotionVector<>& loc_force,
                                            MotionVector<>& loc_torque) override;

    /// Compute Q, the generalized load. Calls the parent implementation and then,
    /// if action-only, clears the reaction on body A.
    virtual void ComputeQ(MotionState* state_x, MotionStateDelta* state_w) override;

    virtual void ComputeJacobian(MotionState* state_x,
                                 MotionStateDelta* state_w,
                                 MotionMatrixRef mK,
                                 MotionMatrixRef mR,
                                 MotionMatrixRef mM) override;

  protected:
    AxisMode m_axis_mode;
    MotionVector<> m_axis;
    double m_magnitude;
    double m_scalar_torque;
    double m_coordinate;
    double m_coordinate_rate;
    bool m_action_only;
    std::shared_ptr<TorqueFunctor> m_functor;

    // Three-point axis reference (AXIS_THREE_POINT only):
    // host body (null = ground) + point position in that body's local coordinates.
    std::weak_ptr<MotionMarker> m_axis_origin_marker;
    std::weak_ptr<MotionMarker> m_axis_target_marker;
    std::shared_ptr<MotionBody> m_axis_origin_body;
    MotionVector<> m_axis_origin_local;
    std::shared_ptr<MotionBody> m_axis_target_body;
    MotionVector<> m_axis_target_local;

    virtual bool IsStiff() override { return (m_functor != nullptr) || (m_magnitude != 0.0); }
};

}  // end namespace motion

#endif
