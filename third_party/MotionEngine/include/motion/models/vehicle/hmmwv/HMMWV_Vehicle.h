#ifndef HMMWV_VEHICLE_H
#define HMMWV_VEHICLE_H

#include <vector>
#include "motion/core/Coordsys.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/System.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// 基类 for a HMMWV vehicle.
class MOTION_MODELS_API HMMWV_Vehicle : public MotionWheeledVehicle {
  public:
    virtual ~HMMWV_Vehicle() {}

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 3.378; }
    virtual double GetMinTurningRadius() const override { return 7.62; }
    virtual double GetMaxSteeringAngle() const override { return 30.23 * MOTION_DEG_TO_RAD; }

    void SetInitWheelAngVel(const std::vector<double>& omega) {
        assert(omega.size() == 4);
        m_omega = omega;
    }

  protected:
    HMMWV_Vehicle(const std::string& name, MotionContactMethod contactMethod, DrivelineTypeWV driveType)
        : MotionWheeledVehicle(name, contactMethod), m_driveType(driveType), m_omega({0, 0, 0, 0}) {}

    HMMWV_Vehicle(const std::string& name, MotionSystem* system, DrivelineTypeWV driveType)
        : MotionWheeledVehicle(name, system), m_driveType(driveType), m_omega({0, 0, 0, 0}) {}

    DrivelineTypeWV m_driveType;
    std::vector<double> m_omega;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
