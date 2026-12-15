#ifndef MOTION_PAC89TIRE_H
#define MOTION_PAC89TIRE_H

#include <vector>

#include "motion/physics/Body.h"
#include "motion/assets/CylinderShape.h"

#include "motion/vehicle/wheeled_vehicle/tire/ForceElementTire.h"
#include "motion/vehicle/Terrain.h"

// The following undef is required in order to compile in conda-forge
// on OSX for Python 3.6 (somehow termios.h gets included and defines
// B0 to be 0, leading to a syntax error).
// see https://github.com/projectchrono/chrono/pull/222
#undef B0

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Pacjeka 89 轮胎模型.
class MOTION_VEHICLE_API MotionPac89Tire : public MotionForceElementTire {
  public:
    MotionPac89Tire(const std::string& name);

    virtual ~MotionPac89Tire() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "Pac89Tire"; }

    /// Add visualization assets for the rigid tire subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the rigid tire subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// 获取 tire radius.
    virtual double GetRadius() const override { return m_states.R_eff; }

    /// 设置 limit for camber angle (in degrees).  Default: 3 degrees.
    void SetGammaLimit(double gamma_limit) { m_gamma_limit = gamma_limit; }

    /// 获取 width of the tire.
    virtual double GetWidth() const override { return m_width; }

    /// 获取 tire deflection
    virtual double GetDeflection() const override { return m_data.depth; }

    /// Get visualization width.
    virtual double GetVisualizationWidth() const { return m_width; }

    /// 获取 slip angle used in Pac89 (expressed in radians).
    /// The reported value will have opposite sign to that reported by MotionTire::GetSlipAngle
    /// because MotionPac89 uses internally a different frame convention.
    double GetSlipAngle_internal() const { return m_states.cp_side_slip; }

    /// 获取 longitudinal slip used in Pac89.
    /// The reported value will be similar to that reported by MotionTire::GetLongitudinalSlip.
    double GetLongitudinalSlip_internal() const { return m_states.cp_long_slip; }

    /// 获取 camber angle used in Pac89 (expressed in radians).
    /// The reported value will be similar to that reported by MotionTire::GetCamberAngle.
    double GetCamberAngle_internal() { return m_gamma * MOTION_DEG_TO_RAD; }

  protected:
    /// 设置 parameters in the Pac89 model.
    virtual void SetPac89Params() = 0;

    double m_kappa;  ///< longitudinal slip (percentage)
    double m_alpha;  ///< slip angle (degrees)
    double m_gamma;  ///< camber angle (degrees)

    double m_gamma_limit;  ///< limit camber angle (degrees)

    /// Road friction
    double m_mu;
    /// Tire reference friction
    double m_mu0;

    /// Pac89 轮胎模型 parameters
    double m_unloaded_radius;
    double m_width;
    double m_rolling_resistance;
    double m_lateral_stiffness;
    VehicleSide m_measured_side;

    struct PacCoeff {
        double A0;
        double A1;
        double A2;
        double A3;
        double A4;
        double A5;
        double A6;
        double A7;
        double A8;
        double A9;
        double A10;
        double A11;
        double A12;
        double A13;

        double B0;
        double B1;
        double B2;
        double B3;
        double B4;
        double B5;
        double B6;
        double B7;
        double B8;
        double B9;
        double B10;

        double C0;
        double C1;
        double C2;
        double C3;
        double C4;
        double C5;
        double C6;
        double C7;
        double C8;
        double C9;
        double C10;
        double C11;
        double C12;
        double C13;
        double C14;
        double C15;
        double C16;
        double C17;
    };

    PacCoeff m_PacCoeff;

    /// Initialize this tire by associating it to the specified wheel.
    virtual void Initialize(std::shared_ptr<MotionWheel> wheel) override;

    /// Update the state of this tire system at the current time.
    virtual void Synchronize(double time,              ///< [in] current time
                             const MotionTerrain& terrain  ///< [in] reference to the terrain system
                             ) override;

    /// Advance the state of this tire by the specified time step.
    virtual void Advance(double step) override;

    struct ContactData {
        bool in_contact;      // true if disc in contact with terrain
        MotionCoordsys<> frame;   // contact frame (x: long, y: lat, z: normal)
        MotionVector<> vel;       // relative velocity expressed in contact frame
        double normal_force;  // magnitude of normal contact force
        double depth;         // penetration depth
    };

    struct TireStates {
        double cp_long_slip;     // Contact Path - Longitudinal Slip State (Kappa)
        double cp_side_slip;     // Contact Path - Side Slip State (Alpha)
        double vx;               // Longitudinal speed
        double vsx;              // Longitudinal slip velocity
        double vsy;              // Lateral slip velocity = Lateral velocity
        double omega;            // Wheel angular velocity about its spin axis
        double R_eff;            // Effective Radius
        MotionVector<> disc_normal;  //(temporary for debug)
    };

    TireStates m_states;
    std::shared_ptr<MotionCylinderShape> m_cyl_shape;  ///< visualization cylinder asset
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
