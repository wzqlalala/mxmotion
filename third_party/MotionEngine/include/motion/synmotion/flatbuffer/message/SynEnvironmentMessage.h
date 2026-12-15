#ifndef SYN_ENVIRONMENT_MESSAGE_H
#define SYN_ENVIRONMENT_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"
#include "motion/synmotion/flatbuffer/message/SynMAPMessage.h"
#include "motion/synmotion/flatbuffer/message/SynSPATMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

///@brief The environment agent state class
/// This should be inherited and stored with additional state information relevant to the environment agent
/// Should hold frequently passed data, such as synchronization information
/// For infrequently passed data, please see SynAgentDescriptionMessage
///
class SYN_API SynEnvironmentMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynEnvironmentMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey());

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    std::shared_ptr<SynMAPMessage> map_message;
    std::shared_ptr<SynSPATMessage> spat_message;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
