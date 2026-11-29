#ifndef MOTION_FUNCTIONPOSITION_XYZFUNCTIONS_H
#define MOTION_FUNCTIONPOSITION_XYZFUNCTIONS_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/FunctionPosition.h"


namespace motion {

/// @addtogroup motion_functions
/// @{

/// A motion function p=f(s) where p(t) is defined with three
/// independent MotionFunction objects, each for px, py, pz component.

class MotionApi MotionFunctionPosition_XYZfunctions : public MotionFunctionPosition {

  public:
	MotionFunctionPosition_XYZfunctions();
	MotionFunctionPosition_XYZfunctions(const MotionFunctionPosition_XYZfunctions& other);
	virtual ~MotionFunctionPosition_XYZfunctions();

    /// "Virtual" copy constructor.
    virtual MotionFunctionPosition_XYZfunctions* Clone() const override { return new MotionFunctionPosition_XYZfunctions(*this); }

	/// 设置 fx(s) function for the X component of the motion, ie. p.x = fx(s)
	void SetFunctionX(std::shared_ptr<MotionFunction> mx) {
		this->px = mx;
	}
	/// 获取 fx(s) function for the X component of the motion, ie. p.x = fx(s)
	std::shared_ptr<MotionFunction> GetFunctionX() {
		return this->px;
	}
	/// 设置 fy(s) function for the Y component of the motion, ie. p.y = fy(s)
	void SetFunctionY(std::shared_ptr<MotionFunction> my) {
		this->py = my;
	}
	/// 获取 fy(s) function for the Y component of the motion, ie. p.y = fy(s)
	std::shared_ptr<MotionFunction> GetFunctionY() {
		return this->py;
	}
	/// 设置 fz(s) function for the Z component of the motion, ie. p.z = fz(s)
	void SetFunctionZ(std::shared_ptr<MotionFunction> mz) {
		this->pz = mz;
	}
	/// 获取 fz(s) function for the Z component of the motion, ie. p.z = fz(s)
	std::shared_ptr<MotionFunction> GetFunctionZ() {
		return this->pz;
	}

    /// 返回 p value of the function, at s, as p=f(s).
	virtual MotionVector<> Get_p(double s) const override;

    /// 返回 dp/ds derivative of the function, at s.
	virtual MotionVector<> Get_p_ds(double s) const override;

    /// 返回 ddp/dsds double derivative of the function, at s.
    virtual MotionVector<> Get_p_dsds(double s) const override;

    /// 返回一个n estimate of the domain of the function argument.
	virtual void Estimate_s_domain(double& smin, double& smax) const override;

   
    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

private:
	std::shared_ptr<MotionFunction> px;
	std::shared_ptr<MotionFunction> py;
	std::shared_ptr<MotionFunction> pz;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionPosition_XYZfunctions, 0)

}  // end namespace motion

#endif
