#ifndef MOTION_MARKER_H
#define MOTION_MARKER_H

#include <cstdlib>
#include <iostream>

#include "motion/core/FrameMoving.h"
#include "motion/core/Log.h"
#include "motion/core/Math.h"
#include "motion/functions/Function.h"
#include "motion/physics/Object.h"

namespace motion {

// Forward reference
class MotionBody;

/// Markers are auxiliary reference frames which belong to rigid bodies and move
/// together with them. Most often, markers are used as references to build
/// MotionLink() constraints between two rigid bodies.
/// The MotionMarker objects allow also to user-define a motion law of marker respect
/// to parent MotionBody, if needed to represent imposed trajectories etc.

class MotionApi MotionMarker : public MotionObj, public MotionFrameMoving<double> {

  public:
    enum eMotionMarkerMotion {
        M_MOTION_FUNCTIONS = 0,  ///< marker uses its own x, y, z functions
        M_MOTION_KEYFRAMED = 1,  ///< marker moved via external key frames (derivatives obtained with BDF)
        M_MOTION_EXTERNAL = 2,   ///< marker moved via external functions (derivatives provided)
    };

  private:
    eMotionMarkerMotion motion_type;  ///< type of marker motion

    std::shared_ptr<MotionFunction> motion_X;    ///< user imposed motion for X coord, body relative
    std::shared_ptr<MotionFunction> motion_Y;    ///< user imposed motion for Y coord, body relative
    std::shared_ptr<MotionFunction> motion_Z;    ///< user imposed motion for Z coord, body relative
    std::shared_ptr<MotionFunction> motion_ang;  ///< user imposed angle rotation about axis
    Vector motion_axis;      ///< this is the axis for the user imposed rotation

    MotionBody* Body;  ///< points to parent body

    Coordsys rest_coord;  ///< relative resting position for function=0.
    Coordsys origin_coord;  ///< marker���ȫ�ֳ�ʼλ��

    Coordsys last_rel_coord;     ///< These values are set for each marker update, and are
    Coordsys last_rel_coord_dt;  ///< used internally to guess if there's some external routine
    double last_time;            ///< which moves the marker, so marker motion is guessed by BDF.

    /// Absolute position of frame (expressed in absolute coordinate system).
    /// Computed at each Update() call; Useful for efficiency reasons.
    MotionFrameMoving<double> abs_frame;  ///< absolute frame position

    MOTION_ENUM_MAPPER_BEGIN(eMotionMarkerMotion);
    MOTION_ENUM_VAL(M_MOTION_FUNCTIONS);
    MOTION_ENUM_VAL(M_MOTION_KEYFRAMED);
    MOTION_ENUM_VAL(M_MOTION_EXTERNAL);
    MOTION_ENUM_MAPPER_END(eMotionMarkerMotion);

  public:
    MotionMarker();
    MotionMarker(const std::string& name,
             MotionBody* body,
             const MotionCoordsys<>& rel_pos,
             const MotionCoordsys<>& rel_pos_dt,
             const MotionCoordsys<>& rel_pos_dtdt);
    MotionMarker(const MotionMarker& other);
    ~MotionMarker();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMarker* Clone() const override { return new MotionMarker(*this); }

    /// 获取 address of the parent 刚体.
    MotionBody* GetBody() const { return Body; }
    /// 设置 parent 刚体.
    void SetBody(MotionBody* newRB) { Body = newRB; }

    /// Set body-relative coord. and update auxiliary variables
    /// Also, current position becomes the 'resting position' coordinates
    /// for the current time.
    void Impose_Rel_Coord(const Coordsys& m_coord);

    /// 设置一个bsolute coordinates  and update auxiliary variables
    /// Also, current position becomes the 'resting position' coordinates
    /// for the current time.
    void Impose_Abs_Coord(const Coordsys& m_coord);

    /// 获取 'resting position' (that is, the position which the
    /// marker should have when the x,y,z motion laws are at time=0).
    const Coordsys& GetRest_Coord() const { return rest_coord; }

    const Coordsys& GetmarkerOrigin_Coord() const { return origin_coord; }

    void SetmarkerOrigin_Coord(const MotionVector<>& mpos) { origin_coord.pos = mpos; }

    //
    // Body-relative coordinates
    //

    // No functions here...
    //  In order to get/set  body-relative coordinates,
    // you can use the methods of the MotionFrameMoving parent
    // class: for example use  my_marker->SetCoord(newpos) to
    // impose a new position&rotation, etc.
    //  NOTE!! after each modification of the frame position,
    // speed, acceleration etc., you should remember to call UpdateState()
    // if you want to kee updated also the absolute coordinates , ie. the
    // auxiliary structure to get with GetAbsFrame().

    //
    // Absolute coordinates (auxiliary data)
    //

    /// Get reference to the inner 'absolute frame' auxiliary
    /// coordinates. This object (coordinates/speeds/accel. of marker
    /// expressed in absolute coordinates) is useful for performance
    /// reasons. Note! it is updated only after each Update() function.
    const MotionFrameMoving<double>& GetAbsFrame() const { return abs_frame; }

