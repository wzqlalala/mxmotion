#ifndef SYN_SCM_MESSAGE_H
#define SYN_SCM_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"

#include "motion/vehicle/terrain/SCMDeformableTerrain.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

/// SCM Message
class SYN_API SynSCMMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynSCMMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey());

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    std::vector<vehicle::SCMDeformableTerrain::NodeLevel> modified_nodes;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
