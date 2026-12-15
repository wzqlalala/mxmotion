#ifndef MOTION_CONTINUUMELECTROSTATICS_H
#define MOTION_CONTINUUMELECTROSTATICS_H

#include "motion/fea/ContinuumPoisson3D.h"

namespace motion {
namespace fea {

/// 类： material for FEA electrostatic problems.

class MotionContinuumElectrostatics : public MotionContinuumPoisson3D {
  private:
    double e_permittivity;

  public:
    MotionContinuumElectrostatics() : e_permittivity(1) {}
    MotionContinuumElectrostatics(const MotionContinuumElectrostatics& other) : MotionContinuumPoisson3D(other) {
        e_permittivity = other.e_permittivity;
    }
    virtual ~MotionContinuumElectrostatics() {}

    /// 设置 e absolute permittivity constant of the material,
    /// expressed in Faraday per meter  [ F/m ].
    /// 设置 conductivity matrix as isotropic (diagonal k)
    void SetPermittivity(double me) {
        e_permittivity = me;
        ConstitutiveMatrix.setZero();
        ConstitutiveMatrix.fillDiagonal(e_permittivity);
    }

    /// 设置 e absolute permittivity by using the relative
    /// permittivity er, since e = er*e0 with e0 the constant permittivity
    /// of vacuum, so this is easier than using SetPermittivity(),
    /// Examples: air er=1.000589, rubber er=7, water er=80, glass 4-10 (approx.)
    void SetRelativePermettivity(double re) { SetPermittivity(re * 8.854187817e-12); }

    /// 获取 e absolute permittivity constant of the material,
    /// expressed in Faraday per meter  [ F/m ].
    double GetPermittivity() const { return e_permittivity; }

    /// 获取 e permittivity matrix
    MotionMatrixDynamic<> Get_PermittivityEmatrix() { return ConstitutiveMatrix; }
};

}  // end namespace fea
}  // end namespace motion

#endif
