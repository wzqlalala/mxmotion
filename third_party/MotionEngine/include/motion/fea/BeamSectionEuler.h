#ifndef MOTION_BEAMSECTIONEULER_H
#define MOTION_BEAMSECTIONEULER_H

#include "motion/fea/BeamSection.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{

/// 基类 for all constitutive models of sections of Euler beams.
/// To be used with MotionElementBeamEuler.
/// For practical purposes, either you use the concrete inherited classes like MotionBeamSectionEulerSimple,
/// MotionBeamSectionEulerAdvanced etc., or you inherit your class from this.

class MotionApi MotionBeamSectionEuler : public MotionBeamSection {
  public:
    MotionBeamSectionEuler()
        : rdamping_beta(0.01),      // default Rayleigh beta damping.
          rdamping_alpha(0),        // default Rayleigh alpha damping.
          JzzJyy_factor(1. / 500.)  // default tiny rotational inertia of section on Y and Z to avoid singular mass
    {}
    virtual ~MotionBeamSectionEuler() {}

    // STIFFNESS INTERFACE

    /// 获取 axial rigidity, usually A*E, but might be ad hoc
    virtual double GetAxialRigidity() const = 0;

    /// 获取 torsion rigidity, for torsion about X axis at elastic center, usually J*G, but might be ad hoc
    virtual double GetXtorsionRigidity() const = 0;

    /// 获取 bending rigidity, for bending about Y axis at elastic center, usually Iyy*E, but might be ad hoc
    virtual double GetYbendingRigidity() const = 0;

    /// 获取 bending rigidity, for bending about Z axis at elastic center, usually Izz*E, but might be ad hoc
    virtual double GetZbendingRigidity() const = 0;

    /// 设置 rotation of the Y Z section axes for which the YbendingRigidity and ZbendingRigidity are defined.
    virtual double GetSectionRotation() const = 0;

    /// 获取 Y position of the elastic center respect to centerline.
    virtual double GetCentroidY() const = 0;
    /// 获取 Z position of the elastic center respect to centerline.
    virtual double GetCentroidZ() const = 0;

    /// 获取 Y position of the shear center respect to centerline.
    virtual double GetShearCenterY() const = 0;
    /// 获取 Z position of the shear center respect to centerline.
    virtual double GetShearCenterZ() const = 0;

    // MASS INTERFACE

    /// Get mass per unit length, ex.SI units [kg/m]
    virtual double GetMassPerUnitLength() const = 0;

    /// 获取 Jxx component of the inertia per unit length (polar inertia) in the Y Z unrotated reference
    /// frame of the section at centerline. Note: it automatically follows Jxx=Jyy+Jzz for the polar theorem. Also,
    /// Jxx=density*Ixx if constant density.
    virtual double GetInertiaJxxPerUnitLength() const = 0;

    /// Compute the 6x6 sectional inertia matrix, as in  {x_momentum,w_momentum}=[Mm]{xvel,wvel}
    /// The matrix is computed in the material reference (i.e. it is the sectional mass matrix)
    virtual void ComputeInertiaMatrix(MotionMatrixNM<double, 6, 6>& M  ///< 6x6 sectional mass matrix values here
                                      ) = 0;

    /// Compute the 6x6 sectional inertia damping matrix [Ri] (gyroscopic matrix damping), as in linearization
    ///  dFi=[Mi]*d{xacc,wacc}+[Ri]*d{xvel,wvel}+[Ki]*d{pos,rot}
    /// The matrix is computed in the material reference, i.e. both linear and rotational coords assumed in the basis of the centerline reference.
    /// Default implementation: falls back to 数值 differentiation of ComputeInertialForce to compute Ri, 
    /// please override this if analytical formula of Ri is known!
    virtual void ComputeInertiaDampingMatrix(MotionMatrixNM<double, 6, 6>& Ri,  ///< 6x6 sectional inertial-damping (gyroscopic damping) matrix values here
        const MotionVector<>& mW    ///< current angular velocity of section, in material frame
    );

    /// Compute the 6x6 sectional inertia stiffness matrix [Ki^], as in linearization
    ///  dFi=[Mi]*d{xacc,wacc}+[Ri]*d{xvel,wvel}+[Ki]*d{pos,rot} 
    /// The matrix is computed in the material reference.
    /// NOTE the matrix already contains the 'geometric' stiffness, so it transforms to absolute transl/local rot just like [Mi] and [Ri]:
    ///  [Ki]_al =[R,0;0,I]*[Ki^]*[R',0;0,I']  , with [Ki^]=([Ki]+[0,f~';0,0])  for f=current force part of inertial forces.
    /// Default implementation: falls back to 数值 differentiation of ComputeInertialForce to compute Ki^, 
    /// please override this if analytical formula of Ki^ is known!
    virtual void ComputeInertiaStiffnessMatrix(MotionMatrixNM<double, 6, 6>& Ki, ///< 6x6 sectional inertial-stiffness matrix [Ki^] values here
        const MotionVector<>& mWvel,      ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,      ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc       ///< current acceleration of section, in material frame (not absolute!)
    );

