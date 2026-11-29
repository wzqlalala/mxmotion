#ifndef SYN_MESSAGE_FACTORY_H
#define SYN_MESSAGE_FACTORY_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

/// Called by CommunicationManager to transform an incoming SynFlatBuffers::Message into a SynMessage
class SYN_API SynMessageFactory {
  public:
    /// Generate the corresponding SynMessage from a SynFlatBuffers::Message*
    static std::shared_ptr<SynMessage> GenerateMessage(const SynFlatBuffers::Message* message);
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
