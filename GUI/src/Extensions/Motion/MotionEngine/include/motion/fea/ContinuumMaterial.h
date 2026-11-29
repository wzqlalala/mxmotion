#ifndef MOTION_CONTINUUMMATERIAL_H
#define MOTION_CONTINUUMMATERIAL_H

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"
#include "motion/core/Tensors.h"

namespace motion {
namespace fea {

/// @addtogroup motion_fea
/// @{

// -----------------------------------------------------------------------------

/// 基类 for properties of materials in a continuum.

class MotionApi MotionContinuumMaterial {
  protected:
    double density;

  public:
    MotionContinuumMaterial(double mdensity = 1000) : density(mdensity) {}
    MotionContinuumMaterial(const MotionContinuumMaterial& other);
    virtual ~MotionContinuumMaterial() {}

    /// 设置 density of the material, in kg/m^2.
    void Set_density(double m_density) { density = m_density; }
    /// 获取 density of the material, in kg/m^2.
    double Get_density() const { return density; }

    virtual void ArchiveOUT(MotionArchiveOut& marchive);
    virtual void ArchiveIN(MotionArchiveIn& marchive);
};

/// 类： the basic properties of materials in an elastic continuum.
/// This is a base material with isotropic hookean elasticity.

class MotionApi MotionContinuumElastic : public MotionContinuumMaterial {
  private:
    double E;                              ///< Young Modulus
    double v;                              ///< Poisson ratio
    double G;                              ///< shear modulus
    double l;                              ///< Lame's modulus
    MotionMatrixDynamic<> StressStrainMatrix;  ///< Elasticity (stiffness) matrix :   = [E] ε

    double damping_M;  ///< Raleigh_damping, M proportional
    double damping_K;  ///< Raleigh_damping, K proportional

  public:
    /// Create a continuum isotropic hookean material.
    /// Default value for Young elastic modulus is low (like a
    /// rubber-type material), and same for density.
    MotionContinuumElastic(double myoung = 10000000, double mpoisson = 0.4, double mdensity = 1000);
    MotionContinuumElastic(const MotionContinuumElastic& other);
    virtual ~MotionContinuumElastic() {}

    /// 设置 Young E elastic modulus, in Pa (N/m^2), as the ratio of the uniaxial
    /// stress over the uniaxial strain, for hookean materials. Intuitively, the
    /// tensile pressure on a side of a parallelepiped in order to double its length.
    /// Note that most metal materials require very high values, ex. steel
    /// has E=210GPa (E=210e9), aluminium E=69e9, and this can cause 数值
    /// problems if you do not set up the simulation integrator properly.
    void Set_E(double m_E);
    /// 获取 Young E elastic modulus, in Pa (N/m^2).
    double Get_E() const { return E; }

    /// 设置 Poisson v ratio, as v=-transverse_strain/axial_strain, so
    /// takes into account the 'squeezing' effect of materials that are pulled (so,
    /// if zero, when you push the two sizes of a cube, it won't inflate). Most
    /// materials have some 0<v<0.5, for example steel has v=0.27..0.30, aluminium v=0.33,
    /// rubber=0.49, etc. Note! v=0.5 means perfectly incompressible material, that
    /// could give problems with some type of 求解器s.
    /// Setting v also changes G.
    void Set_v(double m_v);
    /// 获取 Young v ratio, as v=-transverse_strain/axial_strain.
    double Get_v() const { return v; }

    /// 设置 shear modulus G, in Pa (N/m^2), as the ratio of shear stress to
    /// the shear strain. Setting G also changes Poisson ratio v.
    void Set_G(double m_G);
    /// 获取 shear modulus G, in Pa (N/m^2)
    double Get_G() const { return G; }

    /// Get Lamé first parameter (the second is shear modulus, so Get_G() )
    double Get_l() const { return l; }

    /// Get bulk modulus (increase of pressure for decrease of volume), in Pa.
    double Get_BulkModulus() const { return E / (3 * (1 - 2 * v)); }

    /// Get P-wave modulus (if V=speed of propagation of a P-wave, then (M/density)=V^2 )
    double Get_WaveModulus() const { return E * ((1 - v) / (1 + v) * (1 - 2 * v)); }

    /// Computes Elasticity matrix and stores the value in this->StressStrainMatrix
    /// Note: is performed every time you change a material parameter
    void ComputeStressStrainMatrix();
    /// 获取 Elasticity matrix
    MotionMatrixDynamic<>& Get_StressStrainMatrix() { return StressStrainMatrix; }

    /// Compute elastic stress from elastic strain
    /// (using column tensors, in Voight notation)
    void ComputeElasticStress(MotionStressTensor<>& mstress, const MotionStrainTensor<>& mstrain) const;