    /// Compute the values of inertial force & torque depending on quadratic velocity terms,
    /// that is the gyroscopic torque (null for Euler beam as point-like mass section, might be nonzero if adding
    /// Rayleigh beam theory) and the centrifugal term (if any). All terms expressed in the material reference, ie. the
    /// reference in the centerline of the section.
    virtual void ComputeQuadraticTerms(MotionVector<>& mF,       ///< centrifugal term (if any) returned here
                                       MotionVector<>& mT,       ///< gyroscopic term returned here
                                       const MotionVector<>& mW  ///< current angular velocity of section, in material frame
                                       ) = 0;

    /// Compute the total inertial forces (per unit length). This default implementation falls back to  Fi = [Mi]*{xacc,wacc}+{mF,mT} 
    /// where [Mi] is given by ComputeInertiaMatrix() and {F_quad,T_quad} are given by ComputeQuadraticTerms(), i.e. gyro and centrif.terms. 
    /// Note: both force and torque are returned in the basis of the material frame (not the absolute frame!), 
    /// ex. to apply it to a Motion body, the force must be rotated to absolute basis.
    /// For faster implementations one can override this, ex. avoid doing the [Mi] matrix product.
    virtual void ComputeInertialForce(MotionVector<>& mFi,   ///< total inertial force returned here, in basis of material frame
        MotionVector<>& mTi,      ///< total inertial torque returned here, in basis of material frame
        const MotionVector<>& mWvel,  ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,  ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc   ///< current acceleration of section, in material frame (not absolute!)
    );

    /// The Euler beam model has no rotational inertia per each section, assuming mass is concentrated on
    /// the centerline. However this creates a singular mass matrix, that might end in problems when doing modal
    /// analysis etc. A solution is to force Jyy and Jzz inertials per unit lengths to be a percent of the mass per unit
    /// length. By default it is 1/500. Use this function to set such factor. You can also turn it to zero. Note that
    /// the effect becomes negligible anyway for finer meshing.
    void SetArtificialJyyJzzFactor(double mf) { JzzJyy_factor = mf; }
    double GetArtificialJyyJzzFactor() { return JzzJyy_factor; }

    // DAMPING INTERFACE

    /// 设置 "alpha" Rayleigh damping ratio,  
    /// the mass-proportional structural damping in: R = alpha*M + beta*K 
    virtual void SetBeamRaleyghDampingAlpha(double malpha) { this->rdamping_alpha = malpha; }
    double GetBeamRaleyghDampingAlpha() { return this->rdamping_alpha; }

    /// 设置 "beta" Rayleigh damping ratio,
    /// the stiffness-proportional structural damping in: R = alpha*M + beta*K 
    virtual void SetBeamRaleyghDampingBeta(double mbeta) { this->rdamping_beta = mbeta; }
    double GetBeamRaleyghDampingBeta() { return this->rdamping_beta; }

    /// Set both beta and alpha coefficients in Rayleigh damping model:  R = alpha*M + beta*K. 
    /// For backward compatibility, if one provides only the first parameter, this would be the "beta" 
    /// stiffness-proportional term, and the "alpha" mass proportional term would be left to default zero.
    virtual void SetBeamRaleyghDamping(double mbeta, double malpha = 0) { this->rdamping_beta = mbeta; this->rdamping_alpha = malpha; }


    // Optimization flags

    /// Flag that turns on/off the computation of the [Ri] 'gyroscopic' inertial damping matrix.
    /// If false, Ri=0. Can be used for cpu speedup, profiling, tests. Default: true.
    bool compute_inertia_damping_matrix = true;

    /// Flag that turns on/off the computation of the [Ki] inertial stiffness matrix.
    /// If false, Ki=0. Can be used for cpu speedup, profiling, tests. Default: true.
    bool compute_inertia_stiffness_matrix = true;

    /// Flag for computing the Ri and Ki matrices via 数值 differentiation even if
    /// an analytical expression is provided. Children calsses must take care of this. Default: false.
    bool compute_Ri_Ki_by_num_diff = false;


  protected:
    double rdamping_beta;
    double rdamping_alpha;
    double JzzJyy_factor;
};


class MotionApi MotionBeamSectionEulerSimple : public MotionBeamSectionEuler {
  public:
    double Area;
    double Iyy;
    double Izz;
    double J;
    double G;
    double E;
    double density;
    double Ks_y;
    double Ks_z;

