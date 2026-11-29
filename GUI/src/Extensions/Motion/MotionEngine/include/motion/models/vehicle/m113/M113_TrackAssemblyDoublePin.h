#ifndef M113_TRACK_ASSEMBLY_DOUBLE_PIN_H
#define M113_TRACK_ASSEMBLY_DOUBLE_PIN_H

#include <string>

#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblyDoublePinBase.h"
#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// M113 track assembly using double-pin track shoes.
class MOTION_MODELS_API M113_TrackAssemblyDoublePin : public MotionTrackAssemblyDoublePin {
  public:
    M113_TrackAssemblyDoublePin(VehicleSide side,
                                DoublePinTrackShoeType topology,
                                BrakeType brake_type,
                                bool use_track_bushings,
                                bool use_suspension_bushings,
                                bool use_track_RSDA);

    virtual const MotionVector<> GetSprocketLocation() const override;
    virtual const MotionVector<> GetIdlerLocation() const override;
    virtual const MotionVector<> GetRoadWhelAssemblyLocation(int which) const override;

  private:
    static const MotionVector<> m_sprocket_loc;
    static const MotionVector<> m_idler_loc;
    static const MotionVector<> m_susp_locs_L[5];
    static const MotionVector<> m_susp_locs_R[5];
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
