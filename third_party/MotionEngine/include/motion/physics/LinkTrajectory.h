#ifndef MOTION_LINKTRAJECTORY_H
#define MOTION_LINKTRAJECTORY_H

#include "motion/geometry/Line.h"
#include "motion/physics/LinkLock.h"

namespace motion {

/// MotionLinkTrajectory class.
/// This class implements the 'point on an imposed trajectory' constraint.
/// It can be used also to simulate the imposed motion of objects in space
/// (for motion capture, for example).

class MotionApi MotionLinkTrajectory : public MotionLinkLockLock {

  protected:
    std::shared_ptr<MotionFunction> space_fx;  ///< function providing the time history of the trajectory parameter
    std::shared_ptr<geometry::MotionLine> trajectory_line;  ///< line for the trajectory.
    bool modulo_s;                                      ///< modulation

  public:
    MotionLinkTrajectory();
    MotionLinkTrajectory(const MotionLinkTrajectory& other);
    virtual ~MotionLinkTrajectory() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkTrajectory* Clone() const override { return new MotionLinkTrajectory(*this); }

    /// 获取 address of the function s=s(t) telling
    /// how the curvilinear parameter of the trajectory changes in time.
    std::shared_ptr<MotionFunction> Get_space_fx() const { return space_fx; }

    /// 设置 function s=s(t) telling how the curvilinear parameter
    /// of the trajectory changes in time.
    void Set_space_fx(std::shared_ptr<MotionFunction> m_funct);

    /// Tells that the s in  s=s(t)  function will be wrapped in 0..1 if it is outside 0..1
    void Set_modulo_one_fx(bool mmod) { modulo_s = mmod; }

    /// 获取 address of the trajectory line
    std::shared_ptr<geometry::MotionLine> Get_trajectory_line() const { return trajectory_line; }

    /// 设置 trajectory line (take ownership - does not copy line)
    void Set_trajectory_line(std::shared_ptr<geometry::MotionLine> mline);

    /// Use this function after link creation, to initialize the link from
    /// two joined rigid bodies.
    /// Both rigid bodies must belong to the same MotionSystem.
    /// Two markers will be created and added to the rigid bodies (later,
    /// you can use GetMarker1() and GetMarker2() to access them.
    /// Marker2 will stay in origin of body2. Trajectory is considered relative to body2.
    void Initialize(std::shared_ptr<MotionBody> mbody1,  ///< first  body to join (the one that follows the trajectory)
                    std::shared_ptr<MotionBody> mbody2,  ///< second body to join (the one that contains the trajectory)
                    const MotionVector<>& mpos1,         ///< position of the 'following point' on body1, relative to coordinate of body1.
                    std::shared_ptr<geometry::MotionLine> mline  ///< the line on mbody2 to be followed by point mpos1 of mbody1
                    );

    /// Overrides the parent class function. Here it moves the
    /// constraint mmain marker tangent to the line.
    virtual void UpdateTime(double mytime) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    using MotionLinkMarkers::Initialize;
};

MOTION_CLASS_VERSION(MotionLinkTrajectory,0)

}  // end namespace motion

#endif
