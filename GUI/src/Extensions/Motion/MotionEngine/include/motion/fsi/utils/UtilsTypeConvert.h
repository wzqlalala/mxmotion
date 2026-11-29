#ifndef MOTION_FSI_UTILS_TYPECONVERT_H
#define MOTION_FSI_UTILS_TYPECONVERT_H

#include "motion/core/Quaternion.h"
#include "motion/core/Vector.h"

#include "motion/fsi/ApiFsi.h"
#include "motion/fsi/math/custom_math.h"

namespace motion {
namespace fsi {
namespace utils {

/// @addtogroup fsi_utils
/// @{

/// Convert a Real3 data structure to a MotionVector data structure.
MOTION_FSI_API MotionVector<> ToChVector(const Real3& p3);

/// Convert a Real2 data structure to a MotionVector data structure.
MOTION_FSI_API MotionVector<> ToChVector(const Real2& p2);

/// Convert the first 3 arguments of a Real4 data structure to a MotionVector data structure.
MOTION_FSI_API MotionVector<> ToChVector(const Real4& p4);

/// Convert a Real4 data structure to a MotionQuaternion data structure.
MOTION_FSI_API MotionQuaternion<> ToChQuaternion(const Real4& q4);

/// Convert a MotionVector data structure to a Real3 data structure.
MOTION_FSI_API Real3 ToReal3(const MotionVector<>& v3);

/// Convert a MotionVector and a scalar to a Real4 data structure.
MOTION_FSI_API Real4 ToReal4(const MotionVector<>& v3, Real m);

/// Convert a MotionQuaternion data structure to a Real4 data structure.
MOTION_FSI_API Real4 ToReal4(const MotionQuaternion<>& q4);

/// @} fsi_utils

}  // namespace utils
}  // end namespace fsi
}  // end namespace motion

#endif
