#ifndef MOTION_TRACKED_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H
#define MOTION_TRACKED_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H

#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"
#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_utils
/// @{

/// Customized Motion Irrlicht visualization system for 履带式车辆 simulation.
class MOTION_VEHICLE_API MotionTrackedVehicleVisualSystemIrrlicht : public MotionVehicleVisualSystemIrrlicht {
  public:
    /// Construct a 履带式车辆 Irrlicht visualization.
    MotionTrackedVehicleVisualSystemIrrlicht();

    ~MotionTrackedVehicleVisualSystemIrrlicht() {}

    /// Attach a vehicle to this Irrlicht tracked visualization system.
    virtual void AttachVehicle(vehicle::MotionVehicle* vehicle) override;

    /// Enable/disable rendering of track shoe body frames.
    void RenderTrackShoeFrames(VehicleSide side, bool state, double axis_length = 1);

    /// Enable/disable rendering of sprocket body frame.
    void RenderSprocketFrame(VehicleSide side, bool state, double axis_length = 1);

    /// Enable/disable rendering of idler body frame.
    void RenderIdlerFrame(VehicleSide side, bool state, double axis_length = 1);

  private:
    virtual void renderOtherGraphics() override;
    virtual void renderOtherStats(int left, int top) override;
    void renderContacts(const std::list<MotionTrackContactManager::ContactInfo>& lst,
                        const MotionColor& col,
                        bool normals,
                        bool forces,
                        double scale_normals,
                        double scale_forces);

    MotionTrackedVehicle* m_tvehicle;
    bool m_render_frame_shoes[2];
    bool m_render_frame_sprockets[2];
    bool m_render_frame_idlers[2];
    double m_axis_shoes[2];
    double m_axis_sprockets[2];
    double m_axis_idlers[2];
};

/// @} vehicle_tracked_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
