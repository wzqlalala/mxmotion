#ifndef MOTION_MATERIALSURFACE_SMC_H
#define MOTION_MATERIALSURFACE_SMC_H

#include "motion/physics/MaterialSurface.h"
#include "motion/physics/ImpactNormalLaw.h"

namespace motion {

/// Material data for a collision surface for use with smooth (penalty) contact method.
class MotionApi MotionMaterialSurfaceSMC : public MotionMaterialSurface {

  public:
    MotionMaterialSurfaceSMC();
    MotionMaterialSurfaceSMC(const MotionMaterialSurfaceSMC& other);
    ~MotionMaterialSurfaceSMC() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMaterialSurfaceSMC* Clone() const override { return new MotionMaterialSurfaceSMC(*this); }

    virtual MotionContactMethod GetContactMethod() const override { return MotionContactMethod::SMC; }

    /// Young's modulus.
    void SetYoungModulus(float val) { young_modulus = val; }
    float GetYoungModulus() const { return young_modulus; }

    // Poisson ratio.
    void SetPoissonRatio(float val) { poisson_ratio = val; }
    float GetPoissonRatio() const { return poisson_ratio; }

    /// Constant cohesion force.
    void SetAdhesion(float val) { constant_adhesion = val; }
    float GetAdhesion() const { return constant_adhesion; }

    /// Adhesion multiplier in the Derjaguin-Muller-Toporov model.
    /// <pre>
    /// In this model,
    ///    adhesion = adhesionMultDMT * sqrt(R_eff)
    /// given the surface energy, w,
    ///    adhesionMultDMT = 2 * MOTION_PI * w * sqrt(R_eff)
    /// given the equilibrium penetration distance, y_eq,
    ///    adhesionMultDMT = 4.0 / 3.0 * E_eff * powf(y_eq, 1.5)
    /// </pre>
    void SetAdhesionMultDMT(float val) { adhesionMultDMT = val; }
    float GetAdhesionMultDMT() const { return adhesionMultDMT; }

	/// Coefficient for Perko adhesion model.
    /// <pre>
    /// In this model (see Perko et al., 2001),
    ///    adhesion = adhesionSPerko * R
    /// The coefficient adhesionSPerko is function of the Hamaker constant A and a measure of cleanliness S.
    /// For lunar regolith, 
    ///    adhesionSPerko = 3.6e-2 * S^2
    /// </pre>
    void SetAdhesionSPerko(float val) { adhesionSPerko = val; }
    float GetAdhesionSPerko() const { return adhesionSPerko; }

    /// Stiffness and damping coefficients
    void SetKn(float val) { kn = val; }
    void SetKt(float val) { kt = val; }
    void SetGn(float val) { gn = val; }
    void SetGt(float val) { gt = val; }

    float GetKn() const { return kn; }
    float GetKt() const { return kt; }
    float GetGn() const { return gn; }
    float GetGt() const { return gt; }

    /// Opt into an explicit IMPACT normal law. This leaves legacy kn/gn and
    /// tangential parameters unchanged. K uses force/length^exponent and C
    /// uses force*time/length in the caller's consistent model units.
    void SetImpactNormalLaw(double stiffness, double damping, double exponent, double damping_full_depth);
    void SetLegacyNormalForceLaw() { normal_force_law = MotionSMCNormalForceLaw::Legacy; }
    MotionSMCNormalForceLaw GetNormalForceLaw() const { return normal_force_law; }
    double GetImpactStiffness() const { return impact_stiffness; }
    double GetImpactDamping() const { return impact_damping; }
    double GetImpactExponent() const { return impact_exponent; }
    double GetImpactDampingFullDepth() const { return impact_dmax; }

    /// Method to allow serialization transient data into ASCII.
    virtual void StreamOUT(MotionStreamOutAscii& mstream) { mstream << "Material SMC \n"; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    float young_modulus;      ///< Young's modulus (elastic modulus)
    float poisson_ratio;      ///< Poisson ratio
    float constant_adhesion;  ///< Constant adhesion force, when constant adhesion model is used
    float adhesionMultDMT;    ///< Adhesion multiplier used in DMT model.
    float adhesionSPerko;     ///< Adhesion multiplier used in Perko model.

    float kn;  ///< user-specified normal stiffness coefficient
    float kt;  ///< user-specified tangential stiffness coefficient
    float gn;  ///< user-specified normal damping coefficient
    float gt;  ///< user-specified tangential damping coefficient

    MotionSMCNormalForceLaw normal_force_law;
    double impact_stiffness;
    double impact_damping;
    double impact_exponent;
    double impact_dmax;  ///< penetration at full damping; not a deadband or penetration cap
};

MOTION_CLASS_VERSION(MotionMaterialSurfaceSMC, 1)

/// Composite SMC material data for a contact pair.
class MotionApi MotionMaterialCompositeSMC : public MotionMaterialComposite {
  public:
    float E_eff;                ///< Effective elasticity modulus
    float G_eff;                ///< Effective shear modulus
    float mu_eff;               ///< Effective coefficient of friction (static, for stick regime)
    float mu_k_eff;             ///< Effective coefficient of kinetic friction (slip regime)
    float muRoll_eff;           ///< Effective coefficient of rolling friction
    float muSpin_eff;           ///< Effective coefficient of spinning friction
    float cr_eff;               ///< Effective coefficient of restitution
    float adhesion_eff;         ///< Effective cohesion force
    float adhesionMultDMT_eff;  ///< Effective adhesion multiplier (DMT model)
    float adhesionSPerko_eff;   ///< Effective adhesion multiplier (Perko model)

    float kn;  ///< normal stiffness coefficient
    float kt;  ///< tangential stiffness coefficient
    float gn;  ///< normal viscous damping coefficient
    float gt;  ///< tangential viscuous damping coefficient

    MotionSMCNormalForceLaw normal_force_law;
    double impact_stiffness;
    double impact_damping;
    double impact_exponent;
    double impact_dmax;

    MotionMaterialCompositeSMC();

    /// Mixed normal laws are rejected. For two IMPACT materials, exponent and
    /// full-depth must agree; K and physical C are averaged arithmetically.
    /// Tangential and friction properties keep their existing strategy.
    MotionMaterialCompositeSMC(MotionMaterialCompositionStrategy* strategy,
                           std::shared_ptr<MotionMaterialSurfaceSMC> mat1,
                           std::shared_ptr<MotionMaterialSurfaceSMC> mat2);
};

}  // end namespace motion

#endif
