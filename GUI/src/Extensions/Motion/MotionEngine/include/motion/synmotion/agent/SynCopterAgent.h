#ifndef SYN_COPTER_AGENT_H
#define SYN_COPTER_AGENT_H

#include "motion/synmotion/SynApi.h"
#include "motion/synmotion/agent/SynAgent.h"
#include "motion/synmotion/flatbuffer/message/SynCopterMessage.h"

#include "motion/models/robot/copters/Copter.h"

#include "motion/physics/BodyAuxRef.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_agent
/// @{

/// Agent wrapper of a copter 模型, sends out SynCopterMessage-s to synchronize its state
class SYN_API SynCopterAgent : public SynAgent {
  public:
    ///@brief Construct a copter agent with an optional copter object
    ///
    ///@param copter the copter this agent is responsible for (will be null if the agent is a zombie)
    SynCopterAgent(motion::copter::Copter<6>* copter = nullptr);

    ///@brief Destructor.
    virtual ~SynCopterAgent();

    ///@brief Initialize this agents zombie representation
    /// Bodies are added and represented in the lead agent's world.
    ///
    ///@param system the MotionSystem used to initialize the zombie
    virtual void InitializeZombie(MotionSystem* system) override;

    ///@brief Synchronize this agents zombie with the rest of the simulation.
    /// Updates agent based on the passed message.
    /// Any message can be passed, so a check should be done to ensure this message was intended for this agent.
    ///
    ///@param message the message to process and is used to update the position of the zombie
    virtual void SynchronizeZombie(std::shared_ptr<SynMessage> message) override;

    ///@brief Update this agent
    /// Typically used to update the state representation of the agent to be distributed to other agents
    ///
    virtual void Update() override;

    ///@brief Generates messages to be sent to other nodes
    /// Will create or get messages and pass them into the referenced message vector
    ///
    ///@param messages a referenced vector containing messages to be distributed from this rank
    virtual void GatherMessages(SynMessageList& messages) override { messages.push_back(m_state); }

    ///@brief 获取 description messages for this agent
    /// A single agent may have multiple description messages
    ///
    ///@param messages a referenced vector containing messages to be distributed from this rank
    virtual void GatherDescriptionMessages(SynMessageList& messages) override { messages.push_back(m_description); }

    // ------------------------------------------------------------------------

    ///@brief 设置 zombie visualization files
    ///
    ///@param chassis_vis_file the file used for chassis visualization
    ///@param propeller_vis_file the file used for propeller visualization
    void SetZombieVisualizationFiles(std::string chassis_vis_file, std::string propeller_vis_file) {
        m_description->SetVisualizationFiles(chassis_vis_file, propeller_vis_file);
    }

    ///@brief 设置 number of propellers of the underlying copter
    ///
    ///@param num_props number of propellers of the underlying copter
    void SetNumProps(int num_props) { m_description->SetNumProps(num_props); }

    ///@brief 设置 Agent ID
    ///
    virtual void SetKey(AgentKey agent_key) override;

    // ------------------------------------------------------------------------

  protected:
    ///@brief Helper method used to create a MotionTriangleMeshShape to be used on as a zombie body
    ///
    ///@param filename the file to generate a MotionTriangleMeshShape from
    ///@return std::shared_ptr<MotionTriangleMeshShape>
    std::shared_ptr<MotionTriangleMeshShape> CreateMeshZombieComponent(const std::string& filename);

    ///@brief Create a zombie chassis body.
    ///
    ///@param filename the filename that describes the MotionTriangleMeshShape that should represent the chassis
    ///@param system the system to add the body to
    std::shared_ptr<MotionBody> CreateChassisZombieBody(const std::string& filename, MotionSystem* system);

    // ------------------------------------------------------------------------

    motion::copter::Copter<6>* m_copter;  ///< Pointer to the MotionCopter this class wraps

    std::shared_ptr<SynCopterStateMessage> m_state;              ///< State of the copter (See SynCopterMessage)
    std::shared_ptr<SynCopterDescriptionMessage> m_description;  ///< Description for zombie creation on discovery

    std::shared_ptr<MotionBody> m_zombie_body;             ///< agent's zombie body
    std::vector<std::shared_ptr<MotionBody>> m_prop_list;  ///< vector of this agent's zombie propellers
};

/// @} synmotion_agent

}  // namespace synmotion
}  // namespace motion

#endif
