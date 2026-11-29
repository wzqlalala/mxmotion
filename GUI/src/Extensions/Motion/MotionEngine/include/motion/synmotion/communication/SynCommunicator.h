#ifndef SYN_COMMUNICATOR_H
#define SYN_COMMUNICATOR_H

#include "motion/synmotion/SynApi.h"
#include "motion/synmotion/flatbuffer/SynFlatBuffersManager.h"
#include "motion/synmotion/flatbuffer/message/SynMessage.h"

#include <vector>
#include <functional>

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_communication
/// @{

/// 基类 communicator used to establish and facilitate communication between nodes
class SYN_API SynCommunicator {
  public:
    ///@brief 默认构造函数
    ///
    SynCommunicator();

    ///@brief Destructor
    ///
    virtual ~SynCommunicator();

    ///@brief Initialization method typically responsible for establishing a connection.
    /// Although not necessarily true, this method should handle initial peer-to-peer communication.
    /// This could mean a simple handshake or an actual exchange of information used during the simulation.
    ///
    virtual void Initialize();

    ///@brief This method is responsible for continuous synmotionus synchronization steps
    /// This method is the blocking form of the communication interface.
    /// This method could use synmotionus method calls to implement its communication interface.
    /// For asynmotionus method cases, please use/implement Asynchronize()
    ///
    virtual void Synchronize() = 0;

    ///@brief This method is responsible for blocking until an action is received or done.
    /// For example, a process may call Barrier to wait until another process has established
    /// certain classes and initialized certain quantities. This functionality should be implemented
    /// in this method.
    ///
    virtual void Barrier() = 0;

    // -----------------------------------------------------------------------------------------------

    ///@brief Reset the communicator
    /// Will clear out message buffers
    ///
    void Reset();

    ///@brief Add the messages to the outgoing message buffer
    ///
    ///@param messages a list of handles to messages to add to the outgoing buffer
    void AddOutgoingMessages(SynMessageList& messages);

    /// @brief Adds a quit message to the queue telling other nodes to end the simulation
    void AddQuitMessage();

    ///@brief Add the messages to the incoming message buffer
    ///
    ///@param messages a list of handles to messages to add to the incoming buffer
    void AddIncomingMessages(SynMessageList& messages);

    ///@brief Process a data buffer by passing it to the underlying FlatBuffersManager
    ///
    ///@param data the data to process
    void ProcessBuffer(std::vector<uint8_t>& data);

    ///@brief 获取 messages received by the communicator
    ///
    ///@return SynMessageList the received messages
    virtual SynMessageList& GetMessages() { return m_incoming_messages; }

    // -----------------------------------------------------------------------------------------------

  protected:
    bool m_initialized;  ///< whether the communicator has been initialized

    SynMessageList m_incoming_messages;           ///< Incoming messages
    SynFlatBuffersManager m_flatbuffers_manager;  ///< flatbuffer manager for this rank
};

/// @} synmotion_communication

}  // namespace synmotion
}  // namespace motion

#endif
