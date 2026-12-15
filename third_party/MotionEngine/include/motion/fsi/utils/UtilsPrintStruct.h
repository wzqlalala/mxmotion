#ifndef MOTION_FSI_UTILS_PRINTSTRUCT_H
#define MOTION_FSI_UTILS_PRINTSTRUCT_H

#include "motion/fsi/ApiFsi.h"
#include "motion/fsi/math/custom_math.h"
#include <thrust/device_vector.h>
#include <thrust/host_vector.h>

namespace motion {
namespace fsi {
namespace utils {

/// @addtogroup fsi_utils
/// @{

/// Print a Real2 struct.
void printStruct(struct Real2& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", " << std::endl;
}

/// Print a Int2 struct.
void printStruct(struct int2& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", " << std::endl;
}

/// Print a Real3 struct.
void printStruct(struct Real3& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", ";
    std::cout << "z = " << s.z << ", " << std::endl;
}

/// Print a Int3 struct.
void printStruct(struct int3& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", ";
    std::cout << "z = " << s.z << ", " << std::endl;
}

/// Print a Real4 struct.
void printStruct(struct Real4& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", ";
    std::cout << "z = " << s.z << ", ";
    std::cout << "w = " << s.w << ", " << std::endl;
}

/// Print a Int4 struct.
void printStruct(struct int4& s) {
    std::cout << "x = " << s.x << ", ";
    std::cout << "y = " << s.y << ", ";
    std::cout << "z = " << s.z << ", ";
    std::cout << "w = " << s.w << ", " << std::endl;
}

/// @} fsi_utils

}  // end namespace utils
}  // end namespace fsi
}  // end namespace motion

#endif
