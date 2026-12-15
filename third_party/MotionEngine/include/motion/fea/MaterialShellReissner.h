#ifndef MOTION_MATERIALSHELLREISSNER_H
#define MOTION_MATERIALSHELLREISSNER_H

#include <array>
#include <vector>

#include "motion/fea/ElementShell.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{


//  forward
class MotionMaterialShellReissner;



/// Base interface for elasticity of 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// Children classes must implement the ComputeStress function to get
///    {n_u,n_v,m_u,m_v}=f({e_u,e_v,k_u,k_v})
/// Inherited materials do not define any thickness, which should be
/// a property of the element or its layer(s) using this material.

class MotionApi MotionElasticityReissner {
  public:
    MotionElasticityReissner() : section(nullptr) {}

    virtual ~MotionElasticityReissner() {}

    /// Compute the generalized force and torque, given actual deformation and curvature.
	/// This MUST be implemented by subclasses.
    virtual void ComputeStress(MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
                               MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
                               MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
                               MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
                               const MotionVector<>& eps_u,  ///< strains along \e u direction
                               const MotionVector<>& eps_v,  ///< strains along \e v direction
                               const MotionVector<>& kur_u,  ///< curvature along \e u direction
                               const MotionVector<>& kur_v,  ///< curvature along \e v direction
                               const double z_inf,       ///< layer lower z value (along thickness coord)
                               const double z_sup,       ///< layer upper z value (along thickness coord)
                               const double angle        ///< layer angle respect to x (if needed)
    ) = 0;

    /// Compute the 12x12 stiffness matrix [Km] , that is [ds/de], the tangent of the constitutive relation
    /// stresses/strains. 
    /// By default, it is computed by backward differentiation from the ComputeStress() function,
    /// but inherited classes should better provide an analytical form, if possible.
    virtual void ComputeStiffnessMatrix(MotionMatrixRef mC,           ///< tangent matrix
                                 const MotionVector<>& eps_u,  ///< strains along \e u direction
                                 const MotionVector<>& eps_v,  ///< strains along \e v direction
                                 const MotionVector<>& kur_u,  ///< curvature along \e u direction
                                 const MotionVector<>& kur_v,  ///< curvature along \e v direction
                                 const double z_inf,       ///< layer lower z value (along thickness coord)
                                 const double z_sup,       ///< layer upper z value (along thickness coord)
                                 const double angle        ///< layer angle respect to x (if needed)
    );

    MotionMaterialShellReissner* section;
};



/// Elasticity of 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// This class implements material properties for a layer from the Reissner theory,
/// for the case of isotropic linear linear elastic material.
/// This is probably the material that you need most often when using 6-field shells.
/// Previously: MotionMaterialShellReissnerIsothropic

class MotionApi MotionElasticityReissnerIsothropic : public MotionElasticityReissner {
  public:
    /// Construct an isotropic material.
    MotionElasticityReissnerIsothropic   (double E,            ///< Young's modulus
                                      double nu,           ///< Poisson ratio
                                      double alpha = 1.0,  ///< shear factor
                                      double beta = 0.1    ///< torque factor
    );

    /// 返回 elasticity moduli
    double Get_E() const { return m_E; }
    /// 返回 Poisson ratio
    double Get_nu() const { return m_nu; }
    /// 返回 shear factor
    double Get_alpha() const { return m_alpha; }
    /// 返回 torque factor
    double Get_beta() const { return m_beta; }

    /// The FE code will evaluate this function to compute
    /// per-unit-length forces/torques given the u,v strains/curvatures.
    virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

