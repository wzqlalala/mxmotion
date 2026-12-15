#ifndef M113_TRACK_ASSEMBLY_RIGID_ANCF_CB_H
#define M113_TRACK_ASSEMBLY_RIGID_ANCF_CB_H

#include <string>

#include "motion/models/ApiModels.h"
#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblyBandANCFBase.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// M113 continuous band track assembly subsystem using rigid-link track shoes.
class MOTION_MODELS_API M113_TrackAssemblyBandANCF : public MotionTrackAssemblyBandANCF {
  public:
    M113_TrackAssemblyBandANCF(VehicleSide side,
                               BrakeType brake_type,
                               MotionTrackShoeBandANCF::ElementType element_type,
                               bool constrain_curvature,
                               int num_elements_length,
                               int num_elements_width,
                               bool use_suspension_bushings);

    virtual const MotionVector<> GetSprocketLocation() const override;
    virtual const MotionVector<> GetIdlerLocation() const override;
    virtual const MotionVector<> GetRoadWhelAssemblyLocation(int which) const override;

  private:
    /// Create the contact material for the web mesh, consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;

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
