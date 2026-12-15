#ifndef MOTION_ELEMENT_ANCF_H
#define MOTION_ELEMENT_ANCF_H

#include "motion/core/Quadrature.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 基类 for ANCF elements.
class MotionApi MotionElementANCF {
  public:
    MotionElementANCF() : m_full_dof(true), m_element_dof(0) {}
    virtual ~MotionElementANCF() {}

  protected:
    int m_element_dof;           ///< actual number of degrees of freedom for the element
    bool m_full_dof;             ///< true if all node variables are active (not fixed)
    MotionArray<int> m_mapping_dof;  ///< indices of active DOFs (set only is some are fixed)
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
