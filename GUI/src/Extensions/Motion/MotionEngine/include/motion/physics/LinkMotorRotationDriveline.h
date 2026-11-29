#ifndef MOTION_LINKMOTORROTATIONDRIVELINE_H
#define MOTION_LINKMOTORROTATIONDRIVELINE_H


#include "motion/physics/LinkMotorRotation.h"
#include "motion/physics/Shaft.h"
#include "motion/physics/ShaftsBody.h"

namespace motion {


/// This is an "interface" from 3D to a powertrain/powertrain that is modeled via
/// 1D elements such as MotionShaft, MotionShaftsMotor, MotionShaftsGearbox, MotionShaftsClutch, etc. 
///
///  This is the most avanced type of "motor" because using many of those 1D
/// elements one can build very complex drivelines, for example use
/// this MotionLinkMotorRotationDriveline to represent a drive+reducer,
/// hence taking into account of the inertia of the motor shaft (as in
/// many cases of robotic actuators, that has electric drives+reducers.)
/// At the same time, using 1D elements avoids the unnecessary complication 
/// of using complete 3D parts to make fast spindles, 3D gears etc. 
///
///  The 1D driveline is "interfaced" to the two connected threedimensional
/// parts using two "inner" 1D shafts, each rotating as the connected 3D part;
/// it is up to the user to build the driveline that connects those two shafts.
///
///  Most often the driveline is a graph starting at inner shaft 2 (consider 
/// it to be the truss for holding the motor drive, also the support for reducers 
/// if any) and ending at inner shaft 1 (consider it to be the output, i.e. the 
/// slow-rotation spindle).
///  Note that it is up to the user to create a driveline where all torques are
/// balanced action/reactions: in this case, 
///    GetMotorTorque() = GetInnerTorque1() = - GetInnerTorque2(). 
/// This is not true for example, for an unbalanced driveline where one of the 
/// two inner shafts is connected to some external MotionShaft. 

class MotionApi MotionLinkMotorRotationDriveline : public MotionLinkMotorRotation {

    std::shared_ptr<MotionShaft> innershaft1;            
    std::shared_ptr<MotionShaft> innershaft2;            
    std::shared_ptr<MotionShaftsBody> innerconstraint1;  
    std::shared_ptr<MotionShaftsBody> innerconstraint2;  

  public:
    MotionLinkMotorRotationDriveline();
    MotionLinkMotorRotationDriveline(const MotionLinkMotorRotationDriveline& other);
    virtual ~MotionLinkMotorRotationDriveline();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorRotationDriveline* Clone() const override { return new MotionLinkMotorRotationDriveline(*this); }


	virtual void SetSystem(MotionSystem* m_system) override {
		MotionPhysicsItem::SetSystem(m_system);
		innershaft1->SetSystem(m_system);
		innershaft2->SetSystem(m_system);
	}

    /// Access the inner 1D shaft connected to the rotation of body1 about dir of motor shaft.
    /// The shaft can be connected to other shafts with MotionShaftsClutch or similar items.
    std::shared_ptr<MotionShaft> GetInnerShaft1() const { return innershaft1; }

    /// Access the inner 1D shaft connected to the rotation of body2 about dir of motor shaft,
    /// The shaft can be connected to other shafts with MotionShaftsClutch or similar items.
    std::shared_ptr<MotionShaft> GetInnerShaft2() const { return innershaft2; }

    /// 获取 torque between body 1 and inner shaft 1. 
    /// Note: cohincident with GetMotorTorque() of this motor.
    /// Note: if driveline is not connected to outer 1D shafts, it should be GetInnerTorque2() = - GetInnerTorque1()
    double GetInnerTorque1() const { return innerconstraint1->GetTorqueReactionOnShaft(); }

    /// 获取 torque between body 2 and inner shaft 2 
    /// Note, if driveline is not connected to outer 1D shafts, it should be GetInnerTorque2() = - GetInnerTorque1()
    double GetInnerTorque2() const { return innerconstraint2->GetTorqueReactionOnShaft(); }

    /// 获取 current actuator reaction torque [Nm]
    virtual double GetMotorTorque() const override { return GetInnerTorque1();}

    /// Initialize the generic mate, given the two bodies to be connected, and the absolute position of
    /// the mate (the two frames to connect on the bodies will be initially coincindent to that frame).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            MotionFrame<> mabsframe                   ///< mate frame, in abs. coordinate
                            ) override;

    /// Specialized initialization for LinkMotorRotationDriveline, given the two bodies to be connected, the positions
    /// of the two frames to connect on the bodies (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionFrame<> mframe1,                    ///< slave frame 1 (rel. or abs.)
                            MotionFrame<> mframe2                     ///< master frame 2 (rel. or abs.)
                            ) override;

    /// Specialized initialization for LinkMotorRotationDriveline based on passing two vectors (point + dir) on the two
    /// bodies, which will represent the X axes of the two frames (Y and Z will be built from the X vector via Gram
    /// Schmidt orthonormalization).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< origin of slave frame 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< origin of master frame 2 (rel. or abs.)
                            MotionVector<> mnorm1,                    ///< X axis of slave plane 1 (rel. or abs.)
                            MotionVector<> mnorm2                     ///< X axis of master plane 2 (rel. or abs.)
                            ) override;

    // Compute offsets of sub-objects, offsetting all the contained sub objects (the inner shafts)
	virtual void Setup() override;

    // Update this object. Also relinks the innerconstraints.
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //
    virtual int GetDOF() override;
    virtual int GetDOC() override;
    virtual int GetDOC_c() override;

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
    virtual void IntStateIncrement(const unsigned int off_x,
                                   MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   const MotionStateDelta& Dv) override;
    virtual void IntStateGetIncrement(const unsigned int off_x,
                                   const MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   MotionStateDelta& Dv) override;
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void IntLoadResidual_Mv(const unsigned int off,
                                    MotionVectorDynamic<>& R,
                                    const MotionVectorDynamic<>& w,
                                    const double c) override;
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

    //
    // SOLVER INTERFACE (old)
    //

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesQbIncrementPosition(double step) override;


    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

};

MOTION_CLASS_VERSION(MotionLinkMotorRotationDriveline,0)





}  // end namespace motion

#endif
