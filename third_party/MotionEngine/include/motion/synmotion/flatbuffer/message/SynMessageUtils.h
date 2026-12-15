#ifndef SYN_MESSAGE_UTILS_H
#define SYN_MESSAGE_UTILS_H

#include "motion/synmotion/flatbuffer/message/SynFlatBuffers_generated.h"

#include "motion/vehicle/wheeled_vehicle/Tire.h"

#include "motion/synmotion/SynApi.h"

namespace motion {
namespace synmotion {

class SYN_API AgentKey {
  public:
    AgentKey() : AgentKey(-1, -1) {}
    AgentKey(int node_id, int agent_id);
    AgentKey(const SynFlatBuffers::AgentKey* agent_key) : AgentKey(agent_key->node_id(), agent_key->agent_id()){};

    std::string GetKeyString() const;

    std::size_t operator()(const AgentKey& k) const { return k.m_unique_id; }
    bool operator==(const AgentKey& other) const { return m_unique_id == other.GetUniqueID(); }
    bool operator<(const AgentKey& other) const { return m_unique_id < other.GetUniqueID(); }

    int GetNodeID() const { return m_node_id; }
    int GetAgentID() const { return m_agent_id; }
    int GetUniqueID() const { return m_unique_id; }
    const SynFlatBuffers::AgentKey* const GetFlatbuffersKey() const;

  private:
    int m_node_id;
    int m_agent_id;
    int m_unique_id;
};

/// @addtogroup synmotion_flatbuffer
/// @{

/// Wrapper for several constructs that are common to many flatbuffer messages (Vectors, Quaternions, frames)
class SYN_API SynPose {
  public:
    ///@brief Construct a new Pose object
    SynPose(const MotionVector<>& mv = MotionVector<>(0, 0, 0), const MotionQuaternion<>& mq = MotionQuaternion<>(1, 0, 0, 0));

    ///@brief Construct a new Pose object
    SynPose(const MotionFrameMoving<>& frame);

    ///@brief Construct a new Pose object from a FlatBuffers pose object
    ///
    ///@param pose the FlatBuffers pose object
    SynPose(const SynFlatBuffers::Pose* pose);

    ///@brief Convert this pose object to a flatbuffers pose type
    ///
    ///@param builder the FlatBuffer builder used to construct messages
    ///@return flatbuffers::Offset<SynFlatBuffers::Pose> the flatbuffer pose
    flatbuffers::Offset<SynFlatBuffers::Pose> ToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const;

    MotionFrameMoving<>& GetFrame() { return m_frame; }

  private:
    MotionFrameMoving<> m_frame;
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
