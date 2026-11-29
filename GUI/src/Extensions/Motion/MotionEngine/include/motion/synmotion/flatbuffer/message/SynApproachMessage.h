#ifndef SYN_APPROACH_MESSAGE_H
#define SYN_APPROACH_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"
#include "motion/synmotion/flatbuffer/message/SynSPATMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

/// @brief Lane that is grouped into an approach with other ApproachLanes
struct ApproachLane {
    double width;                           ///< define the width of the lane. Control points to the side is width/2.
    std::vector<MotionVector<>> controlPoints;  ///< The points define the center of the lane.

    ApproachLane(double width, std::vector<MotionVector<>> controlPoints) : width(width), controlPoints(controlPoints) {}
    ApproachLane(const SynFlatBuffers::Approach::Lane* lane);
};

///@brief Approach message
class SYN_API SynApproachMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynApproachMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey());

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts a received spat flatbuffer message to a SynMessage
    ///
    ///@param message the spat flatbuffer message to convert to a SynMessage
    void ConvertSPATFromFlatBuffers(const SynFlatBuffers::Approach::State* message);

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    std::vector<ApproachLane> lanes;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
