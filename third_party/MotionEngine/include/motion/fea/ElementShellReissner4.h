#ifndef MOTION_ELEMENTSHELLEANS4_H
#define MOTION_ELEMENTSHELLEANS4_H

#include <vector>
#include <array>

#include "motion/fea/ElementShell.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/fea/MaterialShellReissner.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Laminated thick shell with geometrically exact kinematics, with 4 nodes.
/// It generalizes the Reissner thick shell theory (in fact each layer requires 
/// a MotionMaterialShellReissner) by using the Chroscielewski 6-dof field shell theory
/// as discussed in:
///
/// Wojciech Witkowski, "4-Node combined 壳单元 with semi-EAS-ANS strain interpolations 
/// in 6-parameter shell theories with drilling degrees of freedom", Comp.Mech 2009.
/// 
/// This specific implementation is based on the paper:
///
/// Marco Morandini, Pierangelo Masarati, "Implementation and validation of 
/// a 4-node shell 有限元", IDETC/CIE 2014.
///
/// The node numbering is in ccw fashion as in the following scheme:
/// <pre>
///         v
///         ^
///         |
/// D o-----+-----o C
///   |     |     |
/// --+-----+-----+----> u
///   |     |     |
/// A o-----+-----o B
/// </pre>
class MotionApi MotionElementShellReissner4 : public MotionElementShell, public MotionLoadableUV, public MotionLoadableUVW {
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 4>;

    MotionElementShellReissner4();
    ~MotionElementShellReissner4();

    /// Definition of a layer
    class Layer {
      public:
        /// 返回 layer thickness.
        double Get_thickness() const { return m_thickness; }

        /// 返回 fiber angle.
        double Get_theta() const { return m_theta; }

        /// 返回 layer material.
        std::shared_ptr<MotionMaterialShellReissner> GetMaterial() const { return m_material; }

      private:
        /// Private constructor (a layer can be created only by adding it to an element)
        Layer(MotionElementShellReissner4* element,                  ///< containing element
              double thickness,                                  ///< layer thickness
              double theta,                                      ///< fiber angle
              std::shared_ptr<MotionMaterialShellReissner> material  ///< layer material
              );

        /// Initial setup for this layer
        void SetupInitial();

        MotionElementShellReissner4* m_element;                   ///< containing 壳单元
        std::shared_ptr<MotionMaterialShellReissner> m_material;  ///< layer material
        double m_thickness;                                   ///< layer thickness
        double m_theta;                                       ///< fiber angle

        friend class MotionElementShellReissner4;
        friend class MyForce;
        friend class MyJacobian;
    };

    /// 获取 number of nodes used by this element.
    virtual int GetNnodes() override { return 4; }

    /// 获取 number of coordinates in the field used by the referenced nodes.
    virtual int GetNdofs() override { return 4 * 6; }

    /// 获取 number of coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs(int n) override { return 6; }

    /// Specify the nodes of this element.
    /// The node numbering is in ccw fashion as in the following scheme:
    ///         v
    ///         ^
    /// D o-----+-----o C
    ///   |     |     |
    /// --+-----+-----+-> u
    ///   |     |     |
    /// A o-----+-----o B
    ///
    void SetNodes(std::shared_ptr<MotionNodeFEAxyzrot> nodeA,
                  std::shared_ptr<MotionNodeFEAxyzrot> nodeB,
                  std::shared_ptr<MotionNodeFEAxyzrot> nodeC,
                  std::shared_ptr<MotionNodeFEAxyzrot> nodeD);

