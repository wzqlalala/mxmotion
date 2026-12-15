#ifndef MOTION_BEAMSECTIONCABLE_H
#define MOTION_BEAMSECTIONCABLE_H


#include "motion/fea/BeamSection.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{



/// Simplified geometry for a 'cable' beam section in 3D, that is a beam
/// without torsional stiffness and with circular section (i.e.same Ixx and Iyy properties).
/// This material can be shared between multiple beams.
class MotionApi MotionBeamSectionCable : public MotionBeamSection {
  public:
    double Area;
    double I;
    double E;
    double density;
    double rdamping;

    MotionBeamSectionCable()
        : E(0.01e9),      // default E stiffness: (almost rubber)
          density(1000),  // default density: water
          rdamping(0.01)  // default Rayleigh damping.
    {
        SetDiameter(0.01);  // defaults Area, I
    }

    virtual ~MotionBeamSectionCable() {}

    /// 设置 cross sectional area A of the beam (m^2)
    void SetArea(const double ma) { this->Area = ma; }
    double GetArea() const { return this->Area; }

    /// 设置 I moment of inertia of the beam (for flexion about y axis or z axis)
    /// Note: since this simple section assumes circular section, Iyy=Izz=I
    void SetI(double ma) { this->I = ma; }
    double GetI() const { return this->I; }

    /// Shortcut: set Area and I inertia at once,
    /// given the diameter of the beam assumed
    /// with circular shape.
    void SetDiameter(double diameter) {
        this->Area = MOTION_PI * pow((0.5 * diameter), 2);
        this->I = (MOTION_PI / 4.0) * pow((0.5 * diameter), 4);

        this->SetDrawCircularRadius(diameter / 2);
    }

    /// 设置 density of the beam (kg/m^3)
    void SetDensity(double md) { this->density = md; }
    double GetDensity() const { return this->density; }

    /// Set E, the Young elastic modulus (N/m^2)
    void SetYoungModulus(double mE) { this->E = mE; }
    double GetYoungModulus() const { return this->E; }

    /// 设置 Rayleigh damping ratio r (as in: R = r * K ), to do: also mass-proportional term
    void SetBeamRaleyghDamping(double mr) { this->rdamping = mr; }
    double GetBeamRaleyghDamping() { return this->rdamping; }
};

/// @} fea_utils

}  // end namespace fea
}  // end namespace motion

#endif
