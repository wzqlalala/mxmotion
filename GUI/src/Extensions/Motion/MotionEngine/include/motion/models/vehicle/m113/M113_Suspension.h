#ifndef M113_SUSPENSION_H
#define M113_SUSPENSION_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/tracked_vehicle/suspension/TranslationalDamperSuspensionBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Linear-damper M113 track suspension.
class MOTION_MODELS_API M113_Suspension : public MotionTranslationalDamperSuspension {
  public:
    M113_Suspension(const std::string& name, VehicleSide side, int index, bool use_bushings, bool has_shock);
    ~M113_Suspension();

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the idler subsystem reference frame.
    virtual const MotionVector<> GetLocation(PointId which) override;

    /// 返回 mass of the arm body.
    virtual double GetArmMass() const override { return m_arm_mass; }
    /// 返回 moments of inertia of the arm body.
    virtual const MotionVector<>& GetArmInertia() const override { return m_arm_inertia; }
    /// 返回一个 visualization radius for the arm body.
    virtual double GetArmVisRadius() const override { return m_arm_radius; }

    /// Return bushing data.
    virtual std::shared_ptr<MotionVehicleBushingData> getArmBushingData() const override { return m_bushing_data; }

    /// 返回 free (rest) angle of the spring element.
    virtual double GetSpringRestAngle() const override { return 0; }
    /// 返回 functor object for the torsional spring torque.
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetSpringTorqueFunctor() const override {
        return m_spring_torqueCB;
    }
    /// 返回 functor object for the translational shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> GetShockForceFunctor() const override { return m_shock_forceCB; }

  private:
    VehicleSide m_side;

    std::shared_ptr<MotionLinkRSDA::TorqueFunctor> m_spring_torqueCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shock_forceCB;
    std::shared_ptr<MotionVehicleBushingData> m_bushing_data;

    static const double m_arm_mass;
    static const MotionVector<> m_arm_inertia;
    static const double m_arm_radius;

    static const double m_torsion_a0;
    static const double m_torsion_k;
    static const double m_torsion_c;
    static const double m_torsion_t;

    static const double m_shock_c;
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
