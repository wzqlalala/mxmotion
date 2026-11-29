#ifndef MOTION_ELEMENT_HEXA_COROT_20_H
#define MOTION_ELEMENT_HEXA_COROT_20_H

#include "motion/fea/ElementHexahedron.h"
#include "motion/fea/ElementGeneric.h"
#include "motion/fea/ElementCorotational.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/GaussIntegrationRule.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 类： FEA elements of hexahedron type (isoparametric 3D bricks) with 20 nodes.
class MotionApi MotionElementHexaCorot_20 : public MotionElementHexahedron,
                                    public MotionElementGeneric,
                                    public MotionElementCorotational,
                                    public MotionLoadableUVW {
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 20>;

    MotionElementHexaCorot_20();
    ~MotionElementHexaCorot_20();

    virtual int GetNnodes() override { return 20; }
    virtual int GetNdofs() override { return 20 * 3; }
    virtual int GetNodeNdofs(int n) override { return 3; }

    double GetVolume() { return Volume; }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return nodes[n]; }

    /// 返回 specified hexahedron node (0 <= n <= 7).
    virtual std::shared_ptr<MotionNodeFEAxyz> GetHexahedronNode(int n) override { return nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyz> nodeA,
                          std::shared_ptr<MotionNodeFEAxyz> nodeB,
                          std::shared_ptr<MotionNodeFEAxyz> nodeC,
                          std::shared_ptr<MotionNodeFEAxyz> nodeD,
                          std::shared_ptr<MotionNodeFEAxyz> nodeE,
                          std::shared_ptr<MotionNodeFEAxyz> nodeF,
                          std::shared_ptr<MotionNodeFEAxyz> nodeG,
                          std::shared_ptr<MotionNodeFEAxyz> nodeH,
                          std::shared_ptr<MotionNodeFEAxyz> nodeI,
                          std::shared_ptr<MotionNodeFEAxyz> nodeJ,
                          std::shared_ptr<MotionNodeFEAxyz> nodeK,
                          std::shared_ptr<MotionNodeFEAxyz> nodeL,
                          std::shared_ptr<MotionNodeFEAxyz> nodeM,
                          std::shared_ptr<MotionNodeFEAxyz> nodeN,
                          std::shared_ptr<MotionNodeFEAxyz> nodeO,
                          std::shared_ptr<MotionNodeFEAxyz> nodeP,
                          std::shared_ptr<MotionNodeFEAxyz> nodeQ,
                          std::shared_ptr<MotionNodeFEAxyz> nodeR,
                          std::shared_ptr<MotionNodeFEAxyz> nodeS,
                          std::shared_ptr<MotionNodeFEAxyz> nodeT);

    //
    // QUADRATURE functions
    //

    virtual void SetDefaultIntegrationRule() { this->ir->SetIntOnCube(27, &this->GpVector); }

    virtual void SetReducedIntegrationRule() { this->ir->SetIntOnCube(8, &this->GpVector); }

    virtual void SetIntegrationRule(int nPoints) { this->ir->SetIntOnCube(nPoints, &this->GpVector); }

    //
    // FEA functions
    //

    /// Fills the N shape function matrix with the
    /// values of shape functions at r,s,t parametric coordinates, where
    /// each parameter is in [-1...+1] range.
    /// It stores the Ni(r,s,t) values in a 1 row, 20 columns matrix N.
    void ShapeFunctions(ShapeVector& N, double r, double s, double t);

    /// Fills the D vector (displacement) with the current field values at the nodes of the element, with proper
    /// ordering. If the D vector has not the size of this->GetNdofs(), it will be resized. For corotational elements,
    /// field is assumed in local reference!
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    /// Puts inside 'Jacobian' and 'J1' the Jacobian matrix and the shape functions derivatives matrix of the element
    /// The vector "coord" contains the natural coordinates of the 积分 point
    /// in case of hexahedral elements natural coords vary in the classical range -1 ... +1
    virtual void ComputeJacobian(MotionMatrixDynamic<>& Jacobian, MotionMatrixDynamic<>& J1, MotionVector<> coord);

    /// Computes the matrix of partial derivatives and puts data in "MatrB"
    ///	evaluated at natural coordinates zeta1,...,zeta4 . Also computes determinant of jacobian.
    /// note: in case of hexahedral elements natural coord. vary in the range -1 ... +1
    virtual void ComputeMatrB(MotionMatrixDynamic<>& MatrB, double zeta1, double zeta2, double zeta3, double& JacobianDet);

    /// Computes the matrix of partial derivatives and puts data in "GaussPt"
    ///	Stores the determinant of the jacobian in "JacobianDet"
    virtual void ComputeMatrB(MotionGaussPoint* GaussPt, double& JacobianDet);

    /// Computes the global STIFFNESS MATRIX of the element:
    /// K = Volume * [B]' * [D] * [B]
    /// The number of Gauss Point is defined by SetIntegrationRule function (default: 27 Gp)
    virtual void ComputeStiffnessMatrix();

    /// Update element at each time step.
    virtual void Update() override;

    // Compute large rotation of element for corotational approach
    virtual void UpdateRotation() override;

    /// 返回 strain tensor at given parameters.
    /// The tensor is in the original undeformed unrotated reference.
    MotionStrainTensor<> GetStrain(double z1, double z2, double z3);

    /// 返回 stress tensor at given parameters.
    /// The tensor is in the original undeformed unrotated reference.
    MotionStressTensor<> GetStress(double z1, double z2, double z3);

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

    /// 获取 StiffnessMatrix
    const MotionMatrixDynamic<>& GetStiffnessMatrix() const { return StiffnessMatrix; }

    /// 获取 Nth gauss point
    MotionGaussPoint* GetGaussPoint(int N) { return GpVector[N]; }

    //
    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

    //
    // Functions for MotionLoadable interface
    //

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() override { return 20 * 3; }

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() override { return 20 * 3; }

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
    virtual int GetSubBlocks() override { return 20; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 3; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !nodes[nblock]->IsFixed(); }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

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

    /// This is needed so that it can be accessed by MotionLoaderVolumeGravity
    virtual double GetDensity() override { return this->Material->Get_density(); }

  private:
    virtual void SetupInitial(MotionSystem* system) override { ComputeStiffnessMatrix(); }

    std::vector<std::shared_ptr<MotionNodeFEAxyz> > nodes;
    std::shared_ptr<MotionContinuumElastic> Material;
    MotionMatrixDynamic<> StiffnessMatrix;

    MotionGaussIntegrationRule* ir;
    std::vector<MotionGaussPoint*> GpVector;
    double Volume;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
