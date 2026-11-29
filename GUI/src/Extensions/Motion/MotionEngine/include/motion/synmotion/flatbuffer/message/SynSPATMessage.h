#ifndef SYN_SPAT_MESSAGE_H
#define SYN_SPAT_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

enum class LaneColor { GREEN, YELLOW, RED };

/// Lane for the purpose of SPAT messages (i.e. something that can have its light color change)
struct IntersectionLane {
    int intersection;
    int approach;
    int lane;
    LaneColor color;

    IntersectionLane(int intersection, int approach, int lane, LaneColor color)
        : intersection(intersection), approach(approach), lane(lane), color(color) {}
};

/// SPAT Message
class SYN_API SynSPATMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynSPATMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey());

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts a received spat flatbuffer message to a SynMessage
    ///
    ///@param state the spat flatbuffer message to convert to a SynMessage
    void ConvertSPATFromFlatBuffers(const SynFlatBuffers::SPAT::State* state);

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    ///@brief 设置 color
    ///
    ///@param intersection
    ///@param approach
    ///@param lane
    ///@param color
    virtual void SetColor(int intersection, int approach, int lane, LaneColor color);

    std::vector<IntersectionLane> lanes;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
