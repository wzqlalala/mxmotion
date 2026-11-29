#ifndef MOTION_TRACK_SHOE_H
#define MOTION_TRACK_SHOE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/core/Exception.h"

namespace motion {
namespace vehicle {

class MotionTrackAssembly;

/// @addtogroup vehicle_tracked_shoe
/// @{

/// 基类 for a track shoe.
class MOTION_VEHICLE_API MotionTrackShoe : public MotionPart {
  public:
    virtual ~MotionTrackShoe();

    /// 返回 type of track shoe (guiding pin).
    /// A derived class must specify the type of track shoe (which must be
    /// consistent with the idler and road wheels in the containing track assembly.
    virtual GuidePinType GetType() const = 0;

    /// 获取 index of this track shoe within its containing track assembly.
    size_t GetIndex() const { return m_index; }

    /// 获取 shoe body.
    std::shared_ptr<MotionBody> GetShoeBody() const { return m_shoe; }

    /// Get track tension at this track shoe.
    /// Return is the force due to the connections of this track shoe, expressed in the track shoe reference frame.
    virtual MotionVector<> GetTension() const = 0;

    /// 返回 height of the track shoe.
    virtual double GetHeight() const = 0;

    /// 返回 pitch length of the track shoe.
    /// This quantity must agree with the pitch of the sprocket gear.
    virtual double GetPitch() const = 0;

    /// 返回 location for lateral contact with the sprocket, expressed in the shoe reference frame.
    /// This point, which must be in the median plane of the track shoe, is used to enforce lateral contact with the
    /// sprocket as a detracking prevention mechanism. For track shoes with a central guiding pin, this can be the
    /// center of the guiding pin collision shape.
    virtual MotionVector<> GetLateralContactPoint() const = 0;

    /// Return contact geometry and material for interaction with terrain.
    virtual MotionVehicleGeometry GetGroundContactGeometry() const { return MotionVehicleGeometry(); }

    /// Turn on/off collision flag for the shoe body.
    void SetCollide(bool val) { m_shoe->SetCollide(val); }

    /// Initialize this track shoe subsystem.
    /// The track shoe is created within the specified system and initialized
    /// at the specified location and orientation (expressed in the global frame).
    /// All actual work is deferred to derived classes (subsystem templates) which
    /// must create the bodies, joints, etc.  In addition, a derived class must set
    /// the track shoe body's identifier to BodyID::SHOES.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] handle to the 底盘 body
                            const MotionVector<>& location,             ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation          ///< [in] orientation relative to the 底盘 frame
                            ) = 0;

    /// 设置 index of this track shoe within its containing track assembly.
    void SetIndex(size_t index) { m_index = index; }

    /// Connect this track shoe to the specified neighbor.
    /// This function must be called only after all track shoes have been initialized.
    virtual void Connect(std::shared_ptr<MotionTrackShoe> next,  ///< [in] handle to the neighbor track shoe
                         MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                         MotionChassis* 底盘,                 ///< [in] associated 底盘
                         bool ccw                            ///< [in] track assembled in counter clockwise direction
                         ) = 0;

  protected:
    /// Construct a track shoe subsystem with given name.
    MotionTrackShoe(const std::string& name);

    size_t m_index;                  ///< index of this track shoe within its containing track assembly
    std::shared_ptr<MotionBody> m_shoe;  ///< handle to the shoe body

    friend class MotionTrackAssembly;
};

/// Vector of handles to track shoe subsystems.
typedef std::vector<std::shared_ptr<MotionTrackShoe> > MotionTrackShoeList;

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
