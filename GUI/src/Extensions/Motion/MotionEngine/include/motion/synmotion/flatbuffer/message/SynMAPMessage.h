#ifndef SYN_MAP_MESSAGE_H
#define SYN_MAP_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"
#include "motion/synmotion/flatbuffer/message/SynApproachMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

/// Contains some number of approaches - see ApproachMessage
struct Intersection {
    std::vector<std::shared_ptr<SynApproachMessage>> approaches;
};

/// Store the Map information in the simulation. Currently only used for traffic light. A Map has Intersections which
/// have approaches which have lanes
class SYN_API SynMAPMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynMAPMessage(AgentKey source_key = AgentKey(), AgentKey destination_key = AgentKey());

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    ///@brief Add the lane to environment.
    ///
    ///@param intersection
    ///@param approach
    ///@param lane
    ///@return int The lane's position in that approach
    virtual unsigned AddLane(int intersection, int approach, ApproachLane lane);

    std::vector<Intersection> intersections;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
