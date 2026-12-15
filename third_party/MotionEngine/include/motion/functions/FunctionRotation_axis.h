#ifndef MOTION_FUNCTIONROTATION_AXIS_H
#define MOTION_FUNCTIONROTATION_AXIS_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/FunctionRotation.h"


namespace motion {

/// @addtogroup motion_functions
/// @{

/// A rotation function q=f(s) where q(s) is defined with axis V and angle alpha, assuming fixed axis of rotation V
/// and a angle of rotation alpha about that axis, expressed with a MotionFunction object  alpha=alpha(s).
/// By default, the axis is the Z axis, and rotation is constant zero rotation.

class MotionApi MotionFunctionRotation_axis : public MotionFunctionRotation {

  public:
	MotionFunctionRotation_axis();
	MotionFunctionRotation_axis(const MotionFunctionRotation_axis& other);
	virtual ~MotionFunctionRotation_axis();

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation_axis* Clone() const override { return new MotionFunctionRotation_axis(*this); }

	/// 设置 angle(s) function expressing the rotation about the fixed axis of rotation. Angle assumed in radians.
	void SetFunctionAngle(std::shared_ptr<MotionFunction> mx) {
		this->fangle = mx;
	}
	/// 获取 angle(s) function expressing the rotation about the fixed axis of rotation. Angle assumed in radians.
	std::shared_ptr<MotionFunction> GetFunctionAngle() {
		return this->fangle;
	}

	/// 设置 fixed axis of rotation. It must be unit length. Default Z vector.
	void SetAxis(const MotionVector<>& mv) {
		this->axis = mv;
	}
	/// 获取 fixed axis of rotation. 
	MotionVector<> GetAxis() {
		return this->axis;
	}

    
   
	/// 返回 rotation as a quaternion, function of s, as q=f(s).
	virtual MotionQuaternion<> Get_q(double s) const override;

    /// 返回 derivative of the rotation function, at s, expressed as angular velocity w in local frame.
	virtual MotionVector<> Get_w_loc(double s) const override;

    /// 返回 derivative of the rotation function, at s, expressed as angular acceleration in local frame.
	virtual MotionVector<> Get_a_loc(double s) const override;


    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

private:
	std::shared_ptr<MotionFunction> fangle;
	MotionVector<> axis;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionRotation_axis, 0)

}  // end namespace motion

#endif
