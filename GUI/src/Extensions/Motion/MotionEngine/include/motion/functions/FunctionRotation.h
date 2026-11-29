#ifndef MOTION_FUNCTIONROTATION_H
#define MOTION_FUNCTIONROTATION_H

#include <memory.h>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"
#include "motion/core/Quaternion.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Interface base class for scalar->quaternion functions of the type:
///
///    q= f(s)
///
/// where q is a unit quaternion (i.e. a rotation in 3D) and s is a scalar (ex. time) 
/// Classes inherited from MotionFunctionRotation are often
/// used to set time-dependent rotation, for example to set
/// the imposed alignment of a rigid body in space. 
/// Inherited classes must override at least the Get_q() method, 
/// in order to represent more complex functions.

class MotionApi MotionFunctionRotation {

  public:
    MotionFunctionRotation() {}
    MotionFunctionRotation(const MotionFunctionRotation& other) {}
    virtual ~MotionFunctionRotation() {}

    /// "Virtual" copy constructor.
    virtual MotionFunctionRotation* Clone() const = 0;

    // THE MOST IMPORTANT MEMBER FUNCTIONS
    // At least Get_p() should be overridden by derived classes.

    /// 返回 rotation as a quaternion, function of s, as q=f(s).
    virtual MotionQuaternion<> Get_q(double s) const = 0;

    /// 返回 derivative of the rotation function, at s, expressed as angular velocity w in local frame.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get w only from the Get_p() function. (however, if the analytical derivative
    /// is known, it may better to implement a custom method).
	virtual MotionVector<> Get_w_loc(double s) const;

    /// 返回 derivative of the rotation function, at s, expressed as angular acceleration in local frame.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get angular acceleration only from the Get_q() function. (however, if the analytical derivative
    /// is known, it may be better to implement a custom method).
	virtual MotionVector<> Get_a_loc(double s) const;

    /// 返回一个n estimate of the domain of the function argument.
    /// (ex. can be used for automatic zooming in a GUI, or for computing the bounding box)
    virtual void Estimate_s_domain(double& smin, double& smax) const {
        smin = 0.0;
        smax = 1.0;
    }

    /// Update could be implemented by children classes, ex. to launch callbacks
    virtual void Update(const double t) {}
 
    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunctionRotation, 0)

}  // end namespace motion

#endif
