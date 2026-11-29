#ifndef MOTION_FIALATIRE_H
#define MOTION_FIALATIRE_H

#include <vector>

#include "motion/physics/Body.h"
#include "motion/assets/CylinderShape.h"

#include "motion/vehicle/wheeled_vehicle/tire/ForceElementTire.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Fiala based 轮胎模型.
class MOTION_VEHICLE_API MotionFialaTire : public MotionForceElementTire {
  public:
    MotionFialaTire(const std::string& name);

    virtual ~MotionFialaTire() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "FialaTire"; }

    /// Add visualization assets for the rigid tire subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the rigid tire subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// 获取 tire width.
    /// For a Fiala tire, this is the unloaded tire radius.
    virtual double GetRadius() const override { return m_unloaded_radius; }

    /// 获取 width of the tire.
    virtual double GetWidth() const override { return m_width; }

    /// Get visualization width.
    virtual double GetVisualizationWidth() const { return m_width; }

    /// 获取 tire slip angle computed internally by the Fiala model (in radians).
    /// The reported value will be similar to that reported by MotionTire::GetSlipAngle.
    double GetSlipAngle_internal() const { return m_states.alpha; }

    /// 获取 tire longitudinal slip computed internally by the Fiala model.
    /// The reported value will be different from that reported by MotionTire::GetLongitudinalSlip
    /// because MotionFialaTire uses the loaded tire radius for its calculation.
    double GetLongitudinalSlip_internal() const { return m_states.kappa; }

    /// Get the camber angle for the Fiala 轮胎模型 (in radians).
    /// MotionFialaTire does not calculate its own camber angle. This value is the same as that
    /// reported by MotionTire::GetCamberAngle.
    double GetCamberAngle_internal() { return GetCamberAngle(); }

    /// 获取 tire deflection.
    virtual double GetDeflection() const override { return m_data.depth; }

    /// Generate basic tire plots.
    /// This function creates a Gnuplot script file with the specified name.
    void WritePlots(const std::string& plFileName, const std::string& plTireFormat);

  protected:
    /// 设置 parameters in the Fiala model.
    virtual void SetFialaParams() = 0;

    /// Calculate Patch Forces
    void FialaPatchForces(double& fx, double& fy, double& mz, double kappa, double alpha, double fz);

    /// Fiala 轮胎模型 parameters

    double m_unloaded_radius;
    double m_width;
    double m_rolling_resistance;
    double m_c_slip;
    double m_c_alpha;
    double m_u_min;
    double m_u_max;
    double m_relax_length_x;
    double m_relax_length_y;

    // Fiala extensions from ADAMS/Car user source example and TMeasy
    double m_mu;    ///< Actual friction coefficient of the road
    double m_mu_0;  ///< Local friction coefficient of the road for given parameters

    /// Switch for dynamic mode (relaxation)
    bool m_dynamic_mode;
    double m_time;        // actual system time
    double m_time_trans;  // end of start transient

    /// Initialize this tire by associating it to the specified wheel.
    virtual void Initialize(std::shared_ptr<MotionWheel> wheel) override;

    /// Update the state of this tire system at the current time.
    virtual void Synchronize(double time,              ///< [in] current time
                             const MotionTerrain& terrain  ///< [in] reference to the terrain system
                             ) override;

    /// Advance the state of this tire by the specified time step.
    virtual void Advance(double step) override;

    struct TireStates {
        double kappa;   // Contact Path - Stationary Longitudinal Slip State (Kappa)
        double alpha;   // Contact Path - Stationary Side Slip State (Alpha)
        double abs_vx;  // Longitudinal speed
        double abs_vt;  // Longitudinal transport speed
        double vsx;     // Longitudinal slip velocity
        double vsy;     // Lateral slip velocity = Lateral velocity
        double omega;   // Wheel angular velocity about its spin axis (temporary for debug)
        double Fx_l;
        double Fy_l;
        MotionVector<> disc_normal;  // temporary for debug
    };

    TireStates m_states;
    std::shared_ptr<MotionCylinderShape> m_cyl_shape;  ///< visualization cylinder asset
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
