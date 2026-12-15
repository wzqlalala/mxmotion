#ifndef MROLE_VEHICLE_H
#define MROLE_VEHICLE_H

#include <vector>
#include "motion/core/Coordsys.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/System.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// 基类 for a mrole vehicle.
class MOTION_MODELS_API mrole_Vehicle : public MotionWheeledVehicle {
  public:
    virtual ~mrole_Vehicle() {}

    virtual int GetNumberAxles() const override { return 4; }

    virtual double GetWheelbase() const override { return 4.225; }  // front susp -> (susp3+susp4)/2
    virtual double GetMinTurningRadius() const override { return 9.1; }
    virtual double GetMaxSteeringAngle() const override { return 24.66 * MOTION_DEG_TO_RAD; }

    void SetInitWheelAngVel(const std::vector<double>& omega) {
        assert(omega.size() == 4);
        m_omega = omega;
    }

  protected:
    mrole_Vehicle(const std::string& name, MotionContactMethod contactMethod, DrivelineTypeWV driveType)
        : MotionWheeledVehicle(name, contactMethod), m_driveType(driveType), m_omega({0, 0, 0, 0}) {}

    mrole_Vehicle(const std::string& name, MotionSystem* system, DrivelineTypeWV driveType)
        : MotionWheeledVehicle(name, system), m_driveType(driveType), m_omega({0, 0, 0, 0}) {}

    DrivelineTypeWV m_driveType;
    std::vector<double> m_omega;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
