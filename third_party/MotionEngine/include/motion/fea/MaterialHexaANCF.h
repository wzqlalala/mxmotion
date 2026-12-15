#ifndef MOTION_MATERIALBRICKANCF_H
#define MOTION_MATERIALBRICKANCF_H

#include "motion/fea/ElementGeneric.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Definition of materials to be used for ANCF brick elements.
class MotionApi MotionMaterialHexaANCF {
  public:
    /// Construct an isotropic material.
    MotionMaterialHexaANCF(double rho,  ///< material density
                       double E,    ///< Young's modulus
                       double nu    ///< Poisson ratio
    );

    /// Construct a (possibly) orthotropic material.
    MotionMaterialHexaANCF(double rho,            ///< material density
                       const MotionVector<>& E,   ///< elasticity moduli (E_x, E_y, E_z)
                       const MotionVector<>& nu,  ///< Poisson ratios (nu_xy, nu_xz, nu_yz)
                       const MotionVector<>& G    ///< shear moduli (G_xy, G_xz, G_yz)
    );

    /// 返回 material density.
    double Get_rho() const { return m_rho; }

    const MotionMatrixNM<double, 6, 6>& Get_D() const { return m_D; }

  private:
    /// Calculate the matrix form of 6x6 stiffness tensor
    void Calc_D(const MotionVector<>& E, const MotionVector<>& nu, const MotionVector<>& G);

    double m_rho;                  ///< density
    MotionMatrixNM<double, 6, 6> m_D;  ///< matrix of elastic coefficients

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
