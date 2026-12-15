#ifndef MOTION_MATRIXCOROTATION_H
#define MOTION_MATRIXCOROTATION_H

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix33.h"

namespace motion {
namespace fea {

/// @addtogroup fea_math
/// @{

/// Perform a corotation (warping) of a K matrix by pre- or post- multiplying
/// it with a C matrix that has 3x3 rotation matrices R as diagonal blocks,
/// so that C*K  means:
/// <pre>
///            [R      ]  [       ]
///            [   R   ] *[   K   ]
///            [      R]  [       ]
/// </pre>
///
/// This is often used in FEA codes to rotate a K local stiffness matrix
/// and to obtain a global stiffness matrix.
/// This class provides methods to do either C*K or also C*K*C' , without
/// explicitly building C, for improved performance.
class MotionApi MotionMatrixCorotation {
  public:
    /// Perform a corotation (warping) of a K matrix by pre-multiplying
    /// it with a C matrix; C has 3x3 rotation matrices R as diagonal blocks
    static void ComputeCK(MotionMatrixConstRef K,     ///< matrix to pre-corotate
                          const MotionMatrix33<>& R,  ///< 3x3 rotation matrix
                          const int nblocks,      ///< number of rotation blocks
                          MotionMatrixRef CK          ///< result matrix: C*K
    );

    /// Perform a corotation (warping) of a K matrix by post-multiplying
    /// it with a transposed C matrix; C has 3x3 rotation matrices R as diagonal blocks
    static void ComputeKCt(MotionMatrixConstRef K,     ///< matrix to post-corotate
                           const MotionMatrix33<>& R,  ///< 3x3 rotation matrix (will be used transposed)
                           const int nblocks,      ///< number of rotation blocks
                           MotionMatrixRef KC          ///< result matrix: C*K
    );

    /// Perform a corotation (warping) of a K matrix by pre-multiplying
    /// it with a C matrix; C has 3x3 rotation matrices R as diagonal blocks
    /// (generic version with different rotations)
    static void ComputeCK(MotionMatrixConstRef K,                   ///< matrix to pre-corotate
                          const std::vector<MotionMatrix33<>*>& R,  ///< 3x3 rotation matrices
                          const int nblocks,                    ///< number of rotation blocks
                          MotionMatrixRef CK                        ///< result matrix: C*K
    );

    /// Perform a corotation (warping) of a K matrix by post-multiplying
    /// it with a transposed C matrix; C has 3x3 rotation matrices R as diagonal blocks
    /// (generic version with different rotations)
    static void ComputeKCt(MotionMatrixConstRef K,                   ///< matrix to post-corotate
                           const std::vector<MotionMatrix33<>*>& R,  ///< 3x3 rotation matrices (used transposed)
                           const int nblocks,                    ///< number of rotation blocks
                           MotionMatrixRef KC                        ///< result matrix: C*K
    );
};

/// @} fea_math

}  // end namespace fea
}  // end namespace motion

#endif
