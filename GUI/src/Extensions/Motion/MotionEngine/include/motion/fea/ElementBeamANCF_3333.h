#ifndef MOTION_ELEMENTBEAMANCF3333_H
#define MOTION_ELEMENTBEAMANCF3333_H

#include <vector>

#include "motion/fea/MaterialBeamANCF.h"

#include "motion/fea/ElementANCF.h"
#include "motion/fea/ElementBeam.h"
#include "motion/fea/NodeFEAxyzDD.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// ANCF 梁单元 with three nodes.  The coordinates at each node are the position vector
/// and the 2 position vector gradients in the cross-section.
///
/// The node numbering, as follows:
/// <pre>
///               v
///               ^
///               |
/// A o-----+-----o-----+-----o B -> u
///              /C
///             w
/// </pre>
/// where C is the third and central node.

class MotionApi MotionElementBeamANCF_3333 : public MotionElementANCF,
                                     public MotionElementBeam,
                                     public MotionLoadableU,
                                     public MotionLoadableUVW {
  public:
    // Using fewer than 2 Gauss quadrature points along the beam axis (NP) or through each cross section direction (NT)
    // will likely result in 数值 issues with the element.
    static const int NP = 3;                 ///< number of Gauss quadrature along beam axis
    static const int NT = 2;                 ///< number of quadrature points through cross section
    static const int NIP_D0 = NP * NT * NT;  ///< number of Gauss quadrature points excluding the Poisson effect for the
                                             ///< Enhanced Continuum Mechanics method
    static const int NIP_Dv =
        NP;  ///< number of Gauss quadrature points including the Poisson effect for reduced 积分 along the
             ///< beam axis for the Enhanced Continuum Mechanics method (Full Gauss quadrature points along the beam
             ///< axis (xi direction) and 1 point Gauss quadrature in the eta and zeta directions)
    static const int NIP =
        NIP_D0 + NIP_Dv;       ///< total number of 积分 points for the Enhanced Continuum Mechanics method
    static const int NSF = 9;  ///< number of shape functions

    using VectorN = MotionVectorN<double, NSF>;
    using Vector3N = MotionVectorN<double, 3 * NSF>;
    using VectorNIP_D0 = MotionVectorN<double, NIP_D0>;
    using VectorNIP_Dv = MotionVectorN<double, NIP_Dv>;
    using Matrix3xN = MotionMatrixNM<double, 3, NSF>;
    using MatrixNx3 = MotionMatrixNM<double, NSF, 3>;
    using MatrixNx3c = MotionMatrixNM_col<double, NSF, 3>;
    using MatrixNx6 = MotionMatrixNM<double, NSF, 6>;
    using MatrixNxN = MotionMatrixNM<double, NSF, NSF>;

    /// Internal force calculation method
    enum class IntFrcMethod {
        ContInt,  ///< "Continuous Integration" style method - Typically fastest for this element
        PreInt    ///< "Pre-Integration" style method
    };

    MotionElementBeamANCF_3333();
    ~MotionElementBeamANCF_3333() {}

    /// 获取 number of nodes used by this element.
    virtual int GetNnodes() override { return 3; }

    /// 获取 number of coordinates in the field used by the referenced nodes.
    virtual int GetNdofs() override { return 3 * 9; }

    /// 获取 number of active coordinates in the field used by the referenced nodes.
    virtual int GetNdofs_active() override { return m_element_dof; }

    /// 获取 number of coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs(int n) override { return m_nodes[n]->GetNdofX(); }

    /// 获取 number of active coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs_active(int n) override { return m_nodes[n]->GetNdofX_active(); }

    /// Specify the nodes of this element.
    void SetNodes(std::shared_ptr<MotionNodeFEAxyzDD> nodeA,
                  std::shared_ptr<MotionNodeFEAxyzDD> nodeB,
                  std::shared_ptr<MotionNodeFEAxyzDD> nodeC);

    /// Specify the element dimensions.
    void SetDimensions(double lenX, double thicknessY, double thicknessZ);

    /// Specify the element material.
    void SetMaterial(std::shared_ptr<MotionMaterialBeamANCF> beam_mat);

    /// 返回 material.
    std::shared_ptr<MotionMaterialBeamANCF> GetMaterial() const { return m_material; }

    /// Access the n-th node of this element.
    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return m_nodes[n]; }

    /// 获取一个 handle to the first node of this element.
    std::shared_ptr<MotionNodeFEAxyzDD> GetNodeA() const { return m_nodes[0]; }

    /// 获取一个 handle to the second node of this element.
    std::shared_ptr<MotionNodeFEAxyzDD> GetNodeB() const { return m_nodes[1]; }

    /// 获取一个 handle to the third (middle) node of this element.
    std::shared_ptr<MotionNodeFEAxyzDD> GetNodeC() const { return m_nodes[2]; }

    /// 设置 structural damping.
    void SetAlphaDamp(double a);

    /// 获取 element length in the xi direction (when there is no deformation of the element)
    double GetLengthX() const { return m_lenX; }

    /// Get the total thickness of the 梁单元 in the eta direction (when there is no deformation of the element)
    double GetThicknessY() { return m_thicknessY; }

    /// Get the total thickness of the 梁单元 in the zeta direction (when there is no deformation of the element)
    double GetThicknessZ() { return m_thicknessZ; }

    /// 设置 calculation method to use for the generalized internal force and its Jacobian calculations.  This should
    /// be set prior to the start of the simulation since can be a significant amount of pre-calculation overhead
    /// required.
    void SetIntFrcCalcMethod(IntFrcMethod method);

    /// 返回 type of calculation method currently set for the generalized internal force and its Jacobian
    /// calculations.
    IntFrcMethod GetIntFrcCalcMethod() { return m_method; }

    /// 获取 Green-Lagrange strain tensor at the normalized element coordinates (xi, eta, zeta) at the current state
    /// of the element.  Normalized element coordinates span from -1 to 1.
    MotionMatrix33<> GetGreenLagrangeStrain(const double xi, const double eta, const double zeta);

    /// 获取 2nd Piola-Kirchoff stress tensor at the normalized element coordinates (xi, eta, zeta) at the current
    /// state of the element.  Normalized element coordinates span from -1 to 1.
    MotionMatrix33<> GetPK2Stress(const double xi, const double eta, const double zeta);

    /// 获取 von Mises stress value at the normalized element coordinates (xi, eta, zeta) at the current state
    /// of the element.  Normalized element coordinates span from -1 to 1.
    double GetVonMissesStress(const double xi, const double eta, const double zeta);

  public:
    // Interface to MotionElementBase base class
    // -------------------------------------

    /// Fill the D vector (column matrix) with the current field values at the nodes of the element, with proper
    /// ordering. If the D vector has not the size of this->GetNdofs(), it will be resized.
    ///  {Pos_a Dv_a Dw_a  Pos_b Dv_b Dw_b  Pos_c Dv_c Dw_c}
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    /// Update the state of this element.
    virtual void Update() override;

    /// Set M equal to the global mass matrix.
    virtual void ComputeMmatrixGlobal(MotionMatrixRef M) override;

    /// Add contribution of element inertia to total nodal masses
    virtual void ComputeNodalMass() override;

    /// Compute the generalized internal force vector for the current nodal coordinates as set the value in the Fi
    /// vector.
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

    /// Set H as a linear combination of M, K, and R.
    ///   H = Mfactor * [M] + Kfactor * [K] + Rfactor * [R],
    /// where [M] is the mass matrix, [K] is the stiffness matrix, and [R] is the damping matrix.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Compute the generalized force vector due to gravity using the efficient ANCF specific method
    virtual void ComputeGravityForces(MotionVectorDynamic<>& Fg, const MotionVector<>& G_acc) override;

    // Interface to MotionElementBeam base class (and similar methods)
    // --------------------------------------

    // Dummy method definition - Does not translate to an ANCF continuum mechanics based 梁单元
    virtual void EvaluateSectionStrain(const double, motion::MotionVector<double>&) override {}

    // Dummy method definition - Does not translate to an ANCF continuum mechanics based 梁单元
    virtual void EvaluateSectionForceTorque(const double,
                                            motion::MotionVector<double>&,
                                            motion::MotionVector<double>&) override {}

    /// 获取 xyz displacement of a point on the beam line,
    /// and the rotation RxRyRz of section plane, at abscissa '(xi,0,0)'.
    /// xi = -1 at node A and xi = 1 at node B
    virtual void EvaluateSectionDisplacement(const double xi, MotionVector<>& u_displ, MotionVector<>& u_rotaz) override {}

    /// 获取 absolute xyz position of a point on the beam line,
    /// and the absolute rotation of section plane, at abscissa '(xi,0,0)'.
    /// xi = -1 at node A and xi = 1 at node B
    virtual void EvaluateSectionFrame(const double xi, MotionVector<>& point, MotionQuaternion<>& rot) override;

    /// 获取 absolute xyz position of a point on the beam line specified in normalized coordinates
    /// xi = -1 at node A and xi = 1 at node B
    void EvaluateSectionPoint(const double xi, MotionVector<>& point);

    /// 获取 absolute xyz velocity of a point on the beam line specified in normalized coordinates
    /// xi = -1 at node A and xi = 1 at node B
    void EvaluateSectionVel(const double xi, MotionVector<>& Result);

    // Functions for MotionLoadable interface
    // ----------------------------------

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return 3 * 9; }

    /// 获取 number of DOFs affected by this element (velocity part).
    virtual int LoadableGet_ndof_w() override { return 3 * 9; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (velocity part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, = 1 for a thermal problem, etc.
    virtual int Get_field_ncoords() override { return 9; }

    /// Tell the number of DOFs blocks (ex. =1 for a body, =4 for a tetrahedron, etc.)
    virtual int GetSubBlocks() override { return 3; }

    /// 获取 offset of the i-th sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return m_nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the i-th sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 9; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !m_nodes[nblock]->IsFixed(); }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at xi coordinate of the beam line, each ranging in -1..+1
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    /// For this ANCF element, only the first 6 entries in F are used in the calculation.  The first three entries is
    /// the applied force in global coordinates and the second 3 entries is the applied moment in global space.
    virtual void ComputeNF(const double xi,             ///< parametric coordinate along the beam axis
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate
                           ) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at xi,eta,zeta coordinates of the volume, each ranging in -1..+1
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    /// For this ANCF element, only the first 6 entries in F are used in the calculation.  The first three entries is
    /// the applied force in global coordinates and the second 3 entries is the applied moment in global space.
    virtual void ComputeNF(const double xi,             ///< parametric coordinate in volume
                           const double eta,            ///< parametric coordinate in volume
                           const double zeta,           ///< parametric coordinate in volume
                           MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is = n.field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// This is needed so that it can be accessed by MotionLoaderVolumeGravity.
    /// Density is the average mass per unit volume in the reference state of the element.
    virtual double GetDensity() override;

    /// 获取 tangent to the beam axis at the parametric coordinate xi.
    /// xi = -1 at node A and xi = 1 at node B
    MotionVector<> ComputeTangent(const double xi);

  private:
    /// Initial setup. This is used to precompute matrices that do not change during the simulation, such as the local
    /// stiffness of each element (if any), the mass, etc.
    virtual void SetupInitial(MotionSystem* system) override;

    // Internal computations
    // ---------------------

    /// Compute the mass matrix & generalized gravity force of the element.
    /// Note: in this implementation, a constant density material is assumed
    void ComputeMassMatrixAndGravityForce();

    /// Precalculate constant matrices and scalars for the internal force calculations.  This selects and calls the
    /// method for the style of internal force calculations that is currently selected.
    void PrecomputeInternalForceMatricesWeights();

    /// Precalculate constant matrices and scalars for the "Continuous Integration" style method
    void PrecomputeInternalForceMatricesWeightsContInt();

    /// Precalculate constant matrices and scalars for the "Pre-Integration" style method
    void PrecomputeInternalForceMatricesWeightsPreInt();

    /// Calculate the generalized internal force for the element at the current nodal coordinates and time derivatives
    /// of the nodal coordinates using the "Continuous Integration" style method assuming damping is included
    void ComputeInternalForcesContIntDamping(MotionVectorDynamic<>& Fi);

    /// Calculate the generalized internal force for the element at the current nodal coordinates and time derivatives
    /// of the nodal coordinates using the "Continuous Integration" style method assuming no damping
    void ComputeInternalForcesContIntNoDamping(MotionVectorDynamic<>& Fi);

    /// Calculate the generalized internal force for the element at the current nodal coordinates and time derivatives
    /// of the nodal coordinates using the "Pre-Integration" style method assuming damping (works well for the case of
    /// no damping as well)
    void ComputeInternalForcesContIntPreInt(MotionVectorDynamic<>& Fi);

    /// Calculate the calculate the Jacobian of the internal force integrand using the "Continuous Integration" style
    /// method assuming damping is included This function calculates a linear combination of the stiffness (K) and
    /// damping (R) matrices,
    ///     J = Kfactor * K + Rfactor * R + Mfactor * M
    /// for given coefficients Kfactor, Rfactor, and Mfactor.
    /// This Jacobian includes the global mass matrix M with the global stiffness and damping matrix in H.
    void ComputeInternalJacobianContIntDamping(MotionMatrixRef& H, double Kfactor, double Rfactor, double Mfactor);

    /// Calculate the calculate the Jacobian of the internal force integrand using the "Continuous Integration" style
    /// method assuming damping is not included This function calculates just the stiffness (K) matrix,
    ///     J = Kfactor * K + Mfactor * M
    /// for given coefficients Kfactor and Mfactor.
    /// This Jacobian includes the global mass matrix M with the global stiffness in H.
    void ComputeInternalJacobianContIntNoDamping(MotionMatrixRef& H, double Kfactor, double Mfactor);

    /// Calculate the calculate the Jacobian of the internal force integrand using the "Pre-Integration" style method
    /// assuming damping is included This function calculates a linear combination of the stiffness (K) and damping (R)
    /// matrices,
    ///     J = Kfactor * K + Rfactor * R + Mfactor * M
    /// for given coefficients Kfactor, Rfactor, and Mfactor.
    /// This Jacobian includes the global mass matrix M with the global stiffness and damping matrix in H.
    void ComputeInternalJacobianPreInt(MotionMatrixRef& H, double Kfactor, double Rfactor, double Mfactor);

    /// Calculate the current 3Nx1 vector of nodal coordinates.
    void CalcCoordVector(Vector3N& e);

    /// Calculate the current 3xN matrix of nodal coordinates.
    void CalcCoordMatrix(Matrix3xN& ebar);

    /// Calculate the current 3Nx1 vector of nodal coordinate time derivatives.
    void CalcCoordDerivVector(Vector3N& edot);

    /// Calculate the current 3xN matrix of nodal coordinate time derivatives.
    void CalcCoordDerivMatrix(Matrix3xN& ebardot);

    /// Calculate the current Nx6 matrix of the transpose of the nodal coordinates and nodal coordinate time
    /// derivatives.
    void CalcCombinedCoordMatrix(MatrixNx6& ebar_ebardot);

    /// Calculate the Nx1 Compact Vector of the Normalized Shape Functions (just the unique values)
    void Calc_Sxi_compact(VectorN& Sxi_compact, double xi, double eta, double zeta);

    /// Calculate the Nx1 Compact Vector of the Derivative of the Normalized Shape Functions with respect to xi
    void Calc_Sxi_xi_compact(VectorN& Sxi_xi_compact, double xi, double eta, double zeta);

    /// Calculate the Nx1 Compact Vector of the Derivative of the Normalized Shape Functions with respect to eta
    void Calc_Sxi_eta_compact(VectorN& Sxi_eta_compact, double xi, double eta, double zeta);

    /// Calculate the Nx1 Compact Vector of the Derivative of the Normalized Shape Functions with respect to zeta
    void Calc_Sxi_zeta_compact(VectorN& Sxi_zeta_compact, double xi, double eta, double zeta);

    /// Calculate the Nx3 Compact Matrix of the Derivatives of the Normalized Shape Functions with respect to xi, eta,
    /// and then zeta
    void Calc_Sxi_D(MatrixNx3c& Sxi_D, double xi, double eta, double zeta);

    /// Calculate the element Jacobian of the reference configuration with respect to the normalized configuration
    void Calc_J_0xi(MotionMatrix33<double>& J_0xi, double xi, double eta, double zeta);

    /// Calculate the determinate of the element Jacobian of the reference configuration with respect to the normalized
    /// configuration
    double Calc_det_J_0xi(double xi, double eta, double zeta);

    /// Access a statically-allocated set of tables, from 0 to a 10th order, with precomputed tables.
    static MotionQuadratureTables* GetStaticGQTables();

    IntFrcMethod m_method;                                 ///< internal force and Jacobian calculation method
    std::shared_ptr<MotionMaterialBeamANCF> m_material;        ///< material model
    std::vector<std::shared_ptr<MotionNodeFEAxyzDD>> m_nodes;  ///< element nodes

    double m_lenX;             ///< total element length along X
    double m_thicknessY;       ///< total element length along Y
    double m_thicknessZ;       ///< total element length along Z
    double m_Alpha;            ///< structural damping
    bool m_damping_enabled;    ///< Flag to run internal force damping calculations
    VectorN m_GravForceScale;  ///< Gravity scaling matrix used to get the generalized force due to gravity
    Matrix3xN m_ebar0;         ///< Element Position Coordinate Vector for the Reference Configuration
    MotionVectorN<double, (NSF * (NSF + 1)) / 2>
        m_MassMatrix;        /// Mass Matrix in extra compact form (Upper Triangular Part only)
    MotionMatrixDynamic<> m_SD;  ///< Precomputed corrected normalized shape function derivative matrices ordered by columns
                             ///< instead of by Gauss quadrature points used for the "Continuous Integration" style
                             ///< method for both the section of the Enhanced Continuum Mechanics method that includes
                             ///< the Poisson effect followed separately by the section that does not
    MotionMatrixDynamic_col<> m_kGQ_D0;  ///< Precomputed Gauss-Quadrature Weight & Element Jacobian scale factors used
                                     ///< for the "Continuous Integration" style method for excluding the Poisson
                                     ///< effect in the Enhanced Continuum Mechanics method
    MotionMatrixDynamic_col<>
        m_kGQ_Dv;  ///< Precomputed Gauss-Quadrature Weight & Element Jacobian scale factors used for the "Continuous
                   ///< Integration" style method for including the Poisson effect.  Selective reduced 积分 is
                   ///< used for capturing the Poisson effect with the Enhanced Continuum Mechanics method with only one
                   ///< point Gauss quadrature for the directions in the beam cross section and the full Gauss
                   ///< quadrature points only along the beam axis
    MotionMatrixDynamic_col<> m_O1;         ///< Precomputed Matrix combined with the nodal coordinates used for the
                                        ///< "Pre-Integration" style method internal force calculation
    MotionMatrixDynamic_col<> m_O2;         ///< Precomputed Matrix combined with the nodal coordinates used for the
                                        ///< "Pre-Integration" style method Jacobian calculation
    MotionMatrixDynamic_col<> m_K3Compact;  ///< Precomputed Matrix combined with the nodal coordinates used for the
                                        ///< "Pre-Integration" style method internal force calculation
    MotionMatrixDynamic_col<>
        m_K13Compact;  ///< Saved results from the generalized internal force calculation that are reused for the
                       ///< Jacobian calculations for the "Pre-Integration" style method

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
