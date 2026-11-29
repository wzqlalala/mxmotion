#ifndef MOTION_MATERIALBEAMANCF_H
#define MOTION_MATERIALBEAMANCF_H

#include "motion/fea/ElementBeam.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Definition of materials to be used for ANCF beams utilizing the Enhanced Continuum Mechanics based method
class MotionApi MotionMaterialBeamANCF {
  public:
    /// Construct an isotropic material.
    MotionMaterialBeamANCF(double rho,  ///< material density
                       double E,    ///< Young's modulus
                       double nu,   ///< Poisson ratio
                       double k1,   ///< Shear correction factor along beam local y axis
                       double k2    ///< Shear correction factor along beam local z axis
    );

    /// Construct a (possibly) orthotropic material.
    MotionMaterialBeamANCF(double rho,            ///< material density
                       const MotionVector<>& E,   ///< elasticity moduli (E_x, E_y, E_z)
                       const MotionVector<>& nu,  ///< Poisson ratios (nu_xy, nu_xz, nu_yz)
                       const MotionVector<>& G,   ///< shear moduli (G_xy, G_xz, G_yz)
                       double k1,             ///< Shear correction factor along beam local y axis
                       double k2              ///< Shear correction factor along beam local z axis
    );

    /// 返回 material density.
    double Get_rho() const { return m_rho; }

    /// Complete Elasticity Tensor in 6x6 matrix form
    void Get_D(MotionMatrixNM<double, 6, 6>& D);

    /// Diagonal components of the 6x6 elasticity matrix form without the terms contributing to the Poisson effect
    const MotionVectorN<double, 6>& Get_D0() const { return m_D0; }

    /// Upper 3x3 block of the elasticity matrix with the terms contributing to the Poisson effect
    const MotionMatrixNM<double, 3, 3>& Get_Dv() const { return m_Dv; }

    /// 返回 matrix of elastic coefficients: Diagonal terms. (For compatibility with MotionElementBeam only)
    const MotionMatrixNM<double, 6, 6>& Get_E_eps() const { return m_E_eps; }

    /// 返回 matrix of elastic coefficients: Coupling terms. (For compatibility with MotionElementBeam only)
    const MotionMatrixNM<double, 6, 6>& Get_E_eps_Nu() const { return m_E_eps_Nu; }

  private:
    /// Calculate the matrix form of two stiffness tensors used by the ANCF beam for selective reduced 积分 of
    /// the Poisson effect k1 and k2 are Timoshenko shear correction factors.
    void Calc_D0_Dv(const MotionVector<>& E, const MotionVector<>& nu, const MotionVector<>& G, double k1, double k2);

    /// Calculate the matrix of elastic coefficients: k1 and k2 are Timoshenko shear correction factors. (For
    /// compatibility with MotionElementBeam only)
    void Calc_E_eps(const MotionVector<>& E, const MotionVector<>& nu, const MotionVector<>& G, double k1, double k2);

    /// Calculate the matrix of elastic coefficients. (For compatibility with MotionElementBeam only)
    void Calc_E_eps_Nu(const MotionVector<>& E, const MotionVector<>& nu, const MotionVector<>& G);

    double m_rho;               ///< density
    MotionVectorN<double, 6> m_D0;  ///< Diagonal components of the 6x6 elasticity matrix form without the terms
                                ///< contributing to the Poisson effect
    MotionMatrixNM<double, 3, 3>
        m_Dv;  ///< Upper 3x3 block of the elasticity matrix with the terms contributing to the Poisson effect
    MotionMatrixNM<double, 6, 6> m_E_eps;  ///< matrix of elastic coefficients (For compatibility with MotionElementBeam only)
    MotionMatrixNM<double, 6, 6>
        m_E_eps_Nu;  ///< matrix of elastic coefficients (For compatibility with MotionElementBeam only)

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
