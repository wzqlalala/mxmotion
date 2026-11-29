#ifndef SYN_LOG_H
#define SYN_LOG_H

#include "motion/synmotion/SynApi.h"

#include "motion/core/Log.h"

/// @addtogroup synmotion_utils
/// @{

namespace motion {
namespace synmotion {

/// Will set the node id for this specific node.
/// That way, the logger will print the correct node id
SYN_API void SetLogNodeID(int node_id);

/// "Overriden" global function to get the current MotionLog object
/// Will prepend any output with the global id set from SetLogNodeID
SYN_API MotionStreamOutAscii& SynLog();

}  // namespace synmotion
}  // namespace motion

/// @} synmotion_utils

#endif