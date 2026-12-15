#ifndef MOTION_FUNCTIONPOSITION_LINE_H
#define MOTION_FUNCTIONPOSITION_LINE_H

#include "motion/geometry/Line.h"
#include "motion/functions/FunctionPosition.h"
#include "motion/functions/Function_Base.h"


namespace motion {

/// @addtogroup motion_functions
/// @{

/// A motion function p=f(s) where p(t) is defined with a
/// MotionLine geometry object, ex. MotionLineArc or MotionLineBspline etc.

class MotionApi MotionFunctionPosition_line : public MotionFunctionPosition {

  public:
	MotionFunctionPosition_line();
	MotionFunctionPosition_line(const MotionFunctionPosition_line& other);
	virtual ~MotionFunctionPosition_line();

    /// "Virtual" copy constructor.
    virtual MotionFunctionPosition_line* Clone() const override { return new MotionFunctionPosition_line(*this); }


	/// 获取 trajectory line
    std::shared_ptr<geometry::MotionLine> GetLine() const { return trajectory_line; }

    /// 设置 trajectory line (take ownership - does not copy line)
	void SetLine(std::shared_ptr<geometry::MotionLine> mline) { trajectory_line = mline; }


	/// 获取 address of the function u=u(s) telling
    /// how the curvilinear parameter u of the spline changes in s (time).
    std::shared_ptr<MotionFunction> GetSpaceFunction() const { return space_fx; }

    /// 设置 function u=u(s) telling how the curvilinear parameter
    /// of the spline changes in s (time).
	/// Otherwise, by default, is a linear ramp, so evaluates the spline from begin at s=0 to end at s=1 
	void SetSpaceFunction(std::shared_ptr<MotionFunction> m_funct) { space_fx = m_funct; }


    /// 返回 p value of the function, at s, as p=f(s).
	virtual MotionVector<> Get_p(double s) const override;

    /// 返回 dp/ds derivative of the function, at s.
	virtual MotionVector<> Get_p_ds(double s) const override;

    /// 返回 ddp/dsds double derivative of the function, at s.
    virtual MotionVector<> Get_p_dsds(double s) const override;
   
    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

private:
	std::shared_ptr<geometry::MotionLine> trajectory_line;

	std::shared_ptr<MotionFunction> space_fx;  
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionPosition_line, 0)

}  // end namespace motion

#endif
