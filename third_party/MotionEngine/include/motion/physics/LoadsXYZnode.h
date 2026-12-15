#ifndef MOTION_LOADSXYZNODE_H
#define MOTION_LOADSXYZNODE_H

#include "motion/physics/Load.h"
#include "motion/physics/NodeXYZ.h"
#include "motion/physics/Body.h"
#include "motion/functions/Function.h"

namespace motion {

// This file contains a number of ready-to-use loads (MotionLoad inherited classes and
// their embedded MotionLoader classes) that can be applied to objects of MotionNodeXYZ (and 
// inherited classes) type.
// These are 'simplified' tools, that save you from inheriting your custom 
// loads. 
// Or just look at these classes and learn how to implement some special type of load.


// A first example, mostly an exercise, that inherits from MotionLoaderUVWatomic:

/// FORCE AT XYZ NODE
/// Loader for a constant force applied at a XYZ node.
/// Note that an equivalent shortcut is to set directly the node's own force member data
/// as mynode->SetForce(), but this other approach is more object-oriented (es. you can 
/// apply multiple forces at a single node, etc)
/// Another option is to use MotionLoadXYZnodeForceAbsolute
class MotionLoaderXYZnode : public MotionLoaderUVWatomic {
  private:
    MotionVector<> force;

  public:
    // Useful: a constructor that also sets MotionLoadable
    MotionLoaderXYZnode(std::shared_ptr<MotionLoadableUVW> mloadable) : MotionLoaderUVWatomic(mloadable, 0, 0, 0), force(VNULL) {}

    // Compute F=F(u,v,w)
    // Implement it from base class.
    virtual void ComputeF(const double U,        ///< parametric coordinate -not used
                          const double V,        ///< parametric coordinate -not used
                          const double W,        ///< parametric coordinate -not used
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) {
        F.segment(0, 3) = force.eigen();
    }

    /// 设置 force, assumed to be constant in space and time and assumed applied at the node.
    void SetForce(const MotionVector<>& mf) { force = mf; }

    /// 获取 applied force.
    const MotionVector<>& GetForce() const { return force; }
};

/// Force at XYZ node (ready to use load)
class MotionLoadXYZnode : public MotionLoad<MotionLoaderXYZnode> {
  public:
    MotionLoadXYZnode(std::shared_ptr<MotionNodeXYZ> mloadable) : MotionLoad<MotionLoaderXYZnode>(mloadable) {}
};



////////////////////////////////////////////////////////////////////////////
// 
//  LOADS ON:   MotionNodeXYZ


/// 基类 for loads representing a concentrated force acting on a MotionNodeXYZ.
/// Users should inherit from this and implement custom ComputeForce(), this is enough
/// to have the load working.
/// Note: there are already some predefined examples, ie. children classes 
/// with common concrete implementations, such as MotionLoadXYZnodeForceAbsolute ;
/// take inspiration from those example to inherit your own load if they are not enough.
class MotionApi MotionLoadXYZnodeForce : public MotionLoadCustom {
  public:
    MotionLoadXYZnodeForce(std::shared_ptr<MotionNodeXYZ> body  ///< node to apply load to
    );

    /// Compute the force on the node, in absolute coordsystem,
    /// given position of node as abs_pos.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeForce(const MotionVector<>& abs_pos,
									 const MotionVector<>& abs_vel,
                                           MotionVector<>& abs_force) = 0;

	// Optional: inherited classes could implement this to avoid the
    // default numerical computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

	/// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in absolute coordinate system, assumed applied to node
    MotionVector<> GetForce() const { return computed_abs_force; }

  protected:

	/// Inherited classes could override this and return true, if the load benefits from a jacobian
	/// when using implicit integrators. 
    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;

	MotionVector<> computed_abs_force;
};



 // Example: 
