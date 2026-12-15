#ifndef MOTION_MATERIALSHELLANCF_H
#define MOTION_MATERIALSHELLANCF_H

#include "motion/fea/ElementShell.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Definition of materials to be used for ANCF shells.
/// This class implements material properties for a layer.
class MotionApi MotionMaterialShellANCF {
  public:
    /// Construct an isotropic material.
    MotionMaterialShellANCF(double rho,  ///< material density
                        double E,    ///< Young's modulus
                        double nu    ///< Poisson ratio
    );

    /// Construct a (possibly) orthotropic material.
    MotionMaterialShellANCF(double rho,            ///< material density
                        const MotionVector<>& E,   ///< elasticity moduli (E_x, E_y, E_z)
                        const MotionVector<>& nu,  ///< Poisson ratios (nu_xy, nu_xz, nu_yz)
                        const MotionVector<>& G    ///< shear moduli (G_xy, G_xz, G_yz)
    );

    /// 返回 material density.
    double Get_rho() const { return m_rho; }

    /// 返回 matrix of elastic coefficients.
    const MotionMatrixNM<double, 6, 6>& Get_E_eps() const { return m_E_eps; }

  private:
    /// Calculate the matrix of elastic coefficients.
    void Calc_E_eps(const MotionVector<>& E, const MotionVector<>& nu, const MotionVector<>& G);

    double m_rho;                      ///< density
    MotionMatrixNM<double, 6, 6> m_E_eps;  ///< matrix of elastic coefficients

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
