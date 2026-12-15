#ifndef MOTION_LINKMOTIONIMPOSED_H
#define MOTION_LINKMOTIONIMPOSED_H

#include "motion/physics/LinkMate.h"
#include "motion/functions/FunctionPosition.h"
#include "motion/functions/FunctionRotation.h"

namespace motion {

/// A joint that enforces position and rotation between two frames on two bodies, using six 
/// rheonomic constraints. 
/// That is, position and rotation of Body 1 are precisely enforced respect to Body 1 by using 
/// functions of time, where functions are defined via MotionFunctionRotation and MotionFunctionPosition objects.
/// A typical usage scenario is where Body 2 is a fixed body, representing the absolute reference,
/// so you move/rotate Body 1 in space according to the provided functions; this is the case for example where
/// you have some data coming from a motion capture hardware following the motion, say, of a human head,
/// and you want to replicate the motion of that head in 3D space.
/// This joint imposes all the 6 DOFs of a body, including rotations, differently from the MotionLinkTrajectory
/// that imposes only the position but leaves rotation free.
/// Note that if you are interested in simply imposing a straight motion, just use  MotionLinkMotorLinearPosition,
/// and if you just need to impose a rotation on a shaft, just use the MotionLinkMotorRotationAngle.
/// Note: no compliance is allowed, so if the imposed motion hits an undeformable obstacle it mets a pathological
/// situation and the solver result can be unstable/unpredictable.
/// Think at it as a 6DOF servo drive with "infinitely stiff" control.
/// By default it is initialized with no motion / no rotation, so by default is just like welding the two bodies,
/// so it is up to the user to provide proper MotionFunctionRotation and a proper MotionFunctionPosition.

class MotionApi MotionLinkMotionImposed : public MotionLinkMateGeneric {
  public:
    MotionLinkMotionImposed();
    MotionLinkMotionImposed(const MotionLinkMotionImposed& other);
    virtual ~MotionLinkMotionImposed();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotionImposed* Clone() const override { return new MotionLinkMotionImposed(*this); }

	/// 设置 position function for a generic 3D rotation, as p=p(t) vector function.
	/// Use an object from one of the MotionFunctionPosition inherited classes to this end.
    /// This function should be C0 continuous and, to prevent acceleration spikes,
    /// it should ideally be C1 continuous.
	/// The position is imposed to frame1 respect to frame2, in frame2 coordinate system.
    void SetPositionFunction(std::shared_ptr<MotionFunctionPosition> mf) { position_function = mf; }

	/// 获取 position function q=q(t).
    std::shared_ptr<MotionFunctionPosition> GetPositionFunction() const { return position_function; }

    /// 设置 rotation function for a generic 3D rotation, as  q=q(t) quaternion rotation function.
	/// Use an object from one of the MotionFunctionRotation inherited classes to this end.
    /// This function should be C0 continuous and, to prevent acceleration spikes,
    /// it should ideally be C1 continuous.
	/// The position is imposed to frame1 respect to frame2, in frame2 coordinate system.
    void SetRotationFunction(std::shared_ptr<MotionFunctionRotation> mf) { rotation_function = mf; }

    /// 获取 rotation function q=q(t).
    std::shared_ptr<MotionFunctionRotation> GetRotationFunction() const { return rotation_function; }

	/// For plotting etc: get the last computed value of imposed rotation and position,
	/// expressed as the "moving" MotionFrame M respect to frame2.
	MotionFrame<>& GetFrameM2() { return frameM2; }

	/// 获取 link coordinate system, expressed relative to Body2 (the 'master' body). This represents the 'main'
    /// reference of the link: reaction forces and reaction torques are expressed in this coordinate system. 
	/// Note: differently from most other MotionLinkMate -inherited links, that assume the frame2 as link coodrinate system,
	/// in this case we use the "moving" auxiliary frame M whose motion is concatenated to frame2 (in absolute coordinates,
	/// such moving frame will be cohincident with frame1 if the constraint is well assembled - in fact this makes constraint
	/// forces more intuitive, as one will get reaction forces and torques as applied to the frame1 of moving body 1).
    virtual MotionCoordsys<> GetLinkRelativeCoords() override { return (frameMb2).GetCoord(); }

    void Update(double mytime, bool update_assets) override;

    //
    // STATE FUNCTIONS
    //
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;

    //
    // SOLVER INTERFACE (OLD)
    //
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:

	std::shared_ptr<MotionFunctionPosition> position_function;
	std::shared_ptr<MotionFunctionRotation> rotation_function;
	MotionFrame<> frameM2; // last updated value of the moving frame M respect to frame 2 (the frame connected to body 2)
	MotionFrame<> frameMb2; // last updated value of the moving frame M respect to body 2 
}; 

MOTION_CLASS_VERSION(MotionLinkMotionImposed, 0)

}  // end namespace motion

#endif
