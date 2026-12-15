#ifndef SYN_CONTROLLER_FUNCTIONS_H
#define SYN_CONTROLLER_FUNCTIONS_H

#include <tuple>

#include "motion/synmotion/flatbuffer/message/SynSPATMessage.h"
#include "motion/synmotion/flatbuffer/message/SynApproachMessage.h"

#ifdef SENSOR
#include "motion/sensor/sensors/LidarSensor.h"
#endif

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_controller
/// @{

/// @param p point that the distance is computed from
/// @param l1 one end of the line
/// @param l2 other end of the line
double DistanceToLine(MotionVector<> p, MotionVector<> l1, MotionVector<> l2);

/// @brief front, back and width define a box, check if pos is inside that box
/// @param pos vector position to be checked against the box
/// @param front vector position, line between this and back divides the box into two rectangles
/// @param back vector defining the back center of the box rectangle
/// @param width i.e. box_area = width * (front - back).length
bool IsInsideBox(MotionVector<> pos, MotionVector<> front, MotionVector<> back, double width);

/// @brief Checks if pos is inside the (assumed convex) quadrilateral defined by vectors for each vertex
bool IsInsideQuad(MotionVector<> pos, MotionVector<> sp1, MotionVector<> sp2, MotionVector<> cp3, MotionVector<> cp4);

/// @brief Compute barycentric coordinates (u, v, w) for point p with respect to triangle (a, b, c)
void Barycentric(MotionVector<> p, MotionVector<> a, MotionVector<> b, MotionVector<> c, double& u, double& v, double& w);

/// @brief update inside_box, dist and current_* variables based on info from a MAP message
/// @param synmsg must be castable to type SynMAPMessage
/// @param veh_pos current GREF vector location of the vehicle
/// @param rank of the vehicle we are checking
/// @param[in,out] inside_box whether the vehicle was in the stopping box for this particular lane
/// @param[in,out] current_lane if we're in a box, which lane that belonged to
/// @param[in,out] current_approach if we're in a box, which approach that belonged to
/// @param[in,out] current_intersection if we're in a box, which intersection that belonged to
/// @param[in,out] dist if vehicle is in box, how far is the vehicle from the box's stopping point (front of the box)
void UpdateLaneInfoFromMAP(std::shared_ptr<SynMessage> synmsg,
                           MotionVector<> veh_pos,
                           const int& rank,
                           bool& inside_box,
                           int& current_lane,
                           int& current_approach,
                           int& current_intersection,
                           double& dist);

/// @brief update current_lane, inside_box and dist based on info from an Approach Message
void UpdateInsideBoxFromApproachMessage(std::shared_ptr<SynApproachMessage> app_msg,
                                        MotionVector<> veh_pos,
                                        int& current_lane,
                                        bool& inside_box,
                                        double& dist);

/// @brief calls UpdateInsideBoxFromApproachMessage
void UpdateInsideBoxFromMessage(std::shared_ptr<SynMessage> synmsg,
                                MotionVector<> veh_pos,
                                int& current_lane,
                                bool& inside_box,
                                double& dist);

/// @brief Given an intersection, approach and lane, parse a SPAT message (synmsg) and return the lane color
LaneColor GetLaneColorFromMessage(std::shared_ptr<SynMessage> synmsg,
                                  const int intersection,
                                  const int approach,
                                  const int lane);

#ifdef SENSOR
/// @brief Refresh passed lidar data, and search the resulting point cloud for points closer than min_val
double GetProximityToPointCloud(std::shared_ptr<sensor::MotionLidarSensor> lidar,
                                double min_val,
                                &sensor::UserDIBUfferPtr recent_lidar_data);
#endif

/// @} synmotion_controller

}  // namespace synmotion
}  // namespace motion

#endif  // SYN_CONTROLLER_FUNCTIONS_H
