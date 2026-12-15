#ifndef MOTION_TRACK_ASSEMBLY_SEGMENTED_H
#define MOTION_TRACK_ASSEMBLY_SEGMENTED_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/TrackAssembly.h"

#include "motion/physics/LinkRSDA.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// 基类 for segmented track assemblies.
/// Track shoes in such an assembly are modeled with one or more rigid bodies connected through joints or bushings.
class MOTION_VEHICLE_API MotionTrackAssemblySegmented : public MotionTrackAssembly {
  public:
    virtual ~MotionTrackAssemblySegmented() {}

    /// Enable/disable modeling of track bending stiffness.
    /// This function activates or deactivates the RSDA elements used to model bending stiffness.
    /// As such, it has no effect if a bending torque functor is not provided.
    void EnableTrackBendingStiffness(bool val);

    /// 返回 functor for calculating the torque that models track bending stiffness.
    /// If null, bending stiffness is not considered.
    std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetTorqueFunctor() const { return m_torque_funct; }

    /// Get parameters for modeling bushing in the track shoe connections.
    /// This data is ignored if using kinematic joints to connect the track shoes.
    std::shared_ptr<MotionVehicleBushingData> GetBushingData() const { return m_bushing_data; }

  protected:
    /// Default torque functor for implementing track bending stiffness.
    class MOTION_VEHICLE_API TrackBendingFunctor : public MotionLinkRSDA::TorqueFunctor {
      public:
        TrackBendingFunctor(double k, double c, double t = 0) : m_k(k), m_c(c), m_t(t) {}
        virtual double evaluate(double time, double angle, double vel, const MotionLinkRSDA& link) override;
      private:
        double m_k;
        double m_c;
        double m_t;
    };

    MotionTrackAssemblySegmented(const std::string& name,  ///< [in] name of the subsystem
                             VehicleSide side          ///< [in] assembly on left/right vehicle side
    );

    std::shared_ptr<MotionLinkRSDA::TorqueFunctor> m_torque_funct;  ///< torque for track bending stiffness
    std::shared_ptr<MotionVehicleBushingData> m_bushing_data;       ///< track pin bushings
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