    /// Compute 12x12 stiffness matrix [Km] , that is [ds/de], the tangent of the constitutive relation
    /// per-unit-length forces/torques vs generalized strains.
    virtual void ComputeStiffnessMatrix(
        MotionMatrixRef mC,           ///< tangent matrix
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

  private:
    double m_E;      ///< elasticity moduli
    double m_nu;     ///< Poisson ratio
    double m_alpha;  ///< shear factor
    double m_beta;   ///< torque factor
};


/// Elasticity of 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// This class implements material properties for a layer from the Reissner theory,
/// for the case of orthotropic linear elastic material.
/// This is useful for laminated shells. One direction can be made softer than the other.
/// Note that the angle and the thickness are defined when adding a material with this elasticity to
/// a shell 有限元 (ex. MotionElementShellReissner4) as a layer.
/// Previously: MotionMaterialShellReissnerOrthotropic

class MotionApi MotionElasticityReissnerOrthotropic : public MotionElasticityReissner {
  public:
    /// Construct an orthotropic material
    MotionElasticityReissnerOrthotropic   (double m_E_x,    ///< Young's modulus on x
                                       double m_E_y,    ///< Young's modulus on y
                                       double m_nu_xy,  ///< Poisson ratio xy (for yx it holds: nu_yx*E_x = nu_xy*E_y)
                                       double m_G_xy,   ///< Shear modulus, in plane
                                       double m_G_xz,   ///< Shear modulus, transverse
                                       double m_G_yz,   ///< Shear modulus, transverse
                                       double m_alpha = 1.0,  ///< shear factor
                                       double m_beta = 0.1    ///< torque factor
    );
    /// Construct an orthotropic material as sub case isotropic
    MotionElasticityReissnerOrthotropic   (double m_E,            ///< Young's modulus on x
                                       double m_nu,           ///< Poisson ratio
                                       double m_alpha = 1.0,  ///< shear factor
                                       double m_beta = 0.1    ///< torque factor
    );

    /// 返回 elasticity moduli, on x
    double Get_E_x() const { return E_x; }
    /// 返回 elasticity moduli, on y
    double Get_E_y() const { return E_y; }
    /// 返回 Poisson ratio, for xy
    double Get_nu_xy() const { return nu_xy; }
    /// 返回 Poisson ratio, for yx (follows xy as it must be nu_yx*E_x = nu_xy*E_y)
    double Get_nu_yx() const { return nu_xy * (E_y / E_x); }
    /// 返回 shear mod, in plane
    double Get_G_xy() const { return G_xy; }
    /// 返回 shear mod, transverse
    double Get_G_xz() const { return G_xz; }
    /// 返回 shear mod, transverse
    double Get_G_yz() const { return G_yz; }
    /// 返回 shear factor
    double Get_alpha() const { return alpha; }
    /// 返回 torque factor
    double Get_beta() const { return beta; }

    /// The FE code will evaluate this function to compute
    /// per-unit-length forces/torques  given the u,v strains/curvatures.
    virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

    /// /// Compute the 12x12 stiffness matrix [Km] , that is [ds/de], the tangent of the constitutive relation
    /// stresses/strains. 
	virtual void ComputeStiffnessMatrix(
        MotionMatrixRef mC,           ///< tangent matrix
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

  private:
    double E_x;    ///< elasticity moduli
    double E_y;    ///< elasticity moduli
    double nu_xy;  ///< Poisson ratio
    double G_xy;   ///< Shear factor, in plane
    double G_xz;   ///< Shear factor, out of plane
    double G_yz;   ///< Shear factor, out of plane
    double alpha;  ///< shear factor
    double beta;   ///< torque factor
};


// ----------------------------------------------------------------------------

/// Generic linear elasticity for 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// This uses a 12x12 matrix [E] from user-input data. The [E] matrix can be 
/// computed from a preprocessing stage using a FEA analysis over a detailed 3D model
/// of a slab of shell, hence recovering the 6x6 matrix in the linear mapping:
/// {n,m}=[E]{e,k}.

class MotionApi MotionElasticityReissnerGeneric : public MotionElasticityReissner {
  public:
    MotionElasticityReissnerGeneric();

    virtual ~MotionElasticityReissnerGeneric() {}

    /// Access the 12x12 [E] matrix, for getting/setting its values.
    /// This is the matrix that defines the linear elastic constitutive model
    /// as it maps  yxz displacements "e" and xyz rotations "k"
    /// to the "n" force and  "m" torque as in
    ///   {n_u,n_v,m_u,m_v}=[E]{e_u,e_v,k_u,k_v}.
    MotionMatrixNM<double, 12, 12>& Ematrix() { return this->mE; }

    /// The FE code will evaluate this function to compute
    /// per-unit-length forces/torques  given the u,v strains/curvatures.
    virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    ) override;

    /// /// Compute the 12x12 stiffness matrix [Km] , that is [ds/de], the tangent of the constitutive relation
    /// stresses/strains. 
	virtual void ComputeStiffnessMatrix(
        MotionMatrixRef mC,           ///< tangent matrix
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    ) override;

