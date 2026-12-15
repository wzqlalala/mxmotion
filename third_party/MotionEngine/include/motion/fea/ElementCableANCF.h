#ifndef MOTION_ELEMENTCABLEANCF_H
#define MOTION_ELEMENTCABLEANCF_H

#include "motion/core/Vector.h"

#include "motion/fea/BeamSectionCable.h"
#include "motion/fea/ElementANCF.h"
#include "motion/fea/ElementBeam.h"
#include "motion/fea/NodeFEAxyzD.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Simple 梁单元 with two nodes and ANCF gradient-deficient formulation.
/// For this 'basic' implementation, constant section and constant material are assumed along the beam coordinate.
/// Torsional stiffness is impossible because of the formulation. \n
/// Based on the formulation in \n
/// "Analysis of Thin Beams and Cables Using the Absolute Nodal Co-ordinate Formulation",
/// J. Gerstmayr, A. Shabana, Nonlinear Dynamics (2006) 45: 109-130, DOI: 10.1007/s11071-006-1856-1
class MotionApi MotionElementCableANCF : public MotionElementANCF, public MotionElementBeam, public MotionLoadableU, public MotionLoadableUVW {
  public:
    using ShapeVector = MotionMatrixNM<double, 1, 4>;

    bool m_use_damping;  ///< Boolean indicating whether internal damping is added
    double m_alpha;      ///< Scaling factor for internal damping

    MotionElementCableANCF();
    ~MotionElementCableANCF() {}

    virtual int GetNnodes() override { return 2; }

    /// 获取 number of coordinates in the field used by the referenced nodes.
    virtual int GetNdofs() override { return 2 * 6; }

    /// 获取 number of active coordinates in the field used by the referenced nodes.
    virtual int GetNdofs_active() override { return m_element_dof; }

    /// 获取 number of coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs(int n) override { return m_nodes[n]->GetNdofX(); }

