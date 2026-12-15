#ifndef MOTION_ELEMENT_TETRA_COROT_4_H
#define MOTION_ELEMENT_TETRA_COROT_4_H

#include <cmath>

#include "motion/fea/ElementTetrahedron.h"
#include "motion/fea/ElementGeneric.h"
#include "motion/fea/ElementCorotational.h"
#include "motion/fea/ContinuumPoisson3D.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/NodeFEAxyzP.h"
#include "motion/core/Tensors.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Tetrahedron FEA element with 4 nodes.
/// This is a classical element with linear displacement, hence with constant stress and constant strain. It can be
/// easily used for 3D FEA problems.
class MotionApi MotionElementTetraCorot_4 : public MotionElementTetrahedron,
                                    public MotionElementGeneric,
                                    public MotionElementCorotational,
                                    public MotionLoadableUVW {
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 4>;

    MotionElementTetraCorot_4();
    ~MotionElementTetraCorot_4();

    virtual int GetNnodes() override { return 4; }
    virtual int GetNdofs() override { return 4 * 3; }
    virtual int GetNodeNdofs(int n) override { return 3; }

    double GetVolume() { return Volume; }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return nodes[n]; }

    /// 返回 specified tetrahedron node (0 <= n <= 3).
    virtual std::shared_ptr<MotionNodeFEAxyz> GetTetrahedronNode(int n) override { return nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyz> nodeA,
                          std::shared_ptr<MotionNodeFEAxyz> nodeB,
                          std::shared_ptr<MotionNodeFEAxyz> nodeC,
                          std::shared_ptr<MotionNodeFEAxyz> nodeD);

    //
    // FEM functions
    //

    /// Update element at each time step.
    virtual void Update() override;

    /// Fills the N shape function matrix with the
    /// values of shape functions at r,s,t 'volume' coordinates, where
    /// r=1 at 2nd vertex, s=1 at 3rd, t = 1 at 4th. All ranging in [0...1].
    /// The last (u, u=1 at 1st vertex) is computed form the first 3 as 1.0-r-s-t.
    /// NOTE! actually N should be a 3row, 12 column sparse matrix,
    /// as  N = [n1*eye(3) n2*eye(3) n3*eye(3) n4*eye(3)]; ,
    /// but to avoid wasting zero and repeated elements, here
    /// it stores only the n1 n2 n3 n4 values in a 1 row, 4 columns matrix.
    void ShapeFunctions(ShapeVector& N, double r, double s, double t);

    /// Fills the D vector (displacement) with the currentfield values at the nodes of the element, with proper
    /// ordering. If the D vector has not the size of this->GetNdofs(), it will be resized.For corotational elements,
    /// field is assumed in local reference!
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    double ComputeVolume();

    /// Computes the local STIFFNESS MATRIX of the element:
    /// K = Volume * [B]' * [D] * [B]
    virtual void ComputeStiffnessMatrix();

    /// compute large rotation of element for corotational approach
    virtual void UpdateRotation() override;

    /// Sets H as the global stiffness matrix K, scaled  by Kfactor. Optionally, also
    /// superimposes global damping matrix R, scaled by Rfactor, and global mass matrix M multiplied by Mfactor.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Computes the internal forces (ex. the actual position of nodes is not in relaxed reference position) and set
    /// values in the Fi vector.
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

    //
    // Custom properties functions
    //

    /// 设置 material of the element
    void SetMaterial(std::shared_ptr<MotionContinuumElastic> my_material) { Material = my_material; }
    std::shared_ptr<MotionContinuumElastic> GetMaterial() { return Material; }

    /// 获取 partial derivatives matrix MatrB and the StiffnessMatrix
    const MotionMatrixDynamic<>& GetMatrB() const { return MatrB; }
    const MotionMatrixDynamic<>& GetStiffnessMatrix() const { return StiffnessMatrix; }

    /// 返回 strain tensor (note that the tetrahedron 4 nodes is a linear
    /// element, thus the strain is constant in the entire volume).
    /// The tensor is in the original undeformed unrotated reference.
    MotionStrainTensor<> GetStrain();

    /// 返回 stress tensor (note that the tetrahedron 4 nodes is a linear
    /// element, thus the stress is constant in the entire volume).
    /// The tensor is in the original undeformed unrotated reference.
    MotionStressTensor<> GetStress();

    /// This function computes and adds corresponding masses to ElementBase member m_TotalMass
    void ComputeNodalMass() override;

    //
    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

    //
    // Functions for MotionLoadable interface
    //

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() override { return 4 * 3; }

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() override { return 4 * 3; }

    /// Gets all the DOFs packed in a single vector (position part)
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (speed part)
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field: here the {x,y,z} displacement
    virtual int Get_field_ncoords() override { return 3; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 4; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 3; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !nodes[nblock]->IsFixed(); }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V,W coordinates of the volume, each ranging in 0..+1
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

    /// This is needed so that it can be accessed by MotionLoaderVolumeGravity
    virtual double GetDensity() override { return this->Material->Get_density(); }

    /// If true, use quadrature over u,v,w in [0..1] range as tetrahedron volumetric coords, with z=1-u-v-w
    /// otherwise use quadrature over u,v,w in [-1..+1] as box isoparametric coords.
    virtual bool IsTetrahedronIntegrationNeeded() override { return true; }

  private:
    /// Initial setup: set up the element's parameters and matrices
    virtual void SetupInitial(MotionSystem* system) override;

    std::vector<std::shared_ptr<MotionNodeFEAxyz> > nodes;
    std::shared_ptr<MotionContinuumElastic> Material;
    MotionMatrixDynamic<> MatrB;            // matrix of shape function's partial derivatives
    MotionMatrixDynamic<> StiffnessMatrix;  // undeformed local stiffness matrix
    MotionMatrixNM<double, 4, 4> mM;        // for speeding up corotational approach
    double Volume;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

