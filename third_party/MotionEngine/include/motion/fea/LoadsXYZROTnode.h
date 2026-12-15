#ifndef MOTION_LOADSXYZROTNODE_H
#define MOTION_LOADSXYZROTNODE_H

#include "motion/physics/Load.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/physics/Body.h"
#include "motion/functions/Function.h"

namespace motion {
namespace fea {

////////////////////////////////////////////////////////////////////////////
//
//  LOADS ON:   MotionNodeFEAxyzrot

/// 基类 for loads representing a concentrated wrench (force + torque) acting on a MotionNodeFEAxyzrot.
/// Users should inherit from this and implement custom ComputeForceTorque(), this is enough to have the load working.
/// Note: there are already some predefined examples, i.e. children classes with common concrete implementations, such
/// as MotionLoadXYZROTnodeForceAbsolute; take inspiration from those example to inherit your own load if they are not
/// enough.
class MotionApi MotionLoadXYZROTnode : public MotionLoadCustom {
  public:
    MotionLoadXYZROTnode(std::shared_ptr<MotionNodeFEAxyzrot> body  ///< node to apply load to
    );

    /// Compute the force and torque on the node, in absolute coordsystem,
    /// given absolute position and speed of node passed via node_frame_abs_pos_vel.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& node_frame_abs_pos_vel,
                                    MotionVector<>& abs_force,
                                    MotionVector<>& abs_torque) = 0;

    // Optional: inherited classes could implement this to avoid the
    // default 数值 computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in absolute coordinate system, assumed applied to node
    MotionVector<> GetForce() const { return computed_abs_force; }

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied torque, expressed in absolute coordinate system, assumed applied to node
    MotionVector<> GetTorque() const { return computed_abs_torque; }

  protected:
    /// Inherited classes could override this and return true, if the load benefits from a jacobian
    /// when using implicit integrators.
    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;

    MotionVector<> computed_abs_force;
    MotionVector<> computed_abs_torque;
};

/// Load representing a concentrated force acting on a MotionNodeXYZ, as a constant force, or it provides a function to
/// modulate it with time. As it is constant in space, IsStiff() is false, as default.
class MotionApi MotionLoadXYZROTnodeForceAbsolute : public MotionLoadXYZROTnode {
  public:
    MotionLoadXYZROTnodeForceAbsolute(std::shared_ptr<MotionNodeFEAxyzrot> node,  ///< node to apply load to
                                  const MotionVector<>& force  ///< force to apply, assumed in absolute coordsys,
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZROTnodeForceAbsolute* Clone() const override { return new MotionLoadXYZROTnodeForceAbsolute(*this); }

    /// Compute the force on the node, in absolute coordsystem,
    /// given absolute position and speed of node passed via node_frame_abs_pos_vel.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& node_frame_abs_pos_vel,
                                    MotionVector<>& abs_force,
                                    MotionVector<>& abs_torque) override;

    /// 设置 applied force vector: it is assumed constant, unless a
    /// non-constant scaling time function is provided.
    /// It is expressed in absolute coordinates.
    void SetForceBase(const MotionVector<>& force);

    /// 返回 current force vector (scaled by the current modulation value).
    MotionVector<> GetForce() const;

    /// Set modulation function.
    /// This is a function of time which (optionally) modulates the specified applied force.
    /// By default the modulation is a constant function, always returning a value of 1.
    void SetModulationFunction(std::shared_ptr<MotionFunction> modulation) { m_modulation = modulation; }

  protected:
    MotionVector<> m_force_base;  ///< base force value

    std::shared_ptr<MotionFunction> m_modulation;  ///< modulation function of time
    double m_scale;                            ///< scaling factor (current modulation value)

    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;
};

////////////////////////////////////////////////////////////////////////////
//
//  LOADS ON:   MotionNodeFEAxyzrot ---- MotionNodeFEAxyzrot

/// 基类 for loads representing a concentrated wrench (force & torque) acting between two MotionNodeFEAxyzrot.
/// The force & torque is applied between two local references attached to the two nodes, loc_application_A and
/// loc_application_B, not necessarily centered in the respective nodes. Users should inherit from this and implement a
/// custom ComputeForceTorque(), this is enough to have the load working. Note: there are already some predefined
/// examples, ie. children classes with common concrete implementations, such as
/// MotionLoadXYZROTnodeXYZROTnodeBushingSpherical MotionLoadXYZROTnodeXYZROTnodeBushingMate, etc.; take inspiration from those
/// example to inherit your own load if they are not enough.
class MotionApi MotionLoadXYZROTnodeXYZROTnode : public MotionLoadCustomMultiple {
  public:
    MotionLoadXYZROTnodeXYZROTnode(std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A to apply load to
                               std::shared_ptr<MotionNodeFEAxyzrot> mnodeB,  ///< node B to apply load to, as reaction
                               const MotionFrame<>& abs_application  ///< location of load element (in abs. coordinates)
    );

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A. Inherited
    /// classes MUST IMPLEMENT THIS.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB, MotionVector<>& loc_force, MotionVector<>& loc_torque) = 0;

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    // Optional: inherited classes could implement this to avoid the
    // default 数值 computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetForce() const { return locB_force; }

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied torque, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetTorque() const { return locB_torque; }

