#ifndef ROTATIONAL_DAMPER_SUSPENSION_H
#define ROTATIONAL_DAMPER_SUSPENSION_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/suspension/RotationalDamperSuspensionBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_悬架
/// @{

/// Torsion-bar 悬架 system using linear dampers constructed with data from
/// file (JSON format)
class MOTION_VEHICLE_API RotationalDamperSuspension : public MotionRotationalDamperSuspension {
  public:
    RotationalDamperSuspension(const std::string& filename, bool has_shock, bool lock_arm);
    RotationalDamperSuspension(const rapidjson::Document& d, bool has_shock, bool lock_arm);
    ~RotationalDamperSuspension();

    /// 返回 mass of the arm body.
    virtual double GetArmMass() const override { return m_arm_mass; }
    /// 返回 moments of inertia of the arm body.
    virtual const MotionVector<>& GetArmInertia() const override { return m_arm_inertia; }
    /// 返回一个 visualization radius for the arm body.
    virtual double GetArmVisRadius() const override { return m_arm_radius; }

    /// 返回 free (rest) angle of the spring element.
    virtual double GetSpringRestAngle() const override { return m_spring_rest_angle; }
    /// 返回 functor object for the torsional spring torque.
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetSpringTorqueFunctor() const override {
        return m_spring_torqueCB;
    }
    /// 返回 functor object for the torsional shock force.
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetShockTorqueCallback() const override {
        return m_shock_torqueCB;
    }

  private:
    virtual const MotionVector<> GetLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    double m_spring_rest_angle;
    std::shared_ptr<MotionLinkRSDA::TorqueFunctor> m_spring_torqueCB;
    std::shared_ptr<MotionLinkRSDA::TorqueFunctor> m_shock_torqueCB;

    MotionVector<> m_points[NUM_POINTS];

    double m_arm_mass;
    MotionVector<> m_arm_inertia;
    double m_arm_radius;
};

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
