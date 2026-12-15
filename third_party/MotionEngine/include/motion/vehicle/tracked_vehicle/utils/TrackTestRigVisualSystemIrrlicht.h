#ifndef MOTION_TRACK_TESTRIG_VISUAL_SYSTEM_IRRLICHT_H
#define MOTION_TRACK_TESTRIG_VISUAL_SYSTEM_IRRLICHT_H

#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"
#include "motion/vehicle/tracked_vehicle/test_rig/TrackTestRig.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_utils
/// @{

/// Customized Motion Irrlicht application for track test rig visualization.
class MOTION_VEHICLE_API MotionTrackTestRigVisualSystemIrrlicht : public MotionVehicleVisualSystemIrrlicht {
  public:
    /// Construct a track test rig Irrlicht application.
    MotionTrackTestRigVisualSystemIrrlicht();

    ~MotionTrackTestRigVisualSystemIrrlicht() {}

    /// Attach a vehicle to this Irrlicht track rig visualization system.
    virtual void AttachVehicle(vehicle::MotionVehicle* vehicle) override;

    /// Enable/disable rendering of track shoe body frames.
    void RenderTrackShoeFrames(bool state, double axis_length = 1);

    /// Enable/disable rendering of sprocket body frame.
    void RenderSprocketFrame(bool state, double axis_length = 1);

    /// Enable/disable rendering of idler body frame.
    void RenderIdlerFrame(bool state, double axis_length = 1);

  private:
    virtual void renderOtherGraphics() override;
    void renderContacts(const std::list<MotionTrackContactManager::ContactInfo>& lst,
                        const MotionColor& col,
                        bool normals,
                        bool forces,
                        double scale_normals,
                        double scale_forces);

    MotionTrackTestRig* m_rig;
    bool m_render_frame_shoes;
    bool m_render_frame_sprocket;
    bool m_render_frame_idler;
    double m_axis_shoes;
    double m_axis_sprocket;
    double m_axis_idler;
};

/// @} vehicle_tracked_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