    /// 设置 application frame of bushing on bodyA
    void SetApplicationFrameA(const MotionFrame<>& mpA) { loc_application_A = mpA; }
    MotionFrame<> GetApplicationFrameA() const { return loc_application_A; }

    /// 设置 application frame of bushing on bodyB
    void SetApplicationFrameB(const MotionFrame<>& mpB) { loc_application_B = mpB; }
    MotionFrame<> GetApplicationFrameB() const { return loc_application_B; }

    /// 获取一个bsolute coordinate of frame A (last computed)
    MotionFrameMoving<> GetAbsoluteFrameA() const { return frame_Aw; }

    /// 获取一个bsolute coordinate of frame B (last computed)
    MotionFrameMoving<> GetAbsoluteFrameB() const { return frame_Bw; }

    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeA() const;
    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeB() const;

  protected:
    MotionFrame<> loc_application_A;  ///< application point on body A (local)
    MotionFrame<> loc_application_B;  ///< application point on body B (local)
    MotionVector<> locB_force;        ///< store computed values here
    MotionVector<> locB_torque;       ///< store computed values here
    MotionFrameMoving<> frame_Aw;     ///< for results
    MotionFrameMoving<> frame_Bw;     ///< for results
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic bushing acting between two bodies.
/// The bushing is between two local references attached to the two nodes, loc_application_A and loc_application_B,
/// not necessarily centered in the respective nodes.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
class MotionApi MotionLoadXYZROTnodeXYZROTnodeBushingSpherical : public MotionLoadXYZROTnodeXYZROTnode {
  public:
    MotionLoadXYZROTnodeXYZROTnodeBushingSpherical(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeB,  ///< node B
        const MotionFrame<>&
            abs_application,  ///< create bushing here, in abs. coordinates. Will define loc_application_A and B
        const MotionVector<>& mstiffness,  ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping     ///< damping, along x y z axes of the abs_application
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZROTnodeXYZROTnodeBushingSpherical* Clone() const override {
        return new MotionLoadXYZROTnodeXYZROTnodeBushingSpherical(*this);
    }

    /// Set stiffness, along the x y z axes of frame of loc_application_B, es [N/m]
    void SetStiffness(const MotionVector<> mstiffness) { stiffness = mstiffness; }
    MotionVector<> GetStiffness() const { return stiffness; }

    /// Set damping, along the x y z axes of frame of loc_application_B, es [Ns/m]
    void SetDamping(const MotionVector<> mdamping) { damping = mdamping; }
    MotionVector<> GetDamping() const { return damping; }

  protected:
    MotionVector<> stiffness;
    MotionVector<> damping;

    virtual bool IsStiff() override { return true; }

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elasto-plastic bushing acting between two MotionNodeFEAxyzrot.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second node. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
/// Also, it allows a very simple plasticity model, to cap the plastic force on x,y,z given three yelds.
class MotionApi MotionLoadXYZROTnodeXYZROTnodeBushingPlastic : public MotionLoadXYZROTnodeXYZROTnodeBushingSpherical {
  public:
    MotionLoadXYZROTnodeXYZROTnodeBushingPlastic(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeB,  ///< node B
        const MotionFrame<>&
            abs_application,  ///< create the bushing here, in abs. coordinates. Will define loc_application_A and B
        const MotionVector<>& mstiffness,  ///< stiffness, along the x y z axes of the abs_application
        const MotionVector<>& mdamping,    ///< damping, along the x y z axes of the abs_application
        const MotionVector<>& myield       ///< plastic yield, along the x y z axes of the abs_application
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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic translational/rotational bushing acting between two MotionNodeFEAxyzrot nodes.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body , and three rotational stiffness values for (small) rotations about X Y Z of the
/// same coordinate system.
/// This is equivalent to having a bushing with 6x6 diagonal local stiffness matrix.
class MotionApi MotionLoadXYZROTnodeXYZROTnodeBushingMate : public MotionLoadXYZROTnodeXYZROTnodeBushingSpherical {
  public:
    MotionLoadXYZROTnodeXYZROTnodeBushingMate(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeB,  ///< node B
        const MotionFrame<>&
            abs_application,  ///< create the bushing here, in abs. coordinates. Will define loc_application_A and B
        const MotionVector<>& mstiffness,     ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping,       ///< damping, along x y z axes of the abs_application
        const MotionVector<>& mrotstiffness,  ///< rotational stiffness, about x y z axes of the abs_application
        const MotionVector<>& mrotdamping     ///< rotational damping, about x y z axes of the abs_application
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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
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
class MotionApi MotionLoadXYZROTnodeXYZROTnodeBushingGeneric : public MotionLoadXYZROTnodeXYZROTnode {
  public:
    MotionLoadXYZROTnodeXYZROTnodeBushingGeneric(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeB,  ///< node B
        const MotionFrame<>&
            abs_application,  ///< create the bushing here, in abs. coordinates. Will define loc_application_A and B
        MotionMatrixConstRef mstiffness,  ///< stiffness as a 6x6 matrix, local in the abs_application frame
        MotionMatrixConstRef mdamping     ///< damping as a 6x6 matrix, local in the abs_application frame
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZROTnodeXYZROTnodeBushingGeneric* Clone() const override {
        return new MotionLoadXYZROTnodeXYZROTnodeBushingGeneric(*this);
    }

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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

////////////////////////////////////////////////////////////////////////////
//
//  LOADS ON:   MotionNodeFEAxyzrot ---- MotionBody

/// 基类 for loads representing a concentrated wrench (force & torque) acting between a MotionNodeFEAxyzrot and a
/// MotionBody The force & torque is applied between two local references attached to the two nodes, loc_application_A and
/// loc_application_B, not necessarily centered in the respective nodes. Users should inherit from this and implement a
/// custom ComputeForceTorque(), this is enough to have the load working. Note: there are already some predefined
/// examples, ie. children classes with common concrete implementations, such as MotionLoadXYZROTnodeBodyBushingSpherical
/// MotionLoadXYZROTnodeBodyBushingMate, etc.; take inspiration from those example to inherit your
/// own load if they are not enough.
class MotionApi MotionLoadXYZROTnodeBody : public MotionLoadCustomMultiple {
  public:
    MotionLoadXYZROTnodeBody(std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A to apply load to as reaction,
                         std::shared_ptr<MotionBody> mbodyB,           ///< body B to apply load to,
                         const MotionFrame<>& abs_application          ///< location of load element (in abs. coordinates)
    );

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A. Inherited
    /// classes MUST IMPLEMENT THIS.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB, MotionVector<>& loc_force, MotionVector<>& loc_torque) = 0;

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    // Optional: inherited classes could implement this to avoid the
    // default 数值 computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetForce() const { return locB_force; }

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied torque, expressed in coordinate system of loc_application_B, assumed applied to body B
    MotionVector<> GetTorque() const { return locB_torque; }

    /// 设置 application frame of bushing on bodyA
    void SetApplicationFrameA(const MotionFrame<>& mpA) { loc_application_A = mpA; }
    MotionFrame<> GetApplicationFrameA() const { return loc_application_A; }

    /// 设置 application frame of bushing on bodyB
    void SetApplicationFrameB(const MotionFrame<>& mpB) { loc_application_B = mpB; }
    MotionFrame<> GetApplicationFrameB() const { return loc_application_B; }

    /// 获取一个bsolute coordinate of frame A (last computed)
    MotionFrameMoving<> GetAbsoluteFrameA() const { return frame_Aw; }

    /// 获取一个bsolute coordinate of frame B (last computed)
    MotionFrameMoving<> GetAbsoluteFrameB() const { return frame_Bw; }

    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeA() const;
    std::shared_ptr<MotionBody> GetBodyB() const;

  protected:
    MotionFrame<> loc_application_A;  ///< application point on body A (local)
    MotionFrame<> loc_application_B;  ///< application point on body B (local)
    MotionVector<> locB_force;        ///< store computed values here
    MotionVector<> locB_torque;       ///< store computed values here
    MotionFrameMoving<> frame_Aw;     ///< for results
    MotionFrameMoving<> frame_Bw;     ///< for results
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic bushing acting between a MotionNodeFEAxyzrot and a MotionBody.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
class MotionApi MotionLoadXYZROTnodeBodyBushingSpherical : public MotionLoadXYZROTnodeBody {
  public:
    MotionLoadXYZROTnodeBodyBushingSpherical(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionBody> mbodyB,           ///< body B
        const MotionFrame<>& abs_application,         ///< bushing location, in abs. coordinates.
        const MotionVector<>& mstiffness,             ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping                ///< damping, along x y z axes of the abs_application
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZROTnodeBodyBushingSpherical* Clone() const override {
        return new MotionLoadXYZROTnodeBodyBushingSpherical(*this);
    }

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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elasto-plastic bushing acting between a MotionNodeFEAxyzrot and a MotionBody.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body. This is equivalent to having a bushing with 3x3 diagonal local stiffness matrix.
/// Also, it allows a very simple plasticity model, to cap the plastic force on x,y,z given three yelds.
class MotionApi MotionLoadXYZROTnodeBodyBushingPlastic : public MotionLoadXYZROTnodeBodyBushingSpherical {
  public:
    MotionLoadXYZROTnodeBodyBushingPlastic(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionBody> mbodyB,           ///< body B
        const MotionFrame<>& abs_application,         ///< create the bushing here, in abs. coordinates.
        const MotionVector<>& mstiffness,             ///< stiffness, along the x y z axes of the abs_application
        const MotionVector<>& mdamping,               ///< damping, along the x y z axes of the abs_application
        const MotionVector<>& myield                  ///< plastic yield, along the x y z axes of the abs_application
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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic translational/rotational bushing acting between a MotionNodeFEAxyzrot and a MotionBody.
/// It uses three values for stiffness along the X Y Z axes of a coordinate system attached
/// to the second body , and three rotational stiffness values for (small) rotations about X Y Z of the
/// same coordinate system.
/// This is equivalent to having a bushing with 6x6 diagonal local stiffness matrix.
class MotionApi MotionLoadXYZROTnodeBodyBushingMate : public MotionLoadXYZROTnodeBodyBushingSpherical {
  public:
    MotionLoadXYZROTnodeBodyBushingMate(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionBody> mbodyB,           ///< body B
        const MotionFrame<>& abs_application,         ///< create the bushing here, in abs. coordinates.
        const MotionVector<>& mstiffness,             ///< stiffness, along x y z axes of the abs_application
        const MotionVector<>& mdamping,               ///< damping, along x y z axes of the abs_application
        const MotionVector<>& mrotstiffness,          ///< rotational stiffness, about x y z axes of the abs_application
        const MotionVector<>& mrotdamping             ///< rotational damping, about x y z axes of the abs_application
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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;
};

//------------------------------------------------------------------------------------------------

/// Load for a visco-elastic translational/rotational bushing acting between a MotionNodeFEAxyzrot and a MotionBody.
/// It uses a full user-defined 6x6 matrix [K] to express the local stiffness of the
/// bushing, assumed expressed in the bushing coordinate system  attached
/// to the second body. A user-defined 6x6 matrix [D] can be defined for damping, as well.
/// Note that this assumes small rotations.
/// Differently from the simpler MotionLoadBodyBodyBushingMate and MotionLoadBodyBodyBushingSpherical
/// this can represent coupled effects, by using extra-diagonal terms in [K] and/or [D].
class MotionApi MotionLoadXYZROTnodeBodyBushingGeneric : public MotionLoadXYZROTnodeBody {
  public:
    MotionLoadXYZROTnodeBodyBushingGeneric(
        std::shared_ptr<MotionNodeFEAxyzrot> mnodeA,  ///< node A
        std::shared_ptr<MotionBody> mbodyB,           ///< body B
        const MotionFrame<>& abs_application,         ///< create the bushing here, in abs. coordinates.
        MotionMatrixConstRef mstiffness,              ///< stiffness as a 6x6 matrix, local in the abs_application frame
        MotionMatrixConstRef mdamping                 ///< damping as a 6x6 matrix, local in the abs_application frame
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZROTnodeBodyBushingGeneric* Clone() const override {
        return new MotionLoadXYZROTnodeBodyBushingGeneric(*this);
    }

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

    /// Compute the wrench (force & torque) between the two nodes, expressed in local frame of loc_application_B,
    /// given rel_AB, i.e. the position and speed of loc_application_A respect to loc_application_B, expressed in frame
    /// of loc_application_B. Force is assumed applied to loc_application_B, and its opposite reaction to A.
    virtual void ComputeForceTorque(const MotionFrameMoving<>& rel_AB,
                                    MotionVector<>& loc_force,
                                    MotionVector<>& loc_torque) override;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

}  // namespace fea
}  // namespace motion

#endif