/// Load representing a concentrated force acting on a MotionNodeXYZ,
/// as a constant force, or it provides a function to modulate 
/// it with time.
class MotionApi MotionLoadXYZnodeForceAbsolute : public MotionLoadXYZnodeForce {
  public:
    MotionLoadXYZnodeForceAbsolute(std::shared_ptr<MotionNodeXYZ> node,  ///< node to apply load to
                    const MotionVector<>& force        ///< force to apply, assumed in absolute coordsys,
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZnodeForceAbsolute* Clone() const override { return new MotionLoadXYZnodeForceAbsolute(*this); }

	/// Compute the force on the node, in absolute coordsystem,
    /// given position of node as abs_pos.
    virtual void ComputeForce(const MotionVector<>& abs_pos,
									 const MotionVector<>& abs_vel,
                                           MotionVector<>& abs_force) override;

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
//  LOADS ON:   MotionNodeXYZ ---- MotionNodeXYZ


/// 基类 for loads representing a concentrated force acting between two MotionNodeXYZ.
/// Users should inherit from this and implement a custom ComputeForce(), this is enough
/// to have the load working.
/// Note: there are already some predefined examples, ie. children classes 
/// with common concrete implementations, such as MotionLoadXYZnodeXYZnodeSpring MotionLoadXYZnodeXYZnodeBushing etc.;
/// take inspiration from those example to inherit your own load if they are not enough.
class MotionApi MotionLoadXYZnodeXYZnode : public MotionLoadCustomMultiple {
  public:
    MotionLoadXYZnodeXYZnode(std::shared_ptr<MotionNodeXYZ> mnodeA,  ///< node A to apply load to
						 std::shared_ptr<MotionNodeXYZ> mnodeB   ///< node B to apply load to, as reaction
    );

    /// Compute the force on the node A, in absolute coordsystem,
    /// given position and speed of node respect to the other. Node B gets the opposite.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeForce(const MotionVector<>& rel_pos,
							  const MotionVector<>& rel_vel,
                              MotionVector<>& abs_force) = 0;

	// Optional: inherited classes could implement this to avoid the
    // default numerical computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// Compute Q, the generalized load.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

	/// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in absolute coordinate system, assumed applied to node
    MotionVector<> GetForce() const { return computed_abs_force; }

  protected:

	/// Inherited classes could override this and return true, if the load benefits from a jacobian
	/// when using implicit integrators. 
    virtual bool IsStiff() override { return false; }

    virtual void Update(double time) override;

	MotionVector<> computed_abs_force;
};


 // Example:   
/// Load representing a spring between two MotionNodeXYZ, with given damping and spring constants,
/// directed as the distance between the two.
class MotionApi MotionLoadXYZnodeXYZnodeSpring : public MotionLoadXYZnodeXYZnode {
  public:
    MotionLoadXYZnodeXYZnodeSpring(std::shared_ptr<MotionNodeXYZ> mnodeA,  ///< node to apply load to
                               std::shared_ptr<MotionNodeXYZ> mnodeB,  ///< node to apply load to as reaction
                               double mK,                          ///< stiffness,
                               double mR,                          ///< damping,
                               double mD0 = 0                      ///< initial rest length
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZnodeXYZnodeSpring* Clone() const override { return new MotionLoadXYZnodeXYZnodeSpring(*this); }

	/// Compute the force on the nodeA, in absolute coordsystem,
    /// given relative position of nodeA respect to B, in absolute basis
    virtual void ComputeForce(const MotionVector<>& rel_pos,
									 const MotionVector<>& rel_vel,
                                           MotionVector<>& abs_force) override;

    /// Set stiffness, along direction, es [N/m]
    void SetStiffness(const double mstiffness) { K = mstiffness; }
    double GetStiffness() const { return K; }

    /// Set damping, along direction, es [Ns/m]
    void SetDamping(const double mdamping) { R = mdamping; }
    double GetDamping() const { return R; }

	/// Set initial spring length, es [m]
    void SetRestLength(const double mrest) { d_0 = mrest; }
    double GetRestLength() const { return d_0; }

	/// Use this to enable the stiff force computation (i.e. it enables the
	/// automated computation of the jacobian by numerical differentiation to 
	/// elp the convergence of implicit integrators, but adding CPU overhead).
	void SetStiff(bool ms) { this->is_stiff = ms; }

  protected:
	  double K;
	  double R;
	  double d_0;
	  bool is_stiff;

	  virtual bool IsStiff() override { return is_stiff; }
};