  private:
    MotionMatrixNM<double, 12, 12> mE;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};






// ----------------------------------------------------------------------------

/// 基类 for internal variables of Reissner shells materials.
/// Especially useful for plasticity, where internal variables are used
/// to carry information on plastic flow, accumulated flow, etc.
class MotionApi MotionShellReissnerInternalData {
  public:
    MotionShellReissnerInternalData() : p_strain_acc(0) {}

    virtual ~MotionShellReissnerInternalData(){};

    virtual void Copy(const MotionShellReissnerInternalData& other) { p_strain_acc = other.p_strain_acc; }

    double p_strain_acc;  // accumulated flow,  \overbar\eps^p  in Neto-Owen book
};

/// Base interface for plasticity of 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// Children classes must implement the ComputeStressWithReturnMapping to compute
/// effective stress and strain given a tentative strain that might violate the yeld function.
/// Inherited materials do not define any thickness, which should be
/// a property of the element or its layer(s) using this material.
class MotionApi MotionPlasticityReissner {
  public:
    MotionPlasticityReissner();

    virtual ~MotionPlasticityReissner() {}

    /// Given a trial strain, it computes the effective stress and strain by
    /// clamping against the yeld surface. An implicit return mapping 积分
    /// step is computed automatically per each call of this function.
    /// Note: for the elastic part, it must use the elasticity model in this->section->elasticity.
    /// If not beyond yeld, simply:
    ///      elastic strain = tot strain - plastic strain
    /// If it is beyond yeld:
    ///      elastic strain is computed by fully implicit strain 积分 with return mapping,
    ///      and plastic strains in "data_new" are updated.
    /// Returns true if it had to do return mapping, false if it was in elastic regime
	/// This MUST be implemented by subclasses.
    virtual bool ComputeStressWithReturnMapping(
		MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        MotionShellReissnerInternalData& data_new,  ///< updated material internal variables, at this point, including {p_strain_e, p_strain_k, p_strain_acc}
        const MotionVector<>& eps_u_trial,  ///< trial strains along \e u direction
        const MotionVector<>& eps_v_trial,  ///< trial strains along \e v direction
        const MotionVector<>& kur_u_trial,  ///< trial curvature along \e u direction
        const MotionVector<>& kur_v_trial,  ///< trial curvature along \e v direction
        const MotionShellReissnerInternalData& data,  ///< trial material internal variables, at this point, including {p_strain_e, p_strain_k, p_strain_acc}
		const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) 
        ) = 0;

    /// Compute the 12x12 tangent material stiffness matrix [Km] = d&sigma;/d&epsilon;,
    /// given actual internal data and deformation and curvature (if needed). If in
    /// plastic regime, uses elastoplastic matrix, otherwise uses elastic.
    /// This must be overridden by subclasses if an analytical solution is
    /// known (preferred for high performance), otherwise the base behaviour here is to compute
    /// [Km] by 数值 differentiation calling ComputeStressWithReturnMapping() multiple times.
    virtual void ComputeStiffnessMatrixElastoplastic(
        MotionMatrixRef K,        ///< 12x12 material elastoplastic stiffness matrix values here
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
		const MotionShellReissnerInternalData& data,  ///< updated material internal variables, at this point including {p_strain_e, p_strain_k, p_strain_acc}
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) 
    );

    // Populate a vector with the appropriate MotionBeamSectionPlasticity data structures.
    // Children classes may override this. By default uses MotionBeamMaterialInternalData for basic plasticity.
    // Thanks to unique_ptr there is no need to call delete for the pointed objects.
    virtual void CreatePlasticityData(int numpoints,
                                      std::vector<std::unique_ptr<MotionShellReissnerInternalData>>& plastic_data);


    MotionMaterialShellReissner* section;

    double nr_yeld_tolerance;
    int nr_yeld_maxiters;
};


// ----------------------------------------------------------------------------


/// Base interface for damping of 6-field Reissner-Mindlin shells (kinematically-exact shell theory
/// as in Witkowski et al.) to be used in a MotionMaterialShellReissner.
/// Children classes should implement a ComputeStress function that returns generalized stresses
/// given time derivatives of strains as:
///   {n_u,n_v,m_u.m_v}=f({e_u',e_v',k_u',k_v'})

class MotionApi MotionDampingReissner {
  public:
    MotionDampingReissner() : section(nullptr) {}

    virtual ~MotionDampingReissner() {}

