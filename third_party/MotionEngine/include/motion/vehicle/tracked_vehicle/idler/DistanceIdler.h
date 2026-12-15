#ifndef DISTANCE_IDLER_H
#define DISTANCE_IDLER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/idler/DistanceIdlerBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_idler
/// @{

/// Distance idler model constructed with data from file (JSON format).
class MOTION_VEHICLE_API DistanceIdler : public MotionDistanceIdler {
  public:
    DistanceIdler(const std::string& filename);
    DistanceIdler(const rapidjson::Document& d);
    ~DistanceIdler() {}

    virtual double GetCarrierMass() const override { return m_carrier_mass; }
    virtual const MotionVector<>& GetCarrierInertia() override { return m_carrier_inertia; }
    virtual double GetCarrierVisRadius() const override { return m_carrier_vis_radius; }

    virtual double GetTensionerExtensionTime() const override { return m_tensioner_time; }
    virtual double GetTensionerDistance() const override { return m_tensioner_dist; }

  private:
    virtual const MotionVector<> GetLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];

    double m_carrier_mass;
    MotionVector<> m_carrier_inertia;

    double m_carrier_vis_radius;

    double m_pitch_angle;

    double m_tensioner_time;
    double m_tensioner_dist;
};

/// @} vehicle_tracked_idler

}  // end namespace vehicle
}  // end namespace motion

#endif
