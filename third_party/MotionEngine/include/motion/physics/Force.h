#ifndef MOTION_FORCE_H
#define MOTION_FORCE_H

#include <cfloat>
#include <memory.h>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "motion/core/Log.h"
#include "motion/core/Math.h"
#include "motion/functions/Function.h"
#include "motion/physics/Object.h"

namespace motion {

// Forward reference
class MotionBody;

/// Forces are objects which must be attached to rigid bodies in order
/// to apply torque or force to such body. MotionForce objects are able to
/// represent either forces and torques, depending on a flag.

class MotionApi MotionForce : public MotionObj {
  public:
    /// Types of force application
    enum ForceType { FORCE, TORQUE };

    /// Reference for position frame
    enum ReferenceFrame { BODY, WORLD };

    /// Reference for alignment
    enum AlignmentFrame { BODY_DIR, WORLD_DIR };

  public:
    MotionForce();
    MotionForce(const MotionForce& other);
    ~MotionForce() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionForce* Clone() const override { return new MotionForce(*this); }

    /// 返回 parent body (the force belongs to this 刚体)
    MotionBody* GetBody() { return Body; }
    /// 设置 parent body (the force belongs to this 刚体)
    void SetBody(MotionBody* newRB) { Body = newRB; }

    /// 设置 mode (force or torque)
    void SetMode(ForceType m_mode) { mode = m_mode; }
    ForceType GetMode() const { return mode; }

    /// 设置 alignment method.
    /// The force will rotate together with this reference.
    void SetAlign(AlignmentFrame m_align) { align = m_align; }
    AlignmentFrame GetAlign() const { return align; }

    /// 设置 alignment method.
    /// The force application point will follow this reference.
    void SetFrame(ReferenceFrame m_frame) {
        frame = m_frame;
        SetVpoint(vpoint);
    }
    ReferenceFrame GetFrame() const { return frame; }

    /// 获取 application point, in absolute coordinates.
    MotionVector<> GetVpoint() const { return vpoint; }
    /// 获取 application point, in 刚体 coordinates.
    MotionVector<> GetVrelpoint() const { return vrelpoint; }

    /// 设置 application point, in absolute coordinates.
    void SetVpoint(MotionVector<> mypoint);
    /// 设置 application point, in 刚体 coordinates.
    void SetVrelpoint(MotionVector<> myrelpoint);

    /// 获取 force (or torque) direction, in absolute coordinates.
    MotionVector<> GetDir() const { return vdir; }
    /// 获取 force (or torque) direction, in 刚体 coordinates.
    MotionVector<> GetRelDir() const { return vreldir; }
    /// 设置 force (or torque) direction, in absolute coordinates.
    void SetDir(MotionVector<> newf);
    /// 设置 force (or torque) direction, in 刚体 coordinates.
    void SetRelDir(MotionVector<> newf);

    /// Sets force (or torque) modulus.
    void SetMforce(double newf);
    /// Gets force (or torque) modulus.
    double GetMforce() const { return mforce; }

    /// Sets a function for time-modulation of the force.
    void SetModulation(std::shared_ptr<MotionFunction> m_funct) { modula = m_funct; }
    std::shared_ptr<MotionFunction> GetModulation() const { return modula; }

    /// Sets a function for time dependency of position (on x axis)
    void SetMove_x(std::shared_ptr<MotionFunction> m_funct) { move_x = m_funct; }
    std::shared_ptr<MotionFunction> GetMove_x() const { return move_x; }
    /// Sets a function for time dependency of position (on y axis)
    void SetMove_y(std::shared_ptr<MotionFunction> m_funct) { move_y = m_funct; }
    std::shared_ptr<MotionFunction> GetMove_y() const { return move_y; }
    /// Sets a function for time dependency of position (on z axis)
    void SetMove_z(std::shared_ptr<MotionFunction> m_funct) { move_z = m_funct; }
    std::shared_ptr<MotionFunction> GetMove_z() const { return move_z; }