    MotionBeamSectionEulerSimple()
        : E(0.01e9),     // default E stiffness: (almost rubber)
          density(1000)  // default density: water
    {
        SetGwithPoissonRatio(0.3);            // default G (low poisson ratio)
        SetAsRectangularSection(0.01, 0.01);  // defaults Area, Ixx, Iyy, Ks_y, Ks_z, J
    }

    virtual ~MotionBeamSectionEulerSimple() {}

    /// 设置 cross sectional area A of the beam (m^2)
    void SetArea(const double ma) { this->Area = ma; }
    double GetArea() const { return this->Area; }

    /// 设置 Iyy moment of inertia of the beam (for flexion about y axis)
    /// Note: some textbook calls this Iyy as Iz
    void SetIyy(double ma) { this->Iyy = ma; }
    double GetIyy() const { return this->Iyy; }

    /// 设置 Izz moment of inertia of the beam (for flexion about z axis)
    /// Note: some textbook calls this Izz as Iy
    void SetIzz(double ma) { this->Izz = ma; }
    double GetIzz() const { return this->Izz; }

    /// 设置 J torsion constant of the beam (for torsion about x axis)
    void SetJ(double ma) { this->J = ma; }
    double GetJ() const { return this->J; }

    /// 设置 Timoshenko shear coefficient Ks for y shear, usually about 0.8,
    /// (for elements that use this, ex. the Timoshenko beams, or Reddy's beams)
    void SetKsy(double ma) { this->Ks_y = ma; }
    double GetKsy() const { return this->Ks_y; }

    /// 设置 Timoshenko shear coefficient Ks for z shear, usually about 0.8,
    /// (for elements that use this, ex. the Timoshenko beams, or Reddy's beams)
    void SetKsz(double ma) { this->Ks_z = ma; }
    double GetKsz() const { return this->Ks_z; }

    /// Shortcut: set Area, Ixx, Iyy, Ksy, Ksz and J torsion constant
    /// at once, given the y and z widths of the beam assumed
    /// with rectangular shape.
    void SetAsRectangularSection(double width_y, double width_z) {
        this->Area = width_y * width_z;
        this->Izz = (1.0 / 12.0) * width_z * pow(width_y, 3);
        this->Iyy = (1.0 / 12.0) * width_y * pow(width_z, 3);

        // use Roark's formulas for torsion of rectangular sect:
        double t = MotionMin(width_y, width_z);
        double b = MotionMax(width_y, width_z);
        this->J = b * pow(t, 3) * ((1.0 / 3.0) - 0.210 * (t / b) * (1.0 - (1.0 / 12.0) * pow((t / b), 4)));

        // set Ks using Timoshenko-Gere formula for solid rect.shapes
        double poisson = this->E / (2.0 * this->G) - 1.0;
        this->Ks_y = 10.0 * (1.0 + poisson) / (12.0 + 11.0 * poisson);
        this->Ks_z = this->Ks_y;

        this->SetDrawThickness(width_y, width_z);
    }

    /// Shortcut: set Area, Ixx, Iyy, Ksy, Ksz and J torsion constant
    /// at once, given the diameter of the beam assumed
    /// with circular shape.
    void SetAsCircularSection(double diameter) {
        this->Area = MOTION_PI * pow((0.5 * diameter), 2);
        this->Izz = (MOTION_PI / 4.0) * pow((0.5 * diameter), 4);
        this->Iyy = Izz;

        // exact expression for circular beam J = Ixx ,
        // where for polar theorem Ixx = Izz+Iyy
        this->J = Izz + Iyy;

        // set Ks using Timoshenko-Gere formula for solid circular shape
        double poisson = this->E / (2.0 * this->G) - 1.0;
        this->Ks_y = 6.0 * (1.0 + poisson) / (7.0 + 6.0 * poisson);
        this->Ks_z = this->Ks_y;

        this->SetDrawCircularRadius(diameter / 2);
    }

    /// 设置 density of the beam (kg/m^3)
    void SetDensity(double md) { this->density = md; }
    double GetDensity() const { return this->density; }

    /// Set E, the Young elastic modulus (N/m^2)
    void SetYoungModulus(double mE) { this->E = mE; }
    double GetYoungModulus() const { return this->E; }

    /// Set G, the shear modulus, used for computing the torsion rigidity = J*G
    void SetGshearModulus(double mG) { this->G = mG; }
    double GetGshearModulus() const { return this->G; }

    /// Set G, the shear modulus, given current E and the specified Poisson ratio
    void SetGwithPoissonRatio(double mpoisson) { this->G = this->E / (2.0 * (1.0 + mpoisson)); }

    // INTERFACES

