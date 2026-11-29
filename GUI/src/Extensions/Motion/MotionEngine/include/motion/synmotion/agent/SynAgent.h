#ifndef SYN_AGENT_H
#define SYN_AGENT_H

#include "motion/synmotion/SynApi.h"
#include "motion/synmotion/flatbuffer/message/SynMessage.h"

#include "motion/physics/System.h"

#include <functional>

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_agent
/// @{

/// 基类 for SynMotion agents.
class SYN_API SynAgent {
  public:
    ///@brief Construct a agent with the specified node_id
    ///
    ///@param agent_key the agent id associated with this agent (defaults to uninitialized)
    SynAgent(AgentKey agent_key = {0, 0});

    ///@brief Destructor.
    virtual ~SynAgent();

    ///@brief Initialize this agents zombie representation
    /// Bodies are added and represented in the lead agent's world.
    ///
    ///@param system the MotionSystem used to initialize the zombie
    virtual void InitializeZombie(MotionSystem* system) = 0;

    ///@brief Synchronize this agents zombie with the rest of the simulation.
    /// Updates agent based on the passed message.
    /// Any message can be passed, so a check should be done to ensure this message was intended for this agent.
    ///
    ///@param message the message to process and is used to update the position of the zombie
    virtual void SynchronizeZombie(std::shared_ptr<SynMessage> message) = 0;

    ///@brief Update this agent
    /// Typically used to update the state representation of the agent to be distributed to other agents
    ///
    virtual void Update() = 0;

    ///@brief Generates messages to be sent to other nodes
    /// Should create or get messages and pass them into the referenced message vector
    ///
    ///@param messages a referenced vector containing messages to be distributed from this rank
    virtual void GatherMessages(SynMessageList& messages) = 0;

    ///@brief 获取 description messages for this agent
    /// A single agent may have multiple description messages
    ///
    ///@param messages a referenced vector containing messages to be distributed from this rank
    virtual void GatherDescriptionMessages(SynMessageList& messages) = 0;

    ///@brief Process an incoming message.
    ///
    ///@param msg the received message to be processed
    virtual void ProcessMessage(std::shared_ptr<SynMessage> msg);

    ///@brief Register a new zombie
    ///
    ///@param zombie the new zombie
    virtual void RegisterZombie(std::shared_ptr<SynAgent> zombie) {}

    // -------------------------------------------------------------------------

    void SetProcessMessageCallback(std::function<void(std::shared_ptr<SynMessage>)> callback);

    // -------------------------------------------------------------------------

    int GetID() { return m_agent_key.GetAgentID(); }

    AgentKey GetKey() { return m_agent_key; }
    virtual void SetKey(AgentKey agent_key) { m_agent_key = agent_key; }

  protected:
    AgentKey m_agent_key;

    std::function<void(std::shared_ptr<SynMessage>)> m_process_message_callback;
};

/// Vector of handles to agents.
typedef std::vector<std::shared_ptr<SynAgent>> SynAgentList;

/// @} synmotion_agent

}  // namespace synmotion
}  // namespace motion

#endif
