#ifndef MOTION_ELEMENTBEAM_H
#define MOTION_ELEMENTBEAM_H

#include "motion/fea/ElementGeneric.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 基类 for most structural elements of 'beam' type.
class MotionApi MotionElementBeam : public MotionElementGeneric {
  protected:
    double mass;
    double length;

  public:
    MotionElementBeam() {
        length = 0;  // will be computed by Setup(), later
        mass = 0;    // will be computed by Setup(), later
    }

    virtual ~MotionElementBeam() {}

    //
    // beam-specific functions
    //

    /// 获取 xyz displacement of a point on the beam line,
    /// and the rotation RxRyRz of section plane, at abscissa 'eta'.
    /// Note, eta=-1 at node1, eta=+1 at node2.
    virtual void EvaluateSectionDisplacement(const double eta,
                                             MotionVector<>& u_displ,
                                             MotionVector<>& u_rotaz) = 0;

    /// 获取 absolute xyz position of a point on the beam line,
    /// and the absolute rotation of section plane, at abscissa 'eta'.
    /// Note, eta=-1 at node1, eta=+1 at node2.
    virtual void EvaluateSectionFrame(const double eta,
                                      MotionVector<>& point,
                                      MotionQuaternion<>& rot) = 0;

    /// 获取 force (traction x, shear y, shear z) and the
    /// torque (torsion on x, bending on y, on bending on z) at a section along
    /// the beam line, at abscissa 'eta'.
    /// Note, eta=-1 at node1, eta=+1 at node2.
    /// Results are not corotated, and are expressed in the reference system of beam.
    virtual void EvaluateSectionForceTorque(const double eta,
                                            MotionVector<>& Fforce,
                                            MotionVector<>& Mtorque) = 0;

    /// 获取 axial and bending strain of the ANCF "cable" element
    virtual void EvaluateSectionStrain(const double eta, MotionVector<>& StrainV) = 0;

    /// The full mass of the beam, (with const. section, density, etc.)
    double GetMass() { return this->mass; }

    /// The rest length of the bar
    double GetRestLength() { return this->length; }

    /// 设置 rest length of the bar (usually this should be automatically done
    /// when SetupInitial is called on beams element, given the current state, but one
    /// might need to override this, ex for precompressed beams etc).
    void SetRestLength(double ml) { this->length = ml; }
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
