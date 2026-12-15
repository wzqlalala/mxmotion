#ifndef MOTION_KBLOCKGENERIC_H
#define MOTION_KBLOCKGENERIC_H

#include "motion/solver/Kblock.h"
#include "motion/solver/Variables.h"

namespace motion {

/// Class that represent nxn sparse blocks to put into K global matrix, that is blocks that connect N 'variables' and
/// build a matrix K in a sparse variational inequality VI(Z*x-d,K):
///
/// See MotionSystemDescriptor for more information about the overall problem and data representation.
///
/// Note that K blocks often have a physical interpretation as stiffness, but not always, for example they can represent
/// hessians. Note that all blocks in K, all masses and constraint jacobians Cq are not really assembled in large
/// matrices, so to exploit sparsity.

class MotionApi MotionKblockGeneric : public MotionKblock {

  private:
    MotionMatrixDynamic<double> K;
    std::vector<MotionVariables*> variables;

  public:
    MotionKblockGeneric() {}
    MotionKblockGeneric(std::vector<MotionVariables*> mvariables);
    MotionKblockGeneric(MotionVariables* mvariableA, MotionVariables* mvariableB);
    virtual ~MotionKblockGeneric() {}

    /// Assignment operator: copy from other object
    MotionKblockGeneric& operator=(const MotionKblockGeneric& other);

    /// Set references to the constrained objects, each of MotionVariables type,
    /// automatically creating/resizing K matrix if needed.
    void SetVariables(std::vector<MotionVariables*> mvariables);

    /// 返回 number of referenced MotionVariables items
    virtual size_t GetNvars() const override { return variables.size(); }

    /// Access the m-th vector variable object
    MotionVariables* GetVariableN(unsigned int m_var) const { return variables[m_var]; }

    /// Access the K stiffness matrix as a single block,
    /// referring only to the referenced MotionVariable objects
    virtual MotionMatrixRef Get_K() override { return K; }

    /// Computes the product of the corresponding blocks in the system matrix (ie. the K matrix blocks) by 'vect', and
    /// add to 'result'.
    /// NOTE: the 'vect' and 'result' vectors must already have the size of the total variables & constraints in the
    /// system; the procedure will use the MotionVariable offsets (that must be already updated) to know the indexes in
    /// result and vect.
    virtual void MultiplyAndAdd(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Add the diagonal of the stiffness matrix block(s) as a column vector to 'result'.
    /// NOTE: the 'result' vector must already have the size of system unknowns, ie the size of the total variables &
    /// constraints in the system; the procedure will use the MotionVariable offsets (that must be already updated).
    virtual void DiagonalAdd(MotionVectorRef result) override;

    /// Writes the K matrix associated to these variables into
    /// a global 'storage' matrix, at the offsets of variables.
    /// Most 求解器s do not need this: the sparse 'storage' matrix is used for testing, for
    /// direct 求解器s, for dumping full matrix to Matlab for checks, etc.
    virtual void Build_K(MotionSparseMatrix& storage, bool add) override;
};

}  // end namespace motion

#endif