    /// 获取 axial rigidity, usually A*E, but might be ad hoc
    virtual double GetAxialRigidity() const override { return this->Area * this->E; }

    /// 获取 torsion rigidity, for torsion about X axis at elastic center, usually J*G, but might be ad hoc
    virtual double GetXtorsionRigidity() const override { return this->J * this->G; }

    /// 获取 bending rigidity, for bending about Y axis at elastic center, usually Iyy*E, but might be ad hoc
    virtual double GetYbendingRigidity() const override { return this->Iyy * this->E; }

    /// 获取 bending rigidity, for bending about Z axis at elastic center, usually Izz*E, but might be ad hoc
    virtual double GetZbendingRigidity() const override { return this->Izz * this->E; }

    /// 设置 rotation of the Y Z section axes for which the YbendingRigidity and ZbendingRigidity are defined.
    virtual double GetSectionRotation() const override { return 0; }

    /// 获取 Y position of the elastic center respect to centerline.
    virtual double GetCentroidY() const override { return 0; }
    /// 获取 Z position of the elastic center respect to centerline.
    virtual double GetCentroidZ() const override { return 0; }

    /// 获取 Y position of the shear center respect to centerline.
    virtual double GetShearCenterY() const override { return 0; }
    /// 获取 Z position of the shear center respect to centerline.
    virtual double GetShearCenterZ() const override { return 0; }

    /// Compute the 6x6 sectional inertia matrix, as in  {x_momentum,w_momentum}=[Mm]{xvel,wvel}
    virtual void ComputeInertiaMatrix(MotionMatrixNM<double, 6, 6>& M) override;

    /// Compute the 6x6 sectional inertia damping matrix [Ri] (gyroscopic matrix damping)
    virtual void ComputeInertiaDampingMatrix(MotionMatrixNM<double, 6, 6>& Ri,  ///< 6x6 sectional inertial-damping (gyroscopic damping) matrix values here
        const MotionVector<>& mW    ///< current angular velocity of section, in material frame
    ) override;

    /// Compute the 6x6 sectional inertia stiffness matrix [Ki^]
    virtual void ComputeInertiaStiffnessMatrix(MotionMatrixNM<double, 6, 6>& Ki, ///< 6x6 sectional inertial-stiffness matrix [Ki^] values here
        const MotionVector<>& mWvel,      ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,      ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc       ///< current acceleration of section, in material frame (not absolute!)
    ) override;

    /// Compute the centrifugal term and gyroscopic term
    virtual void ComputeQuadraticTerms(MotionVector<>& mF, MotionVector<>& mT, const MotionVector<>& mW) override;

    /// Get mass per unit length, ex.SI units [kg/m]
    virtual double GetMassPerUnitLength() const override { return this->Area * this->density; }

    /// 获取 Jxx component of the inertia per unit length (polar inertia) in the Y Z unrotated reference
    /// frame of the section at centerline. Note: it automatically follows Jxx=Jyy+Jzz for the polar theorem. Also,
    /// Jxx=density*Ixx if constant density.
    virtual double GetInertiaJxxPerUnitLength() const override { return (this->Iyy + this->Izz) * this->density; }
};

// for backward compatibility - note it WILL BE DEPRECATED
using MotionBeamSectionBasic = MotionBeamSectionEulerSimple;

class MotionApi MotionBeamSectionEulerAdvanced : public MotionBeamSectionEulerSimple {
  public:
    double alpha;  // Rotation of Izz Iyy respect to reference line x
    double Cy;     // Centroid (elastic center, tension center)
    double Cz;
    double Sy;  // Shear center
    double Sz;

    MotionBeamSectionEulerAdvanced() : alpha(0), Cy(0), Cz(0), Sy(0), Sz(0) {}

    virtual ~MotionBeamSectionEulerAdvanced() {}

    /// 设置 rotation in [rad], about elastic center, of the Y Z axes for which the
    /// Iyy and Izz are computed.
    void SetSectionRotation(double ma) { this->alpha = ma; }

    /// 设置 displacement of the centroid C (i.e. the elastic center,
    /// or tension center) with respect to the reference beam line.
    void SetCentroid(double my, double mz) {
        this->Cy = my;
        this->Cz = mz;
    }

    /// 设置 displacement of the shear center S with respect to the reference beam line.
    /// For shapes like rectangles, rotated rectangles, etc., it corresponds to the centroid C,
    /// but for "L" shaped or "U" shaped beams this is not always true, and the shear center
    /// accounts for torsion effects when a shear force is applied.
    void SetShearCenter(double my, double mz) {
        this->Sy = my;
        this->Sz = mz;
    }

    // INTERFACES

    virtual double GetSectionRotation() const override { return this->alpha; }

    virtual double GetCentroidY() const override { return this->Cy; }
    virtual double GetCentroidZ() const override { return this->Cz; }

