#ifndef SYN_MESSAGE_H
#define SYN_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessageUtils.h"
#include "motion/synmotion/flatbuffer/message/SynFlatBuffers_generated.h"

#include <map>

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

typedef flatbuffers::Offset<SynFlatBuffers::Message> FlatBufferMessage;

///@brief SynMessage is the base class for all messages
/// Basically wraps the FlatBuffer methods to better handle the SynMotion message passing system
/// Will be inherited from to create new message types
class SYN_API SynMessage {
  public:
    ///@brief Destroy the SynMessage object
    virtual ~SynMessage() {}

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) = 0;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const = 0;

    ///@brief 获取 key of the source of this message
    ///
    ///@return AgentKey the source key
    AgentKey GetSourceKey() { return m_source_key; }

    ///@brief 设置 key of the source of this message
    ///
    ///@param source_key AgentKey the source key
    void SetSourceKey(AgentKey source_key) { m_source_key = source_key; }

    ///@brief 获取 key of the destination for this message
    ///
    ///@return AgentKey the destination key
    AgentKey GetDestinationKey() { return m_destination_key; }

    SynFlatBuffers::Type GetMessageType() { return m_msg_type; }
    void SetMessageType(SynFlatBuffers::Type msg_type) { m_msg_type = msg_type; }

    double time;  ///< simulation time

  protected:
    ///@brief Constructor
    ///
    ///@param source_key the key of the source to which the message is sent from
    ///@param destination_key the key of the destination to which the message is sent to
    SynMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey())
        : time(0.0),
          m_source_key(source_key),
          m_destination_key(destination_key),
          m_msg_type(SynFlatBuffers::Type::Type_NONE) {}

    AgentKey m_source_key;       ///< key for the source which sent this message
    AgentKey m_destination_key;  ///< key for the destination of this message

    SynFlatBuffers::Type m_msg_type;  ///< Type of message that we contain
};

typedef std::vector<std::shared_ptr<SynMessage>> SynMessageList;

typedef std::map<int, std::map<int, std::shared_ptr<SynMessage>>> SynMessageMap;

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
