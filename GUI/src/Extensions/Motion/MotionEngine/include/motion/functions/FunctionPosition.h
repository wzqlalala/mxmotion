#ifndef MOTION_FUNCTIONPOSITION_H
#define MOTION_FUNCTIONPOSITION_H

#include <memory.h>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"
#include "motion/core/Vector.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Interface base class for scalar->vector functions of the type:
///
///    p= f(s)
///
/// where p is a 3D vector (ex. a position) and s is a scalar (ex. time) 
/// Classes inherited from MotionFunctionPosition are often
/// used to set time-dependent positions, for example to set
/// the imposed trajectory of a rigid body in space. 
/// Inherited classes must override at least the Get_p() method, 
/// in order to represent more complex functions.

class MotionApi MotionFunctionPosition {

  public:
    MotionFunctionPosition() {}
    MotionFunctionPosition(const MotionFunctionPosition& other) {}
    virtual ~MotionFunctionPosition() {}

    /// "Virtual" copy constructor.
    virtual MotionFunctionPosition* Clone() const = 0;

    // THE MOST IMPORTANT MEMBER FUNCTIONS
    // At least Get_p() should be overridden by derived classes.

    /// 返回 p value of the function, at s, as p=f(s).
    virtual MotionVector<> Get_p(double s) const = 0;

    /// 返回 dp/ds derivative of the function, at s.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get dp/dt only from the Get_p() function. (however, if the analytical derivative
    /// is known, it may better to implement a custom method).
    virtual MotionVector<> Get_p_ds(double s) const { return ((Get_p(s + BDF_STEP_LOW) - Get_p(s)) / BDF_STEP_LOW); }

    /// 返回 ddp/dsds double derivative of the function, at s.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get ddp/dsds only from the Get_p() function. (however, if the analytical derivative
    /// is known, it may be better to implement a custom method).
    virtual MotionVector<> Get_p_dsds(double s) const { return ((Get_p_ds(s + BDF_STEP_LOW) - Get_p_ds(s)) / BDF_STEP_LOW); };

    /// 返回一个n estimate of the domain of the function argument.
    /// (ex. can be used for automatic zooming in a GUI, or for computing the bounding box)
    virtual void Estimate_s_domain(double& smin, double& smax) const {
        smin = 0.0;
        smax = 1.0;
    }

    /// 返回一个n estimate of the range of the function value. By default it samples the function N times, 
	/// but children classes migh implement a more efficient closed form solution.
    /// (ex. can be used for automatic zooming in a GUI)
    virtual void Estimate_boundingbox(MotionVector<>& pmin, MotionVector<>& pmax) const;


    /// Update could be implemented by children classes, ex. to launch callbacks
    virtual void Update(const double t) {}

   
    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionPosition, 0)

}  // end namespace motion

#endif
