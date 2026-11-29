#ifndef MOTION_HEXAHEDRON_H
#define MOTION_HEXAHEDRON_H

#include "motion/fea/NodeFEAxyz.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 基类 for a FEA element with hexahedral shape.
class MotionApi MotionElementHexahedron {
  public:
    MotionElementHexahedron() {}
    virtual ~MotionElementHexahedron() {}

    /// 返回 specified hexahedron node (0 <= n <= 7).
    virtual std::shared_ptr<MotionNodeFEAxyz> GetHexahedronNode(int n) = 0;
};

/// @} fea_elements

}  // namespace fea
}  // namespace motion

#endif
