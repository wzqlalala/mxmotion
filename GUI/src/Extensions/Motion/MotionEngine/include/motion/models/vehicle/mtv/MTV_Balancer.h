#ifndef MTV_BALANCER_H
#define MTV_BALANCER_H

#include "motion/models/ApiModels.h"
#include "motion/vehicle/wheeled_vehicle/subchassis/BalancerBase.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// MTV balancer subsystem (installed on rear chassis).
class MOTION_MODELS_API MTV_Balancer : public MotionBalancer {
  public:
    MTV_Balancer(const std::string& name);

    virtual const MotionVector<> GetLocation(PointId which) override;

    virtual double GetBalancerBeamMass() const override { return m_beam_mass; }
    virtual const MotionVector<>& GetBalancerBeamInertia() const override { return m_beam_inertia; }
    virtual const double GetBalancerMaxPitch() const override { return m_beam_max_pitch; }
    virtual const MotionVector<>& GetBalancerBeamDimensions() const override { return m_beam_dimensions; }

  private:
    static const double m_beam_max_pitch;
    static const double m_beam_mass;
    static const MotionVector<> m_beam_inertia;
    static const MotionVector<> m_beam_dimensions;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
