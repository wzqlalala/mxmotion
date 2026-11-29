#ifndef BALANCER_H
#define BALANCER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/subchassis/BalancerBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_sub底盘
/// @{

/// Balancer sub底盘 system constructed with data from file.
class MOTION_VEHICLE_API Balancer : public MotionBalancer {
  public:
    Balancer(const std::string& filename);
    Balancer(const rapidjson::Document& d);
    ~Balancer();

    virtual double GetBalancerBeamMass() const override { return m_beam_mass; }
    virtual const MotionVector<>& GetBalancerBeamInertia() const override { return m_beam_inertia; }
    virtual const double GetBalancerMaxPitch() const override { return m_beam_max_pitch; }
    virtual const MotionVector<>& GetBalancerBeamDimensions() const override { return m_beam_dimensions; }

    virtual std::shared_ptr<MotionVehicleBushingData> GetBushingData() const override { return m_bushingData; }

  private:
    virtual const MotionVector<> GetLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];
    double m_beam_max_pitch;
    double m_beam_mass;
    MotionVector<> m_beam_inertia;
    MotionVector<> m_beam_dimensions;

    std::shared_ptr<MotionVehicleBushingData> m_bushingData;
};

/// @} vehicle_wheeled_sub底盘

}  // end namespace vehicle
}  // end namespace motion

#endif
