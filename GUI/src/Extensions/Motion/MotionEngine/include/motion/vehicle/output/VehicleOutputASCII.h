#ifndef MOTION_VEHICLE_OUTPUT_ASCII_H
#define MOTION_VEHICLE_OUTPUT_ASCII_H

#include <string>
#include <fstream>

#include "motion/vehicle/VehicleOutput.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// ASCII text vehicle output database.
class MOTION_VEHICLE_API MotionVehicleOutputASCII : public MotionVehicleOutput {
  public:
    MotionVehicleOutputASCII(const std::string& filename);
    ~MotionVehicleOutputASCII();

  private:
    virtual void WriteTime(int frame, double time) override;
    virtual void WriteSection(const std::string& name) override;

    virtual void WriteBodies(const std::vector<std::shared_ptr<MotionBody>>& bodies) override;
    virtual void WriteAuxRefBodies(const std::vector<std::shared_ptr<MotionBodyAuxRef>>& bodies) override;
    virtual void WriteMarkers(const std::vector<std::shared_ptr<MotionMarker>>& markers) override;
    virtual void WriteShafts(const std::vector<std::shared_ptr<MotionShaft>>& shafts) override;
    virtual void WriteJoints(const std::vector<std::shared_ptr<MotionLink>>& joints) override;
    virtual void WriteCouples(const std::vector<std::shared_ptr<MotionShaftsCouple>>& couples) override;
    virtual void WriteLinSprings(const std::vector<std::shared_ptr<MotionLinkTSDA>>& springs) override;
    virtual void WriteRotSprings(const std::vector<std::shared_ptr<MotionLinkRSDA>>& springs) override;
    virtual void WriteBodyLoads(const std::vector<std::shared_ptr<MotionLoadBodyBody>>& loads) override;

    std::ofstream m_stream;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
