#ifndef MOTION_KBLOCK_H
#define MOTION_KBLOCK_H

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"

namespace motion {

/// 基类 for representing items which introduce block-sparse matrices, that is blocks that connect some
/// 'variables' and build a matrix K in a sparse variational inequality VI(Z*x-d,K):
///
/// See MotionSystemDescriptor for more information about the overall problem and data representation.
///
/// Note that K blocks often have a physical interpretation as stiffness, but not always, for example they can represent
/// hessians. Note that all blocks in K, all masses and constraint jacobians Cq are not really assembled in large
/// matrices, so to exploit sparsity.

class MotionApi MotionKblock {
  public:
    MotionKblock() {}
    virtual ~MotionKblock() {}

    /// 返回 number of referenced MotionVariables items
    virtual size_t GetNvars() const = 0;

    /// Access the K stiffness matrix as a single block, referring only to the referenced MotionVariable objects
    virtual MotionMatrixRef Get_K() = 0;

    /// Computes the product of the corresponding blocks in the system matrix (ie. the K matrix blocks) by 'vect', and
    /// add to 'result'.
    /// NOTE: 'vect' and 'result' must already have the size of the total variables & constraints in the system.
    virtual void MultiplyAndAdd(MotionVectorRef result, MotionVectorConstRef vect) const = 0;

    /// Add the diagonal of the stiffness matrix block(s) as a column vector to 'result'.
    /// NOTE: 'result' must already have the size of the total variables & constraints in the system.
    virtual void DiagonalAdd(MotionVectorRef result) = 0;

    /// Writes (and adds) the K matrix associated to these variables into a global 'storage' matrix, at the offsets of
    /// variables. Most 求解器s do not need this: the sparse 'storage' matrix is used for testing, for direct 求解器s,
    /// for dumping full matrix to Matlab for checks, etc.
    virtual void Build_K(MotionSparseMatrix& storage, bool add = true) = 0;
};

}  // end namespace motion

#endif
