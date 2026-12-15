#ifndef MARDER_IDLER_H
#define MARDER_IDLER_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/tracked_vehicle/idler/TranslationalIdlerBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Idler and tensioner 模型 for the Marder vehicle.
class MOTION_MODELS_API Marder_Idler : public MotionTranslationalIdler {
  public:
    Marder_Idler(const std::string& name, VehicleSide side);
    ~Marder_Idler() {}

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the idler subsystem reference frame.
    virtual const MotionVector<> GetLocation(PointId which) override;

    /// 返回 mass of the carrier body.
    virtual double GetCarrierMass() const override { return m_carrier_mass; }
    /// 返回 moments of inertia of the carrier body.
    virtual const MotionVector<>& GetCarrierInertia() override { return m_carrier_inertia; }
    /// 返回一个 visualization radius for the carrier body.
    virtual double GetCarrierVisRadius() const override { return m_carrier_radius; }

    /// 返回 pitch angle of the prismatic joint.
    virtual double GetPrismaticPitchAngle() const override { return 0; }

    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> GetTensionerForceCallback() const override {
        return m_tensionerForceCB;
    }

    /// 返回 free length for the tensioner spring.
    virtual double GetTensionerFreeLength() const override { return m_tensioner_l0; }

  private:
    VehicleSide m_side;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_tensionerForceCB;

    static const double m_carrier_mass;
    static const MotionVector<> m_carrier_inertia;
    static const double m_carrier_radius;

    static const double m_tensioner_l0;
    static const double m_tensioner_k;
    static const double m_tensioner_c;
    static const double m_tensioner_f;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
