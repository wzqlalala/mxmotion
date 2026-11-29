#ifndef MOTION_FUNCTIONROTATION_SPLINE_H
#define MOTION_FUNCTIONROTATION_SPLINE_H

#include "motion/functions/FunctionRotation.h"
#include "motion/functions/Function_Base.h"


namespace motion {

/// @addtogroup motion_functions
/// @{


/// A rotation function q=f(s) that interpolates n rotations using a "quaternion spline" of
/// generic order. 
/// For order 1 (linear) this boils down to a classical SLERP interpolation.
/// For higher orders, this operates as in the paper  "A C^2-continuous B-spline quaternion curve interpolating
/// a given sequence of solid orientations", Myoung-Jun Kim, Myung-Soo Kim. 1995. DOI:10.1109/CA.1995.393545.
/// Note, except for order 1 (linear) the rotation does not pass through control points, 
/// just like for positions in Bspline, except for first and last point. Exact interpolation requires the 'inversion' of the control points (to do).

class MotionApi MotionFunctionRotation_spline : public MotionFunctionRotation {

  public:
    /// Constructor. By default constructs a linear SLERP between two identical null rotations
    MotionFunctionRotation_spline();

    /// Constructor from a given array of control points; each control point is a rotation to interpolate. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    MotionFunctionRotation_spline(
        int morder,                             ///< order p: 1= linear, 2=quadratic, etc.
        const std::vector<MotionQuaternion<> >& mrotations,  ///< control points, size n. Each is a rotation. Required: at least n >= p+1
        MotionVectorDynamic<>* mknots = 0           ///< knots, size k. Required k=n+p+1. If not provided, initialized to uniform.
    );

	MotionFunctionRotation_spline(const MotionFunctionRotation_spline& other);
	virtual ~MotionFunctionRotation_spline();

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation_spline* Clone() const override { return new MotionFunctionRotation_spline(*this); }


	/// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert u->U,
    /// where u is in knot range, calling this:
    double ComputeUfromKnotU(const double u) const {
        return (u - knots(p)) / (knots(knots.size() - 1-p) - knots(p));
    }
    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert U->u,
    /// where u is in knot range, calling this:
    double ComputeKnotUfromU(const double U) const {
        return U * (knots(knots.size() - 1-p) - knots(p)) + knots(p);
    }

    /// Access the rotations, ie. quaternion spline control points
    std::vector<MotionQuaternion<> >& Rotations() { return rotations; }

    /// Access the knots
    MotionVectorDynamic<>& Knots() { return knots; }

    /// 获取 order of spline
    int GetOrder() { return p; }

    /// Initial easy setup from a given array of rotations (quaternion spline control points). Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    virtual void SetupData(
        int morder,                         ///< order p: 1= linear, 2=quadratic, etc.
        const std::vector<MotionQuaternion<> >& mrotations,  ///< rotations, size n. Required: at least n >= p+1
        MotionVectorDynamic<>* mknots = 0  ///< knots, size k. Required k=n+p+1. If not provided, initialized to uniform.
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

MOTION_CLASS_VERSION(MotionFunctionRotation_spline, 0)

}  // end namespace motion

#endif
