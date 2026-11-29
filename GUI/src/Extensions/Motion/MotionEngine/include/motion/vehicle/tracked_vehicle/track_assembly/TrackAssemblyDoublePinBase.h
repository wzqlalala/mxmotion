#ifndef MOTION_TRACK_ASSEMBLY_DOUBLE_PIN_H
#define MOTION_TRACK_ASSEMBLY_DOUBLE_PIN_H

#include <vector>

#include "motion/core/Vector2.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblySegmented.h"
#include "motion/vehicle/tracked_vehicle/sprocket/SprocketDoublePinBase.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeDoublePinBase.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Definition of a double-pin track assembly.
/// A track assembly consists of a sprocket, an idler (with tensioner mechanism),
/// a set of 悬架s (road-wheel assemblies), and a collection of track shoes.
/// This class defines the template for a track assembly using double-pin track shoes.
class MOTION_VEHICLE_API MotionTrackAssemblyDoublePin : public MotionTrackAssemblySegmented {
  public:
    MotionTrackAssemblyDoublePin(const std::string& name,  ///< [in] name of the subsystem
                             VehicleSide side          ///< [in] assembly on left/right vehicle side
    );

    virtual ~MotionTrackAssemblyDoublePin() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackAssemblyDoublePin"; }

    /// 获取 number of track shoes.
    virtual size_t GetNumTrackShoes() const override { return m_shoes.size(); }

    /// 获取一个 handle to the sprocket.
    virtual std::shared_ptr<MotionSprocket> GetSprocket() const override { return m_sprocket; }

    /// 获取一个 handle to the specified track shoe subsystem.
    virtual std::shared_ptr<MotionTrackShoe> GetTrackShoe(size_t id) const override { return m_shoes[id]; }

  protected:
    std::shared_ptr<MotionSprocketDoublePin> m_sprocket;  ///< sprocket subsystem
    MotionTrackShoeDoublePinList m_shoes;                 ///< track shoes

  private:
    /// Assemble track shoes over wheels.
    /// Return true if the track shoes were initialized in a counter clockwise
    /// direction and false otherwise.
    virtual bool Assemble(std::shared_ptr<MotionBodyAuxRef> chassis) override final;

    /// Remove all track shoes from assembly.
    virtual void RemoveTrackShoes() override final;

    /// 工具函数 function to create the bodies of the specified track shoe with the given configuration. This version
    /// specifies locations and orientations for the shoe and connector bodies separately (in 2D, in the (x-z) plane).
    void CreateTrackShoe(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< associated vehicle 底盘
                         size_t index,                           ///< index of track shoe within assembly
                         MotionVector2<> ps,                         ///< (x-z) location of shoe body
                         MotionVector2<> pc,                         ///< (x-z) location of connector body
                         double as,                              ///< shoe body angle
                         double ac                               ///< connector body angle
    );

    double m_sprocket_offset;
    double m_connector_offset;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