    /// Compute the generalized cut force and cut torque, caused by structural damping,
    /// given actual deformation speed and curvature speed.
    /// This MUST be implemented by subclasses.
    virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& deps_u,  ///< time derivative of strains along \e u direction
        const MotionVector<>& deps_v,  ///< time derivative of strains along \e v direction
        const MotionVector<>& dkur_u,  ///< time derivative of curvature along \e u direction
        const MotionVector<>& dkur_v,  ///< time derivative of curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) 
        ) = 0;

    /// Compute the 12x12 tangent material damping matrix, ie the jacobian [Rm]=dstress/dstrainspeed.
    /// This must be overridden by subclasses if an analytical solution is
    /// known (preferred for high performance), otherwise the base behaviour here is to compute
    /// [Rm] by 数值 differentiation calling ComputeStress() multiple times.
    virtual void ComputeDampingMatrix(	MotionMatrixRef R,      ///< 12x12 material damping matrix values here
										const MotionVector<>& deps_u,  ///< time derivative of strains along \e u direction
										const MotionVector<>& deps_v,  ///< time derivative of strains along \e v direction
										const MotionVector<>& dkur_u,  ///< time derivative of curvature along \e u direction
										const MotionVector<>& dkur_v,  ///< time derivative of curvature along \e v direction
										const double z_inf,       ///< layer lower z value (along thickness coord)
										const double z_sup,       ///< layer upper z value (along thickness coord)
										const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

    MotionMaterialShellReissner* section;
};




/// Simple Rayleight damping of a Reissner-mindlin shell,
/// where damping is proportional to stiffness via a beta coefficient.
/// In order to generalize it also in case of nonlinearity, the full
/// element tangent stiffness matrix cannot be used (it may contain negative eigenvalues)
/// and it can't be used to recover instant nodal caused by damping as F=beta*K*q_dt
/// so it is generalized to the following implementation at the material stress level
///   <pre>
///   {n,m}=beta*[E]*{e',k'}
///   </pre>
/// where 
/// - beta is the 2nd Rayleigh damping parameter
/// - [E] is the 6x6 shell stiffness matrix at the undeformed unstressed case (hence assumed constant)
/// - {e',k'} is the speed of deformation/curvature
/// Note that the alpha mass-proportional parameter (the first of the alpha,beta parameters of the original
/// Rayleigh model) is not supported.

class MotionApi MotionDampingReissnerRayleigh : public MotionDampingReissner {
  public:
		/// Construct the Rayleigh damping model from the stiffness model used by the shell layer.
		/// This is important because the Rayleigh damping is proportional to the stiffness,
		/// so the model must know which is the stiffness matrix of the material.
	    /// Note: melasticity must be alreay set with proper values: its [E] stiffness matrix will be
		/// fetched just once for all.
	MotionDampingReissnerRayleigh(std::shared_ptr<MotionElasticityReissner> melasticity, const double& mbeta = 0);

	virtual ~MotionDampingReissnerRayleigh() {}

	/// Compute the generalized cut force and cut torque, caused by structural damping,
    /// given actual deformation speed and curvature speed.
	virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& deps_u,  ///< time derivative of strains along \e u direction
        const MotionVector<>& deps_v,  ///< time derivative of strains along \e v direction
        const MotionVector<>& dkur_u,  ///< time derivative of curvature along \e u direction
        const MotionVector<>& dkur_v,  ///< time derivative of curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle        ///< layer angle respect to x (if needed) 
        );

    /// Compute the 6x6 tangent material damping matrix, ie the jacobian [Rm]=dstress/dstrainspeed.
    /// In this model, it is beta*[E] where [E] is the 12x12 stiffness matrix at material level, assumed constant
    virtual void ComputeDampingMatrix(	MotionMatrixRef R,      ///< 12x12 material damping matrix values here
										const MotionVector<>& deps_u,  ///< time derivative of strains along \e u direction
										const MotionVector<>& deps_v,  ///< time derivative of strains along \e v direction
										const MotionVector<>& dkur_u,  ///< time derivative of curvature along \e u direction
										const MotionVector<>& dkur_v,  ///< time derivative of curvature along \e v direction
										const double z_inf,       ///< layer lower z value (along thickness coord)
										const double z_sup,       ///< layer upper z value (along thickness coord)
										const double angle        ///< layer angle respect to x (if needed) -not used in this, isotropic
    );

	/// 获取 beta Rayleigh parameter (stiffness proportional damping)
    double GetBeta() { return beta; }
    /// 设置 beta Rayleigh parameter (stiffness proportional damping)
	void SetBeta(const double mbeta) { beta = mbeta; }


  private:
	std::shared_ptr<MotionElasticityReissner> section_elasticity;
    MotionMatrixNM<double, 12, 12> E_const; // to store the precomputed stiffness matrix at undeformed unstressed initial state
	double beta;
	bool updated;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};




