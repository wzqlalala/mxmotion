#ifndef MOTION_SHAFT_H
#define MOTION_SHAFT_H

#include "motion/physics/PhysicsItem.h"
#include "motion/physics/Loadable.h"
#include "motion/solver/VariablesShaft.h"


namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionSystem;

///  类： one-degree-of-freedom mechanical parts with associated
///  inertia (mass, or J moment of inertial for rotating parts).
///  In most cases these represent shafts that can be used to build 1D models
///  of power trains. This is more efficient than simulating power trains
///  modeled with full 3D MotionBody objects.

class MotionApi MotionShaft : public MotionPhysicsItem, public MotionLoadable {

  private:
    double torque;  ///< The torque acting on shaft (force, if used as linear DOF)

    double pos;       //< shaft angle
    double pos_dt;    //< shaft angular velocity
    double pos_dtdt;  //< shaft angular acceleration

    double inertia;  ///< shaft J moment of inertia (or mass, if used as linear DOF)

    MotionVariablesShaft variables;  ///< used as an interface to the solver

    float max_speed;  ///< limit on linear speed

    float sleep_time;
    float sleep_minspeed;
    float sleep_minwvel;
    float sleep_starttime;

    bool fixed;
    bool limitspeed;
    bool sleeping;
    bool use_sleeping;

    unsigned int id;  ///< shaft id used for internal indexing

  public:
    MotionShaft();
    MotionShaft(const MotionShaft& other);
    ~MotionShaft() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaft* Clone() const override { return new MotionShaft(*this); }

    //
    // FLAGS
    //

    /// 设置 'fixed' state of the shaft. If true, it does not rotate
    /// despite constraints, forces, etc.
    void SetShaftFixed(bool mev) {
        fixed = mev;
        variables.SetDisabled(mev);
    }
    bool GetShaftFixed() const { return fixed; }
    /// Trick. 设置 maximum shaft velocity (beyond this limit it will
    /// be clamped). This is useful in virtual reality and real-time
    /// simulations.
    /// The realism is limited, but the simulation is more stable.
    void SetLimitSpeed(bool mlimit) { limitspeed = mlimit; }
    bool GetLimitSpeed() const { return limitspeed; }

    /// Trick. If use sleeping= true, shafts which do not rotate
    /// for too long time will be deactivated, for optimization.
    /// The realism is limited, but the simulation is faster.
    void SetUseSleeping(bool ms) { use_sleeping = ms; }
    bool GetUseSleeping() const { return use_sleeping; }

    /// Force the shaft in sleeping mode or not (usually this state change is not
    /// handled by users, anyway, because it is mostly automatic).
    void SetSleeping(bool ms) { sleeping = ms; }
    /// Tell if the shaft is actually in sleeping state.
    bool GetSleeping() const { return sleeping; }

    /// Put the shaft in sleeping state if requirements are satisfied.
    bool TrySleeping();

    /// Return true if the shaft is currently active and thereofre included into the system solver.
    /// A shaft is inactive if it is fixed to ground or is in sleep mode.
    virtual bool IsActive() const override { return !(sleeping || fixed); }

    //
    // 函数
    //

    /// 设置 shaft id for indexing (only used internally)
    void SetId(unsigned int identifier) { id = identifier; }

    /// 获取 shaft id for indexing (only used internally)
    unsigned int GetId() const { return id; }

    /// Number of coordinates of the shaft
    virtual int GetDOF() override { return 1; }

    /// Returns reference to the encapsulated MotionVariables,
    MotionVariablesShaft& Variables() { return variables; }

