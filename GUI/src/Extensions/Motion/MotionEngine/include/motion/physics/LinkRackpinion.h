#ifndef MOTION_LINKRACKPINION_H
#define MOTION_LINKRACKPINION_H

#include "motion/physics/LinkMate.h"

namespace motion {

/// Rack-pinion link between two body frames.
/// It correctly handles the direction of transmitted force
/// given the teeth pressure angle.

class MotionApi MotionLinkRackpinion : public MotionLinkMateGeneric {

  protected:
    double R;         ///< primitive radius of the pinion
    double alpha;     ///< inclination of action line
    double beta;      ///< helix angle
    double phase;     ///< mounting phase angle
    bool checkphase;  ///< keep gear always on phase

    double a1;  ///< continuous pinion rotation relative to the rack

    MotionVector<> contact_pt;

    MotionFrame<double> local_pinion;  ///< pinion shaft pos & dir (frame Z axis), relative to body1
    MotionFrame<double> local_rack;    ///< rack direction (frame X axis), relative to body2

  public:
    MotionLinkRackpinion();
    MotionLinkRackpinion(const MotionLinkRackpinion& other);
    virtual ~MotionLinkRackpinion() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkRackpinion* Clone() const override { return new MotionLinkRackpinion(*this); }

    using MotionLinkMateGeneric::Initialize;

    /// Initialize with the pinion shaft along frame 1 Z and the rack guide along frame 2 X.
    void Initialize(std::shared_ptr<MotionBodyFrame> pinion,
                    std::shared_ptr<MotionBodyFrame> rack,
                    bool frames_are_relative,
                    MotionFrame<> pinion_frame,
                    MotionFrame<> rack_frame) override;

    void Initialize(std::shared_ptr<MotionBodyFrame> pinion,
                    std::shared_ptr<MotionBodyFrame> rack,
                    bool points_are_relative,
                    MotionVector<> pinion_point,
                    MotionVector<> rack_point,
                    MotionVector<> pinion_frame_x,
                    MotionVector<> rack_frame_x) override;

    void Update(double mytime, bool update_assets = true) override;
    virtual void UpdateTime(double mytime) override;

    // data get/set

    /// 获取 primitive radius of the pinion.
    double GetPinionRadius() const { return R; }
    /// 设置 primitive radius of the pinion.
    void SetPinionRadius(double mR) { R = mR; }

    /// 获取 pressure angle (usually 20?for typical gears)
    double GetAlpha() const { return alpha; }
    /// 设置 pressure angle (usually 20?for typical gears)
    void SetAlpha(double mset) { alpha = mset; }

    /// 获取 angle of teeth in bevel gears (0?for spur gears)
    double GetBeta() const { return beta; }
    /// 设置 angle of teeth in bevel gears (0?for spur gears)
    void SetBeta(double mset) { beta = mset; }

    /// Pinion angle (radians) corresponding to the initial rack position when checking phase.
    double GetPhase() const { return phase; }
    /// 设置 initial phase of rotation of pinion respect to rack
    void SetPhase(double mset) { phase = mset; }

    /// If true, enforce check on exact phase between gears
    /// (otherwise after many simulation steps the phasing
    /// may be affected by numerical error accumulation).
    /// By default, it is turned off.
    /// Note that, to ensure the correct phasing during the many
    /// rotations, an algorithm will update an accumulator with total rotation
    /// values, which might be affected by loss of numerical precision
    /// after few thousands of revolutions; keep in mind this if you do
    /// real-time simulations which must run for many hours.
    void SetCheckphase(bool mset) { checkphase = mset; }
    bool GetCheckphase() const { return checkphase; }

    /// Get continuous pinion rotation relative to the rack, measured from the reference pose.
    double Get_a1() const { return a1; }
    /// Reset the angle and rack travel reference to the pose at the next update.
    void Reset_a1();

    /// Set pinion shaft position and direction, in body1-relative reference.
    /// The shaft direction is the Z axis of that frame.
    void SetPinionFrame(MotionFrame<double> mf);
    /// Get pinion shaft position and direction, in body1-relative reference.
    /// The shaft direction is the Z axis of that frame.
    MotionFrame<double> GetPinionFrame() const { return local_pinion; }

    /// Set rack position and direction, in body2-relative reference.
    /// The rack direction is the X axis of that frame.
    void SetRackFrame(MotionFrame<double> mf);
    /// Get rack position and direction, in body2-relative reference.
    /// The rack direction is the X axis of that frame.
    MotionFrame<double> GetRackFrame() const { return local_rack; }

    /// Get pinion shaft direction in absolute reference
    MotionVector<> GetAbsPinionDir();
    /// Get pinion position in absolute reference
    MotionVector<> GetAbsPinionPos();

    /// Get rack direction in absolute reference
    MotionVector<> GetAbsRackDir();
    /// Get rack position in absolute reference
    MotionVector<> GetAbsRackPos();

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    void CaptureMountingFrames();
    double rack_side = 0;  ///< +/-1 along the rack normal, or 0 before the first update
    double reference_angle = 0;
    double reference_travel = 0;
    double phase_residual = 0;
};

MOTION_CLASS_VERSION(MotionLinkRackpinion, 1)

}  // end namespace motion

#endif
