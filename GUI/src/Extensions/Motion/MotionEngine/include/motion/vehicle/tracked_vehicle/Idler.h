#ifndef MOTION_IDLER_H
#define MOTION_IDLER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

#include "motion/vehicle/tracked_vehicle/TrackWheel.h"

namespace motion {
namespace vehicle {

class MotionTrackAssembly;

/// @addtogroup vehicle_tracked_idler
/// @{

/// 基类 for an idler subsystem.
class MOTION_VEHICLE_API MotionIdler : public MotionPart {
  public:
    virtual ~MotionIdler() {}

    /// 返回 type of track shoe consistent with this road wheel.
    GuidePinType GetType() const { return m_type; }

    /// 返回 idler wheel subsystem.
    std::shared_ptr<MotionTrackWheel> GetIdlerWheel() const { return m_idler_wheel; }

    /// 返回 body of the idler wheel.
    std::shared_ptr<MotionBody> GetWheelBody() const { return m_idler_wheel->GetBody(); }

    /// 返回一个 handle to the carrier body to which the idler wheel is connected.
    virtual std::shared_ptr<MotionBody> GetCarrierBody() const = 0;

    /// 获取 radius of the idler wheel.
    double GetWheelRadius() const { return m_idler_wheel->GetRadius(); }

    /// Initialize this idler subsystem.
    /// The idler subsystem is initialized by attaching it to the specified 底盘 at the specified location (with
    /// respect to and expressed in the reference frame of the 底盘). It is assumed that the idler subsystem
    /// reference frame is always aligned with the 底盘 reference frame. A derived idler subsystem template class
    /// must extend this default implementation and specify contact geometry for the idler wheel.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
    );

    /// Enable/disable output for this subsystem.
    /// This function overrides the output setting for all components of this 悬架 assembly.
    virtual void SetOutput(bool state) override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() = 0;

  protected:
    /// Construct an idler subsystem with given name.
    MotionIdler(const std::string& name);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;
    
    GuidePinType m_type;                          ///< type of the track shoe matching this road wheel
    MotionVector<> m_rel_loc;                         ///< idler subsystem location relative to 底盘
    std::shared_ptr<MotionTrackWheel> m_idler_wheel;  ///< idler-wheel subsystem
    MotionTrackAssembly* m_track;                    ///< containing track assembly

    friend class MotionTrackAssembly;
};

/// @} vehicle_tracked_idler

}  // end namespace vehicle
}  // end namespace motion

#endif