    //
    // STATE FUNCTIONS
    //

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGather(const unsigned int off_x,
                                MotionState& x,
                                const unsigned int off_v,
                                MotionStateDelta& v,
                                double& T) override;
    virtual void IntStateScatter(const unsigned int off_x,
                                 const MotionState& x,
                                 const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const double T,
                                 bool full_update) override;
    virtual void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void IntLoadResidual_Mv(const unsigned int off,
                                    MotionVectorDynamic<>& R,
                                    const MotionVectorDynamic<>& w,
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
    // SOLVER FUNCTIONS
    //

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    /// 设置 'fb' part of the encapsulated MotionVariables to zero.
    virtual void VariablesFbReset() override;

    /// Adds the current torques in the 'fb' part: qf+=torques*factor
    virtual void VariablesFbLoadForces(double factor = 1) override;

    /// Initialize the 'qb' part of the MotionVariables with the
    /// current value of shaft speed. Note: since 'qb' is the unknown , this
    /// function seems unnecessary, unless used before VariablesFbIncrementMq()
    virtual void VariablesQbLoadSpeed() override;

    /// Adds M*q (masses multiplied current 'qb') to Fb, ex. if qb is initialized
    /// with v_old using VariablesQbLoadSpeed, this method can be used in
    /// timestepping schemes that do: M*v_new = M*v_old + forces*dt
    virtual void VariablesFbIncrementMq() override;

    /// Fetches the shaft speed from the 'qb' part of the MotionVariables (does not
    /// updates the full shaft state) and sets it as the current shaft speed.
    /// If 'step' is not 0, also computes the approximate acceleration of
    /// the shaft using backward differences, that is  accel=(new_speed-old_speed)/step.
    virtual void VariablesQbSetSpeed(double step = 0) override;

    /// Increment shaft position by the 'qb' part of the MotionVariables,
    /// multiplied by a 'step' factor.
    ///     pos+=qb*step
    virtual void VariablesQbIncrementPosition(double step) override;

    /// Tell to a system descriptor that there are variables of type
    /// MotionVariables in this object (for further passing it to a solver)
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

	//
	// INTERFACE to MotionLoadable
	// 
	virtual int LoadableGet_ndof_x() override { return 1; }
    virtual int LoadableGet_ndof_w() override { return 1; }
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override { mD(block_offset) = this->GetPos(); }
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override { mD(block_offset) = this->GetPos_dt(); }
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override { x_new(off_x) = x(off_x) + Dv(off_v); }
    virtual int Get_field_ncoords() override { return 1; }
    virtual int GetSubBlocks() override { return 1; }
    virtual unsigned int GetSubBlockOffset(int nblock) override { return this->GetOffset_w(); }
    virtual unsigned int GetSubBlockSize(int nblock) override { return 1; }
    virtual bool IsSubBlockActive(int nblock) const override { return true; }
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override { mvars.push_back(&this->Variables()); };


    // 其他 functions

    /// Set no speed and no accelerations (but does not change the position)
    void SetNoSpeedNoAcceleration() override;

    /// 设置 torque applied to the shaft
    void SetAppliedTorque(double mtorque) { torque = mtorque; }
    /// 获取 torque applied to the shaft
    double GetAppliedTorque() const { return torque; }

    /// 设置 angular position
    void SetPos(double mp) { pos = mp; }
    /// 获取 angular position
    double GetPos() const { return pos; }

    /// 设置 angular velocity
    void SetPos_dt(double mp) { pos_dt = mp; }
    /// 获取 angular velocity
    double GetPos_dt() const { return pos_dt; }

    /// 设置 angular acceleration
    void SetPos_dtdt(double mp) { pos_dtdt = mp; }
    /// 获取 angular acceleration
    double GetPos_dtdt() const { return pos_dtdt; }

    /// Inertia of the shaft. Must be positive.
    /// Try not to mix bodies with too high/too low values of mass, for numerical stability.
    void SetInertia(double newJ);
    double GetInertia() const { return inertia; }

    /// Trick. 设置 maximum velocity (beyond this limit it will
    /// be clamped). This is useful in virtual reality and real-time
    /// simulations, to increase robustness at the cost of realism.
    /// This limit is active only if you set  SetLimitSpeed(true);
    void SetMaxSpeed(float m_max_speed) { max_speed = m_max_speed; }
    float GetMaxSpeed() const { return max_speed; }

    /// When this function is called, the speed of the shaft is clamped
    /// into limits posed by max_speed and max_wvel  - but remember to
    /// put the shaft in the SetLimitSpeed(true) mode.
    void ClampSpeed();

    /// 设置 amount of time which must pass before going automatically in
    /// sleep mode when the shaft has very small movements.
    void SetSleepTime(float m_t) { sleep_time = m_t; }
    float GetSleepTime() const { return sleep_time; }

    /// 设置 max linear speed to be kept for 'sleep_time' before freezing.
    void SetSleepMinSpeed(float m_t) { sleep_minspeed = m_t; }
    float GetSleepMinSpeed() const { return sleep_minspeed; }

    /// 设置 max linear speed to be kept for 'sleep_time' before freezing.
    void SetSleepMinWvel(float m_t) { sleep_minwvel = m_t; }
    float GetSleepMinWvel() const { return sleep_minwvel; }

    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the shaft at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaft,0)


}  // end namespace motion

#endif
