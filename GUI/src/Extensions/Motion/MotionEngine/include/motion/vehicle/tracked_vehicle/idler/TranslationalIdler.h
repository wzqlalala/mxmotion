#ifndef TRANSLATIONAL_IDLER_H
#define TRANSLATIONAL_IDLER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/idler/TranslationalIdlerBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_idler
/// @{

/// Translational idler model constructed with data from file (JSON format).
class MOTION_VEHICLE_API TranslationalIdler : public MotionTranslationalIdler {
  public:
    TranslationalIdler(const std::string& filename);
    TranslationalIdler(const rapidjson::Document& d);
    ~TranslationalIdler() {}

    virtual double GetCarrierMass() const override { return m_carrier_mass; }
    virtual const MotionVector<>& GetCarrierInertia() override { return m_carrier_inertia; }
    virtual double GetCarrierVisRadius() const override { return m_carrier_vis_radius; }

    virtual double GetPrismaticPitchAngle() const override { return m_pitch_angle; }

    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> GetTensionerForceCallback() const override { return m_tensionerForceCB; }
    virtual double GetTensionerFreeLength() const override { return m_tensioner_l0; }

  private:
    virtual const MotionVector<> GetLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];

    double m_carrier_mass;
    MotionVector<> m_carrier_inertia;

    double m_carrier_vis_radius;

    double m_pitch_angle;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_tensionerForceCB;
    double m_tensioner_l0;
};

/// @} vehicle_tracked_idler

}  // end namespace vehicle
}  // end namespace motion

#endif
