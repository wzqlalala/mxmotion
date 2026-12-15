#ifndef WHEELED_TRAILER_H
#define WHEELED_TRAILER_H

#include "motion/vehicle/wheeled_vehicle/WheeledTrailer.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled
/// @{

/// Wheeled trailer model constructed from a JSON specification file.
class MOTION_VEHICLE_API WheeledTrailer : public MotionWheeledTrailer {
  public:
    /// Create a wheeld trailer system from the provided JSON specification file.
    /// If indicated, the associated tires are also created (if specified in the JSON file).
    WheeledTrailer(MotionSystem* system, const std::string& filename, bool create_tires = true);

    ~WheeledTrailer() {}

    virtual int GetNumberAxles() const override { return m_num_axles; }

    virtual void Initialize(std::shared_ptr<MotionChassis> frontChassis) override;

  private:
    void Create(const std::string& filename, bool create_tires);

  private:
    int m_num_axles;                           // number of axles for this vehicle
    std::vector<MotionVector<> > m_suspLocations;  // locations of the suspensions relative to chassis
    std::vector<double> m_wheelSeparations;    // wheel separations for each axle
};

/// @} vehicle_wheeled

}  // end namespace vehicle
}  // end namespace motion

#endif
