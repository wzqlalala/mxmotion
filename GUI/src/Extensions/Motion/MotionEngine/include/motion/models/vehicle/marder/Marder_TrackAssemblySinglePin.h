#ifndef MARDER_TRACK_ASSEMBLY_SINGLE_PIN_H
#define MARDER_TRACK_ASSEMBLY_SINGLE_PIN_H

#include <string>

#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblySinglePinBase.h"
#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Marder track assembly using single-pin track shoes.
class MOTION_MODELS_API Marder_TrackAssemblySinglePin : public MotionTrackAssemblySinglePin {
  public:
    Marder_TrackAssemblySinglePin(VehicleSide side, BrakeType brake_type);

    virtual const MotionVector<> GetSprocketLocation() const override;
    virtual const MotionVector<> GetIdlerLocation() const override;
    virtual const MotionVector<> GetRoadWhelAssemblyLocation(int which) const override;
    virtual const MotionVector<> GetRollerLocation(int which) const override;

  private:
    static const MotionVector<> m_sprocket_loc;
    static const MotionVector<> m_idler_loc;
    static const MotionVector<> m_susp_locs_L[6];
    static const MotionVector<> m_susp_locs_R[6];
    static const MotionVector<> m_supp_locs_L[3];
    static const MotionVector<> m_supp_locs_R[3];

    static const double m_right_x_offset;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