    virtual double GetShearCenterY() const override { return this->Sy; }
    virtual double GetShearCenterZ() const override { return this->Sz; }
};

// for backward compatibility - note it WILL BE DEPRECATED
using MotionBeamSectionAdvanced = MotionBeamSectionEulerAdvanced;

class MotionApi MotionBeamSectionEulerAdvancedGeneric : public MotionBeamSectionEuler {
  protected:
    double Ax;     // axial rigidity
    double Txx;    // torsion rigidity
    double Byy;    // bending about yy rigidity
    double Bzz;    // bending about zz rigidity
    double alpha;  // section rotation about elastic center
    double Cy;     // Centroid (elastic center, tension center)
    double Cz;
    double Sy;  // Shear center
    double Sz;
    double mu;   // mass per unit length
    double Jxx;  // inertia per unit length
    double My;   // Mass center
    double Mz;

  public:
    MotionBeamSectionEulerAdvancedGeneric()
        : Ax(1), Txx(1), Byy(1), Bzz(1), alpha(0), Cy(0), Cz(0), Sy(0), Sz(0), mu(1000), Jxx(1), My(0), Mz(0) {}

    MotionBeamSectionEulerAdvancedGeneric(
        const double mAx,      ///< axial rigidity
        const double mTxx,     ///< torsion rigidity
        const double mByy,     ///< bending regidity about yy
        const double mBzz,     ///< bending rigidity about zz
        const double malpha,   ///< section rotation about elastic center [rad]
        const double mCy,      ///< elastic center y displacement respect to centerline
        const double mCz,      ///< elastic center z displacement respect to centerline
        const double mSy,      ///< shear center y displacement respect to centerline
        const double mSz,      ///< shear center z displacement respect to centerline
        const double mmu,      ///< mass per unit length
        const double mJxx,     ///< polar inertia Jxx per unit lenght, measured respect to centerline
        const double mMy = 0,  ///< mass center y displacement respect to centerline
        const double mMz = 0   ///< mass center z displacement respect to centerline
        )
        : Ax(mAx),
          Txx(mTxx),
          Byy(mByy),
          Bzz(mBzz),
          alpha(malpha),
          Cy(mCy),
          Cz(mCz),
          Sy(mSy),
          Sz(mSz),
          mu(mmu),
          Jxx(mJxx),
          My(mMy),
          Mz(mMz) {}

    virtual ~MotionBeamSectionEulerAdvancedGeneric() {}

    /// 设置 axial rigidity, usually A*E for uniform elasticity, but for nonuniform elasticity
    /// here you can put a value ad-hoc from a preprocessor
    virtual void SetAxialRigidity(const double mv) { Ax = mv; }

    /// 设置 torsion rigidity, for torsion about X axis, at elastic center,
    /// usually J*G for uniform elasticity, but for nonuniform elasticity
    /// here you can put a value ad-hoc from a preprocessor
    virtual void SetXtorsionRigidity(const double mv) { Txx = mv; }

    /// 设置 bending rigidity, for bending about Y axis, at elastic center,
    /// usually Iyy*E for uniform elasticity, but for nonuniform elasticity
    /// here you can put a value ad-hoc from a preprocessor
    virtual void SetYbendingRigidity(const double mv) { Byy = mv; }

    /// 设置 bending rigidity, for bending about Z axis, at elastic center,
    /// usually Izz*E for uniform elasticity, but for nonuniform elasticity
    /// here you can put a value ad-hoc from a preprocessor
    virtual void SetZbendingRigidity(const double mv) { Bzz = mv; }

    /// 设置 rotation in [rad], abour elastic center, of the Y Z axes for which the
    /// YbendingRigidity and ZbendingRigidity values are defined.
    virtual void SetSectionRotation(const double mv) { alpha = mv; }

    /// 设置 Y position of the elastic center respect to centerline.
    virtual void SetCentroidY(const double mv) { Cy = mv; }
    /// 设置 Z position of the elastic center respect to centerline.
    virtual void SetCentroidZ(const double mv) { Cz = mv; }

    /// 设置 Y position of the shear center respect to centerline.
    virtual void SetShearCenterY(const double mv) { Sy = mv; }
    /// 设置 Z position of the shear center respect to centerline.
    virtual void SetShearCenterZ(const double mv) { Sz = mv; }

    /// Set mass per unit length, ex.SI units [kg/m]
    /// For uniform density it would be A*density, but for nonuniform density
    /// here you can put a value ad-hoc from a preprocessor
    virtual void SetMassPerUnitLength(const double mv) { mu = mv; }

