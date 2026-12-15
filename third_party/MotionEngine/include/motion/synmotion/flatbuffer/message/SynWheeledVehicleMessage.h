#ifndef SYN_WHEELED_VEHICLE_MESSAGE_H
#define SYN_WHEELED_VEHICLE_MESSAGE_H

#include "motion/synmotion/flatbuffer/message/SynMessage.h"

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_flatbuffer
/// @{

/// State class that holds state information for a SynWheeledVehicle
class SYN_API SynWheeledVehicleStateMessage : public SynMessage {
  public:
    SynWheeledVehicleStateMessage();

    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    SynWheeledVehicleStateMessage(AgentKey source_key, AgentKey destination_key);

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    // -------------------------------------------------------------------------------

    ///@brief 设置 state variables
    ///
    ///@param time simulation time
    ///@param chassis vehicle's chassis pose
    ///@param wheels vector of the vehicle's wheel poses
    void SetState(double time, SynPose chassis, std::vector<SynPose> wheels);

    // -------------------------------------------------------------------------------

    SynPose chassis;              ///< vehicle's chassis pose
    std::vector<SynPose> wheels;  ///< vector of vehicle's wheels
};

// ------------------------------------------------------------------------------------

/// Description class that holds description information for a SynWheeledVehicle
class SYN_API SynWheeledVehicleDescriptionMessage : public SynMessage {
  public:
    ///@brief Constructor
    ///
    ///@param source_key the id of the source to which the message is sent from
    ///@param destination_key the id of the destination to which the message is sent to
    ///@param json the json specification file used to create an agent
    SynWheeledVehicleDescriptionMessage(AgentKey source_key = AgentKey(),
                                        AgentKey destination_key = AgentKey(),
                                        const std::string& json = "");

    ///@brief Converts a received flatbuffer message to a SynMessage
    ///
    ///@param message the flatbuffer message to convert to a SynMessage
    virtual void ConvertFromFlatBuffers(const SynFlatBuffers::Message* message) override;

    ///@brief Converts this object to a flatbuffer message
    ///
    ///@param builder a flatbuffer builder to construct the message with
    ///@return FlatBufferMessage the constructed flatbuffer message
    virtual FlatBufferMessage ConvertToFlatBuffers(flatbuffers::FlatBufferBuilder& builder) const override;

    // -------------------------------------------------------------------------------

    ///@brief 设置 visualization files from a JSON specification file
    ///
    ///@param filename the json specification file
    void SetZombieVisualizationFilesFromJSON(const std::string& filename);

    ///@brief 设置 visualization files used for zombie visualization
    ///
    ///@param chassis_vis_file filename for the chassis zombie visualization
    ///@param wheel_vis_file filename for the wheel zombie visualization
    ///@param tire_vis_file filename for the tire zombie visualization
    void SetVisualizationFiles(const std::string& chassis_vis_file,
                               const std::string& wheel_vis_file,
                               const std::string& tire_vis_file);

    ///@brief 设置 total number of wheels for this vehicle
    ///
    ///@param num_wheels the total number of wheels on the vehicle
    void SetNumWheels(int num_wheels);

    // -------------------------------------------------------------------------------

    std::string json = "";  ///< the json specification file that is used to create an agent

    std::string chassis_vis_file = "";  ///< file name for chassis zombie visualization
    std::string wheel_vis_file = "";    ///< file name for wheel zombie visualization
    std::string tire_vis_file = "";     ///< file name for tire zombie visualization

    int num_wheels = 0;  ///< number of wheels the zombie vehicle has
};

/// @} synmotion_flatbuffer

}  // namespace synmotion
}  // namespace motion

#endif
