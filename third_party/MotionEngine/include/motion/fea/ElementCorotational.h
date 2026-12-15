#ifndef MOTION_COROTATIONAL_H
#define MOTION_COROTATIONAL_H

#include "motion/fea/PolarDecomposition.h"
#include "motion/fea/MatrixCorotation.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 类： corotational elements (elements with rotation matrices that follow the global motion of the element).
class MotionApi MotionElementCorotational {
  protected:
    MotionMatrix33<> A;  // rotation matrix

  public:
    MotionElementCorotational() { A.setIdentity(); }

    virtual ~MotionElementCorotational() {}

    /// Access the cumulative rotation matrix of the element.
    /// The rotation is expressed relative to initial reference position of element.
    MotionMatrix33<>& Rotation() { return A; }

    /// Given the actual position of the nodes, re计算 cumulative rotation matrix A.
    virtual void UpdateRotation() = 0;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
