#ifndef SYN_SIMULATION_MESSAGE_H
#define SYN_SIMULATION_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

///@brief This class contains diagnostic and simulation configuration based information that is
/// typically passed between CommunicationManagers in the initialization phase
///
class SYN_API SynSimulationMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynSimulationMessage(AgentKey source_key = AgentKey(),
                         AgentKey destination_key = AgentKey(),
                         bool quit_sim = false);

    ///@brief Destroy the SynMessage object
    virtual ~SynSimulationMessage();

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    // ---------------------------------------------------------------

    bool m_quit_sim;  ///< Instruction to end the simulation early
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
