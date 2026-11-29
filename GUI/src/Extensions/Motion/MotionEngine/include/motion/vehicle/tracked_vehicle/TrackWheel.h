#ifndef MOTION_TRACK_WHEEL_H
#define MOTION_TRACK_WHEEL_H

#include "motion/physics/System.h"
#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/LinkLock.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

class MotionTrackAssembly;

/// @addtogroup vehicle_tracked_悬架
/// @{

/// 基类 for a track wheel subsystem.
class MOTION_VEHICLE_API MotionTrackWheel : public MotionPart {
  public:
    virtual ~MotionTrackWheel();

    /// 返回 type of track shoe consistent with this track wheel.
    virtual GuidePinType GetType() const = 0;

    /// 获取一个 handle to the wheel body.
    std::shared_ptr<MotionBody> GetBody() const { return m_wheel; }

    /// 获取一个 handle to the revolute joint.
    std::shared_ptr<MotionLinkLockRevolute> GetRevolute() const { return m_revolute; }

    /// 返回 mass of the track wheel body.
    virtual double GetMass() const = 0;

    /// 返回 moments of inertia of the track wheel body.
    virtual const MotionVector<>& GetInertia() = 0;

    /// 获取 radius of the track wheel.
    virtual double GetRadius() const = 0;

    /// 返回 total width of the track wheel.
    virtual double GetWidth() const = 0;

    /// Turn on/off collision flag for the track wheel (default: true).
    void SetCollide(bool val) { m_wheel->SetCollide(val); }

    /// Initialize this track wheel subsystem.
    /// The track wheel subsystem is initialized by attaching it to the specified
    /// carrier body at the specified location (with respect to and expressed in the
    /// reference frame of the 底盘). It is assumed that the track wheel subsystem
    /// reference frame is always aligned with the 底盘 reference frame.
    /// A derived track wheel subsystem template class must extend this default
    /// implementation and specify contact geometry for the track wheel.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            std::shared_ptr<MotionBody> carrier,     ///< [in] carrier body
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
    );

    /// Log current constraint violations.
    void LogConstraintViolations();

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

  protected:
    /// Construct a road-wheel subsystem with given name.
    MotionTrackWheel(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) = 0;

    virtual void Output(MotionVehicleOutput& database) const override;

    std::shared_ptr<MotionBody> m_wheel;                 ///< track wheel body
    std::shared_ptr<MotionLinkLockRevolute> m_revolute;  ///< wheel revolute joint
    std::shared_ptr<MotionMaterialSurface> m_material;   ///< contact material;
    MotionTrackAssembly* m_track;                        ///< containing track assembly

    friend class MotionTrackAssembly;
};

/// Vector of track wheel subsystems.
typedef std::vector<std::shared_ptr<MotionTrackWheel> > MotionTrackWheelList;

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