    /// 设置 Jxx component of the inertia per unit length (polar inertia), computed at centerline.
    /// For uniform density it would be Ixx*density or, by polar theorem, (Izz+Iyy)*density, but for
    /// nonuniform density here you can put a value ad-hoc from a preprocessor
    virtual void SetInertiaJxxPerUnitLength(const double mv) { Jxx = mv; }

    /// Set inertia moment per unit length Jxx_massref, as assumed computed in the "mass reference"
    /// frame, ie. centered at the center of mass. Call this after you set SetCenterOfMass() and SetMassPerUnitLength()
    virtual void SetInertiaJxxPerUnitLengthInMassReference(const double mv) {
        Jxx = mv + this->mu * this->Mz * this->Mz + this->mu * this->My * this->My;
    }

    /// Get inertia moment per unit length Jxx_massref, as assumed computed in the "mass reference"
    /// frame, ie. centered at the center of mass
    virtual double GetInertiaJxxPerUnitLengthInMassReference() {
        return this->Jxx - this->mu * this->Mz * this->Mz - this->mu * this->My * this->My;
    }

    /// "mass reference": set the displacement of the center of mass respect to
    /// the section centerline reference.
    void SetCenterOfMass(double my, double mz) {
        this->My = my;
        this->Mz = mz;
    }
    double GetCenterOfMassY() { return this->My; }
    double GetCenterOfMassZ() { return this->Mz; }

    // INTERFACES

    /// 获取 axial rigidity, usually A*E, but might be ad hoc
    virtual double GetAxialRigidity() const override { return this->Ax; }

    /// 获取 torsion rigidity, for torsion about X axis at elastic center, usually J*G, but might be ad hoc
    virtual double GetXtorsionRigidity() const override { return this->Txx; }

    /// 获取 bending rigidity, for bending about Y axis at elastic center, usually Iyy*E, but might be ad hoc
    virtual double GetYbendingRigidity() const override { return this->Byy; }

    /// 获取 bending rigidity, for bending about Z axis at elastic center, usually Izz*E, but might be ad hoc
    virtual double GetZbendingRigidity() const override { return this->Bzz; }

    /// 设置 rotation of the Y Z section axes for which the YbendingRigidity and ZbendingRigidity are defined.
    virtual double GetSectionRotation() const override { return this->alpha; }

    /// 获取 Y position of the elastic center respect to centerline.
    virtual double GetCentroidY() const override { return this->Cy; }
    /// 获取 Z position of the elastic center respect to centerline.
    virtual double GetCentroidZ() const override { return this->Cz; }

    /// 获取 Y position of the shear center respect to centerline.
    virtual double GetShearCenterY() const override { return this->Sy; }
    /// 获取 Z position of the shear center respect to centerline.
    virtual double GetShearCenterZ() const override { return this->Sz; }

    /// Compute the 6x6 sectional inertia matrix, as in  {x_momentum,w_momentum}=[Mm]{xvel,wvel}
    virtual void ComputeInertiaMatrix(MotionMatrixNM<double, 6, 6>& M) override;

    /// Compute the 6x6 sectional inertia damping matrix [Ri] (gyroscopic matrix damping)
    virtual void ComputeInertiaDampingMatrix(MotionMatrixNM<double, 6, 6>& Ri,  ///< 6x6 sectional inertial-damping (gyroscopic damping) matrix values here
        const MotionVector<>& mW    ///< current angular velocity of section, in material frame
    ) override;

    /// Compute the 6x6 sectional inertia stiffness matrix [Ki^]
    virtual void ComputeInertiaStiffnessMatrix(MotionMatrixNM<double, 6, 6>& Ki, ///< 6x6 sectional inertial-stiffness matrix [Ki^] values here
        const MotionVector<>& mWvel,      ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,      ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc       ///< current acceleration of section, in material frame (not absolute!)
    ) override;

    /// Compute the centrifugal term and gyroscopic term
    virtual void ComputeQuadraticTerms(MotionVector<>& mF, MotionVector<>& mT, const MotionVector<>& mW) override;

    /// Get mass per unit length, ex.SI units [kg/m]
    virtual double GetMassPerUnitLength() const override { return this->mu; }

    /// 获取 Jxx component of the inertia per unit length (polar inertia), at centerline.
    virtual double GetInertiaJxxPerUnitLength() const override { return this->Jxx; }
};

/// A simple specialization of MotionBeamSectionEuler if you just need the simplest model
/// for a rectangular centered beam, with uniform elasticity and uniform density.
/// This section automatically itializes at construction:
/// - elasticity  as rectangular section
/// - inertia     as rectangular section
/// - damping:    none   - you can set it later
class MotionApi MotionBeamSectionEulerEasyRectangular : public MotionBeamSectionEulerSimple {
  public:
    MotionBeamSectionEulerEasyRectangular(double width_y,  ///< width of section in y direction
                                      double width_z,  ///< width of section in z direction
                                      double E,        ///< Young modulus
                                      double G,        ///< Shear modulus (only needed for the torsion)
                                      double density   ///< volumetric density (ex. in SI units: [kg/m^3])
    );
};

