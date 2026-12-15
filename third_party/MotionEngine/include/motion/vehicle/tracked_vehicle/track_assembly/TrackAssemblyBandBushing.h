#ifndef TRACK_ASSEMBLY_BAND_BUSHING_H
#define TRACK_ASSEMBLY_BAND_BUSHING_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblyBandBushingBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Band-bushing track assembly model constructed from a JSON specification file
class MOTION_VEHICLE_API TrackAssemblyBandBushing : public MotionTrackAssemblyBandBushing {
  public:
    TrackAssemblyBandBushing(const std::string& filename);
    TrackAssemblyBandBushing(const rapidjson::Document& d);
    ~TrackAssemblyBandBushing() {}

    virtual const MotionVector<> GetSprocketLocation() const override { return m_sprocket_loc; }
    virtual const MotionVector<> GetIdlerLocation() const override { return m_idler_loc; }
    virtual const MotionVector<> GetRoadWhelAssemblyLocation(int which) const override { return m_susp_locs[which]; }
    virtual const MotionVector<> GetRollerLocation(int which) const override { return m_roller_locs[which]; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    void ReadSprocket(const std::string& filename, int output);
    void ReadTrackShoes(const std::string& filename, int num_shoes, int output);

    int m_num_susp;
    int m_num_rollers;
    int m_num_track_shoes;

    MotionVector<> m_sprocket_loc;
    MotionVector<> m_idler_loc;
    std::vector<MotionVector<>> m_susp_locs;
    std::vector<MotionVector<>> m_roller_locs;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
