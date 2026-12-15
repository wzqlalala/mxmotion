#ifndef MOTION_VEHICLE_OUTPUT_H
#define MOTION_VEHICLE_OUTPUT_H

#include <vector>
#include <string>

#include "motion/vehicle/ApiVehicle.h"

#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/Marker.h"
#include "motion/physics/Shaft.h"
#include "motion/physics/Link.h"
#include "motion/physics/ShaftsCouple.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LoadsBody.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// 基类 for a vehicle output database.
class MOTION_VEHICLE_API MotionVehicleOutput {
  public:
    enum Type {
        ASCII,  ///< ASCII text
        JSON,   ///< JSON
        HDF5    ///< HDF-5
    };

    MotionVehicleOutput() {}
    virtual ~MotionVehicleOutput() {}

    virtual void WriteTime(int frame, double time) = 0;

    virtual void WriteSection(const std::string& name) = 0;

    virtual void WriteBodies(const std::vector<std::shared_ptr<MotionBody>>& bodies) = 0;
    virtual void WriteAuxRefBodies(const std::vector<std::shared_ptr<MotionBodyAuxRef>>& bodies) = 0;
    virtual void WriteMarkers(const std::vector<std::shared_ptr<MotionMarker>>& markers) = 0;
    virtual void WriteShafts(const std::vector<std::shared_ptr<MotionShaft>>& shafts) = 0;
    virtual void WriteJoints(const std::vector<std::shared_ptr<MotionLink>>& joints) = 0;
    virtual void WriteCouples(const std::vector<std::shared_ptr<MotionShaftsCouple>>& couples) = 0;
    virtual void WriteLinSprings(const std::vector<std::shared_ptr<MotionLinkTSDA>>& springs) = 0;
    virtual void WriteRotSprings(const std::vector<std::shared_ptr<MotionLinkRSDA>>& springs) = 0;
    virtual void WriteBodyLoads(const std::vector<std::shared_ptr<MotionLoadBodyBody>>& loads) = 0;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