/// A simple specialization of MotionBeamSectionEuler if you just need the simplest model
/// for a beam with circular centered section, with uniform elasticity and uniform density.
/// This section automatically itializes at construction:
/// - elasticity  as circular section
/// - inertia     as circular section
/// - damping:    none   - you can set it later
class MotionApi MotionBeamSectionEulerEasyCircular : public MotionBeamSectionEulerSimple {
  public:
    MotionBeamSectionEulerEasyCircular(double diameter,  ///< diameter of circular section
                                   double E,         ///< Young modulus
                                   double G,         ///< Shear modulus (only needed for the torsion)
                                   double density    ///< volumetric density (ex. in SI units: [kg/m^3])
    );
};

class MotionApi MotionBeamSectionRayleighSimple : public MotionBeamSectionEulerSimple {
public:

    MotionBeamSectionRayleighSimple() {}

    virtual ~MotionBeamSectionRayleighSimple() {}

    /// Compute the 6x6 sectional inertia matrix, as in  {x_momentum,w_momentum}=[Mm]{xvel,wvel}
    virtual void ComputeInertiaMatrix(MotionMatrixNM<double, 6, 6>& M) override;

    /// Compute the 6x6 sectional inertia damping matrix [Ri] (gyroscopic matrix damping)
    virtual void ComputeInertiaDampingMatrix(MotionMatrixNM<double, 6, 6>& Ri,  ///< 6x6 sectional inertial-damping (gyroscopic damping) matrix values here
        const MotionVector<>& mW    ///< current angular velocity of section, in material frame
    ) override;

    /// Compute the 6x6 sectional inertia stiffness matrix [Ki^]
    virtual void ComputeInertiaStiffnessMatrix(MotionMatrixNM<double, 6, 6>& Ki, ///< 6x6 sectional inertial-stiffness matrix [Ki^] values here
        const MotionVector<>& mWvel,      ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,      ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc       ///< current acceleration of section, in material frame (not absolute!)
    ) override;

    /// Compute the centrifugal term and gyroscopic term
    virtual void ComputeQuadraticTerms(MotionVector<>& mF, MotionVector<>& mT, const MotionVector<>& mW) override;
};


/// This works exactly as MotionBeamSectionEulerEasyRectangular, 
/// but adds the effect of Jyy Jzz rotational sectional inertias.
class MotionApi MotionBeamSectionRayleighEasyRectangular : public MotionBeamSectionRayleighSimple {
  public:
      MotionBeamSectionRayleighEasyRectangular(double width_y,  ///< width of section in y direction
          double width_z,  ///< width of section in z direction
          double E,        ///< Young modulus
          double G,        ///< Shear modulus (only needed for the torsion)
          double density   ///< volumetric density (ex. in SI units: [kg/m^3])
      );
};

/// This works exactly as MotionBeamSectionEulerEasyCircular, 
/// but adds the effect of Jyy Jzz rotational sectional inertias.
class MotionApi MotionBeamSectionRayleighEasyCircular : public MotionBeamSectionRayleighSimple {
  public:
      MotionBeamSectionRayleighEasyCircular(double diameter,  ///< diameter of circular section
          double E,         ///< Young modulus
          double G,         ///< Shear modulus (only needed for the torsion)
          double density    ///< volumetric density (ex. in SI units: [kg/m^3])
      );
};


/// This works exactly as MotionBeamSectionEulerAdvancedGeneric, 
/// but adds the effect of Jyy Jzz rotational sectional inertias.
/// The Jxx inertia of the Euler base class is automatically computed from Jyy Jzz by the polar theorem.
class MotionApi MotionBeamSectionRayleighAdvancedGeneric : public MotionBeamSectionEulerAdvancedGeneric {
  protected:
      double Jzz; // sectional inertia per unit length, in centerline reference, measured along centerline main axes
      double Jyy; // sectional inertia per unit length, in centerline reference, measured along centerline main axes
      double Jyz; // sectional inertia per unit length, in centerline reference, measured along centerline main axes
  public:
    MotionBeamSectionRayleighAdvancedGeneric()
        : Jzz(0.5), Jyy(0.5), Jyz(0) {}

