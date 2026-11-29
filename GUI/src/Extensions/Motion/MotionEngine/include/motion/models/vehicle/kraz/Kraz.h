#ifndef KRAZ_H
#define KRAZ_H

#include "motion/models/ApiModels.h"

#include "motion/models/vehicle/kraz/Kraz_tractor.h"
#include "motion/models/vehicle/kraz/Kraz_tractor_Powertrain.h"
#include "motion/models/vehicle/kraz/Kraz_tractor_Tire.h"
#include "motion/models/vehicle/kraz/Kraz_trailer.h"
#include "motion/models/vehicle/kraz/Kraz_trailer_Tire.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Definition of the Kraz 64431 semi-trailer truck assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 for the tractor, the powertrain and tires for the tractor,
/// as well as the trailer and its tires.
class MOTION_MODELS_API Kraz {
  public:
    Kraz();
    Kraz(MotionSystem* system);
    ~Kraz();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetInitPosition(const MotionCoordsys<>& pos) { m_initPos = pos; }
    void SetInitFwdVel(double fwdVel) { m_initFwdVel = fwdVel; }
    void SetInitWheelAngVel(const std::vector<double>& omega) { m_initOmega = omega; }

    void SetTireStepSize(double step_size) { m_tire_step_size = step_size; }

    MotionSystem* GetSystem() const { return m_tractor->GetSystem(); }
    MotionWheeledVehicle& GetTractor() const { return *m_tractor; }
    std::shared_ptr<MotionChassis> GetTractorChassis() const { return m_tractor->GetChassis(); }
    std::shared_ptr<MotionBodyAuxRef> GetTractorChassisBody() const { return m_tractor->GetChassisBody(); }
    std::shared_ptr<MotionPowertrain> GetPowertrain() const { return m_tractor->GetPowertrain(); }
    MotionWheeledTrailer& GetTrailer() const { return *m_trailer; }

    void Initialize();

    void SetChassisVisualizationType(VisualizationType vis_tractor, VisualizationType vis_trailer);
    void SetSuspensionVisualizationType(VisualizationType vis_tractor, VisualizationType vis_trailer);
    void SetSteeringVisualizationType(VisualizationType vis);
    void SetWheelVisualizationType(VisualizationType vis_tractor, VisualizationType vis_trailer);
    void SetTireVisualizationType(VisualizationType vis_tractor, VisualizationType vis_trailer);

    void Synchronize(double time, const DriverInputs& driver_inputs, const MotionTerrain& terrain);
    void Advance(double step);

  private:
    MotionContactMethod m_contactMethod;
    CollisionType m_chassisCollisionType;
    bool m_fixed;

    double m_tire_step_size;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    MotionSystem* m_system;
    Kraz_tractor* m_tractor;
    Kraz_trailer* m_trailer;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