    /// Access the n-th node of this element.
    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return m_nodes[n]; }

    /// 获取一个 handle to the first node of this element.
    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeA() const { return m_nodes[0]; }

    /// 获取一个 handle to the second node of this element.
    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeB() const { return m_nodes[1]; }

    /// 获取一个 handle to the third node of this element.
    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeC() const { return m_nodes[2]; }

    /// 获取一个 handle to the fourth node of this element.
    std::shared_ptr<MotionNodeFEAxyzrot> GetNodeD() const { return m_nodes[3]; }

    /// 设置 neutral rotations of nodes A,B,C,D, at once,
    /// assuming the current element position is for zero strain.
    void SetAsNeutral();

    /// Add a layer.
    /// By default, when adding more than one layer, the reference z level of the
    /// 壳单元 is centered along the total thickness.
    void AddLayer(double thickness,                                  ///< layer thickness
                  double theta,                                      ///< fiber angle (radians)
                  std::shared_ptr<MotionMaterialShellReissner> material  ///< layer material
                  );

    /// Impose the reference z level of 壳单元 as centered along the total thickness.
    /// This is the default behavior each time you call AddLayer();
    /// Note! Use after you added all layers.
    void SetLayerZreferenceCentered();

    /// Impose the reference z level of 壳单元 respect to the lower face of bottom layer
    /// Note! Use after you added all layers.
    void SetLayerZreference(double z_from_bottom);

    /// 获取 number of layers.
    size_t GetNumLayers() const { return m_layers.size(); }

    /// 获取一个 handle to the specified layer.
    const Layer& GetLayer(size_t i) const { return m_layers[i]; }

    /// 设置 structural damping: this is the Rayleigh "alpha"
	/// ***OBSOLETE*** create a MotionDampingReissnerRayleigh object and add to layer material to have the same effect
    ///void SetAlphaDamp(double a) { m_Alpha = a; } 

    /// 获取 element length in the X direction.
    double GetLengthX() const { return m_lenX; }
    /// 获取 element length in the Y direction.
    double GetLengthY() const { return m_lenY; }
    /// Get the total thickness of the 壳单元 (might be sum of multiple layer thicknesses)
    double GetThickness() { return tot_thickness; }

    MotionQuaternion<> GetAvgRot() { return T_overline.Get_A_quaternion(); }

    // Shape functions
    // ---------------

    /// Fills the N shape function matrix.
    void ShapeFunctions(ShapeVector& N, double x, double y);

    /// Fills the Nx shape function derivative matrix with respect to X.
    void ShapeFunctionsDerivativeX(ShapeVector& Nx, double x, double y);

    /// Fills the Ny shape function derivative matrix with respect to Y.
    void ShapeFunctionsDerivativeY(ShapeVector& Ny, double x, double y);

    MotionVector<> EvaluateGP(int igp);
    MotionVector<> EvaluatePT(int ipt);

    /// Inner EAS dofs
    virtual unsigned int iGetNumDof(void) const { return 7; };

  private:
    /// Initial setup.
    /// This is used mostly to precompute matrices that do not change during the simulation,
    /// such as the local stiffness of each element (if any), the mass, etc.
    virtual void SetupInitial(MotionSystem* system) override;

    void UpdateNodalAndAveragePosAndOrientation();
    void ComputeInitialNodeOrientation();
    void InterpolateOrientation();
    void ComputeIPCurvature();

    //***TEST*** to make private
  public:
    //
    // DATA
    //
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot> > m_nodes;  ///< element nodes

    std::vector<Layer> m_layers;     ///< element layers
    std::vector<double> m_layers_z;  ///< layer separation z values (not scaled, default centered tot thickness)

    double tot_thickness;                         ///< total element thickness
    double m_lenX;                                ///< element length in X direction
    double m_lenY;                                ///< element length in Y direction

    MotionMatrixNM<double, 24, 24> m_MassMatrix;      ///< mass matrix
    MotionMatrixNM<double, 24, 24> m_JacobianMatrix;  ///< Jacobian matrix (Kfactor*[K] + Rfactor*[R])

    //
    // from original MBDyn
    //
  public:
    // numbered according to
    //
    //         ^
    // 4 o-----+-----o 3
    //   | 1_2 | 2_2 |
    // --+-----+-----+->
    //   | 1_1 | 2_1 |
    // 1 o-----+-----o 2
    //
    enum IntegrationPoint {
        IP_1_1 = 0,
        IP_1_2 = 1,
        IP_1_3 = 2,
        IP_2_1 = 3,
        IP_2_2 = 4,
        IP_2_3 = 5,
        IP_3_1 = 6,
        IP_3_2 = 7,
        IP_3_3 = 8,

        NUMIP = 4
    };

    static double xi_i[NUMIP][2];
    static double w_i[NUMIP];

    // numbered according to the side they are defined on
    enum ShearStrainEvaluationPoint {
        SSEP_1 = 0,
        SSEP_2 = 1,
        SSEP_3 = 2,
        SSEP_4 = 3,

        NUMSSEP = 4
    };

    static double xi_A[NUMSSEP][2];

    enum NodeName {
        NODE1 = 0,
        NODE2 = 1,
        NODE3 = 2,
        NODE4 = 3,

        NUMNODES = 4
    };

    static double xi_n[NUMNODES][2];

    static double xi_0[2];

    enum Deformations {
        STRAIN = 0,
        CURVAT = 1,

        NUMDEFORM = 2
    };

    enum InnerEASdofs { IDOFS = 7 };
    MotionVariablesGenericDiagonalMass* mvariables;

    //***TODO*** make protected
  public:
    // nodal positions (0: initial; otherwise current)
    MotionVector<> xa_0[NUMNODES];
    MotionVector<> xa[NUMNODES];
    // current nodal orientation
    MotionMatrix33<> iTa[NUMNODES];
    MotionMatrix33<> iTa_i[NUMIP];
    MotionMatrix33<> iTa_A[NUMSSEP];
    // Euler vector of Ra
    MotionVector<> phi_tilde_n[NUMNODES];

    // Average orientation matrix
    MotionVector<> phi_tilde_i[NUMIP];
    MotionVector<> phi_tilde_A[NUMSSEP];
    MotionVector<> phi_tilde_0;
    // Average orientation matrix
    //    .. in reference configuration
    MotionMatrix33<> T0_overline;
    //    .. in current configuration
    MotionMatrix33<> T_overline;

    // Orientation matrix
    //    .. in reference configuration
    MotionMatrix33<> T_0_0;
    MotionMatrix33<> T_0_i[NUMIP];
    MotionMatrix33<> T_0_A[NUMSSEP];
    //    .. in current configuration
    MotionMatrix33<> T_0;
    MotionMatrix33<> T_i[NUMIP];
    MotionMatrix33<> T_A[NUMSSEP];

    MotionMatrix33<> Phi_Delta_i[NUMIP][NUMNODES];
    MotionMatrix33<> Phi_Delta_A[NUMIP][NUMNODES];
    MotionMatrix33<> Kappa_delta_i_1[NUMIP][NUMNODES];
    MotionMatrix33<> Kappa_delta_i_2[NUMIP][NUMNODES];

    // rotation tensors
    MotionMatrix33<> Q_i[NUMIP];
    MotionMatrix33<> Q_A[NUMSSEP];

    // Orientation tensor derivative axial vector
    MotionVector<> k_1_i[NUMIP];
    MotionVector<> k_2_i[NUMIP];

    // linear deformation vectors
    //    .. in reference configuration
    MotionVector<> eps_tilde_1_0_i[NUMIP];
    MotionVector<> eps_tilde_2_0_i[NUMIP];
    MotionVector<> eps_tilde_1_0_A[NUMSSEP];
    MotionVector<> eps_tilde_2_0_A[NUMSSEP];
    //    .. in current configuration
    MotionVector<> eps_tilde_1_i[NUMIP];
    MotionVector<> eps_tilde_2_i[NUMIP];
    MotionVector<> eps_tilde_1_A[NUMSSEP];
    MotionVector<> eps_tilde_2_A[NUMSSEP];

    // angular deformation vectors
    //    .. in reference configuration
    MotionVector<> k_tilde_1_0_i[NUMIP];
    MotionVector<> k_tilde_2_0_i[NUMIP];
    //    .. in current configuration
    MotionVector<> k_tilde_1_i[NUMIP];
    MotionVector<> k_tilde_2_i[NUMIP];

    MotionMatrixNM<double, 2, 2> S_alpha_beta_0;
    MotionMatrixNM<double, 2, 2> S_alpha_beta_i[NUMIP];
    MotionMatrixNM<double, 2, 2> S_alpha_beta_A[NUMSSEP];
    double alpha_0;
    double alpha_i[NUMIP];
    MotionMatrixNM<double, 4, 2> L_alpha_beta_i[NUMIP];
    MotionMatrixNM<double, 4, 2> L_alpha_beta_A[NUMSSEP];

    MotionMatrixNM<double, 12, 24> B_overline_i[NUMIP];
    MotionMatrixNM<double, 15, 24> D_overline_i[NUMIP];
    MotionMatrixNM<double, 15, 15> G_i[NUMIP];

    MotionMatrixNM<double, 12, IDOFS> P_i[NUMIP];

    MotionMatrixNM<double, IDOFS, IDOFS> K_beta_beta_i[NUMIP];

    MotionVector<> y_i_1[NUMIP];
    MotionVector<> y_i_2[NUMIP];

    MotionVectorN<double, IDOFS> beta;
    MotionVectorN<double, 12> epsilon_hat;
    MotionVectorN<double, 12> epsilon;

    // Reference constitutive law tangent matrices
    //MotionMatrixNM<double, 12, 12> DRef[NUMIP];

    // stress
    MotionVectorN<double, 12> stress_i[NUMIP];

    // Is first residual
    bool bFirstRes;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

  public:
    // Interface to MotionElementBase base class
    // -------------------------------------

    /// Fill the D vector with the current field values at thenodes of the element, with proper ordering.
    /// If the D vector has not the size of this->GetNdofs_x(), it will be resized.
    ///  {x_a y_a z_a Rx_a Rx_a Rx_a x_b y_b z_b Rx_b Ry_b Rz_b}
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    // Set H as a linear combination of M, K, and R.
    //   H = Mfactor * [M] + Kfactor * [K] + Rfactor * [R],
    // where [M] is the mass matrix, [K] is the stiffness matrix, and [R] is the damping matrix.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Set M as the global mass matrix.
    virtual void ComputeMmatrixGlobal(MotionMatrixRef M) override;

    /// Computes the internal forces.
    /// (E.g. the actual position of nodes is not in relaxed reference position) and set values in the Fi vector.
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

    /// Update the state of this element.
    virtual void Update() override;

    // Interface to MotionElementShell base class
    // --------------------------------------

    virtual void EvaluateSectionDisplacement(const double u,
                                             const double v,
                                             MotionVector<>& u_displ,
                                             MotionVector<>& u_rotaz) override;

    virtual void EvaluateSectionFrame(const double u,
                                      const double v,
                                      MotionVector<>& point,
                                      MotionQuaternion<>& rot) override;

    virtual void EvaluateSectionPoint(const double u,
                                      const double v,
                                      MotionVector<>& point) override;

    // Internal computations
    // ---------------------

    /// Compute Jacobians of the internal forces.
    /// This function calculates a linear combination of the stiffness (K) and damping (R) matrices,
    ///     J = Kfactor * K + Rfactor * R
    /// for given coefficients Kfactor and Rfactor.
    /// This Jacobian will be further combined with the global mass matrix M and included in the global
    /// stiffness matrix H in the function ComputeKRMmatricesGlobal().
    void ComputeInternalJacobians(double Kfactor, double Rfactor);

    /// Compute the mass matrix of the element.
    /// Note: in this 'basic' implementation, constant section and
    /// constant material are assumed
    void ComputeMassMatrix();

    // Functions for MotionLoadable interface
    // ----------------------------------

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return 4 * 7; }

    /// 获取 number of DOFs affected by this element (velocity part).
    virtual int LoadableGet_ndof_w() override { return 4 * 6; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (velocity part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x, MotionState& x_new, const MotionState& x, const unsigned int off_v, const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, = 1 for a thermal problem, etc.
    virtual int Get_field_ncoords() override { return 6; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 4; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return m_nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 6; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !m_nodes[nblock]->IsFixed(); }

    virtual void EvaluateSectionVelNorm(double U, double V, MotionVector<>& Result) override;

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V coordinates of the surface, each ranging in -1..+1
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in surface
                           const double V,              ///< parametric coordinate in surface
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V,W coordinates of the volume, each ranging in -1..+1
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in volume
                           const double V,              ///< parametric coordinate in volume
                           const double W,              ///< parametric coordinate in volume
                           MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is = n.field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// This is needed so that it can be accessed by MotionLoaderVolumeGravity.
    /// Density is mass per unit surface.
    virtual double GetDensity() override;

    /// 获取 normal to the surface at the parametric coordinate U,V.
    /// Each coordinate ranging in -1..+1.
    virtual MotionVector<> ComputeNormal(const double U, const double V) override;
};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
