#ifndef MOTION_FUNCTIONROTATION_SQUAD_H
#define MOTION_FUNCTIONROTATION_SQUAD_H

#include "motion/functions/FunctionRotation.h"
#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{


/// A rotation function q=f(s) that interpolates n rotations using a SQUAD 
/// spherical quadrangle interpolation between quaternions. 
/// Differently from the MotionFunctionRotation_spline of order 3, 
/// this cubic interpolation really passes through the control points.
/// In the original single-span SQUAD algorithm, 4 quaternions are used: the interpolation
/// passes exactly in 1st and 4th, whereas 2nd and 3rd are 'magnetic' as ctrl points 
/// in splines; in our implementation the 2nd and 3rd are computed automatically
/// given the sequence of the many SQUAD spans, per each span, enforcing continuity inter span.

class MotionApi MotionFunctionRotation_SQUAD : public MotionFunctionRotation {

  public:
    /// Constructor. By default constructs a linear SLERP between two identical null rotations
    MotionFunctionRotation_SQUAD();

    /// Constructor from a given array of control points; each control point is a rotation to interpolate. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    MotionFunctionRotation_SQUAD(
        const std::vector<MotionQuaternion<> >& mrotations,  ///< rotations, to interpolate. Required: at least n = 2. 
        MotionVectorDynamic<>* mknots = 0					 ///< knots, as many as control points. If not provided, initialized to uniform.
    );

	MotionFunctionRotation_SQUAD(const MotionFunctionRotation_SQUAD& other);
	virtual ~MotionFunctionRotation_SQUAD();

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation_SQUAD* Clone() const override { return new MotionFunctionRotation_SQUAD(*this); }


	/// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert u->U,
    /// where u is in knot range, calling this:
    double ComputeUfromKnotU(const double u) const {
        return (u - knots(0)) / (knots(knots.size()-1) - knots(0));
    }
    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert U->u,
    /// where u is in knot range, calling this:
    double ComputeKnotUfromU(const double U) const {
        return U * (knots(knots.size()-1) - knots(0)) + knots(0);
    }

    /// Access the rotations, ie. quaternion SQUAD control points
    std::vector<MotionQuaternion<> >& Rotations() { return rotations; }

    /// Access the knots
    MotionVectorDynamic<>& Knots() { return knots; }

    /// 获取 order of spline
    int GetOrder() { return p; }

    /// Initial easy setup from a given array of rotations (quaternion control points). Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    virtual void SetupData(
        const std::vector<MotionQuaternion<> >& mrotations,  ///< rotations, to interpolate. Required: at least n = 2. 
        MotionVectorDynamic<>* mknots = 0  ///< knots, as many as control points. If not provided, initialized to uniform.
    );
	


	/// 获取 address of the function u=u(s) telling
    /// how the curvilinear parameter u of the spline changes in s (time).
    std::shared_ptr<MotionFunction> GetSpaceFunction() const { return space_fx; }

    /// 设置 function u=u(s) telling how the curvilinear parameter
    /// of the spline changes in s (time).
	/// Otherwise, by default, is a linear ramp, so evaluates the spline from begin at s=0 to end at s=1 
	void SetSpaceFunction(std::shared_ptr<MotionFunction> m_funct) { space_fx = m_funct; }

	/// 设置一个s closed periodic spline: start and end rotations will match at 0 and 1 abscyssa as q(0)=q(1),
	/// and the Evaluate() and Derive() functions will operate in periodic way (abscyssa 
	/// greater than 1 or smaller than 0 will wrap to 0..1 range).
	/// The closure will change the knot vector (multiple start end knots will be lost) and
	/// will create auxiliary p control points at the end that will be wrapped to the beginning control points.
	void SetClosed(bool mc);

	/// Tell if the rotation spline is closed periodic
	bool GetClosed() {return closed;}


	/// 返回 q value of the function, at s, as q=f(s).
	/// Parameter s always work in 0..1 range, even if knots are not in 0..1 range.
    /// So if you want to use s in knot range, use ComputeUfromKnotU().
    virtual MotionQuaternion<> Get_q(double s) const override;

    /// 返回 derivative of the rotation function, at s, expressed as angular velocity w in local frame.
	//virtual MotionVector<> Get_w_loc(double s) const override;

    /// 返回 derivative of the rotation function, at s, expressed as angular acceleration in local frame.
	//virtual MotionVector<> Get_a_loc(double s) const override;


    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

	

private:
	std::vector<MotionQuaternion<> > rotations;
    MotionVectorDynamic<> knots;
    int p;
	bool closed;

	std::shared_ptr<MotionFunction> space_fx;  
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionRotation_SQUAD, 0)

}  // end namespace motion

#endif