// ----------------------------------------------------------------------------

/// Material for a single layer of a 6-field Reissner-Mindlin shells 
/// (kinematically-exact shell theory as in Witkowski et al).
/// This base implementation assumes that one creates a MotionMaterialShellReissner
/// by providing three components: 
///
/// - an elasticity model (from MotionElasticityReissner classes)
/// - a plasticity model (optional, from MotionPlasticityReissner classes)
/// - a damping model (optional, from MotionDampingReissner classes)
///
/// Thickness is defined when adding a MotionMaterialShellReissner material as a layer 
/// in a shell 有限元 (ex. MotionElementShellReissner4).
/// A material can be shared between multiple layers.

class MotionApi MotionMaterialShellReissner  {
  public:
    MotionMaterialShellReissner(std::shared_ptr<MotionElasticityReissner> melasticity  ///< elasticity model 
    );

    MotionMaterialShellReissner(
        std::shared_ptr<MotionElasticityReissner> melasticity,  ///< elasticity model 
        std::shared_ptr<MotionPlasticityReissner> mplasticity   ///< plasticity model, if any
    );

    MotionMaterialShellReissner(
        std::shared_ptr<MotionElasticityReissner> melasticity,  ///< elasticity model
        std::shared_ptr<MotionPlasticityReissner> mplasticity,  ///< plasticity model, if any
        std::shared_ptr<MotionDampingReissner>    mdamping      ///< damping model, if any
    );

    virtual ~MotionMaterialShellReissner() {}

    /// Compute the generalized cut force and cut torque, given the actual generalized section strain
    /// expressed as deformation vector e and curvature k, that is: {n_u,n_v,m_u,m_v}=f({e_u,e_v,k_u,k_v}), and
    /// given the actual material state required for plasticity if any (but if mdata=nullptr,
    /// computes only the elastic force).
    /// If there is plasticity, the stress is clamped by automatically performing an implicit return mapping.
    /// In sake of generality, if possible this is the function that should be used by beam 有限元s
    /// to compute internal forces, ex.by some Gauss quadrature.
    virtual void ComputeStress(
        MotionVector<>& n_u,          ///< forces along \e u direction (per unit length)
        MotionVector<>& n_v,          ///< forces along \e v direction (per unit length)
        MotionVector<>& m_u,          ///< torques along \e u direction (per unit length)
        MotionVector<>& m_v,          ///< torques along \e v direction (per unit length)
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle,       ///< layer angle respect to x (if needed) 
        MotionShellReissnerInternalData* mdata_new = nullptr,   ///< updated material internal variables, at this
                                                            ///< point, including {p_strain_e, p_strain_k, p_strain_acc}
        const MotionShellReissnerInternalData* mdata = nullptr  ///< current material internal variables, at this point,
                                                            ///< including {p_strain_e, p_strain_k, p_strain_acc}
    ); 

    /// Compute the 6x6 tangent material stiffness matrix [Km] = d&sigma;/d&epsilon;
    /// at a given strain state, and at given internal data state (if mdata=nullptr,
    /// computes only the elastic tangent stiffenss, regardless of plasticity).
    virtual void ComputeStiffnessMatrix(
        MotionMatrixRef K,			  ///< 12x12 stiffness matrix
        const MotionVector<>& eps_u,  ///< strains along \e u direction
        const MotionVector<>& eps_v,  ///< strains along \e v direction
        const MotionVector<>& kur_u,  ///< curvature along \e u direction
        const MotionVector<>& kur_v,  ///< curvature along \e v direction
        const double z_inf,       ///< layer lower z value (along thickness coord)
        const double z_sup,       ///< layer upper z value (along thickness coord)
        const double angle,       ///< layer angle respect to x (if needed) 
        const MotionShellReissnerInternalData* mdata = nullptr  ///< material internal variables, at this point, if any,
                                                            ///< including {p_strain_e, p_strain_k, p_strain_acc}
    );

    /// 设置 elasticity model for this section.
    /// By default it uses a simple centered linear elastic model, but you can set more complex models.
    void SetElasticity(std::shared_ptr<MotionElasticityReissner> melasticity);

