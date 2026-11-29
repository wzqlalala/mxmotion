#ifndef MOTION_FUNCTIONROTATION_ABCFUNCTIONS_H
#define MOTION_FUNCTIONROTATION_ABCFUNCTIONS_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/FunctionRotation.h"


namespace motion {

/// @addtogroup motion_functions
/// @{

/// A rotation function q=f(s) where q(s) is defined with three MotionFunction objects, each per 
/// an an angle in an intrinsic triplets of angles (ex. Eulero angles, Cardano angles, etc),
/// ex. A=A(s), B=B(s), C=C(s).
/// By default, rotation is constant zero rotation. 
/// By default, the angleset is AngleSet::RXYZ (sequence: X-Y'-Z'' intrinsic), may be changed.

class MotionApi MotionFunctionRotation_ABCfunctions : public MotionFunctionRotation {

  public:
	MotionFunctionRotation_ABCfunctions();
	MotionFunctionRotation_ABCfunctions(const MotionFunctionRotation_ABCfunctions& other);
	virtual ~MotionFunctionRotation_ABCfunctions();

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation_ABCfunctions* Clone() const override { return new MotionFunctionRotation_ABCfunctions(*this); }

	/// 设置 angle function A=A(s) expressing the rotation about the first axis of rotation. Angle assumed in radians.
	void SetFunctionAngleA(std::shared_ptr<MotionFunction> mx) {
		this->angleA = mx;
	}
	/// 获取 angle function A=A(s) expressing the rotation about the fixed axis of rotation. Angle assumed in radians.
	std::shared_ptr<MotionFunction> GetFunctionAngleA() const {
		return this->angleA;
	}

	/// 设置 angle function B=B(s) expressing the rotation about the second axis of rotation. Angle assumed in radians.
	void SetFunctionAngleB(std::shared_ptr<MotionFunction> mx) {
		this->angleB = mx;
	}
	/// 获取 angle function B=B(s) expressing the rotation about the second axis of rotation. Angle assumed in radians.
	std::shared_ptr<MotionFunction> GetFunctionAngleB() const {
		return this->angleB;
	}

	/// 设置 angle function C=C(s) expressing the rotation about the second axis of rotation. Angle assumed in radians.
	void SetFunctionAngleC(std::shared_ptr<MotionFunction> mx) {
		this->angleC = mx;
	}
	/// 获取 angle function C=C(s) expressing the rotation about the second axis of rotation. Angle assumed in radians.
	std::shared_ptr<MotionFunction> GetFunctionAngleC() const {
		return this->angleC;
	}

	/// 设置 angle set: Cardano, Eulero, etc. The angle set define the order of the xyz axes of the intrinsic rotation 
	/// with the three A(s) B(s) C(s) rotations, for example Eulero angle set means that there is a rotation about Z, X', Z'',
	/// Cardano angle set means Z,X',Y', etc. 
	void SetAngleset(const AngleSet mset) {
		this->angleset = mset;
	}
	/// 获取 angle set: Cardano, Eulero, etc. The angle set define the order of the xyz axes of the intrinsic rotation.
	AngleSet GetAngleset() const {
		return this->angleset;
	}


   
	/// 返回 rotation as a quaternion, function of s, as q=f(s).
	virtual MotionQuaternion<> Get_q(double s) const override;


    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

private:
	std::shared_ptr<MotionFunction> angleA;
	std::shared_ptr<MotionFunction> angleB;
	std::shared_ptr<MotionFunction> angleC;
	AngleSet angleset;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionRotation_ABCfunctions, 0)

}  // end namespace motion

#endif
