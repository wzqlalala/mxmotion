#ifndef MOTION_ELEMENTSHELL_H
#define MOTION_ELEMENTSHELL_H

#include "motion/fea/ElementGeneric.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 基类 for most structural elements of 'shell' type.
class MotionApi MotionElementShell : public MotionElementGeneric {
  public:
    MotionElementShell() : mass(0) {}

    virtual ~MotionElementShell() {}

    //
    // shell-specific functions
    //

    /// 获取 xyz displacement of a point on the shell,
    /// and the rotation RxRyRz of section reference, at parametric coordinates 'u' and 'v'.
    /// Note, u=-1..+1 , v= -1..+1 parametric coordinates, except if triangular shell, where u=0..+1, v=0..+1, natural triangle coords.
    /// Results are not corotated.
    virtual void EvaluateSectionDisplacement(const double u,
                                             const double v,
                                             MotionVector<>& u_displ,
                                             MotionVector<>& u_rotaz) = 0;

    /// 获取 absolute xyz position of a point on the shell,
    /// and the absolute rotation of section reference,  at parametric coordinates 'u' and 'v'.
    /// Note, u=-1..+1 , v= -1..+1 parametric coordinates, except if triangular shell, where u=0..+1, v=0..+1, natural triangle coords.
    /// Results are corotated.
    virtual void EvaluateSectionFrame(const double u,
                                      const double v,
                                      MotionVector<>& point,
                                      MotionQuaternion<>& rot) = 0;

    /// 获取 absolute xyz position of a point on the shell,
    /// at parametric coordinates 'u' and 'v'.
    /// Note, u=-1..+1 , v= -1..+1 parametric coordinates, except if triangular shell, where u=0..+1, v=0..+1, natural triangle coords.
    /// Results are corotated.
    virtual void EvaluateSectionPoint(const double u, const double v, MotionVector<>& point) = 0;

    /// Virtual method to plot velocity field distribution.
	/// Note, u=-1..+1 , v= -1..+1 parametric coordinates, except if triangular shell, where u=0..+1, v=0..+1, natural triangle coords.
    virtual void EvaluateSectionVelNorm(double U, double V, MotionVector<>& Result) = 0;

    /*
        /// TODO?????
        /// 获取 tensional state at a point on the shell
        /// at parametric coordinates 'u' and 'v'.
        /// Note, u=-1..+1 , v= -1..+1 parametric coordinates, except if triangular shell, where u=0..+1, v=0..+1, natural triangle coords.
        /// Results are not corotated, and are expressed in the reference system of beam.
        virtual void EvaluateSectionForceTorque(const double eta,
                                                MotionVector<>& Fforce,
                                                MotionVector<>& Mtorque) = 0;
    */


	/// Return false if quadrilateral shell - hence u,v parametric coordinates assumed in -1..+1,
	/// return true if triangular shell - hence u,v are triangle natural coordinates assumed in 0..+1
	virtual bool IsTriangleShell() { return false; }

  protected:
    double mass;

};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