    /// 获取 number of coordinates from the n-th node used by this element.
    virtual int GetNodeNdofs_active(int n) override { return m_nodes[n]->GetNdofX_active(); }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return m_nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyzD> nodeA, std::shared_ptr<MotionNodeFEAxyzD> nodeB);

    // FEM functions

    /// Set the section & material of 梁单元.
    /// It is a shared property, so it can be shared between other beams.
    void SetSection(std::shared_ptr<MotionBeamSectionCable> section) { m_section = section; }

    /// 获取 section & material of the element.
    std::shared_ptr<MotionBeamSectionCable> GetSection() { return m_section; }

    /// 获取 first node (beginning).
    std::shared_ptr<MotionNodeFEAxyzD> GetNodeA() { return m_nodes[0]; }

    /// 获取 second node (ending).
    std::shared_ptr<MotionNodeFEAxyzD> GetNodeB() { return m_nodes[1]; }

    /// Get element length.
    double GetCurrLength() { return (m_nodes[1]->GetPos() - m_nodes[0]->GetPos()).Length(); }

    /// Fills the N shape function matrix with the values of shape functions at abscissa 'xi'.
    /// Note, xi=0 at node1, xi=+1 at node2.
    /// N should be a 3x12 parse matrix, N = [s1*eye(3) s2*eye(3) s3*eye(3) s4*eye(3)],
    /// but is stored here in a compressed form: only the s1 s2 s3 s4 values in a 4x1 column vector.
    virtual void ShapeFunctions(ShapeVector& N, double xi);

    /// Fills the N shape function derivative matrix with the values of shape function derivatives at abscissa 'xi'.
    /// Note, xi=0 at node1, xi=+1 at node2.
    /// In a compressed form, only four values are stored in a 4x1 column vector.
    virtual void ShapeFunctionsDerivatives(ShapeVector& Nd, double xi);

    /// Fills the N shape function derivative matrix with the values of shape function 2nd derivatives at abscissa 'xi'.
    /// Note, xi=0 at node1, xi=+1 at node2.
    /// In a compressed form, only four values are stored in a 4x1 column vector.
    virtual void ShapeFunctionsDerivatives2(ShapeVector& Ndd, double xi);

    virtual void Update() override;

    /// Fills the D vector  with the current field values at the nodes of the element, with proper ordering. If the D
    /// vector has not the size of this->GetNdofs(), it will be resized.
    /// {x_a y_a z_a Dx_a Dx_a Dx_a x_b y_b z_b Dx_b Dy_b Dz_b}
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    /// Computes the stiffness matrix of the element:
    /// K = integral( .... ),
    /// Note: in this 'basic' implementation, constant section and constant material are assumed.
    virtual void ComputeInternalJacobians(double Kfactor, double Rfactor);

    /// Computes the mass matrix of the element.
    /// Note: in this 'basic' implementation, constant section and constant material are assumed.
    virtual void ComputeMassMatrix();

    /// Sets M as the global mass matrix.
    virtual void ComputeMmatrixGlobal(MotionMatrixRef M) override { M = m_MassMatrix; }

    /// Sets H as the global stiffness matrix K, scaled  by Kfactor. Optionally, also superimposes global
    /// damping matrix R, scaled by Rfactor, and global mass matrix M multiplied by Mfactor.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H,
                                          double Kfactor,
                                          double Rfactor = 0,
                                          double Mfactor = 0) override;

    /// Computes the internal forces and set values in the Fi vector.
    /// (e.g. the actual position of nodes is not in relaxed reference position).
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) override;

    /// Compute the generalized force vector due to gravity using the efficient ANCF specific method
    virtual void ComputeGravityForces(MotionVectorDynamic<>& Fg, const MotionVector<>& G_acc) override;

    // Beam-specific functions

    /// 获取 xyz displacement of a point on the beam line and the rotation RxRyRz of section plane, at abscissa
    /// 'eta'. Note, eta=-1 at node1, eta=+1 at node2. Note that 'displ' is the displ.state of 2 nodes, e.g. get it as
    /// GetStateBlock() Results are not corotated.
    virtual void EvaluateSectionDisplacement(const double eta, MotionVector<>& u_displ, MotionVector<>& u_rotaz) override;

    /// 获取 absolute xyz position of a point on the beam line and the absolute rotation of section plane, at
    /// abscissa 'eta'. Note, eta=-1 at node1, eta=+1 at node2. Note that 'displ' is the displ.state of 2 nodes,
    /// e.g. get it as GetStateBlock() Results are corotated (expressed in world reference)
    virtual void EvaluateSectionFrame(const double eta, MotionVector<>& point, MotionQuaternion<>& rot) override;

    /// 获取 force (traction x, shear y, shear z) and the torque (torsion on x, bending on y, on bending on z)
    /// at a section along the beam line, at abscissa 'eta'.
    /// Note, eta=-1 at node1, eta=+1 at node2.
    /// Note that 'displ' is the displ.state of 2 nodes, ex. get it as GetStateBlock().
    /// Results are not corotated, and are expressed in the reference system of beam.
    /// This is not mandatory for the element to work, but it can be useful for plotting, showing results, etc.
    virtual void EvaluateSectionForceTorque(const double eta, MotionVector<>& Fforce, MotionVector<>& Mtorque) override;

    /// 获取 axial and bending strain of the ANCF element torque (torsion on x, bending on y, on bending on z)
    /// at a section along the beam line, at abscissa 'eta'.
    /// Note, eta=-1 at node1, eta=+1 at node2.
    /// Note that 'displ' is the displ.state of 2 nodes, ex. get it as GetStateBlock().
    /// Results are not corotated, and are expressed in the reference system of beam.
    /// This is not mandatory for the element to work, but it can be useful for plotting, showing results, etc.
    virtual void EvaluateSectionStrain(const double eta, MotionVector<>& StrainV) override;

    /// Set structural damping.
    void SetAlphaDamp(double a);

    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

    // Functions for MotionLoadable interface

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return 2 * 6; }

    /// 获取 number of DOFs affected by this element (speed part).
    virtual int LoadableGet_ndof_w() override { return 2 * 6; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (speed part)
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field.
    virtual int Get_field_ncoords() override { return 6; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 2; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return m_nodes[nblock]->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 6; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return !m_nodes[nblock]->IsFixed(); }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function evaluated at U,V coordinates of the surface,
    /// each ranging in -1..+1.  F is a load, N'*F is the resulting generalized load.
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in line
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// Evaluate N'*F , where N is some type of shape function evaluated at U,V,W coordinates of the volume,
    /// each ranging in -1..+1.  F is a load, N'*F is the resulting generalized load.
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

    /// 返回 material density for this element.
    virtual double GetDensity() override { return m_section->Area * m_section->density; }

  private:
    /// Initial setup: precompute mass and matrices that do not change during the simulation.
    virtual void SetupInitial(MotionSystem* system) override;

    /// Worker function for computing the internal forces.
    /// This function takes the nodal coordinates as arguments and is therefore thread-safe.
    /// (Typically invoked by ComputeInternalForces. Used explicitly in the FD Jacobian approximation).
    void ComputeInternalForces_Impl(const MotionVector<>& pA,
                                    const MotionVector<>& dA,
                                    const MotionVector<>& pB,
                                    const MotionVector<>& dB,
                                    const MotionVector<>& pA_dt,
                                    const MotionVector<>& dA_dt,
                                    const MotionVector<>& pB_dt,
                                    const MotionVector<>& dB_dt,
                                    MotionVectorDynamic<>& Fi);

    std::vector<std::shared_ptr<MotionNodeFEAxyzD> > m_nodes;  ///< element nodes
    std::shared_ptr<MotionBeamSectionCable> m_section;
    MotionVectorN<double, 12> m_GenForceVec0;
    MotionMatrixNM<double, 12, 12> m_JacobianMatrix;  ///< Jacobian matrix (Kfactor*[K] + Rfactor*[R])
    MotionMatrixNM<double, 12, 12> m_MassMatrix;      ///< mass matrix
    MotionVectorN<double, 4> m_GravForceScale;        ///< scaling matrix used to get the generalized force due to gravity

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