// -----------------------------------------------------------------------------

/// Tetrahedron FEM element with 4 nodes for scalar fields (for Poisson-like problems).
/// This is a classical element with linear displacement.
/// ***EXPERIMENTAL***
class MotionApi MotionElementTetraCorot_4_P : public MotionElementGeneric, public MotionElementCorotational, public MotionLoadableUVW {
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 4>;

    MotionElementTetraCorot_4_P();
    ~MotionElementTetraCorot_4_P() {}

    virtual int GetNnodes() override { return 4; }
    virtual int GetNdofs() override { return 4 * 1; }
    virtual int GetNodeNdofs(int n) override { return 1; }

    double GetVolume() { return Volume; }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyzP> nodeA,
                          std::shared_ptr<MotionNodeFEAxyzP> nodeB,
                          std::shared_ptr<MotionNodeFEAxyzP> nodeC,
                          std::shared_ptr<MotionNodeFEAxyzP> nodeD);

    //
    // FEM functions
    //

    /// Update element at each time step.
    virtual void Update() override;

    /// Fills the N shape function matrix with the
    /// values of shape functions at zi parametric coordinates, where
    /// z0=1 at 1st vertex, z1=1 at second, z2 = 1 at third (volumetric shape functions).
    /// The 4th is computed form the first 3.  All ranging in [0...1].
    /// NOTE! actually N should be a 3row, 12 column sparse matrix,
    /// as  N = [n1*eye(3) n2*eye(3) n3*eye(3) n4*eye(3)]; ,
    /// but to avoid wasting zero and repeated elements, here
    /// it stores only the n1 n2 n3 n4 values in a 1 row, 4 columns matrix!
    virtual void ShapeFunctions(ShapeVector& N, double z0, double z1, double z2);

    /// Fills the D vector with the current field values at the nodes of the element, with proper ordering. If the D
    /// vector has not the size of this->GetNdofs(), it will be resized. For corotational elements, field is assumed in
    /// local reference!
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    double ComputeVolume();

    /// Computes the local STIFFNESS MATRIX of the element:
    /// K = Volume * [B]' * [D] * [B]
    virtual void ComputeStiffnessMatrix();

    // compute large rotation of element for corotational approach
    // Btw: NOT really needed for Poisson problems
    virtual void UpdateRotation() override;

    /// Sets H as the global stiffness matrix K, scaled  by Kfactor. Optionally, also
    /// superimposes global damping matrix R, scaled by Rfactor, and global mass matrix M multiplied by Mfactor.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Computes the internal 'pseudo-forces' and set values in the Fi vector.
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

    //
    // Custom properties functions
    //

    /// 设置 material of the element
    void SetMaterial(std::shared_ptr<MotionContinuumPoisson3D> my_material) { Material = my_material; }
    std::shared_ptr<MotionContinuumPoisson3D> GetMaterial() { return Material; }

    /// 获取 partial derivatives matrix MatrB and the StiffnessMatrix
    const MotionMatrixDynamic<>& GetMatrB() const { return MatrB; }
    const MotionMatrixDynamic<>& GetStiffnessMatrix() const { return StiffnessMatrix; }

    /// 返回 gradient of P (note that the tetrahedron 4 nodes is a linear
    /// element, thus the gradient is constant in the entire volume).
    /// It is in the original undeformed unrotated reference.
    MotionVectorN<double, 3> GetPgradient();

    //
    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

    //
    // Functions for MotionLoadable interface
    //

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() override { return 4 * 3; }

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() override { return 4 * 3; }

    /// Gets all the DOFs packed in a single vector (position part)
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (speed part)
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field: here the {t} temperature
    virtual int Get_field_ncoords() override { return 1; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 4; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 1; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !nodes[nblock]->IsFixed(); }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V,W coordinates of the volume, each ranging in 0..+1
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

    /// Return 0 if not supportable by MotionLoaderVolumeGravity
    virtual double GetDensity() override { return 0; }

    /// If true, use quadrature over u,v,w in [0..1] range as tetrahedron volumetric coords, with z=1-u-v-w
    /// otherwise use quadrature over u,v,w in [-1..+1] as box isoparametric coords.
    virtual bool IsTetrahedronIntegrationNeeded() override { return true; }

  private:
    /// Initial setup: set up the element's parameters and matrices
    virtual void SetupInitial(MotionSystem* system) override;

    std::vector<std::shared_ptr<MotionNodeFEAxyzP> > nodes;
    std::shared_ptr<MotionContinuumPoisson3D> Material;
    MotionMatrixDynamic<> MatrB;            // matrix of shape function's partial derivatives
    MotionMatrixDynamic<> StiffnessMatrix;  // local stiffness matrix
    MotionMatrixNM<double, 4, 4> mM;        // for speeding up corotational approach
    double Volume;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
