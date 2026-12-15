#ifndef SYN_AGENT_FACTORY_H
#define SYN_AGENT_FACTORY_H

#include "motion/synmotion/SynApi.h"

#include "motion/synmotion/agent/SynAgent.h"

/// TODO: Look into MotionArchive related files

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_agent
/// @{

/// Generates SynTerrain's from JSON files
/// Used to improve generality in Agent classes
class SYN_API SynAgentFactory {
  public:
    /// Generate the corresponding SynAgent from a description message
    static std::shared_ptr<SynAgent> CreateAgent(std::shared_ptr<SynMessage> description);
};

/// @} synmotion_agent

}  // namespace synmotion
}  // namespace motion

#endif
