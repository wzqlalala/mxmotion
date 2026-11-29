#ifndef SYN_DATA_LOADER_H
#define SYN_DATA_LOADER_H

#include <string>

#include "motion/synmotion/SynApi.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_utils
/// @{

/// @brief 设置 path to the SynMotion data directory (ATTENTION: not thread safe)
SYN_API void SetDataPath(const std::string& path);

/// @brief Obtain the current path to the SynMotion data directory (thread safe)
SYN_API const std::string& GetDataPath();

/// @brief Obtain the complete path to the specified filename, given relative to the SynMotion data directory (thread
/// safe)
SYN_API std::string GetDataFile(const std::string& filename);

/// @} synmotion_utils

}  // namespace synmotion
}  // namespace motion

#endif