    /// Sets a function for time dependency of force X component.
    void SetF_x(std::shared_ptr<MotionFunction> m_funct) { f_x = m_funct; }
    std::shared_ptr<MotionFunction> GetF_x() const { return f_x; }
    /// Sets a function for time dependency of force Y component.
    void SetF_y(std::shared_ptr<MotionFunction> m_funct) { f_y = m_funct; }
    std::shared_ptr<MotionFunction> GetF_y() const { return f_y; }
    /// Sets a function for time dependency of force Z component.
    void SetF_z(std::shared_ptr<MotionFunction> m_funct) { f_z = m_funct; }
    std::shared_ptr<MotionFunction> GetF_z() const { return f_z; }

    /// 获取 instant force vector -or torque vector- in absolute coordinates.
    MotionVector<> GetForce() const { return force; }
    /// 获取 instant force vector -or torque vector- in 刚体 coordinates.
    MotionVector<> GetRelForce() const { return relforce; }
    /// 获取 instant force vector -or torque vector- modulus.
    double GetForceMod() const { return force.Length(); }

    /// Gets force-torque applied to 刚体, as lagrangian generalized force (7x1 matrix).
    const MotionVectorN<double, 7>& GetQf() const { return Qf; }
    /// Gets force-torque applied to 刚体, as force vector (in absol.coords)
    /// and torque vector (in body coords).
    void GetBodyForceTorque(MotionVector<>& body_force, MotionVector<>& body_torque) const;

    //
    // UPDATING
    //

    void UpdateTime(double mytime);
    void UpdateState();
    void Update(double mytime);

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    MOTION_ENUM_MAPPER_BEGIN(ForceType);
    MOTION_ENUM_VAL(FORCE);
    MOTION_ENUM_VAL(TORQUE);
    MOTION_ENUM_MAPPER_END(ForceType);

    MOTION_ENUM_MAPPER_BEGIN(ReferenceFrame);
    MOTION_ENUM_VAL(BODY);
    MOTION_ENUM_VAL(WORLD);
    MOTION_ENUM_MAPPER_END(ReferenceFrame);

    MOTION_ENUM_MAPPER_BEGIN(AlignmentFrame);
    MOTION_ENUM_VAL(BODY_DIR);
    MOTION_ENUM_VAL(WORLD_DIR);
    MOTION_ENUM_MAPPER_END(AlignmentFrame);

  private:
    MotionBody* Body;  ///< object of application

    ForceType mode;        ///< force or torque
    ReferenceFrame frame;  ///< fix position in body csys or world csys
    AlignmentFrame align;  ///< fix direction in body csys or world csys

    MotionVector<> vpoint;     ///< absolute point of application
    MotionVector<> vrelpoint;  ///< relative point of application

    std::shared_ptr<MotionFunction> move_x;  ///< motion x (abs or rel, depends on 'frame')
    std::shared_ptr<MotionFunction> move_y;  ///< motion y  ""
    std::shared_ptr<MotionFunction> move_z;  ///< motion z  ""
    MotionVector<> restpos;                  ///< t=0 position (abs or rel, depends on 'frame')

    std::shared_ptr<MotionFunction> f_x;  ///< fv strengh x (abs or rel, see 'align')
    std::shared_ptr<MotionFunction> f_y;  ///< fv strengh y  ""
    std::shared_ptr<MotionFunction> f_z;  ///< fv strengh z  ""

    double mforce;                       ///< fm scalar force strenght
    std::shared_ptr<MotionFunction> modula;  ///< scalar force fm modulation

    MotionVector<> vdir;     ///< force/torque abs.direction
    MotionVector<> vreldir;  ///< force/torque rel direction

    MotionVector<> force;     ///< TOTAL force vect (abs.coord) = fm*vdir +fx+fy+fz
    MotionVector<> relforce;  ///< TOTAL force vect (rel.coord) = fm*vdir +fx+fy+fz

    MotionVectorN<double, 7> Qf;  ///< Lagrangian force
};

MOTION_CLASS_VERSION(MotionForce, 0)

}  // end namespace motion

#endif