    /// Compute elastic strain from elastic stress
    /// (using column tensors, in Voight notation)
    void ComputeElasticStrain(MotionStrainTensor<>& mstrain, const MotionStressTensor<>& mstress) const;

    /// 设置 Rayleigh mass-proportional damping factor alpha, to
    /// build damping R as  R=alpha*M + beta*K
    void Set_RayleighDampingM(double m_d) { damping_M = m_d; }
    /// 设置 Rayleigh mass-proportional damping factor alpha, in R=alpha*M + beta*K
    double Get_RayleighDampingM() const { return damping_M; }

    /// 设置 Rayleigh stiffness-proportional damping factor beta, to
    /// build damping R as  R=alpha*M + beta*K
    void Set_RayleighDampingK(double m_d) { damping_K = m_d; }
    /// 设置 Rayleigh stiffness-proportional damping factor beta, in R=alpha*M + beta*K
    double Get_RayleighDampingK() const { return damping_K; }

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

// -----------------------------------------------------------------------------

/// 类： all elastic materials that can undergo plastic flow.
/// Defines simply some interface functions.

class MotionApi MotionContinuumElastoplastic : public MotionContinuumElastic {
  public:
    MotionContinuumElastoplastic(double myoung = 10000000, double mpoisson = 0.4, double mdensity = 1000)
        : MotionContinuumElastic(myoung, mpoisson, mdensity) {}

    /// 返回一个 scalar value that is 0 on the yield surface, <0 inside (elastic), >0 outside (incompatible->plastic
    /// flow)
    virtual double ComputeYeldFunction(const MotionStressTensor<>& mstress) const = 0;

    /// Compute plastic strain flow (flow derivative dE_plast/dt) from strain,
    /// according to VonMises strain yield theory.
    virtual void ComputePlasticStrainFlow(MotionStrainTensor<>& mplasticstrainflow,
                                          const MotionStrainTensor<>& mtotstrain) const = 0;

    /// Correct the strain-stress by enforcing that elastic stress must remain on the yield
    /// surface, computing a plastic flow to be added to plastic strain while integrating.
    virtual void ComputeReturnMapping(MotionStrainTensor<>& mplasticstrainflow,
                                      const MotionStrainTensor<>& mincrementstrain,
                                      const MotionStrainTensor<>& mlastelasticstrain,
                                      const MotionStrainTensor<>& mlastplasticstrain) const = 0;

    /// 设置 plastic flow rate, i.e. the 'creep' speed. The lower the value, the slower
    /// the plastic flow during dynamic simulations, with delayed plasticity.
    virtual void Set_flow_rate(double mflow_rate) = 0;
    /// 设置 plastic flow rate.
    virtual double Get_flow_rate() const = 0;

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

// -----------------------------------------------------------------------------

/// 类： the basic properties of materials in an elastoplastic continuum,
/// with strain yield limit based on Von Mises yield.

class MotionApi MotionContinuumPlasticVonMises : public MotionContinuumElastoplastic {
  private:
    double elastic_yeld;
    double plastic_yeld;

    double flow_rate;

  public:
    /// Create a continuum isotropic elastoplastic material,
    /// where you can define also plastic and elastic max. stress (yield limits
    /// for transition elastic->plastic and plastic->fracture).
    MotionContinuumPlasticVonMises(double myoung = 10000000,
                               double mpoisson = 0.4,
                               double mdensity = 1000,
                               double melastic_yeld = 0.1,
                               double mplastic_yeld = 0.2);
    MotionContinuumPlasticVonMises(const MotionContinuumPlasticVonMises& other);
    virtual ~MotionContinuumPlasticVonMises() {}

    /// 设置 elastic yield modulus as the maximum VonMises
    /// equivalent strain that can be withstood by material before
    /// starting plastic flow. It defines the transition elastic->plastic.
    void Set_elastic_yeld(double melastic_yeld) { elastic_yeld = melastic_yeld; };
    /// 获取 elastic yield modulus.
    double Get_elastic_yeld() const { return elastic_yeld; }

    /// 设置 plastic yield modulus as the maximum VonMises
    /// equivalent strain that can be withstood by material before
    /// fracture. It defines the transition plastic->fracture.
    void Set_plastic_yeld(double mplastic_yeld) { plastic_yeld = mplastic_yeld; };
    /// 获取 plastic yield modulus.
    double Get_plastic_yeld() const { return plastic_yeld; }

    /// 设置 plastic flow rate. The lower the value, the slower
    /// the plastic flow during dynamic simulations.
    virtual void Set_flow_rate(double mflow_rate) override { flow_rate = mflow_rate; };
    /// 设置 plastic flow rate.
    virtual double Get_flow_rate() const override { return flow_rate; }

    virtual double ComputeYeldFunction(const MotionStressTensor<>& mstress) const override;

