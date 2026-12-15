#ifndef MOTION_ASSIS_CONNECTOR_TORSION_H
#define MOTION_ASSIS_CONNECTOR_TORSION_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/chassis/ChassisConnectorTorsionBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Torsion 底盘 connector model constructed with data from file (JSON format).
class MOTION_VEHICLE_API ChassisConnectorTorsion : public MotionChassisConnectorTorsion {
  public:
    ChassisConnectorTorsion(const std::string& filename);
    ChassisConnectorTorsion(const rapidjson::Document& d);
    ~ChassisConnectorTorsion() {}

    /// 返回 torsion stiffness of the 底盘.
    virtual double GetTorsionStiffness() const override { return m_torsion_stiffness; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_torsion_stiffness;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
