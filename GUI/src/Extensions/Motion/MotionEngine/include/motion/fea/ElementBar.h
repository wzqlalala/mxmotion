#ifndef MOTION_ELEMENTBAR_H
#define MOTION_ELEMENTBAR_H

#include "motion/fea/ElementGeneric.h"
#include "motion/fea/NodeFEAxyz.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// Simple 有限元 with two nodes and a bar that connects them.
/// No bending and torsion stiffness, just like a bar with two spherical joints.
/// In practical terms, this element works a bit like the class MotionElementSpring,
/// but also adds mass along the element, hence point-like mass in the two nodes
/// is not needed.
class MotionApi MotionElementBar : public MotionElementGeneric {
  public:
    MotionElementBar();
    ~MotionElementBar();

    virtual int GetNnodes() override { return 2; }
    virtual int GetNdofs() override { return 2 * 3; }
    virtual int GetNodeNdofs(int n) override { return 3; }

    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) override { return nodes[n]; }

    virtual void SetNodes(std::shared_ptr<MotionNodeFEAxyz> nodeA, std::shared_ptr<MotionNodeFEAxyz> nodeB);

    //
    // FEM functions
    //

    /// Fills the D vector with the current field values at the nodes of the element, with proper ordering.
    /// If the D vector size is not this->GetNdofs(), it will be resized.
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

    /// 设置 cross sectional area of the bar (m^2) (also changes stiffness keeping same E modulus)
    void SetBarArea(double ma) { this->area = ma; }
    double GetBarArea() { return this->area; }

    /// 设置 density of the bar (kg/m^3)
    void SetBarDensity(double md) { this->density = md; }
    double GetBarDensity() { return this->density; }

    /// 设置 Young elastic modulus (N/m^2) (also sets stiffness)
    void SetBarYoungModulus(double mE) { this->E = mE; }
    double GetBarYoungModulus() { return this->E; }

    /// 设置 Rayleigh damping ratio r (as in: R = r * K )
    void SetBarRaleyghDamping(double mr) { this->rdamping = mr; }
    double GetBarRaleyghDamping() { return this->rdamping; }

    /// The full mass of the bar
    double GetMass() { return this->mass; }

    /// The rest length of the bar
    double GetRestLength() { return this->length; }

    /// The current length of the bar (might be after deformation)
    double GetCurrentLength() { return (nodes[1]->GetPos() - nodes[0]->GetPos()).Length(); }

    /// 获取 strain (epsilon), after deformation.
    double GetStrain() { return (GetCurrentLength() - GetRestLength()) / GetRestLength(); }

    /// 获取 elastic stress (sigma), after deformation.
    double GetStress() { return GetBarYoungModulus() * GetStrain(); }

	/// 获取 current force transmitted along the bar direction, 
	/// including the effect of the damper. Positive if pulled. (N)
	virtual double GetCurrentForce();

    //
    // Functions for interfacing to the 求解器
    //            (***not needed, thank to bookkeeping in parent class MotionElementGeneric)

  private:
    /// Initial setup. Precompute mass and matrices that do not change during the simulation, such as the local tangent
    /// stiffness Kl of each element, if needed, etc.
    virtual void SetupInitial(MotionSystem* system) override;

    std::vector<std::shared_ptr<MotionNodeFEAxyz> > nodes;
    double area;
    double density;
    double E;
    double rdamping;
    double mass;
    double length;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
