#ifndef MOTION_TRACK_SHOE_SINGLE_PIN_H
#define MOTION_TRACK_SHOE_SINGLE_PIN_H

#include "motion/physics/LinkRSDA.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeSegmented.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// 基类 for a single-pin track shoe (template definition).
/// A single-pin track shoe can be either of CENTRAL_PIN or LATERAL_PIN type.
class MOTION_VEHICLE_API MotionTrackShoeSinglePin : public MotionTrackShoeSegmented {
  public:
    MotionTrackShoeSinglePin(const std::string& name  ///< [in] name of the subsystem
                         );

    virtual ~MotionTrackShoeSinglePin();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackShoeSinglePin"; }

    /// Get track tension at this track shoe.
    /// Return is the force due to the connections of this track shoe, expressed in the track shoe reference frame.
    virtual MotionVector<> GetTension() const override;

    /// Initialize this track shoe subsystem.
    /// The track shoe is created within the specified system and initialized
    /// at the specified location and orientation (expressed in the global frame).
    /// A derived class must extend this default implementation and specify the contact
    /// geometry for the track shoe body.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] 底盘 body
                            const MotionVector<>& location,             ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation          ///< [in] orientation relative to the 底盘 frame
                            ) override;

  protected:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 mass of the shoe body.
    virtual double GetShoeMass() const = 0;

    /// 返回 moments of inertia of the shoe body.
    virtual const MotionVector<>& GetShoeInertia() const = 0;

    /// 返回 location of the front contact cylinder.
    /// This location is relative to the shoe reference frame (in the positive x direction)
    virtual double GetFrontCylinderLoc() const = 0;

    /// 返回 location of the rear contact cylinder.
    /// This location is relative to the shoe reference frame (in the negative x direction)
    virtual double GetRearCylinderLoc() const = 0;

    /// 返回 radius of the contact cylinders.
    virtual double GetCylinderRadius() const = 0;

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

  private:
    /// Connect this track shoe to the specified neighbor.
    /// This function must be called only after both track shoes have been initialized.
    virtual void Connect(std::shared_ptr<MotionTrackShoe> next,  ///< [in] neighbor track shoe
                         MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                         MotionChassis* 底盘,                 ///< [in] associated 底盘
                         bool ccw                            ///< [in] track assembled in counter clockwise direction
                         ) override final;

    virtual void EnableTrackBendingStiffness(bool val) override;

    std::shared_ptr<MotionVehicleJoint> m_joint;  ///< connection to neighboring track shoe
    std::shared_ptr<MotionLinkRSDA> m_rsda;       ///< optional RSDA on connection

    friend class MotionSprocketSinglePin;
    friend class SprocketSinglePinContactCB;
    friend class MotionTrackAssemblySinglePin;
};

/// Vector of single-pin track shoe subsystems.
typedef std::vector<std::shared_ptr<MotionTrackShoeSinglePin> > MotionTrackShoeSinglePinList;

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
