#ifndef GENERIC_FIALA_TIRE_H
#define GENERIC_FIALA_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/FialaTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Fiala tire 模型 for a generic vehicle.
class MOTION_MODELS_API Generic_FialaTire : public MotionFialaTire {
  public:
    Generic_FialaTire(const std::string& name);
    ~Generic_FialaTire() {}

    virtual double GetNormalStiffnessForce(double depth) const override;
    virtual double GetNormalDampingForce(double depth, double velocity) const override;

    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void SetFialaParams() override;

  private:
    static const double m_normalStiffness;
    static const double m_normalDamping;
    static const double m_mass;
    static const MotionVector<> m_inertia;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