 // Example:
/// Load representing a XYZ bushing between two MotionNodeXYZ, with given 
/// with spring stiffness as a MotionFunction of displacement, for each X,Y,Z direction.
class MotionApi MotionLoadXYZnodeXYZnodeBushing : public MotionLoadXYZnodeXYZnode {
  public:
    MotionLoadXYZnodeXYZnodeBushing(std::shared_ptr<MotionNodeXYZ> mnodeA,  ///< node to apply load to
                                std::shared_ptr<MotionNodeXYZ> mnodeB   ///< node to apply load to as reaction
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZnodeXYZnodeBushing* Clone() const override { return new MotionLoadXYZnodeXYZnodeBushing(*this); }

	/// Compute the force on the nodeA, in absolute coordsystem,
    /// given relative position of nodeA respect to B, in absolute basis
    virtual void ComputeForce(const MotionVector<>& rel_pos,
									 const MotionVector<>& rel_vel,
                                           MotionVector<>& abs_force) override;
	
	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceX(std::shared_ptr<MotionFunction> fx) { force_dX = fx; }

	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceY(std::shared_ptr<MotionFunction> fy) { force_dY = fy; }
	
	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceZ(std::shared_ptr<MotionFunction> fz) { force_dZ = fz; }

	/// Set xyz constant damping coefficients [Ns/m] 
	/// along the three absolute directions xyz
    void SetDamping(const MotionVector<> mdamping) { R = mdamping; }
    MotionVector<> GetDamping() const { return R; }

	/// Use this to enable the stiff force computation (i.e. it enables the
	/// automated computation of the jacobian by numerical differentiation to 
	/// elp the convergence of implicit integrators, but adding CPU overhead).
	void SetStiff(bool ms) { this->is_stiff = ms; }

  protected:
	  std::shared_ptr<MotionFunction> force_dX;
	  std::shared_ptr<MotionFunction> force_dY;
	  std::shared_ptr<MotionFunction> force_dZ;

	  MotionVector<> R;

	  bool is_stiff;

	  virtual bool IsStiff() override { return is_stiff; }
};




////////////////////////////////////////////////////////////////////////////
// 
//  LOADS ON:   MotionNodeXYZ ---- MotionBody



/// 基类 for loads representing a concentrated force acting between a MotionNodeXYZ and a MotionBody
/// Users should inherit from this and implement a custom ComputeForce(), this is enough
/// to have the load working.
/// Note: there are already some predefined examples, ie. children classes 
/// with common concrete implementations, such as MotionLoadXYZnodeBodySpring MotionLoadXYZnodeBodyBushing etc.;
/// take inspiration from those example to inherit your own load if they are not enough.
class MotionApi MotionLoadXYZnodeBody : public MotionLoadCustomMultiple {
  public:
    MotionLoadXYZnodeBody   (std::shared_ptr<MotionNodeXYZ> nodeA,    ///< node
						 std::shared_ptr<MotionBody> bodyB        ///< body 
    );

    /// Compute the force on the nodeA, in local coordsystem of SetApplicationFrameB (the 
	/// auxiliary frame attached to body) given relative position of nodeA respect to B
    /// Body will receive the reaction force.
    /// Inherited classes MUST IMPLEMENT THIS.
    virtual void ComputeForce(const MotionFrameMoving<>& rel_AB,
                               MotionVector<>& loc_force) = 0;

    // Optional: inherited classes could implement this to avoid the
    // default numerical computation of jacobians:
    //   virtual void ComputeJacobian(...) // see MotionLoad

    /// For diagnosis purposes, this can return the actual last computed value of
    /// the applied force, expressed in coordinate system of loc_application_B, assumed applied to node.
    MotionVector<> GetForce() const { return computed_loc_force; }

    /// 设置 application frame of bushing on bodyB
    void SetApplicationFrameB(const MotionFrame<>& mpB) { loc_application_B = mpB; }
    MotionFrame<> GetApplicationFrameB() const { return loc_application_B; }

    /// 获取一个bsolute coordinate of frame B (last computed)
    MotionFrameMoving<> GetAbsoluteFrameB() const { return frame_Bw; }

    std::shared_ptr<MotionNodeXYZ> GetNodeA() const;
    std::shared_ptr<MotionBody> GetBodyB() const;

  protected:
    MotionFrame<> loc_application_B;  ///< application point on body B (local)
    MotionVector<> computed_loc_force;  ///< store computed values here
    MotionFrameMoving<> frame_Aw;     ///< for results
    MotionFrameMoving<> frame_Bw;     ///< for results

    /// Compute Q, the generalized load. It calls ComputeBodyBodyForceTorque, so in
    /// children classes you do not need to implement it.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;
};


