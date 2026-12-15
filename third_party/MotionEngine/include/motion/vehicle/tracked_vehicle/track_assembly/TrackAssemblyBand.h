#ifndef MOTION_TRACK_ASSEMBLY_BAND_H
#define MOTION_TRACK_ASSEMBLY_BAND_H

#include <vector>

#include "motion/core/Vector2.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/TrackAssembly.h"
#include "motion/vehicle/tracked_vehicle/sprocket/SprocketBandBase.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Definition of a continuous band track assembly.
/// A track assembly consists of a sprocket, an idler (with tensioner mechanism),
/// a set of 悬架s (road-wheel assemblies), and a collection of track shoes.
/// This is the base class for continuous band track assembly using rigid tread.
/// 派生类es specify the actual template defintions, using different track shoes.
class MOTION_VEHICLE_API MotionTrackAssemblyBand : public MotionTrackAssembly {
  public:
    MotionTrackAssemblyBand(const std::string& name,  ///< [in] name of the subsystem
                        VehicleSide side          ///< [in] assembly on left/right vehicle side
                        )
        : MotionTrackAssembly(name, side) {}

    virtual ~MotionTrackAssemblyBand() {}

    /// 获取一个 handle to the sprocket.
    virtual std::shared_ptr<MotionSprocket> GetSprocket() const override { return m_sprocket; }

  protected:
    std::shared_ptr<MotionSprocketBand> m_sprocket;  ///< sprocket subsystem

    /// Assembly Algorithm Utility Functions
    bool FindAssemblyPoints(std::shared_ptr<MotionBodyAuxRef> chassis,
                            int num_shoes,
                            const std::vector<double>& connection_lengths,
                            std::vector<MotionVector2<>>& shoe_points);

    void FindCircleTangentPoints(
        MotionVector2<> Circle1Pos,  ///< Center Position of Circle 1
        double Circle1Rad,       ///< Radius of Circle 1
        MotionVector2<> Circle2Pos,  ///< Center Position of Circle 2
        double Circle2Rad,       ///< Radius of Circle 2
        MotionVector2<>& Tan1Pnt1,   ///< Point on Circle 1 for the first calculated outside tangent
        MotionVector2<>& Tan1Pnt2,   ///< Point on Circle 2 for the first calculated outside tangent
        MotionVector2<>& Tan2Pnt1,   ///< Point on Circle 1 for the second calculated outside tangent
        MotionVector2<>& Tan2Pnt2    ///< Point on Circle 2 for the second calculated outside tangent
    );
    void CheckCircleCircle(
        bool& found,  ///< Does an intersection point exist between the circle formed by StartingPoint and Radius with
                      ///< the current circle belt feature
        MotionVector2<>& Point,  ///< Intersection Point, if it exists between the circle formed by StartingPoint and Radius
                             ///< with the current circle belt feature
        MotionMatrixDynamic<>& Features,  ///< Table with the tagent or arc information for the entire belt wrap
        int FeatureIdx,               ///< Current belt feature to check the intersection of
        MotionVector2<>& StartingPoint,   ///< Current Point on the belt wrap
        double Radius                 ///< Length of the current belt segment that needs to be placed on the belt wrap
    );
    void CheckCircleLine(
        bool& found,  ///< Does an intersection point exist between the circle formed by StartingPoint and Radius with
                      ///< the current circle belt feature
        MotionVector2<>& Point,  ///< Intersection Point, if it exists between the circle formed by StartingPoint and Radius
                             ///< with the current circle belt feature
        MotionMatrixDynamic<>& Features,  ///< Table with the tagent or arc information for the entire belt wrap
        int FeatureIdx,               ///< Current belt feature to check the intersection of
        MotionVector2<>& StartingPoint,   ///< Current Point on the belt wrap
        double Radius                 ///< Length of the current belt segment that needs to be placed on the belt wrap
    );

    double m_sprocket_offset;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
