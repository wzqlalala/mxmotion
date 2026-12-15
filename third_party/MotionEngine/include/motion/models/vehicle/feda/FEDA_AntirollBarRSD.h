#ifndef FEDA_ANTIROLLBAR_RSD_H
#define FEDA_ANTIROLLBAR_RSD_H

#include "motion/vehicle/wheeled_vehicle/antirollbar/AntirollBarRSDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// Anti-roll bar subsystem for a FEDA vehicle.
class MOTION_MODELS_API FEDA_AntirollBarRSD : public MotionAntirollBarRSD {
  public:
    FEDA_AntirollBarRSD(const std::string& name);
    ~FEDA_AntirollBarRSD() {}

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

/// @} vehicle_模型s_feda

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