    MotionBeamSectionRayleighAdvancedGeneric(
        const double mAx,      ///< axial rigidity
        const double mTxx,     ///< torsion rigidity
        const double mByy,     ///< bending regidity about yy
        const double mBzz,     ///< bending rigidity about zz
        const double malpha,   ///< section rotation about elastic center [rad]
        const double mCy,      ///< elastic center y displacement respect to centerline
        const double mCz,      ///< elastic center z displacement respect to centerline
        const double mSy,      ///< shear center y displacement respect to centerline
        const double mSz,      ///< shear center z displacement respect to centerline
        const double mmu,      ///< mass per unit length
        const double mJyy,     ///< inertia Jyy per unit lenght, in centerline reference, measured along centerline main axes
        const double mJzz,     ///< inertia Jzz per unit lenght, in centerline reference, measured along centerline main axes
        const double mJyz,     ///< inertia Jyz per unit lenght, in centerline reference, measured along centerline main axes
        const double mMy = 0,  ///< mass center y displacement respect to centerline
        const double mMz = 0   ///< mass center z displacement respect to centerline
        )
        : MotionBeamSectionEulerAdvancedGeneric(mAx,
                                            mTxx,
                                            mByy,
                                            mBzz,
                                            malpha,
                                            mCy,
                                            mCz,
                                            mSy,
                                            mSz,
                                            mmu,
                                            (mJyy + mJzz),
                                            mMy,
                                            mMz),
          Jzz(mJzz),
          Jyy(mJyy),
          Jyz(mJyz) {}

    virtual ~MotionBeamSectionRayleighAdvancedGeneric() {}


    /// 设置 Jyy Jzz Jyz components of the sectional inertia per unit length, 
    /// in centerline reference, measured along centerline main axes.
    /// These are defined as: 
    /// \f$ J_{yy} =  \int_\Omega \rho z^2 d\Omega \f$, also Jyy = Mm(4,4) 
    /// \f$ J_{zz} =  \int_\Omega \rho y^2 d\Omega \f$, also Jzz = Mm(5,5) 
    /// \f$ J_{yz} =  \int_\Omega \rho y z  d\Omega \f$, also Jyz = -Mm(4,5) = -Mm(5,4)
    /// It is not needed to enter also Jxx because Jxx=(Jzz+Jyy) by the polar theorem.
    virtual void SetInertiasPerUnitLength(const double mJyy, const double mJzz, const double mJyz);


    /// Set inertia moments, per unit length, as assumed computed in the Ym Zm "mass reference"
    /// frame, ie. centered at the center of mass and rotated by phi angle to match the main axes of inertia:
    /// \f$ Jm_{yy} =  \int_\Omega \rho z_{m}^2 d\Omega \f$, 
    /// \f$ Jm_{zz} =  \int_\Omega \rho y_{m}^2 d\Omega \f$.
    /// Assuming the center of mass is already set.
    virtual void SetMainInertiasInMassReference(double Jmyy, double Jmzz, double phi);

    /// Get inertia moments, per unit length, as assumed computed in the Ym Zm "mass reference" frame, and the rotation phi of that frame,
    /// ie. inertias centered at the center of mass and rotated by phi angle to match the main axes of inertia:
    /// \f$ Jm_{yy} =  \int_\Omega \rho z_{m}^2 d\Omega \f$, 
    /// \f$ Jm_{zz} =  \int_\Omega \rho y_{m}^2 d\Omega \f$.
    /// Assuming the center of mass is already set.
    virtual void GetMainInertiasInMassReference(double& Jmyy, double& Jmzz, double& phi);



    // INTERFACES

    /// Compute the 6x6 sectional inertia matrix, as in  {x_momentum,w_momentum}=[Mm]{xvel,wvel}
    virtual void ComputeInertiaMatrix(MotionMatrixNM<double, 6, 6>& M) override;

    /// Compute the 6x6 sectional inertia damping matrix [Ri] (gyroscopic matrix damping)
    virtual void ComputeInertiaDampingMatrix(MotionMatrixNM<double, 6, 6>& Ri,  ///< 6x6 sectional inertial-damping (gyroscopic damping) matrix values here
        const MotionVector<>& mW    ///< current angular velocity of section, in material frame
    ) override;

    /// Compute the 6x6 sectional inertia stiffness matrix [Ki^]
    virtual void ComputeInertiaStiffnessMatrix(MotionMatrixNM<double, 6, 6>& Ki, ///< 6x6 sectional inertial-stiffness matrix [Ki^] values here
        const MotionVector<>& mWvel,      ///< current angular velocity of section, in material frame
        const MotionVector<>& mWacc,      ///< current angular acceleration of section, in material frame
        const MotionVector<>& mXacc       ///< current acceleration of section, in material frame (not absolute!)
    ) override;

    /// Compute the centrifugal term and gyroscopic term
    virtual void ComputeQuadraticTerms(MotionVector<>& mF, MotionVector<>& mT, const MotionVector<>& mW) override;
};




/// @} fea_utils

}  // end namespace fea
}  // end namespace motion

#endif
