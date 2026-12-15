#ifndef MOTION_TERAHEDRON_H
#define MOTION_TERAHEDRON_H

#include "motion/fea/NodeFEAxyz.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 基类 for a FEA element with tetrahedral shape.
class MotionApi MotionElementTetrahedron {
  public:
    MotionElementTetrahedron() {}
    virtual ~MotionElementTetrahedron() {}

    /// 返回 specified tetrahedron node (0 <= n <= 3).
    virtual std::shared_ptr<MotionNodeFEAxyz> GetTetrahedronNode(int n) = 0;
};

/// @} fea_elements

}  // namespace fea
}  // namespace motion

#endif
