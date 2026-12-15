#ifndef MOTION_CONSTRAINTTWOBODIES_H
#define MOTION_CONSTRAINTTWOBODIES_H

#include "motion/solver/ConstraintTwo.h"
#include "motion/solver/VariablesBody.h"
#include <array>

namespace motion {

/// This class implements the functionality for a constraint between a couple of two objects of type MotionVariablesBody.

class MotionApi MotionConstraintTwoBodies : public MotionConstraintTwo {
  protected:
    MotionRowVectorN<double, 6> Cq_a;  ///< The [Cq_a] jacobian of the constraint
    MotionRowVectorN<double, 6> Cq_b;  ///< The [Cq_b] jacobian of the constraint

    // Auxiliary data: will be used by iterative constraint 求解器s:

    MotionVectorN<double, 6> Eq_a;  ///< The [Eq_a] product [Eq_a]=[invM_a]*[Cq_a]'
    MotionVectorN<double, 6> Eq_b;  ///< The [Eq_a] product [Eq_b]=[invM_b]*[Cq_b]'

    // 柔性体保留独立的模态变量，关节行同时关联整体运动和模态运动。
    struct ModalBlock {
        MotionVariables* variables = nullptr;
        MotionRowVectorDynamic<> Cq;
        MotionVectorDynamic<> Eq;
    };
    std::array<ModalBlock, 2> modal_blocks;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

  public:
    /// 默认构造函数
    MotionConstraintTwoBodies();

    /// Construct and immediately set references to variables
    MotionConstraintTwoBodies(MotionVariablesBody* mvariables_a, MotionVariablesBody* mvariables_b);

    /// 拷贝构造函数
    MotionConstraintTwoBodies(const MotionConstraintTwoBodies& other);

    virtual ~MotionConstraintTwoBodies() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintTwoBodies* Clone() const override { return new MotionConstraintTwoBodies(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintTwoBodies& operator=(const MotionConstraintTwoBodies& other);

    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_a() override { return Cq_a; }

    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_b() override { return Cq_b; }

    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_a() override { return Eq_a; }

    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_b() override { return Eq_b; }

    /// Set references to the constrained objects, each of MotionVariablesBody type, automatically creating/resizing
    /// jacobians if needed. If variables are not from MotionVariablesBody class, an assert failure happens.
    void SetVariables(MotionVariables* mvariables_a, MotionVariables* mvariables_b) override;

    // 未连接柔性节点的一侧传入 nullptr；重新绑定时清零模态行。
    void SetModalVariables(MotionVariables* variables_a, MotionVariables* variables_b);
    MotionVariables* GetModalVariables_a() const { return modal_blocks[0].variables; }
    MotionVariables* GetModalVariables_b() const { return modal_blocks[1].variables; }
    MotionRowVectorRef Get_Cq_modal_a() { return modal_blocks[0].Cq; }
    MotionRowVectorRef Get_Cq_modal_b() { return modal_blocks[1].Cq; }


    /// This function updates the following auxiliary data:
    ///  - the Eq_a and Eq_b matrices
    ///  - the g_i product
    /// This is often called by 求解器s at the beginning of the solution process.
    /// Most often, inherited classes won't need to override this.
    virtual void Update_auxiliary() override;

    /// This function must computes the product between the row-jacobian of this constraint '[Cq_i]' and the vector of
    /// variables 'v', that is CV=[Cq_i]*v.
    /// This is used for some iterative 求解器s.
    virtual double Compute_Cq_q() override;

    /// This function must increment the vector of variables 'v' with the quantity [invM]*[Cq_i]'*deltal, that is
    /// v+=[invM]*[Cq_i]'*deltal  or better: v+=[Eq_i]*deltal.
    /// This is used for some iterative 求解器s.
    virtual void Increment_q(const double deltal) override;

    /// Computes the product of the corresponding block in the system matrix by 'vect', and add to 'result'.
    /// NOTE: the 'vect' vector must already have the size of the total variables&constraints in the system; the
    /// procedure will use the MotionVariable offsets (that must be already updated) to know the indexes in result and vect;
    virtual void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const override;

    /// Computes the product of the corresponding transposed blocks in the system matrix (ie. the TRANSPOSED jacobian
    /// matrix C_q') by 'l', and add to 'result'. NOTE: the 'result' vector must already have the size of the total
    /// variables&constraints in the system; the procedure will use the MotionVariable offsets (that must be already
    /// updated) to know the indexes in result and vect;
    virtual void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) override;

    /// Puts the two jacobian parts into the 'insrow' row of a sparse matrix, where both portions of the jacobian are
    /// shifted in order to match the offset of the corresponding MotionVariable.The same is done on the 'insrow' column, so
    /// that the sparse matrix is kept symmetric.
    virtual void Build_Cq(MotionSparseMatrix& storage, int insrow) override;
    virtual void Build_CqT(MotionSparseMatrix& storage, int inscol) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