    /// 获取 elasticity model for this section.
    /// Use this function to access parameters such as stiffness, Young modulus, etc.
    /// By default it uses a simple centered linear elastic model.
    std::shared_ptr<MotionElasticityReissner> GetElasticity() { return this->elasticity; }

    /// 设置 plasticity model for this section.
    /// This is independent from the elasticity model.
    /// Note that by default there is no plasticity model,
    /// so by default plasticity never happens.
    void SetPlasticity(std::shared_ptr<MotionPlasticityReissner> mplasticity);

    /// 获取 elasticity model for this section, if any.
    /// Use this function to access parameters such as yeld limit, etc.
    std::shared_ptr<MotionPlasticityReissner> GetPlasticity() { return this->plasticity; }

    /// 设置 damping model for this section.
    /// By default no damping.
    void SetDamping(std::shared_ptr<MotionDampingReissner> mdamping);

    /// 获取 damping model for this section.
    /// By default no damping.
    std::shared_ptr<MotionDampingReissner> GetDamping() { return this->damping; }

	/// 设置 density of the shell (kg/m^3)
    void SetDensity(double md) { this->density = md; }
    double GetDensity() const { return this->density; }

	///for backward compatibility - use GetDensity instead
	double Get_rho() const { return this->density; }

  private:

    std::shared_ptr<MotionElasticityReissner> elasticity;
    std::shared_ptr<MotionPlasticityReissner> plasticity;
    std::shared_ptr<MotionDampingReissner> damping;

	double density;
};


//------------------------------------------------------------------

//
// ONLY FOR BACKWARD COMPATIBILITY
//

/// For backward compatibility only! 
/// New approach: create a MotionElasticityReissnerOrthotropic and create a MotionMaterialShellReissner by passing the elasticity as a parameter.

class MotionApi MotionMaterialShellReissnerIsothropic : public MotionMaterialShellReissner {
  public:
    /// Construct an isotropic material.
    MotionMaterialShellReissnerIsothropic(double mdensity,     ///< material density
                                      double E,            ///< Young's modulus
                                      double nu,           ///< Poisson ratio
                                      double alpha = 1.0,  ///< shear factor
                                      double beta = 0.1    ///< torque factor
                                      )
        : MotionMaterialShellReissner(motion_types::make_shared<MotionElasticityReissnerIsothropic>(E, nu, alpha, beta)) {
		this->SetDensity(mdensity);
	}

};

/// For backward compatibility only! 
/// New approach: create a MotionElasticityReissnerOrthotropic and create a MotionMaterialShellReissner by passing the elasticity as a parameter.

class MotionApi MotionMaterialShellReissnerOrthotropic : public MotionMaterialShellReissner {
public:
    /// Construct an orthotropic material
    MotionMaterialShellReissnerOrthotropic(double mdensity,  ///< material density
                                       double m_E_x,     ///< Young's modulus on x
                                       double m_E_y,     ///< Young's modulus on y
                                       double m_nu_xy,   ///< Poisson ratio xy (for yx it holds: nu_yx*E_x = nu_xy*E_y)
                                       double m_G_xy,    ///< Shear modulus, in plane
                                       double m_G_xz,    ///< Shear modulus, transverse
                                       double m_G_yz,    ///< Shear modulus, transverse
                                       double m_alpha = 1.0,  ///< shear factor
                                       double m_beta = 0.1    ///< torque factor
                                       ) 		
		: MotionMaterialShellReissner(motion_types::make_shared<MotionElasticityReissnerOrthotropic>(m_E_x, m_E_y, m_nu_xy, m_G_xy, m_G_xz, m_G_yz, m_alpha, m_beta)) 
	{
		this->SetDensity(mdensity);
	}

	/// Construct an orthotropic material as sub case isotropic
    MotionMaterialShellReissnerOrthotropic(double mdensity,       ///< material density
                                       double m_E,            ///< Young's modulus on x
                                       double m_nu,           ///< Poisson ratio
                                       double m_alpha = 1.0,  ///< shear factor
                                       double m_beta = 0.1    ///< torque factor
                                       )
        : MotionMaterialShellReissner(
              motion_types::make_shared<MotionElasticityReissnerOrthotropic>(m_E, m_nu, m_alpha, m_beta)) 
	{
		this->SetDensity(mdensity);
	}

};



/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
