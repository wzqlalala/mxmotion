#ifndef MOTION_ELEMENTSHELLBST_H
#define MOTION_ELEMENTSHELLBST_H

#include <vector>
#include <array>

#include "motion/fea/ElementShell.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/MaterialShellKirchhoff.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// A Kirchhoff-Love thin 壳单元 of triangular shape.
/// This is based on the BST Basic Shell Triangle idea of Onate et al., where
/// 3 purely translational nodes are used for the triangle itself, and 3 other
/// purely translational nodes are used from the neighbouring triangles to infer
/// curvature.
///
/// The node numbering is as in the following scheme, where 0-1-2 are the nodes of the 
/// triangle, and 3-4-5 are the nodes from neighbouring elements in the mesh:
/// <pre>
///         
///          2     
///   4 o----o---o 3
///      \   |\  |
///       \  | \ |
///        \ |  \|
///        0 o---o 1
///           \  |
///            \ |
///             \|
///              o 5
/// </pre>
class MotionApi MotionElementShellBST : public MotionElementShell , public MotionLoadableUV, public MotionLoadableUVW 
{
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 3>;

    MotionElementShellBST();
    ~MotionElementShellBST();

    /// Definition of a layer
    class Layer {
      public:
        /// 返回 layer thickness.
        double Get_thickness() const { return m_thickness; }

        /// 返回 fiber angle.
        double Get_theta() const { return m_theta; }

        /// 返回 layer material.
        std::shared_ptr<MotionMaterialShellKirchhoff> GetMaterial() const { return m_material; }

      private:
        /// Private constructor (a layer can be created only by adding it to an element)
        Layer(MotionElementShellBST* element,                        ///< containing element
              double thickness,                                  ///< layer thickness
              double theta,                                      ///< fiber angle
              std::shared_ptr<MotionMaterialShellKirchhoff> material ///< layer material
              );

        /// Initial setup for this layer
        void SetupInitial();

        MotionElementShellBST* m_element;                         ///< containing 壳单元
        std::shared_ptr<MotionMaterialShellKirchhoff> m_material; ///< layer material
        double m_thickness;                                   ///< layer thickness
        double m_theta;                                       ///< fiber angle

        friend class MotionElementShellBST;
        friend class MyForce;
        friend class MyJacobian;
    };

	
    /// Specify the nodes of this element.
	/// The node numbering is as in the following scheme, where 0-1-2 are the nodes of the 
	/// triangle, and 3-4-5 are the nodes from neighbouring elements in the mesh:
	/// On the boundary, one or more of nodes 3,4,5 might be "nullptr".
	/// <pre>     
	///          2     
	///   4 o----o---o 3
	///      \   |\  |
	///       \  | \ |
	///        \ |  \|
	///        0 o---o 1
	///           \  |
	///            \ |
	///             \|
	///              o 5
	/// </pre>
    void SetNodes(std::shared_ptr<MotionNodeFEAxyz> node0,
                  std::shared_ptr<MotionNodeFEAxyz> node1,
                  std::shared_ptr<MotionNodeFEAxyz> node2,
                  std::shared_ptr<MotionNodeFEAxyz> node3,
				  std::shared_ptr<MotionNodeFEAxyz> node4,
			      std::shared_ptr<MotionNodeFEAxyz> node5);

    /// 获取 number of nodes used by this element, not considering those marked with "nullptr" ex. if at boundary
    virtual int GetNnodes() override { return n_usednodes; }

    /// 获取 number of coordinates in the field used by the referenced nodes.
    virtual int GetNdofs() override { return n_usednodes * 3; }

    /// 获取 number of coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs(int n) override { return 3; }