 // Example:
/// Load representing a spring between a MotionNodeXYZ and a MotionBody, where the
/// anchoring to body can be set via SetApplicationFrameB().
class MotionApi MotionLoadXYZnodeBodySpring : public MotionLoadXYZnodeBody {
  public:
	  MotionLoadXYZnodeBodySpring    (std::shared_ptr<MotionNodeXYZ> mnodeA,  ///< node to apply load to
								  std::shared_ptr<MotionBody> mbodyB,   ///< node to apply load to as reaction
								  double mK,	///< stiffness,
								  double mR,	///< damping,
								  double mD0=0	///< initial rest length
    );

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZnodeBodySpring* Clone() const override { return new MotionLoadXYZnodeBodySpring(*this); }

	/// Compute the force on the nodeA, in local coordsystem of SetApplicationFrameB (the 
	/// auxiliary frame attached to body) given relative position of nodeA respect to B
    virtual void ComputeForce(const MotionFrameMoving<>& rel_AB,
                               MotionVector<>& loc_force) override;

    /// Set stiffness, along direction, es [N/m]
    void SetStiffness(const double mstiffness) { K = mstiffness; }
    double GetStiffness() const { return K; }

    /// Set damping, along direction, es [Ns/m]
    void SetDamping(const double mdamping) { R = mdamping; }
    double GetDamping() const { return R; }

	/// Set initial spring length, es [m]
    void SetRestLength(const double mrest) { d_0 = mrest; }
    double GetRestLength() const { return d_0; }

	/// Use this to enable the stiff force computation (i.e. it enables the
	/// automated computation of the jacobian by numerical differentiation to 
	/// elp the convergence of implicit integrators, but adding CPU overhead).
	void SetStiff(bool ms) { this->is_stiff = ms; }

  protected:
	  double K;
	  double R;
	  double d_0;
	  bool is_stiff;

	  virtual bool IsStiff() override { return is_stiff; }
};


 // Example:
/// Load representing a XYZ bushing between a MotionNodeXYZ and a MotionBody application point, with given 
/// with spring stiffness as a MotionFunction of displacement, for each X,Y,Z direction along the 
/// auxiliary frame at the attachment point. You can set the attachment point via SetApplicationFrameB().
class MotionApi MotionLoadXYZnodeBodyBushing : public MotionLoadXYZnodeBody {
  public:
	  MotionLoadXYZnodeBodyBushing   (std::shared_ptr<MotionNodeXYZ> mnodeA,  ///< node to apply load 
								  std::shared_ptr<MotionBody> mbodyB);   ///< body to apply load 

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadXYZnodeBodyBushing* Clone() const override { return new MotionLoadXYZnodeBodyBushing(*this); }

	/// Compute the force on the nodeA, in local coordsystem of SetApplicationFrameB (the 
	/// auxiliary frame attached to body) given relative position of nodeA respect to B
    virtual void ComputeForce(const MotionFrameMoving<>& rel_AB,
                               MotionVector<>& loc_force) override;
	
	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceX(std::shared_ptr<MotionFunction> fx) { force_dX = fx; }

	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceY(std::shared_ptr<MotionFunction> fy) { force_dY = fy; }
	
	/// Set force as a function of displacement on X. Default was constant zero. 
	void SetFunctionForceZ(std::shared_ptr<MotionFunction> fz) { force_dZ = fz; }

	/// Set xyz constant damping coefficients [Ns/m] along the three directions xyz, assuming
	/// local xyz directions of the frame attached to body via SetApplicationFrameB.
    void SetDamping(const MotionVector<> mdamping) { R = mdamping; }
    MotionVector<> GetDamping() const { return R; }

	/// Use this to enable the stiff force computation (i.e. it enables the
	/// automated computation of the jacobian by numerical differentiation to 
	/// elp the convergence of implicit integrators, but adding CPU overhead).
	void SetStiff(bool ms) { this->is_stiff = ms; }

  protected:
	  std::shared_ptr<MotionFunction> force_dX;
	  std::shared_ptr<MotionFunction> force_dY;
	  std::shared_ptr<MotionFunction> force_dZ;
	  
	  MotionVector<> R;

	  bool is_stiff;

	  virtual bool IsStiff() override { return is_stiff; }
};



}  // end namespace motion

#endif
