#ifndef ANTIROLLBAR_RSD_H
#define ANTIROLLBAR_RSD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/antirollbar/AntirollBarRSDBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_antirollbar
/// @{

/// RSD antirollbar model constructed with data from file (JSON format).
class MOTION_VEHICLE_API AntirollBarRSD : public MotionAntirollBarRSD {
  public:
    AntirollBarRSD(const std::string& filename);
    AntirollBarRSD(const rapidjson::Document& d);
    ~AntirollBarRSD() {}

    virtual double getArmMass() const override { return m_arm_mass; }
    virtual MotionVector<> getArmInertia() override { return m_arm_inertia; }

    virtual double getArmLength() const override { return m_arm_length; }
    virtual double getArmWidth() const override { return m_arm_width; }
    virtual double getDroplinkHeight() const override { return m_link_height; }
    virtual double getArmRadius() const override { return m_arm_radius; }

    virtual double getSpringCoefficient() const override { return m_spring_coef; }
    virtual double getDampingCoefficient() const override { return m_damping_coef; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_arm_mass;
    MotionVector<> m_arm_inertia;

    double m_arm_length;
    double m_arm_width;
    double m_link_height;
    double m_arm_radius;

    double m_spring_coef;
    double m_damping_coef;
};

/// @} vehicle_wheeled_antirollbar

}  // end namespace vehicle
}  // end namespace motion

#endif
