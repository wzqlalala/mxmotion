#ifndef GENERIC_ANTIROLLBAR_RSD_H
#define GENERIC_ANTIROLLBAR_RSD_H

#include "motion/vehicle/wheeled_vehicle/antirollbar/AntirollBarRSDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Anti-roll bar subsystem for a generic vehicle.
class MOTION_MODELS_API Generic_AntirollBarRSD : public MotionAntirollBarRSD {
  public:
    Generic_AntirollBarRSD(const std::string& name);
    ~Generic_AntirollBarRSD() {}

    virtual double getArmMass() const override { return m_arm_mass; }
    virtual MotionVector<> getArmInertia() override { return m_arm_inertia; }

    virtual double getArmLength() const override { return m_arm_length; }
    virtual double getArmWidth() const override { return m_arm_width; }
    virtual double getDroplinkHeight() const override { return m_droplink_height; }
    virtual double getArmRadius() const override { return m_arm_radius; }

    virtual double getSpringCoefficient() const override { return m_spring_coef; }
    virtual double getDampingCoefficient() const override { return m_damping_coef; }

  private:
    static const double m_arm_mass;
    static const MotionVector<> m_arm_inertia;
    static const double m_arm_length;
    static const double m_arm_width;
    static const double m_droplink_height;
    static const double m_arm_radius;
    static const double m_spring_coef;
    static const double m_damping_coef;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
