#ifndef MOTION_FUNCTIONROTATION_SETPOINT_H
#define MOTION_FUNCTIONROTATION_SETPOINT_H

#include "motion/functions/FunctionRotation.h"


namespace motion {

/// @addtogroup motion_functions
/// @{


/// A rotation q=f(s) provided from a rotation sample, continuously updated by the user,
/// behaving as a ZOH (zero order hold) of FOH (first order).
/// You must keep the setpoint q updated via multiple
/// calls to SetSetpoint(), for example calling SetSetpoint()
/// at each timestep in the simulation loop.
/// It is assumed that one will later evaluate Get_q(), Get_w_loc() etc. in close vicinity of the setpoint (setpoint history is not saved),
/// preferably ecactly at the same s, but in vicinity of s there will be extrapolation (after last s) and interpolation (before last s) according to:
/// If in ZOH mode: rotation q will persist indefinitely until next call, angular velocity and angular acceleration will be zero. 
/// If in FOH mode: rotation q will interpolate linearly from the previous value, angular velocity will be constant, angular acceleration will be zero.
/// Default: uses FOH mode. Use SetMode() to change it.

class MotionApi MotionFunctionRotation_setpoint : public MotionFunctionRotation {

  public:
	MotionFunctionRotation_setpoint();
	MotionFunctionRotation_setpoint(const MotionFunctionRotation_setpoint& other);
	virtual ~MotionFunctionRotation_setpoint();

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation_setpoint* Clone() const override { return new MotionFunctionRotation_setpoint(*this); }


	/// Type of setpoint interpolation/extrapolation - zero order hold, first order hold, etc.
	enum eChSetpointMode { 
		ZOH,	///< Zero  Order Hold: q constant,  w = a = 0                 in neighbour of setpoint s
		FOH,    ///< First Order Hold: q linear,    w constant, a = 0         in neighbour of setpoint s
		//SOH,	///< First Order Hold: q parabolic, w linear,   a  constant   in neighbour of setpoint s
		OVERRIDE ///< p, w, a are set via SetSetpointAndDerivatives() and will be considered constant in Get_q(s) regardless of s until next SetSetpointAndDerivatives()
	};

	/// @cond
    MOTION_ENUM_MAPPER_BEGIN(eChSetpointMode);
    MOTION_ENUM_VAL(ZOH);
    MOTION_ENUM_VAL(FOH);
	//MOTION_ENUM_VAL(SOH);
    MOTION_ENUM_VAL(OVERRIDE);
    MOTION_ENUM_MAPPER_END(eChSetpointMode);
	/// @endcond

	/// 设置 extrapolation/interpolation mode
	void SetMode(eChSetpointMode mmode) {
		mode = mmode;
	}
	/// 获取 extrapolation/interpolation mode
	eChSetpointMode GetMode() {
		return mode;
	}

	/// Use this to go back to s=0 (the SetSetpoint() function works only if called at increasing s values)
	void Reset(double ms = 0);

	/// 设置 rotation setpoint, and compute its derivatives (angular speed, angular acceleration) automatically
    /// by backward differentiation (only if s is called at increasing small steps, most often s is time).
	/// Note: each time must be called with increasing s so that internally it add sthe 'new' setpoint and scrolls 
	/// the previous samples for computing extrapolation/interpolation, but if called multiple times with exactly the 
	/// same s value, the buffer of past samples is not scrolled: it just recompute setpoint and 
	/// derivatives according to the 'updated' setpoint.
	/// If in ZOH mode: rotation q will persist indefinitely until next call, angular velocity and angular acceleration will be zero. 
	/// If in FOH mode: rotation q will interpolate linearly from the previous value, angular velocity will be constant, angular acceleration will be zero.
    virtual void SetSetpoint(MotionQuaternion<> q_setpoint, double s);

    /// 设置 setpoint, and also its derivatives (angular velocity, angular acceleration). Moreover, changes the mode to eChSetpointMode::OVERRIDE, so 
    /// all values will persist indefinitely until next call, that is multiple calls to Get_q(s) Get_w_loc() etc. will give same 
	/// results (non interpolated) regardless of s.
    virtual void SetSetpointAndDerivatives(MotionQuaternion<> q_setpoint, MotionVector<> w_loc_setpoint, MotionVector<> a_loc_setpoint) {
		mode = eChSetpointMode::OVERRIDE;
        Q = q_setpoint;
        W = w_loc_setpoint;
        A = a_loc_setpoint;
    }
	

	/// 返回 q value of the function, at s, as q=f(s).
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
	eChSetpointMode mode;
	double	   S;
	MotionQuaternion<> Q;
    MotionVector<>     W;
    MotionVector<>     A;
	double	       last_S;
	MotionQuaternion<> last_Q;
    MotionVector<>     last_W;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionRotation_setpoint, 0)

}  // end namespace motion

#endif