    /// 获取 translation and rotation (as a MotionCoordsys) of the marker
    /// respect to the absolute coordinates.
    const Coordsys& GetAbsCoord() const { return abs_frame.GetCoord(); }

    /// 获取 speed of translation and rotation (as a derived MotionCoordsys)
    /// of the marker respect to the absolute coordinates.
    const Coordsys& GetAbsCoord_dt() const { return abs_frame.GetCoord_dt(); }

    /// 获取 acceleration of translation and rotation (as a derived MotionCoordsys)
    /// of the marker respect to the absolute coordinates.
    const Coordsys& GetAbsCoord_dtdt() const { return abs_frame.GetCoord_dtdt(); }

    /// 设置 translation and rotation (as a MotionCoordsys) of the marker
    /// respect to the absolute coordinates.
    /// NOTE! inner use only, for the moment. Use  Impose_Abs_Coord() if needed.
    void SetAbsCoord(const Coordsys& newpos) { abs_frame.SetCoord(newpos); }
    /// 设置 speed of translation and rotation (as a MotionCoordsys) of the marker
    /// respect to the absolute coordinates.
    /// NOTE! inner use only, for the moment.
    void SetAbsCoord_dt(const Coordsys& newpos_dt) { abs_frame.SetCoord(newpos_dt); }
    /// 设置 speed of translation and rotation (as a MotionCoordsys) of the marker
    /// respect to the absolute coordinates.
    /// NOTE! inner use only, for the moment.
    void SetAbsCoord_dtdt(const Coordsys& newpos_dtdt) { abs_frame.SetCoord(newpos_dtdt); }

    /// 获取 angular speed respect to absolute coordinates,
    /// expressed in  absolute coordinates.
    Vector GetAbsWvel() const { return abs_frame.GetWvel_par(); }

    /// 获取 angular acceleration respect to absolute coordinates,
    /// expressed in  absolute coordinates.
    Vector GetAbsWacc() const { return abs_frame.GetWacc_par(); }

    //
    // Imposed motion
    //

    /// 设置 imposed motion law, for translation on X body axis
    void SetMotion_X(std::shared_ptr<MotionFunction> m_funct);
    /// 设置 imposed motion law, for translation on Y body axis
    void SetMotion_Y(std::shared_ptr<MotionFunction> m_funct);
    /// 设置 imposed motion law, for translation on Z body axis
    void SetMotion_Z(std::shared_ptr<MotionFunction> m_funct);
    /// 设置 imposed motion law, for rotation about an axis
    void SetMotion_ang(std::shared_ptr<MotionFunction> m_funct);
    /// 设置 axis of rotation, if rotation motion law is used.
    void SetMotion_axis(Vector m_axis);

    /// The imposed motion law, for translation on X body axis
    std::shared_ptr<MotionFunction> GetMotion_X() const { return motion_X; }
    /// The imposed motion law, for translation on Y body axis
    std::shared_ptr<MotionFunction> GetMotion_Y() const { return motion_Y; }
    /// The imposed motion law, for translation on Z body axis
    std::shared_ptr<MotionFunction> GetMotion_Z() const { return motion_Z; }
    /// The imposed motion law, for rotation about an axis
    std::shared_ptr<MotionFunction> GetMotion_ang() const { return motion_ang; }
    /// 获取 axis of rotation, if rotation motion law is used.
    Vector GetMotion_axis() const { return motion_axis; }

    /// 设置 way the motion of this marker (if any) is handled (see
    /// the eMotionMarkerMotion enum options).
    void SetMotionType(eMotionMarkerMotion m_motion) { motion_type = m_motion; }

    /// 获取 way the motion of this marker (if any) is handled (see
    /// the eMotionMarkerMotion enum options).
    eMotionMarkerMotion GetMotionType() const { return motion_type; }

    //
    // UPDATING
    //

    /// Updates the time.dependant variables (ex: MotionFunction objects which impose the body-relative motion, etc.)
    void UpdateTime(double mytime);

    /// Given current state, updates auxiliary variables (for example the abs_frame data, containing the absolute
    /// pos/speed/acc of the marker.
    void UpdateState();

    /// Both UpdateTime() and UpdateState() at once.
    void Update(double mytime);

    /// Someone (ex. an MotionExternalObject() ) may send this message to
    /// the marker to tell that time has changed (even if simulation is
    /// not running! - so it is different from the usual UpdateTime() -)
    void UpdatedExternalTime(double prevtime, double mtime);

    //
    // UTILITIES
    //

    MotionVector<> Point_World2Ref(const MotionVector<>& point) const;
    MotionVector<> Point_Ref2World(const MotionVector<>& point) const;
    MotionVector<> Dir_World2Ref(const MotionVector<>& dir) const;
    MotionVector<> Dir_Ref2World(const MotionVector<>& dir) const;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionMarker,0)


}  // end namespace motion

#endif
