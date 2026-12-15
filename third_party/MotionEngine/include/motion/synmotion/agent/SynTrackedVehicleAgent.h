#ifndef SYN_TRACKED_VEHICLE_AGENT_H
#define SYN_TRACKED_VEHICLE_AGENT_H

#include "motion/synmotion/SynApi.h"
#include "motion/synmotion/agent/SynAgent.h"
#include "motion/synmotion/flatbuffer/message/SynTrackedVehicleMessage.h"

#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"

#include "motion/physics/BodyAuxRef.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_agent
/// @{

/// Agent wrapper of a tracked vehicle, in particular holds a pointer to a MotionTrackedVehicle and sends out
/// SynTrackedVehicleMessage-s to synchronize its state
class SYN_API SynTrackedVehicleAgent : public SynAgent {
  public:
    ///@brief Construct a tracked vehicle agent with the specified node_id
    ///
    ///@param vehicle the vehicle this agent is responsible for (will be null if agent's a zombie)
    ///@param filename json specification file for zombie visualization
    SynTrackedVehicleAgent(motion::vehicle::MotionTrackedVehicle* vehicle = nullptr, const std::string& filename = "");

    ///@brief Destructor.
    virtual ~SynTrackedVehicleAgent();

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

    ///@brief 设置 zombie visualization files from a JSON specification file
    ///
    ///@param filename the json specification file
    void SetZombieVisualizationFilesFromJSON(const std::string& filename);

    ///@brief 设置 zombie visualization files
    ///
    ///@param chassis_vis_file the file used for chassis visualization
    ///@param track_shoe_vis_file the file used for track shoe visualization
    ///@param left_sprocket_vis_file the file used for left sprocket visualization
    ///@param right_sprocket_vis_file the file used for right sprocket visualization
    ///@param left_idler_vis_file the file used for left idler visualization
    ///@param right_idler_vis_file the file used for right idler visualization
    ///@param left_road_wheel_vis_file the file used for left road_wheel visualization
    ///@param right_road_wheel_vis_file the file used for right road_wheel visualization
    void SetZombieVisualizationFiles(const std::string& chassis_vis_file,
                                     const std::string& track_shoe_vis_file,
                                     const std::string& left_sprocket_vis_file,
                                     const std::string& right_sprocket_vis_file,
                                     const std::string& left_idler_vis_file,
                                     const std::string& right_idler_vis_file,
                                     const std::string& left_road_wheel_vis_file,
                                     const std::string& right_road_wheel_vis_file) {
        m_description->SetVisualizationFiles(chassis_vis_file, track_shoe_vis_file, left_sprocket_vis_file,
                                             right_sprocket_vis_file, left_idler_vis_file, right_idler_vis_file,
                                             left_road_wheel_vis_file, right_road_wheel_vis_file);
    }

    ///@brief 设置 number of assembly components
    ///
    ///@param num_track_shoes number of track shoes
    ///@param num_sprockets number of sprockets
    ///@param num_idlers number of idlers
    ///@param num_road_wheels number of road_wheels
    void SetNumAssemblyComponents(int num_track_shoes, int num_sprockets, int num_idlers, int num_road_wheels) {
        m_description->SetNumAssemblyComponents(num_track_shoes, num_sprockets, num_idlers, num_road_wheels);
    }

    ///@brief 设置 Agent ID
    ///
    virtual void SetKey(AgentKey agent_key) override;

    // ------------------------------------------------------------------------

  private:
    ///@brief Helper method used to create a MotionTriangleMeshShape to be used on as a zombie body
    ///
    ///@param filename the file to generate a MotionTriangleMeshShape from
    ///@return std::shared_ptr<MotionTriangleMeshShape>
    std::shared_ptr<MotionTriangleMeshShape> CreateMeshZombieComponent(const std::string& filename);

    ///@brief Create a zombie chassis body. All MotionVehicles have a chassis, so this can be defined here
    ///
    ///@param filename the filename that describes the MotionTriangleMeshShape that should represent the chassis
    ///@param system the system to add the body to
    std::shared_ptr<MotionBodyAuxRef> CreateChassisZombieBody(const std::string& filename, MotionSystem* system);

    ///@brief 辅助函数 for adding multiple trimeshes to a vector
    /// Will essentially instantiate a MotionBodyAuxRef and set the trimesh as the asset for each
    ///
    ///@param trimesh the original trimesh
    ///@param ref_list the ref list to add the created bodies to
    ///@param system the system that each body must be added to so it can be visualized
    void AddMeshToVector(std::shared_ptr<MotionTriangleMeshShape> trimesh,
                         std::vector<std::shared_ptr<MotionBodyAuxRef>>& ref_list,
                         MotionSystem* system);

    ///@brief 辅助函数 for adding multiple left and right trimeshes to a vector
    /// Will essentially instantiate a MotionBodyAuxRef and set the trimesh as the asset for each
    ///
    ///@param left the original left trimesh
    ///@param right the original right trimesh
    ///@param ref_list the ref list to add the created bodies to
    ///@param system the system that each body must be added to so it can be visualized
    void AddMeshToVector(std::shared_ptr<MotionTriangleMeshShape> left,
                         std::shared_ptr<MotionTriangleMeshShape> right,
                         std::vector<std::shared_ptr<MotionBodyAuxRef>>& ref_list,
                         MotionSystem* system);

    // ------------------------------------------------------------------------

    motion::vehicle::MotionTrackedVehicle* m_vehicle;  ///< Pointer to the MotionTrackedVehicle this class wraps

    std::shared_ptr<SynTrackedVehicleStateMessage> m_state;  ///< State of the vehicle (See SynTrackedVehicleMessage)
    std::shared_ptr<SynTrackedVehicleDescriptionMessage>
        m_description;  ///< Description for zombie creation on discovery

    std::shared_ptr<MotionBodyAuxRef> m_zombie_body;                   ///< agent's zombie body reference
    std::vector<std::shared_ptr<MotionBodyAuxRef>> m_track_shoe_list;  ///< vector of this agent's zombie track shoes
    std::vector<std::shared_ptr<MotionBodyAuxRef>> m_sprocket_list;    ///< vector of this agent's zombie sprockets
    std::vector<std::shared_ptr<MotionBodyAuxRef>> m_idler_list;       ///< vector of this agent's zombie idlers
    std::vector<std::shared_ptr<MotionBodyAuxRef>> m_road_wheel_list;  ///< vector of this agent's zombie road wheels
};

/// @} synmotion_agent

}  // namespace synmotion
}  // namespace motion

#endif
