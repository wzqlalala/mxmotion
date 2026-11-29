#ifndef MOTION_TRACK_ASSEMBLY_BAND_BUSHING_H
#define MOTION_TRACK_ASSEMBLY_BAND_BUSHING_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblyBand.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBandBushingBase.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Definition of a continuous band track assembly using a bushing-based web
/// A track assembly consists of a sprocket, an idler (with tensioner mechanism),
/// a set of 悬架s (road-wheel assemblies), and a collection of track shoes.
/// This class defines the template for a track assembly using a web modeled as
/// multiple rigid segments connected with bushings.
class MOTION_VEHICLE_API MotionTrackAssemblyBandBushing : public MotionTrackAssemblyBand {
  public:
    /// Construct a bushing-based track assembly on the specified vehicle side.
    MotionTrackAssemblyBandBushing(const std::string& name,  ///< [in] name of the subsystem
                               VehicleSide side          ///< [in] assembly on left/right vehicle side
    );

    virtual ~MotionTrackAssemblyBandBushing() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackAssemblyBandBushing"; }

    /// 获取 number of track shoes.
    virtual size_t GetNumTrackShoes() const override { return m_shoes.size(); }

    /// 获取一个 handle to the specified track shoe subsystem.
    virtual std::shared_ptr<MotionTrackShoe> GetTrackShoe(size_t id) const override { return m_shoes[id]; }

  protected:
    MotionTrackShoeBandBushingList m_shoes;  ///< track shoes

  private:
    /// Assemble track shoes over wheels.
    /// Return true if the track shoes were initialized in a counter clockwise
    /// direction and false otherwise.
    virtual bool Assemble(std::shared_ptr<MotionBodyAuxRef> chassis) override final;

    /// Remove all track shoes from assembly.
    virtual void RemoveTrackShoes() override final;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