    virtual void ComputeReturnMapping(MotionStrainTensor<>& mplasticstrainflow,
                                      const MotionStrainTensor<>& mincrementstrain,
                                      const MotionStrainTensor<>& mlastelasticstrain,
                                      const MotionStrainTensor<>& mlastplasticstrain) const override;

    /// Compute plastic strain flow (flow derivative dE_plast/dt) from strain,
    /// according to VonMises strain yield theory.
    virtual void ComputePlasticStrainFlow(MotionStrainTensor<>& mplasticstrainflow,
                                          const MotionStrainTensor<>& mestrain) const override;

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

// -----------------------------------------------------------------------------

/// 类： the basic properties of elastoplastic materials of Drucker-Prager type,
/// that are useful for simulating soils.

class MotionApi MotionContinuumDruckerPrager : public MotionContinuumElastoplastic {
  private:
    double elastic_yeld;
    double alpha;
    double dilatancy;
    double hardening_speed;
    double hardening_limit;
    double flow_rate;

  public:
    /// Create a continuum isotropic Drucker-Prager material
    MotionContinuumDruckerPrager(double myoung = 10000000,
                             double mpoisson = 0.4,
                             double mdensity = 1000,
                             double melastic_yeld = 0.1,
                             double malpha = 0.5,
                             double mdilatancy = 0);
    MotionContinuumDruckerPrager(const MotionContinuumDruckerPrager& other);
    virtual ~MotionContinuumDruckerPrager() {}

    /// 设置 D-P yield modulus C, for Drucker-Prager
    /// yield. It defines the transition elastic->plastic.
    void Set_elastic_yeld(double melastic_yeld) { elastic_yeld = melastic_yeld; }
    /// 获取 elastic yield modulus C
    double Get_elastic_yeld() const { return elastic_yeld; }

    /// 设置 internal friction coefficient A
    void Set_alpha(double malpha) { alpha = malpha; }
    /// 获取 internal friction coefficient A
    double Get_alpha() const { return alpha; }

    /// 设置 C and A parameters of the Drucker-Prager model
    /// starting from more 'practical' values of inner friction angle phi
    /// and cohesion, as used in the faceted Mohr-Coulomb model.
    /// Use the optional parameter inner_approx to set if the faceted
    /// Mohr-Coulomb must be approximated with D-P inscribed (default) or circumscribed.
    void Set_from_MohrCoulomb(double phi, double cohesion, bool inner_approx = true);

    /// 设置 plastic flow rate multiplier. The lower the value, the slower
    /// the plastic flow during dynamic simulations.
    virtual void Set_flow_rate(double mflow_rate) override { flow_rate = mflow_rate; }
    /// 获取 flow rate multiplier.
    virtual double Get_flow_rate() const override { return flow_rate; }

    /// 设置 internal dilatation coefficient (usually 0.. < int.friction)
    void Set_dilatancy(double mdilatancy) { dilatancy = mdilatancy; }
    /// 获取 internal dilatation coefficient
    double Get_dilatancy() const { return dilatancy; }

    /// 设置 hardening limit (usually a bit larger than yield), or softening
    void Set_hardening_limit(double mhl) { hardening_limit = mhl; }
    /// 获取 hardening limit
    double Get_hardening_limit() const { return hardening_limit; }

    /// 设置 hardening inverse speed coeff. for exponential hardening
    /// (the larger, the slower the hardening or softening process that
    /// will asymptotically make yield = hardening_limit )
    void Set_hardening_speed(double mhl) { hardening_speed = mhl; }
    /// 获取 hardening speed
    double Get_hardening_speed() const { return hardening_speed; }

    virtual double ComputeYeldFunction(const MotionStressTensor<>& mstress) const override;

    virtual void ComputeReturnMapping(MotionStrainTensor<>& mplasticstrainflow,
                                      const MotionStrainTensor<>& mincrementstrain,
                                      const MotionStrainTensor<>& mlastelasticstrain,
                                      const MotionStrainTensor<>& mlastplasticstrain) const override;

    /// Compute plastic strain flow direction from strain
    /// according to Drucker-Prager.
    virtual void ComputePlasticStrainFlow(MotionStrainTensor<>& mplasticstrainflow,
                                          const MotionStrainTensor<>& mestrain) const override;

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_fea

}  // end namespace fea

MOTION_CLASS_VERSION(fea::MotionContinuumMaterial, 0)
MOTION_CLASS_VERSION(fea::MotionContinuumElastic, 0)
MOTION_CLASS_VERSION(fea::MotionContinuumElastoplastic, 0)
MOTION_CLASS_VERSION(fea::MotionContinuumPlasticVonMises, 0)
MOTION_CLASS_VERSION(fea::MotionContinuumDruckerPrager, 0)

}  // end namespace motion

#endif
