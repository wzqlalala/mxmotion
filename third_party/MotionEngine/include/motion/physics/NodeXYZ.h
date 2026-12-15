#ifndef MOTION_NODEXYZ_H
#define MOTION_NODEXYZ_H

#include "motion/physics/Loadable.h"
#include "motion/physics/NodeBase.h"
#include "motion/solver/VariablesBodyOwnMass.h"
#include "motion/solver/VariablesNode.h"

namespace motion {

/// 类： a single 'point' node, that has 3 DOF degrees of freedom and a mass.
class MotionApi MotionNodeXYZ : public virtual MotionNodeBase, public MotionLoadableUVW {
  public:
    MotionNodeXYZ();
    MotionNodeXYZ(const MotionVector<>& initial_pos);
    MotionNodeXYZ(const MotionNodeXYZ& other);
    virtual ~MotionNodeXYZ() {}

    MotionNodeXYZ& operator=(const MotionNodeXYZ& other);

    // 函数

    // Access the xyz 'variables' of the node
    virtual MotionVariablesNode& Variables() = 0;

    // Position of the node - in absolute csys.
    const MotionVector<>& GetPos() const { return pos; }
    // Position of the node - in absolute csys.
    void SetPos(const MotionVector<>& mpos) { pos = mpos; }

    // Velocity of the node - in absolute csys.
    const MotionVector<>& GetPos_dt() const { return pos_dt; }
    // Velocity of the node - in absolute csys.
    void SetPos_dt(const MotionVector<>& mposdt) { pos_dt = mposdt; }

    // Acceleration of the node - in absolute csys.
    const MotionVector<>& GetPos_dtdt() const { return pos_dtdt; }
    // Acceleration of the node - in absolute csys.
    void SetPos_dtdt(const MotionVector<>& mposdtdt) { pos_dtdt = mposdtdt; }

    // Get mass of the node. To be implemented in children classes
    virtual double GetMass() const = 0;
    // Set mass of the node. To be implemented in children classes
    virtual void SetMass(double mm) = 0;

    /// 获取 number of degrees of freedom
    virtual int GetNdofX() const override { return 3; }

    // INTERFACE to MotionLoadable

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() override { return 3; }

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() override { return 3; }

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

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron finite element or a cable, etc. Here is 6: xyz displ + xyz rots
    virtual int Get_field_ncoords() override { return 3; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 1; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 3; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return true; }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate Q=N'*F , for Q generalized lagrangian load, where N is some type of matrix
    /// evaluated at point P(U,V,W) assumed in absolute coordinates, and
    /// F is a load assumed in absolute coordinates.
    /// The det[J] is unused.
    virtual void ComputeNF(
        const double U,              ///< x coordinate of application point in absolute space
        const double V,              ///< y coordinate of application point in absolute space
        const double W,              ///< z coordinate of application point in absolute space
        MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
        double& detJ,                ///< Return det[J] here
        const MotionVectorDynamic<>& F,  ///< Input F vector, size is 3, it is Force x,y,z in absolute coords.
        MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
        MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
        ) override;

    /// This is not needed because not used in quadrature.
    virtual double GetDensity() override { return 1; }

    // SERIALIZATION
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    // DATA
    MotionVector<> pos;
    MotionVector<> pos_dt;
    MotionVector<> pos_dtdt;
};

MOTION_CLASS_VERSION(MotionNodeXYZ, 0)

}  // end namespace motion

#endif
