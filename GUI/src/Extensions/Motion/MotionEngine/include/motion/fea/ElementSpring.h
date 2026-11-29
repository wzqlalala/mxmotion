#ifndef MOTION_ELEMENTSPRING_H
#define MOTION_ELEMENTSPRING_H

#include "motion/fea/ElementGeneric.h"
#include "motion/fea/NodeFEAxyz.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Simple 有限元 with two nodes and a spring/damper between the two nodes.
/// This element is mass-less, so if used in dynamic analysis, the two nodes must
/// be set with non-zero point mass.
class MotionApi MotionElementSpring : public MotionElementGeneric {
  public:
    MotionElementSpring();
    ~MotionElementSpring();

    virtual int GetNnodes() override { return 2; }
    virtual int GetNdofs() override { return 2 * 3; }
    virtual int GetNodeNdofs(int n) override { return 3; }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyz> nodeA, std::shared_ptr<MotionNodeFEAxyz> nodeB);

    //
    // FEA functions
    //

    /// Fills the D vector with the current field values at the nodes of the element, with proper ordering.
    /// If the D vector has not the size of this->GetNdofs(), it will be resized.
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) override;

    /// Sets H as the global stiffness matrix K, scaled  by Kfactor. Optionally, also
    /// superimposes global damping matrix R, scaled by Rfactor, and global mass matrix M multiplied by Mfactor.
    /// (For the spring matrix there is no need to corotate local matrices: we already know a closed form expression.)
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

    /// 设置 stiffness of the spring that connects the two nodes (N/m)
    virtual void SetSpringK(double ms) { spring_k = ms; }
    virtual double GetSpringK() { return spring_k; }

    /// 设置 damping of the damper that connects the two nodes (Ns/M)
    virtual void SetDamperR(double md) { damper_r = md; }
    virtual double GetDamperR() { return damper_r; }

	/// 获取 current force transmitted along the spring direction, 
	/// including the effect of the damper. Positive if pulled. (N)
	virtual double GetCurrentForce();

    //
    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

  private:
    /// Initial setup.
    /// No override needed for the spring element because global K is computed on-the-fly in ComputeAddKRmatricesGlobal()
    ////virtual void SetupInitial(MotionSystem* system) override {}

	std::vector<std::shared_ptr<MotionNodeFEAxyz> > nodes;
    double spring_k;
    double damper_r;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