    /// Access the n-th node of this element, not considering those marked with "nullptr" ex. if at boundary
    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return m_nodes[nodes_used_to_six[n]]; }

    /// 获取一个 handle to the n node of this element, among the three of the triangle part, n=0..2
    std::shared_ptr<MotionNodeFEAxyz> GetNodeTriangleN(int n) const { return m_nodes[n]; }

	/// 获取一个 handle to the n node from the three of the neighbouring triangles, n=0..2.  Even if nullptr.
    std::shared_ptr<MotionNodeFEAxyz> GetNodeNeighbourN(int n) const { return m_nodes[3+n]; }

    /// 设置 neutral rotations of nodes at once,
    /// assuming the current element position is for zero strain.
    void SetAsNeutral();

    /// Add a layer.
    /// By default, when adding more than one layer, the reference z level of the
    /// 壳单元 is centered along the total thickness.
    void AddLayer(double thickness,                                  ///< layer thickness
                  double theta,                                      ///< fiber angle (radians)
                  std::shared_ptr<MotionMaterialShellKirchhoff> material  ///< layer material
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

    /// Get the total thickness of the 壳单元 (might be sum of multiple layer thicknesses)
    double GetThickness() { return tot_thickness; }


    // Shape functions
    // ---------------

    /// Fills the N shape function matrix, evaluated in "natural" triangle coordinates U and V.
    void ShapeFunctions(ShapeVector& N, const double u, const double v);

    /// Fills the Nu shape function derivative matrix with respect to U. Note, may remove u,v parms cause constant
    void ShapeFunctionsDerivativeU(ShapeVector& Nu, const double u, const double v);

    /// Fills the Nv shape function derivative matrix with respect to V. Note, may remove u,v parms cause constant
	void ShapeFunctionsDerivativeV(ShapeVector& Nv, const double u, const double v);

	/// Fills the Nx shape function derivative matrix with respect to X local element direction. 
	/// The jacobian Jux = [d{u,v}/d{x,y}] must be provided, often from inverse of Jxu = [d{x,y}/d{u,v}],
	/// so that [Nx;Ny]=[Jux]*[Nu;Nv].   Note, may remove u,v parms cause constant
    void ShapeFunctionsDerivativeX(ShapeVector& Nx, const MotionMatrixNM<double,2,2>& Jux, const double u, const double v);

    /// Fills the Ny shape function derivative matrix with respect to Y local element direction. 
	/// The jacobian Jux = [d{u,v}/d{x,y}] must be provided, often from inverse of Jxu = [d{x,y}/d{u,v}],
	/// so that [Nx;Ny]=[Jux]*[Nu;Nv].   Note, may remove u,v parms cause constant
	void ShapeFunctionsDerivativeY(ShapeVector& Ny, const MotionMatrixNM<double,2,2>& Jux, const double u, const double v);


  private:
    /// Initial setup.
    /// This is used mostly to precompute matrices that do not change during the simulation,
    /// such as the local stiffness of each element (if any), the mass, etc.
    virtual void SetupInitial(MotionSystem* system) override;


    //***TEST*** to make private
	
	int n_usednodes;  // for optimization. Number of non-nullptr nodes
	int nodes_used_to_six[6];  // for optimization. Maps [0,n_usednodes) to six nodes index [0..6). Padded with -1 after n_usednodes.

  public:
    std::vector<std::shared_ptr<MotionNodeFEAxyz> > m_nodes;  ///< element nodes

    std::vector<Layer> m_layers;     ///< element layers
    std::vector<double> m_layers_z;  ///< layer separation z values (not scaled, default centered tot thickness)

    double tot_thickness;  ///< total element thickness

    MotionMatrixNM<double, 2, 2> Jux;  ///< jacobian [d{u,v}/d{x,y}], as inverse of [d{x,y}/d{u,v}]

    double area;    ///< initial element triangle area
    MotionVector<> l0;  ///< initial lengths

    MotionVector<> cM[3];  ///< cM coefficients
    MotionVector<> cI[3];  ///< cI coefficients
    MotionVector<> rI;     ///< rI coefficients = RIi/(RMi/RIi) = (1/hIi)/((1/hMi)(1/hIi))
    MotionVector<> phi0;   ///< initial edge bendings
    MotionVector<> phi;    ///< actual edge bendings (last computed)

    MotionVector<> k0;  ///< initial curvature (not needed?)
    MotionVector<> e0;  ///< initial strain

    MotionVector<> k;  ///< actual curvature (last computed)
    MotionVector<> e;  ///< actual strain (last computed)

    MotionVector<> n;  ///< actual stress, membrane (last computed)
    MotionVector<> m;  ///< actual stress, bending (last computed)

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

  public:
    // Interface to MotionElementBase base class
    // -------------------------------------

    /// Fill the D vector with the current field values at thenodes of the element, with proper ordering.
    /// If the D vector has not the size of this->GetNdofs_x(), it will be resized.
    ///  {x_a y_a z_a  x_b y_b z_b ....}
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    // Set H as a linear combination of M, K, and R.
    //   H = Mfactor * [M] + Kfactor * [K] + Rfactor * [R],
    // where [M] is the mass matrix, [K] is the stiffness matrix, and [R] is the damping matrix.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Computes the internal forces.
    /// (E.g. the actual position of nodes is not in relaxed reference position) and set values in the Fi vector.
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

	void ComputeInternalForces_impl(
        MotionVectorDynamic<>& Fi,                 ///< vector of internal forces
        MotionState& state_x,                      ///< state position to evaluate Fi
        MotionStateDelta& state_w,                 ///< state speed to evaluate Fi
        bool used_for_differentiation = false  ///< true if called during finite-difference Jacobian approximation
    );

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

	virtual void EvaluateSectionVelNorm(double U, double V, MotionVector<>& Result) override;

	virtual bool IsTriangleShell() override { return true; }

    // Internal computations
    // ---------------------

    /// Compute Jacobians of the internal forces.
    /// This function calculates a linear combination of the stiffness (K) and damping (R) matrices,
    ///     J = Kfactor * K + Rfactor * R
    /// for given coefficients Kfactor and Rfactor.
    /// This Jacobian will be further combined with the global mass matrix M and included in the global
    /// stiffness matrix H in the function ComputeKRMmatricesGlobal().
    void ComputeInternalJacobians(double Kfactor, double Rfactor);



    // Functions for MotionLoadable interface
    // ----------------------------------

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return n_usednodes * 3; }

    /// 获取 number of DOFs affected by this element (velocity part).
    virtual int LoadableGet_ndof_w() override { return n_usednodes * 3; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (velocity part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x, MotionState& x_new, const MotionState& x, const unsigned int off_v, const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, = 1 for a thermal problem, etc.
    virtual int Get_field_ncoords() override { return 3; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return n_usednodes; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override {
        return m_nodes[nodes_used_to_six[nblock]]->NodeGetOffsetW();
    }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 3; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !m_nodes[nodes_used_to_six[nblock]]->IsFixed(); }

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

	virtual bool IsTriangleIntegrationNeeded() override { return true; }

	virtual bool IsTrianglePrismIntegrationNeeded() override { return true; }

};

/// @} fea_elements

}  // end of namespace fea
}  // end of namespace motion

#endif
