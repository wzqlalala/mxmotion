#ifndef SEDAN_AI_DRIVER
#define SEDAN_AI_DRIVER

#include "motion/vehicle/driver/AIDriverBase.h"
#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

class MOTION_MODELS_API Sedan_AIDriver : public MotionAIDriver {
  public:
    Sedan_AIDriver(MotionVehicle& vehicle);
    ~Sedan_AIDriver() {}

    /// 返回 value of the vehicle steering input (in [-1,+1]) given the desired front and rear wheel angles.
    /// The underlying assumption is of Ackermann steering of a bicycle 模型.
    /// This implementation ignores the rear angle (always 0 for a front steering vehicle with Ackermann geometry)
    /// and uses a simple linear interpolation from max angle right to max angle left.
    /// Note that the Motion::Vehicle ISO reference frame convention implies that a positive front angle corresponds
    /// to a turn to the left (i.e., positive value of vehicle steering input).
    virtual double CalculateSteering(double front_axle_angle, double rear_axle_angle) override;

  private:
    static const double m_max_front_angle;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
